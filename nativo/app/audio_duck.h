// Central ATS - abaixa o volume dos outros apps (Spotify, navegador...) enquanto a voz
// da navegação fala, como o Android Auto faz. O jogo e a própria central não são mexidos.
// Os volumes originais ficam também num arquivo: se a central fechar no meio de uma fala,
// a próxima vez que ela abrir devolve o volume (senão os apps ficariam baixinhos para sempre).
#pragma once

#include <windows.h>

#include <map>
#include <string>

class AudioDuck {
 public:
  AudioDuck();
  ~AudioDuck();
  void Duck(float level);  // ex.: 0.25 = 25% do volume original
  void Restore();          // fim da fala (o volume pela velocidade continua valendo)
  // volume pela velocidade: 1 = volume original; menor parado (a estrada barulhenta pede mais som)
  void SetSpeedLevel(float level);
  void Tick();  // chamado pelo timer do app: devolve o volume se ninguém pediu em 30 s

 private:
  void Apply();  // volume de cada app = original x fala x velocidade; tudo 1 = devolve o original
  void Save();
  std::map<DWORD, float> saved_;  // processo -> volume original
  float duck_ = 1.0f, speed_ = 1.0f;
  ULONGLONG duckedAt_ = 0;
  std::wstring file_;
};
