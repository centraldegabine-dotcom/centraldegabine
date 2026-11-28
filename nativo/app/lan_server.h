// Central ATS - segunda tela: a Central aberta no navegador de um tablet ou celular, pelo Wi-Fi.
// Servidor HTTP bem simples (só leitura): entrega os arquivos da interface e a telemetria do jogo
// em /api/telemetry (o mesmo formato que a interface usa no navegador). Desligado por padrão.
#pragma once

#include <winsock2.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

class LanServer {
 public:
  ~LanServer() { Stop(); }
  // começa a ouvir na porta (todas as redes do PC); devolve o endereço para abrir no tablet ou ""
  std::string Start(const std::wstring &uiDir, int port);
  void Stop();
  bool Running() const { return listen_ != INVALID_SOCKET; }
  void SetTelemetry(const std::string &json);

 private:
  void Serve(SOCKET s);
  std::wstring uiDir_;
  SOCKET listen_ = INVALID_SOCKET;
  std::thread thread_;
  std::mutex telMutex_;
  std::string telemetry_ = R"({"connected":false,"reason":"sem-jogo"})";
};
