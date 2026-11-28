#include "telemetry_reader.h"

#include <cstring>

#include "json.h"

namespace {

constexpr double MS_TO_KMH = 3.6;
// sem quadro novo por esse tempo = jogo fechou ou travou
constexpr ULONGLONG STALE_MS = 10000;

std::string text(const char *s, size_t size) {
  return std::string(s, strnlen(s, size));
}

float worst(float a, float b) { return a > b ? a : b; }

}  // namespace

TelemetryReader::~TelemetryReader() {
  if (view_) UnmapViewOfFile(view_);
  if (mapping_) CloseHandle(mapping_);
}

bool TelemetryReader::Open() {
  if (view_) return true;
  // o plugin cria a memória quando o jogo abre; tenta de novo a cada 2 s
  const ULONGLONG now = GetTickCount64();
  if (now - lastTry_ < 2000) return false;
  lastTry_ = now;
  mapping_ = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_ATS_SHM_NAME);
  if (!mapping_) return false;
  view_ = static_cast<const CentralAtsTelemetry *>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, sizeof(CentralAtsTelemetry)));
  if (!view_) {
    CloseHandle(mapping_);
    mapping_ = nullptr;
    return false;
  }
  return true;
}

bool TelemetryReader::Snapshot(CentralAtsTelemetry &out) {
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint32_t before = view_->seq;
    if (before & 1) {
      YieldProcessor();
      continue;
    }
    MemoryBarrier();
    memcpy(&out, const_cast<const CentralAtsTelemetry *>(view_), sizeof(out));
    MemoryBarrier();
    if (view_->seq == before) return out.version == CENTRAL_ATS_SHM_VERSION;
  }
  return false;
}

std::string TelemetryReader::ReadJson() {
  CentralAtsTelemetry t;
  if (!Open() || !Snapshot(t) || !t.pluginLoaded) {
    return R"({"connected":false,"reason":"sem-jogo"})";
  }
  if (GetTickCount64() - t.updatedTick > STALE_MS) {
    // memória ainda existe, mas o jogo parou de mandar dados
    if (view_) UnmapViewOfFile(view_);
    if (mapping_) CloseHandle(mapping_);
    view_ = nullptr;
    mapping_ = nullptr;
    return R"({"connected":false,"reason":"sem-jogo"})";
  }

  const char *gameName = t.game == CENTRAL_GAME_ATS ? "ATS" : t.game == CENTRAL_GAME_ETS2 ? "ETS2" : "?";
  const bool cruise = t.cruiseSpeed > 0.1f;

  std::string j;
  j.reserve(2048);
  j += "{\"connected\":true,\"native\":true";
  j += ",\"game\":{\"connected\":true,\"gameName\":" + json::str(gameName);
  j += ",\"paused\":" + json::boolean(t.paused);
  j += ",\"version\":" + json::str(std::to_string(t.gameVersion >> 16) + "." + std::to_string(t.gameVersion & 0xffff));
  // tempos em minutos (a interface aceita número ou data ISO)
  j += ",\"time\":" + json::num(t.gameTimeMin);
  j += ",\"nextRestStopTime\":" + json::num(t.nextRestMin) + "}";

  j += ",\"truck\":{\"make\":" + json::str(text(t.truckBrand, sizeof(t.truckBrand)));
  j += ",\"model\":" + json::str(text(t.truckName, sizeof(t.truckName)));
  j += ",\"speed\":" + json::num(t.speed * MS_TO_KMH);
  j += ",\"cruiseControlOn\":" + json::boolean(cruise);
  j += ",\"cruiseControlSpeed\":" + json::num(t.cruiseSpeed * MS_TO_KMH);
  j += ",\"odometer\":" + json::num(t.odometer);
  j += ",\"displayedGear\":" + json::num(t.gear);
  j += ",\"engineRpm\":" + json::num(t.rpm);
  j += ",\"engineRpmMax\":" + json::num(t.rpmMax);
  j += ",\"engineOn\":" + json::boolean(t.engineOn);
  j += ",\"electricOn\":" + json::boolean(t.electricOn);
  j += ",\"parkBrakeOn\":" + json::boolean(t.parkingBrake);
  j += ",\"fuel\":" + json::num(t.fuel);
  j += ",\"fuelCapacity\":" + json::num(t.fuelCapacity);
  j += ",\"fuelAverageConsumption\":" + json::num(t.fuelAvg);
  j += ",\"fuelRange\":" + json::num(t.fuelRange);
  j += ",\"fuelWarningOn\":" + json::boolean(t.fuelWarning);
  j += ",\"oilTemperature\":" + json::num(t.oilTemp);
  j += ",\"waterTemperature\":" + json::num(t.waterTemp);
  j += ",\"batteryVoltage\":" + json::num(t.battery);
  j += ",\"airPressure\":" + json::num(t.airPressure);
  j += ",\"lightsBeamLowOn\":" + json::boolean(t.lowBeam);
  j += ",\"lightsBeamHighOn\":" + json::boolean(t.highBeam);
  j += ",\"blinkerLeftOn\":" + json::boolean(t.blinkerLeft);
  j += ",\"blinkerRightOn\":" + json::boolean(t.blinkerRight);
  j += ",\"wearEngine\":" + json::num(t.wearEngine);
  j += ",\"wearTransmission\":" + json::num(t.wearTransmission);
  j += ",\"wearCabin\":" + json::num(t.wearCabin);
  j += ",\"wearChassis\":" + json::num(t.wearChassis);
  j += ",\"wearWheels\":" + json::num(t.wearWheels);
  j += ",\"throttle\":" + json::num(t.throttle);
  j += ",\"brake\":" + json::num(t.brake);
  j += ",\"adblue\":" + json::num(t.adblue);
  j += ",\"adblueCapacity\":" + json::num(t.adblueCapacity);
  j += ",\"retarder\":" + json::num(t.retarder);
  j += ",\"retarderSteps\":" + json::num(t.retarderSteps);
  j += ",\"forwardGears\":" + json::num(t.forwardGears);
  j += ",\"motorBrakeOn\":" + json::boolean(t.motorBrake);
  j += ",\"hazardOn\":" + json::boolean(t.hazard);
  j += ",\"wipersOn\":" + json::boolean(t.wipers);
  j += ",\"diffLockOn\":" + json::boolean(t.diffLock);
  j += ",\"placement\":{\"x\":" + json::num(t.posX) + ",\"y\":" + json::num(t.posY) + ",\"z\":" + json::num(t.posZ);
  j += ",\"heading\":" + json::num(t.heading) + ",\"pitch\":" + json::num(t.pitch) + ",\"roll\":" + json::num(t.roll) + "}}";

  j += ",\"trailer\":{\"attached\":" + json::boolean(t.trailerAttached);
  j += ",\"name\":" + json::str(text(t.cargo, sizeof(t.cargo)));
  j += ",\"mass\":" + json::num(t.cargoMass);
  j += ",\"cargoDamage\":" + json::num(t.cargoDamage);
  j += ",\"wear\":" + json::num(worst(t.trailerBody, worst(t.trailerChassis, t.trailerWheels))) + "}";

  if (t.hasJob) {
    j += ",\"job\":{\"income\":" + json::num(static_cast<double>(t.income));
    j += ",\"sourceCity\":" + json::str(text(t.sourceCity, sizeof(t.sourceCity)));
    j += ",\"sourceCompany\":" + json::str(text(t.sourceCompany, sizeof(t.sourceCompany)));
    j += ",\"destinationCity\":" + json::str(text(t.destinationCity, sizeof(t.destinationCity)));
    j += ",\"destinationCompany\":" + json::str(text(t.destinationCompany, sizeof(t.destinationCompany)));
    j += ",\"plannedKm\":" + json::num(t.plannedKm);
    // minuto do jogo em que vence o prazo (0 = sem prazo, ex.: frete rápido sem horário)
    j += ",\"deliveryTime\":" + json::num(t.deliveryTimeMin) + "}";
  } else {
    j += ",\"job\":{}";
  }

  j += ",\"navigation\":{\"estimatedDistance\":" + json::num(t.navDistance);
  j += ",\"estimatedTime\":" + json::num(t.navTime / 60.0);
  j += ",\"speedLimit\":" + json::num(t.navSpeedLimit * MS_TO_KMH) + "}";

  // últimos eventos (a interface ignora os que já mostrou, pelo número seq)
  j += ",\"events\":[";
  bool first = true;
  for (const CentralAtsEvent &e : t.events) {
    if (!e.seq) continue;
    if (!first) j += ",";
    first = false;
    j += "{\"seq\":" + json::num(e.seq) + ",\"id\":" + json::str(text(e.id, sizeof(e.id)));
    j += ",\"text\":" + json::str(text(e.text, sizeof(e.text))) + ",\"text2\":" + json::str(text(e.text2, sizeof(e.text2)));
    j += ",\"amount\":" + json::num(static_cast<double>(e.amount)) + ",\"value\":" + json::num(e.value) + ",\"xp\":" + json::num(e.xp) + "}";
  }
  j += "]}";
  return j;
}
