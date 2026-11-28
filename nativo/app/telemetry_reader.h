// Central ATS - leitura da memória compartilhada escrita pelo plugin do jogo.
#pragma once

#include <windows.h>

#include <string>

#include "central_ats_shm.h"

class TelemetryReader {
 public:
  ~TelemetryReader();
  // Devolve o JSON da telemetria no formato que a interface espera.
  // Se o jogo não estiver aberto (ou sem o plugin), devolve {"connected":false,...}.
  std::string ReadJson();

 private:
  bool Open();
  bool Snapshot(CentralAtsTelemetry &out);

  HANDLE mapping_ = nullptr;
  const CentralAtsTelemetry *view_ = nullptr;
  ULONGLONG lastTry_ = 0;
};
