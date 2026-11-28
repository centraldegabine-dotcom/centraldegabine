// Teste sem o jogo: carrega central_ats_plugin.dll fingindo ser o ATS, manda dados falsos
// pelos callbacks do SDK e confere o JSON que o app lê da memória compartilhada.
// Uso: plugin_test.exe caminho\central_ats_plugin.dll

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "scssdk_telemetry.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"
#include "common/scssdk_telemetry_common_configs.h"
#include "telemetry_reader.h"

namespace {

struct Channel {
  scs_telemetry_channel_callback_t cb;
  scs_context_t ctx;
};
std::map<std::string, Channel> g_channels;
std::map<scs_event_t, scs_telemetry_event_callback_t> g_events;
int g_failures = 0;

SCSAPI_RESULT reg_event(const scs_event_t event, const scs_telemetry_event_callback_t cb, const scs_context_t) {
  g_events[event] = cb;
  return SCS_RESULT_ok;
}
SCSAPI_RESULT unreg_event(const scs_event_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT reg_channel(const scs_string_t name, const scs_u32_t, const scs_value_type_t, const scs_u32_t,
                          const scs_telemetry_channel_callback_t cb, const scs_context_t ctx) {
  g_channels[name] = {cb, ctx};
  return SCS_RESULT_ok;
}
SCSAPI_RESULT unreg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t) { return SCS_RESULT_ok; }
SCSAPI_VOID game_log(const scs_log_type_t, const scs_string_t msg) { printf("  [log do jogo] %s\n", msg); }

void send_float(const char *name, float v) {
  scs_value_t value = {};
  value.type = SCS_VALUE_TYPE_float;
  value.value_float.value = v;
  auto it = g_channels.find(name);
  if (it == g_channels.end()) { printf("  FALHOU: canal %s nao registrado\n", name); ++g_failures; return; }
  it->second.cb(name, SCS_U32_NIL, &value, it->second.ctx);
}

void send_s32(const char *name, int v) {
  scs_value_t value = {};
  value.type = SCS_VALUE_TYPE_s32;
  value.value_s32.value = v;
  auto &c = g_channels.at(name);
  c.cb(name, SCS_U32_NIL, &value, c.ctx);
}

void send_u32(const char *name, unsigned v) {
  scs_value_t value = {};
  value.type = SCS_VALUE_TYPE_u32;
  value.value_u32.value = v;
  auto &c = g_channels.at(name);
  c.cb(name, SCS_U32_NIL, &value, c.ctx);
}

void expect(const std::string &json, const char *piece) {
  if (json.find(piece) == std::string::npos) {
    printf("  FALHOU: esperava encontrar %s\n", piece);
    ++g_failures;
  } else {
    printf("  ok: %s\n", piece);
  }
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    printf("uso: plugin_test.exe central_ats_plugin.dll\n");
    return 2;
  }
  HMODULE dll = LoadLibraryA(argv[1]);
  if (!dll) { printf("nao carregou a DLL (%lu)\n", GetLastError()); return 1; }
  using init_fn = scs_result_t(SCSAPIFUNC *)(scs_u32_t, const scs_telemetry_init_params_t *);
  using shutdown_fn = void(SCSAPIFUNC *)();
  auto init = reinterpret_cast<init_fn>(GetProcAddress(dll, "scs_telemetry_init"));
  auto shutdown = reinterpret_cast<shutdown_fn>(GetProcAddress(dll, "scs_telemetry_shutdown"));
  if (!init || !shutdown) { printf("FALHOU: a DLL nao exporta scs_telemetry_init/shutdown\n"); return 1; }
  printf("DLL carregada, exports ok\n");

  TelemetryReader reader;
  std::string before = reader.ReadJson();
  printf("antes do jogo: %s\n", before.c_str());
  expect(before, "\"connected\":false");

  scs_telemetry_init_params_v101_t params = {};
  params.common.game_name = "American Truck Simulator";
  params.common.game_id = SCS_GAME_ID_ATS;
  params.common.game_version = SCS_TELEMETRY_ATS_GAME_VERSION_CURRENT;
  params.common.log = game_log;
  params.register_for_event = reg_event;
  params.unregister_from_event = unreg_event;
  params.register_for_channel = reg_channel;
  params.unregister_from_channel = unreg_channel;
  if (init(SCS_TELEMETRY_VERSION_1_01, &params) != SCS_RESULT_ok) { printf("FALHOU: init\n"); return 1; }
  printf("init ok: %zu canais, %zu eventos registrados\n", g_channels.size(), g_events.size());

  // configuração do caminhão e da entrega
  scs_named_value_t truck[4] = {};
  truck[0].name = SCS_TELEMETRY_CONFIG_ATTRIBUTE_brand; truck[0].index = SCS_U32_NIL;
  truck[0].value.type = SCS_VALUE_TYPE_string; truck[0].value.value_string.value = "Kenworth";
  truck[1].name = SCS_TELEMETRY_CONFIG_ATTRIBUTE_name; truck[1].index = SCS_U32_NIL;
  truck[1].value.type = SCS_VALUE_TYPE_string; truck[1].value.value_string.value = "W990";
  truck[2].name = SCS_TELEMETRY_CONFIG_ATTRIBUTE_fuel_capacity; truck[2].index = SCS_U32_NIL;
  truck[2].value.type = SCS_VALUE_TYPE_float; truck[2].value.value_float.value = 1135.0f;
  scs_telemetry_configuration_t cfg = {SCS_TELEMETRY_CONFIG_truck, truck};
  g_events[SCS_TELEMETRY_EVENT_configuration](SCS_TELEMETRY_EVENT_configuration, &cfg, nullptr);

  scs_named_value_t job[4] = {};
  job[0].name = SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city; job[0].index = SCS_U32_NIL;
  job[0].value.type = SCS_VALUE_TYPE_string; job[0].value.value_string.value = "Phoenix";
  job[1].name = SCS_TELEMETRY_CONFIG_ATTRIBUTE_income; job[1].index = SCS_U32_NIL;
  job[1].value.type = SCS_VALUE_TYPE_u64; job[1].value.value_u64.value = 31500;
  job[2].name = SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo; job[2].index = SCS_U32_NIL;
  job[2].value.type = SCS_VALUE_TYPE_string; job[2].value.value_string.value = "Maçãs \"frescas\"";
  scs_telemetry_configuration_t jobCfg = {SCS_TELEMETRY_CONFIG_job, job};
  g_events[SCS_TELEMETRY_EVENT_configuration](SCS_TELEMETRY_EVENT_configuration, &jobCfg, nullptr);

  g_events[SCS_TELEMETRY_EVENT_started](SCS_TELEMETRY_EVENT_started, nullptr, nullptr);
  send_float("truck.speed", 25.0f);  // 90 km/h
  send_s32("truck.displayed.gear", 11);
  send_u32("game.time", 1440 + 9 * 60 + 30);  // terça 09:30
  send_float("truck.navigation.distance", 123456.0f);
  send_float("truck.navigation.speed.limit", 29.0576f);  // 65 mph
  g_events[SCS_TELEMETRY_EVENT_frame_end](SCS_TELEMETRY_EVENT_frame_end, nullptr, nullptr);

  // uma multa por excesso de velocidade
  scs_named_value_t fine[3] = {};
  fine[0].name = "fine.offence"; fine[0].index = SCS_U32_NIL;
  fine[0].value.type = SCS_VALUE_TYPE_string; fine[0].value.value_string.value = "speeding";
  fine[1].name = "fine.amount"; fine[1].index = SCS_U32_NIL;
  fine[1].value.type = SCS_VALUE_TYPE_s64; fine[1].value.value_s64.value = 500;
  scs_telemetry_gameplay_event_t fineEvent = {"player.fined", fine};
  if (g_events.count(SCS_TELEMETRY_EVENT_gameplay)) {
    g_events[SCS_TELEMETRY_EVENT_gameplay](SCS_TELEMETRY_EVENT_gameplay, &fineEvent, nullptr);
  } else {
    printf("  FALHOU: evento gameplay nao registrado\n");
    ++g_failures;
  }

  Sleep(2100);  // o leitor tenta abrir a memória a cada 2 s
  const std::string j = reader.ReadJson();
  printf("com o jogo:\n%s\n", j.c_str());
  expect(j, "\"connected\":true");
  expect(j, "\"gameName\":\"ATS\"");
  expect(j, "\"paused\":false");
  expect(j, "\"make\":\"Kenworth\"");
  expect(j, "\"speed\":90");
  expect(j, "\"displayedGear\":11");
  expect(j, "\"time\":2010");
  expect(j, "\"destinationCity\":\"Phoenix\"");
  expect(j, "\"income\":31500");
  expect(j, "\"name\":\"Maçãs \\\"frescas\\\"\"");
  expect(j, "\"estimatedDistance\":123456");
  expect(j, "\"speedLimit\":104.6");
  expect(j, "\"id\":\"player.fined\",\"text\":\"speeding\"");
  expect(j, "\"amount\":500");

  // --hold N: continua mandando dados por N segundos, como se estivesse dirigindo (para ver no app)
  if (argc >= 4 && strcmp(argv[2], "--hold") == 0) {
    const int seconds = atoi(argv[3]);
    printf("simulando direcao por %d s...\n", seconds);
    double x = 0, z = 0, heading = 0.1;
    for (int i = 0; i < seconds * 20; ++i) {
      const float speed = 24.0f + 3.0f * static_cast<float>(sin(i / 40.0));
      heading += 0.0015;
      x -= sin(heading * 6.2832) * speed * 0.05 * 20;
      z -= cos(heading * 6.2832) * speed * 0.05 * 20;
      scs_value_t pl = {};
      pl.type = SCS_VALUE_TYPE_dplacement;
      pl.value_dplacement.position.x = x;
      pl.value_dplacement.position.z = z;
      pl.value_dplacement.orientation.heading = static_cast<float>(heading - floor(heading));
      g_channels.at("truck.world.placement").cb("truck.world.placement", SCS_U32_NIL, &pl, g_channels.at("truck.world.placement").ctx);
      send_float("truck.speed", speed);
      send_float("truck.engine.rpm", 1300.0f + speed * 10);
      send_float("truck.fuel.amount", 700.0f);
      send_float("truck.navigation.distance", 123456.0f - i * 30.0f);
      send_float("truck.navigation.time", 5400.0f - i);
      send_u32("game.time", 1440 + 9 * 60 + 30 + i / 40);
      g_events[SCS_TELEMETRY_EVENT_frame_end](SCS_TELEMETRY_EVENT_frame_end, nullptr, nullptr);
      Sleep(50);
    }
  }

  shutdown();
  const std::string after = reader.ReadJson();
  printf("depois de fechar o jogo: %s\n", after.c_str());
  expect(after, "\"connected\":false");
  FreeLibrary(dll);

  printf(g_failures ? "\n%d FALHA(S)\n" : "\nTUDO CERTO\n", g_failures);
  return g_failures ? 1 : 0;
}
