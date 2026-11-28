// Central ATS - comando de voz ("quanto falta?", "próxima música", "abrir o mapa"...).
// Usa o reconhecimento de fala do próprio Windows (português, sem internet), com uma lista fixa de
// frases: entende só os comandos da Central, o que funciona bem mesmo com o barulho do jogo.
#pragma once

#include <windows.h>

#include <atomic>
#include <string>

class VoiceCommand {
 public:
  // Cada resposta vai para `target` como `msg` com um std::string* (JSON) em lParam.
  VoiceCommand(HWND target, UINT msg) : target_(target), msg_(msg) {}
  // Escuta uma frase (até ~6 s) numa thread; manda {"type":"voiceCmd","state":"ouvindo"|"ok"|"nada"|"erro",...}
  void Listen();
  // Fala livre (o que pesquisar/tocar), depois de um comando como "pesquisar no youtube". Usa o ditado do
  // Windows, que precisa do "Reconhecimento de fala online" ligado. Manda {"type":"voiceFree","purpose",...}
  void ListenFree(const std::string &purpose);

 private:
  void Post(const std::string &json);

  HWND target_;
  UINT msg_;
  std::atomic<bool> busy_{false};
};
