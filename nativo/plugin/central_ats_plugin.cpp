// Central de Cabine - plugin de telemetria para American Truck Simulator / Euro Truck Simulator 2.
// Usa só o SDK oficial da SCS: lê os dados do caminhão e publica numa memória compartilhada
// que o CentralATS.exe lê. Não altera nada no jogo.
//
// Instalação: copie central_ats_plugin.dll para <jogo>\bin\win_x64\plugins\

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdarg>

#include "scssdk_telemetry.h"
#include "eurotrucks2/scssdk_eut2.h"
#include "eurotrucks2/scssdk_telemetry_eut2.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"
#include "common/scssdk_telemetry_common_configs.h"
#include "common/scssdk_telemetry_common_channels.h"
#include "common/scssdk_telemetry_truck_common_channels.h"
#include "common/scssdk_telemetry_trailer_common_channels.h"
#include "common/scssdk_telemetry_common_gameplay_events.h"

#include "central_ats_shm.h"

namespace {

scs_log_t g_log = nullptr;
HANDLE g_mapping = nullptr;
CentralAtsTelemetry *g_shm = nullptr;
// Os callbacks escrevem aqui; no fim de cada quadro copiamos para a memória compartilhada.
CentralAtsTelemetry g_state = {};

void log_line(scs_log_type_t type, const char *fmt, ...) {
  if (!g_log) return;
  char buf[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
  va_end(args);
  g_log(type, buf);
}

void copy_text(char *dst, size_t size, const char *src) {
  strncpy_s(dst, size, src ? src : "", _TRUNCATE);
}

// Cabeça do motorista: memória à parte (a DLL da tela usa para a tela extra presa na cabine)
HANDLE g_headMapping = nullptr;
CentralAtsHead *g_head = nullptr;
CentralAtsHead g_headState = {};

void publish_head() {
  if (!g_head) {
    if (g_headMapping) return;  // já tentou e falhou
    g_headMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(CentralAtsHead), CENTRAL_ATS_HEAD_SHM_NAME);
    if (g_headMapping) g_head = static_cast<CentralAtsHead *>(MapViewOfFile(g_headMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CentralAtsHead)));
    if (!g_head) return;
  }
  g_headState.updatedTick = GetTickCount64();
  const uint32_t seq = g_head->seq + 1;  // ímpar: escrevendo
  g_head->seq = seq;
  MemoryBarrier();
  const size_t skip = offsetof(CentralAtsHead, valid);
  memcpy(reinterpret_cast<char *>(g_head) + skip, reinterpret_cast<const char *>(&g_headState) + skip, sizeof(CentralAtsHead) - skip);
  MemoryBarrier();
  g_head->seq = seq + 1;
}

void close_head() {
  if (g_head) {
    g_headState.valid = 0;
    publish_head();
    UnmapViewOfFile(g_head);
    g_head = nullptr;
  }
  if (g_headMapping) {
    CloseHandle(g_headMapping);
    g_headMapping = nullptr;
  }
}

void publish() {
  if (!g_shm) return;
  g_state.updatedTick = GetTickCount64();
  g_shm->seq = g_shm->seq + 1;  // ímpar: escrevendo
  MemoryBarrier();
  const uint32_t seq = g_shm->seq;
  // copia tudo depois do cabeçalho (version + seq)
  const size_t head = offsetof(CentralAtsTelemetry, updatedTick);
  memcpy(reinterpret_cast<char *>(g_shm) + head, reinterpret_cast<const char *>(&g_state) + head, sizeof(CentralAtsTelemetry) - head);
  MemoryBarrier();
  g_shm->seq = seq + 1;  // par: pronto
  publish_head();
}

bool open_shared_memory() {
  g_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(CentralAtsTelemetry), CENTRAL_ATS_SHM_NAME);
  if (!g_mapping) {
    log_line(SCS_LOG_TYPE_error, "[Central de Cabine] Nao consegui criar a memoria compartilhada (%lu)", GetLastError());
    return false;
  }
  g_shm = static_cast<CentralAtsTelemetry *>(MapViewOfFile(g_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CentralAtsTelemetry)));
  if (!g_shm) {
    log_line(SCS_LOG_TYPE_error, "[Central de Cabine] Nao consegui mapear a memoria compartilhada (%lu)", GetLastError());
    CloseHandle(g_mapping);
    g_mapping = nullptr;
    return false;
  }
  const uint32_t seq = g_shm->seq & ~1u;  // o app pode ter aberto antes de nós
  memset(g_shm, 0, sizeof(CentralAtsTelemetry));
  g_shm->version = CENTRAL_ATS_SHM_VERSION;
  g_shm->seq = seq;
  return true;
}

void close_shared_memory() {
  close_head();
  if (g_shm) {
    g_state.pluginLoaded = 0;
    publish();
    UnmapViewOfFile(g_shm);
    g_shm = nullptr;
  }
  if (g_mapping) {
    CloseHandle(g_mapping);
    g_mapping = nullptr;
  }
}

// ---------- Callbacks de canais ----------

SCSAPI_VOID store_float(const scs_string_t, const scs_u32_t, const scs_value_t *const value, const scs_context_t context) {
  *static_cast<float *>(context) = value ? value->value_float.value : 0.0f;
}

SCSAPI_VOID store_s32(const scs_string_t, const scs_u32_t, const scs_value_t *const value, const scs_context_t context) {
  *static_cast<int32_t *>(context) = value ? value->value_s32.value : 0;
}

SCSAPI_VOID store_u32(const scs_string_t, const scs_u32_t, const scs_value_t *const value, const scs_context_t context) {
  *static_cast<uint32_t *>(context) = value ? value->value_u32.value : 0;
}

SCSAPI_VOID store_bool(const scs_string_t, const scs_u32_t, const scs_value_t *const value, const scs_context_t context) {
  *static_cast<uint8_t *>(context) = value ? (value->value_bool.value ? 1 : 0) : 0;
}

SCSAPI_VOID store_placement(const scs_string_t, const scs_u32_t, const scs_value_t *const value, const scs_context_t) {
  if (!value) return;
  const scs_value_dplacement_t &p = value->value_dplacement;
  g_state.posX = p.position.x;
  g_state.posY = p.position.y;
  g_state.posZ = p.position.z;
  g_state.heading = p.orientation.heading;
  g_state.pitch = p.orientation.pitch;
  g_state.roll = p.orientation.roll;
}

SCSAPI_VOID store_head(const scs_string_t, const scs_u32_t, const scs_value_t *const value, const scs_context_t) {
  if (!value) {
    g_headState.valid = 0;
    return;
  }
  const scs_value_fplacement_t &p = value->value_fplacement;
  g_headState.valid = 1;
  g_headState.x = p.position.x;
  g_headState.y = p.position.y;
  g_headState.z = p.position.z;
  g_headState.heading = p.orientation.heading;
  g_headState.pitch = p.orientation.pitch;
  g_headState.roll = p.orientation.roll;
}

// ---------- Eventos ----------

const scs_named_value_t *find_attr(const scs_telemetry_configuration_t &cfg, const char *name) {
  for (const scs_named_value_t *a = cfg.attributes; a && a->name; ++a) {
    if (strcmp(a->name, name) == 0) return a;
  }
  return nullptr;
}

const char *attr_string(const scs_telemetry_configuration_t &cfg, const char *name) {
  const scs_named_value_t *a = find_attr(cfg, name);
  return (a && a->value.type == SCS_VALUE_TYPE_string) ? a->value.value_string.value : "";
}

float attr_float(const scs_telemetry_configuration_t &cfg, const char *name) {
  const scs_named_value_t *a = find_attr(cfg, name);
  return (a && a->value.type == SCS_VALUE_TYPE_float) ? a->value.value_float.value : 0.0f;
}

uint64_t attr_u64(const scs_telemetry_configuration_t &cfg, const char *name) {
  const scs_named_value_t *a = find_attr(cfg, name);
  if (!a) return 0;
  if (a->value.type == SCS_VALUE_TYPE_u64) return a->value.value_u64.value;
  if (a->value.type == SCS_VALUE_TYPE_u32) return a->value.value_u32.value;
  return 0;
}

SCSAPI_VOID on_frame_end(const scs_event_t, const void *const, const scs_context_t) {
  publish();
}

SCSAPI_VOID on_pause(const scs_event_t event, const void *const, const scs_context_t) {
  g_state.paused = (event == SCS_TELEMETRY_EVENT_paused) ? 1 : 0;
  publish();
}

SCSAPI_VOID on_configuration(const scs_event_t, const void *const event_info, const scs_context_t) {
  const auto *info = static_cast<const scs_telemetry_configuration_t *>(event_info);
  if (strcmp(info->id, SCS_TELEMETRY_CONFIG_truck) == 0) {
    copy_text(g_state.truckBrand, sizeof(g_state.truckBrand), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_brand));
    copy_text(g_state.truckName, sizeof(g_state.truckName), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_name));
    copy_text(g_state.truckId, sizeof(g_state.truckId), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_id));
    g_state.fuelCapacity = attr_float(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_fuel_capacity);
    g_state.rpmMax = attr_float(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_rpm_limit);
    g_state.adblueCapacity = attr_float(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_adblue_capacity);
    g_state.retarderSteps = static_cast<uint32_t>(attr_u64(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_retarder_step_count));
    g_state.forwardGears = static_cast<uint32_t>(attr_u64(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_forward_gear_count));
  } else if (strcmp(info->id, SCS_TELEMETRY_CONFIG_job) == 0) {
    // configuração vazia = sem entrega. A config do job NÃO tem atributo "name" (o SDK lista cargo,
    // cidades, income...), então o teste é "tem algum atributo?" — antes o hasJob ficava sempre 0 e a
    // Central nunca via a entrega (cartão sempre "Sem entrega", sem manobra).
    g_state.hasJob = (info->attributes && info->attributes[0].name) ? 1 : 0;
    copy_text(g_state.cargo, sizeof(g_state.cargo), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo));
    copy_text(g_state.sourceCity, sizeof(g_state.sourceCity), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_city));
    copy_text(g_state.sourceCompany, sizeof(g_state.sourceCompany), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_company));
    copy_text(g_state.destinationCity, sizeof(g_state.destinationCity), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city));
    copy_text(g_state.destinationCompany, sizeof(g_state.destinationCompany), attr_string(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_company));
    g_state.income = attr_u64(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_income);
    g_state.deliveryTimeMin = static_cast<uint32_t>(attr_u64(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_delivery_time));
    g_state.plannedKm = static_cast<uint32_t>(attr_u64(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_planned_distance_km));
    g_state.cargoMass = attr_float(*info, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_mass);
  } else if (strcmp(info->id, SCS_TELEMETRY_CONFIG_trailer) == 0) {
    g_state.trailerAttached = (info->attributes && info->attributes->name) ? 1 : 0;
  }
}

int64_t event_int(const scs_named_value_t *attrs, const char *name) {
  for (const scs_named_value_t *a = attrs; a && a->name; ++a) {
    if (strcmp(a->name, name) != 0) continue;
    switch (a->value.type) {
      case SCS_VALUE_TYPE_s64: return a->value.value_s64.value;
      case SCS_VALUE_TYPE_u64: return static_cast<int64_t>(a->value.value_u64.value);
      case SCS_VALUE_TYPE_s32: return a->value.value_s32.value;
      case SCS_VALUE_TYPE_u32: return a->value.value_u32.value;
      default: return 0;
    }
  }
  return 0;
}

float event_float(const scs_named_value_t *attrs, const char *name) {
  for (const scs_named_value_t *a = attrs; a && a->name; ++a) {
    if (strcmp(a->name, name) == 0 && a->value.type == SCS_VALUE_TYPE_float) return a->value.value_float.value;
  }
  return 0.0f;
}

const char *event_string(const scs_named_value_t *attrs, const char *name) {
  for (const scs_named_value_t *a = attrs; a && a->name; ++a) {
    if (strcmp(a->name, name) == 0 && a->value.type == SCS_VALUE_TYPE_string) return a->value.value_string.value;
  }
  return "";
}

// Guarda multa, pedágio, entrega, balsa e trem para a central mostrar como notificação
SCSAPI_VOID on_gameplay(const scs_event_t, const void *const event_info, const scs_context_t) {
  const auto *info = static_cast<const scs_telemetry_gameplay_event_t *>(event_info);
  const scs_named_value_t *attrs = info->attributes;
  if (strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_job_delivered) == 0 ||
      strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_job_cancelled) == 0) {
    g_state.hasJob = 0;
  }

  const uint32_t seq = g_state.eventCount + 1;
  CentralAtsEvent &e = g_state.events[(seq - 1) % CENTRAL_ATS_MAX_EVENTS];
  memset(&e, 0, sizeof(e));
  copy_text(e.id, sizeof(e.id), info->id);
  if (strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_player_fined) == 0) {
    copy_text(e.text, sizeof(e.text), event_string(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_fine_offence));
    e.amount = event_int(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_fine_amount);
  } else if (strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_player_tollgate_paid) == 0) {
    e.amount = event_int(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_pay_amount);
  } else if (strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_ferry) == 0 ||
             strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_train) == 0) {
    e.amount = event_int(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_pay_amount);
    copy_text(e.text, sizeof(e.text), event_string(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_source_name));
    copy_text(e.text2, sizeof(e.text2), event_string(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_target_name));
  } else if (strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_job_delivered) == 0) {
    e.amount = event_int(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_revenue);
    e.xp = static_cast<int32_t>(event_int(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_earned_xp));
    e.value = event_float(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_cargo_damage);
    copy_text(e.text, sizeof(e.text), g_state.destinationCity);
  } else if (strcmp(info->id, SCS_TELEMETRY_GAMEPLAY_EVENT_job_cancelled) == 0) {
    e.amount = event_int(attrs, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_cancel_penalty);
  }
  e.seq = seq;
  g_state.eventCount = seq;
  publish();
}

// ---------- Abre a Central junto com o jogo ----------
// Sem precisar abrir o app: o plugin abre o CentralATS.exe escondido (só o ícone perto do
// relógio), e ele fecha sozinho quando o jogo fechar. Caminho padrão: a pasta do instalador.
// central_ats_plugin.ini ao lado da DLL pode mudar: "app=C:\...\CentralATS.exe" ou "abrir=0".
void launch_central() {
  if (FindWindowW(L"CentralATSWindow", nullptr)) return;  // já está aberta
  wchar_t exe[MAX_PATH] = {};
  wchar_t base[MAX_PATH];
  if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH)) swprintf_s(exe, L"%s\\Programs\\CentralATS\\CentralATS.exe", base);

  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&launch_central), &self);
  wchar_t ini[MAX_PATH];
  if (self && GetModuleFileNameW(self, ini, MAX_PATH)) {
    wchar_t *dot = wcsrchr(ini, L'.');
    if (dot) wcscpy_s(dot, MAX_PATH - (dot - ini), L".ini");
    FILE *f = nullptr;
    if (_wfopen_s(&f, ini, L"r") == 0 && f) {
      char line[600];
      while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strcmp(line, "abrir=0") == 0) {
          fclose(f);
          return;
        }
        if (strncmp(line, "app=", 4) == 0) MultiByteToWideChar(CP_UTF8, 0, line + 4, -1, exe, MAX_PATH);
      }
      fclose(f);
    }
  }
  if (!exe[0] || GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
    log_line(SCS_LOG_TYPE_warning, "[Central de Cabine] CentralATS.exe nao encontrado; abra a Central pelo atalho");
    return;
  }
  wchar_t cmd[MAX_PATH + 16];
  swprintf_s(cmd, L"\"%s\" --auto", exe);
  wchar_t dir[MAX_PATH];
  wcscpy_s(dir, exe);
  if (wchar_t *slash = wcsrchr(dir, L'\\')) *slash = 0;
  STARTUPINFOW si = {sizeof(si)};
  PROCESS_INFORMATION pi = {};
  // fora do "job" do jogo, quando der: a Steam acompanha os processos do jogo, e a Central (com o adb do
  // celular) aberta por ele fazia a Steam achar que o jogo continuava aberto depois de fechar
  BOOL ok = CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB, nullptr, dir, &si, &pi);
  if (!ok) ok = CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, dir, &si, &pi);
  if (ok) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log_line(SCS_LOG_TYPE_message, "[Central de Cabine] Central aberta junto com o jogo");
  }
}

}  // namespace

// ---------- Entrada do SDK ----------

SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t *const params) {
  if (version != SCS_TELEMETRY_VERSION_1_01 && version != SCS_TELEMETRY_VERSION_1_00) {
    return SCS_RESULT_unsupported;
  }
  const auto *p = static_cast<const scs_telemetry_init_params_v100_t *>(params);
  g_log = p->common.log;

  memset(&g_state, 0, sizeof(g_state));
  g_state.version = CENTRAL_ATS_SHM_VERSION;
  g_state.pluginLoaded = 1;
  g_state.paused = 1;
  g_state.gameVersion = p->common.game_version;
  if (strcmp(p->common.game_id, SCS_GAME_ID_ATS) == 0) g_state.game = CENTRAL_GAME_ATS;
  else if (strcmp(p->common.game_id, SCS_GAME_ID_EUT2) == 0) g_state.game = CENTRAL_GAME_ETS2;

  if (!open_shared_memory()) {
    g_log = nullptr;
    return SCS_RESULT_generic_error;
  }

  const bool events_ok =
      p->register_for_event(SCS_TELEMETRY_EVENT_frame_end, on_frame_end, nullptr) == SCS_RESULT_ok &&
      p->register_for_event(SCS_TELEMETRY_EVENT_paused, on_pause, nullptr) == SCS_RESULT_ok &&
      p->register_for_event(SCS_TELEMETRY_EVENT_started, on_pause, nullptr) == SCS_RESULT_ok &&
      p->register_for_event(SCS_TELEMETRY_EVENT_configuration, on_configuration, nullptr) == SCS_RESULT_ok;
  if (!events_ok) {
    log_line(SCS_LOG_TYPE_error, "[Central de Cabine] Nao consegui registrar os eventos");
    close_shared_memory();
    g_log = nullptr;
    return SCS_RESULT_generic_error;
  }
  // gameplay só existe a partir da API 1.01; se falhar, seguimos sem
  p->register_for_event(SCS_TELEMETRY_EVENT_gameplay, on_gameplay, nullptr);

  const auto reg = [&](const char *name, scs_value_type_t type, scs_telemetry_channel_callback_t cb, void *ctx) {
    p->register_for_channel(name, SCS_U32_NIL, type, SCS_TELEMETRY_CHANNEL_FLAG_no_value, cb, ctx);
  };
  reg(SCS_TELEMETRY_CHANNEL_game_time, SCS_VALUE_TYPE_u32, store_u32, &g_state.gameTimeMin);
  reg(SCS_TELEMETRY_CHANNEL_next_rest_stop, SCS_VALUE_TYPE_s32, store_s32, &g_state.nextRestMin);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_world_placement, SCS_VALUE_TYPE_dplacement, store_placement, nullptr);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_head_offset, SCS_VALUE_TYPE_fplacement, store_head, nullptr);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_speed, SCS_VALUE_TYPE_float, store_float, &g_state.speed);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_engine_rpm, SCS_VALUE_TYPE_float, store_float, &g_state.rpm);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_displayed_gear, SCS_VALUE_TYPE_s32, store_s32, &g_state.gear);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_cruise_control, SCS_VALUE_TYPE_float, store_float, &g_state.cruiseSpeed);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_fuel, SCS_VALUE_TYPE_float, store_float, &g_state.fuel);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_fuel_average_consumption, SCS_VALUE_TYPE_float, store_float, &g_state.fuelAvg);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_fuel_range, SCS_VALUE_TYPE_float, store_float, &g_state.fuelRange);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_fuel_warning, SCS_VALUE_TYPE_bool, store_bool, &g_state.fuelWarning);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_oil_temperature, SCS_VALUE_TYPE_float, store_float, &g_state.oilTemp);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_water_temperature, SCS_VALUE_TYPE_float, store_float, &g_state.waterTemp);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_battery_voltage, SCS_VALUE_TYPE_float, store_float, &g_state.battery);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_brake_air_pressure, SCS_VALUE_TYPE_float, store_float, &g_state.airPressure);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_odometer, SCS_VALUE_TYPE_float, store_float, &g_state.odometer);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_engine_enabled, SCS_VALUE_TYPE_bool, store_bool, &g_state.engineOn);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_electric_enabled, SCS_VALUE_TYPE_bool, store_bool, &g_state.electricOn);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_parking_brake, SCS_VALUE_TYPE_bool, store_bool, &g_state.parkingBrake);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_light_low_beam, SCS_VALUE_TYPE_bool, store_bool, &g_state.lowBeam);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_light_high_beam, SCS_VALUE_TYPE_bool, store_bool, &g_state.highBeam);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_light_lblinker, SCS_VALUE_TYPE_bool, store_bool, &g_state.blinkerLeft);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_light_rblinker, SCS_VALUE_TYPE_bool, store_bool, &g_state.blinkerRight);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_engine, SCS_VALUE_TYPE_float, store_float, &g_state.wearEngine);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_transmission, SCS_VALUE_TYPE_float, store_float, &g_state.wearTransmission);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_cabin, SCS_VALUE_TYPE_float, store_float, &g_state.wearCabin);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_chassis, SCS_VALUE_TYPE_float, store_float, &g_state.wearChassis);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_wheels, SCS_VALUE_TYPE_float, store_float, &g_state.wearWheels);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_navigation_distance, SCS_VALUE_TYPE_float, store_float, &g_state.navDistance);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_navigation_time, SCS_VALUE_TYPE_float, store_float, &g_state.navTime);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_navigation_speed_limit, SCS_VALUE_TYPE_float, store_float, &g_state.navSpeedLimit);
  // painel do motorista
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_effective_throttle, SCS_VALUE_TYPE_float, store_float, &g_state.throttle);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_effective_brake, SCS_VALUE_TYPE_float, store_float, &g_state.brake);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_adblue, SCS_VALUE_TYPE_float, store_float, &g_state.adblue);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_retarder_level, SCS_VALUE_TYPE_u32, store_u32, &g_state.retarder);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_motor_brake, SCS_VALUE_TYPE_bool, store_bool, &g_state.motorBrake);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_hazard_warning, SCS_VALUE_TYPE_bool, store_bool, &g_state.hazard);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_wipers, SCS_VALUE_TYPE_bool, store_bool, &g_state.wipers);
  reg(SCS_TELEMETRY_TRUCK_CHANNEL_differential_lock, SCS_VALUE_TYPE_bool, store_bool, &g_state.diffLock);
  reg(SCS_TELEMETRY_TRAILER_CHANNEL_cargo_damage, SCS_VALUE_TYPE_float, store_float, &g_state.cargoDamage);
  reg(SCS_TELEMETRY_TRAILER_CHANNEL_wear_body, SCS_VALUE_TYPE_float, store_float, &g_state.trailerBody);
  reg(SCS_TELEMETRY_TRAILER_CHANNEL_wear_chassis, SCS_VALUE_TYPE_float, store_float, &g_state.trailerChassis);
  reg(SCS_TELEMETRY_TRAILER_CHANNEL_wear_wheels, SCS_VALUE_TYPE_float, store_float, &g_state.trailerWheels);

  publish();
  log_line(SCS_LOG_TYPE_message, "[Central de Cabine] Plugin carregado (%s %u.%u)", p->common.game_id,
           SCS_GET_MAJOR_VERSION(p->common.game_version), SCS_GET_MINOR_VERSION(p->common.game_version));
  launch_central();
  return SCS_RESULT_ok;
}

SCSAPI_VOID scs_telemetry_shutdown(void) {
  // o jogo desregistra os callbacks sozinho
  close_shared_memory();
  g_log = nullptr;
}

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_DETACH) close_shared_memory();
  return TRUE;
}
