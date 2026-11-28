// Central ATS - "modo tela" dentro da cabine: a DLL do jogo (central_ats_screen.dll) escreve aqui
// onde está o cursor na tela do GPS e os cliques; o CentralATS.exe lê e repassa para a central.
// Quem cria é a DLL; o app só abre quando existir.
#pragma once

#include <cstdint>

#define CENTRAL_INPUT_SHM_NAME L"Local\\CentralATS_Input_v1"
#define CENTRAL_INPUT_MAGIC 0x31504E49u  // "INP1"

#pragma pack(push, 4)
struct CentralInputShm {
  uint32_t magic;
  volatile uint32_t active;    // 1 = modo tela ligado (mouse mexe o cursor da tela do GPS)
  volatile float cursorX;      // 0..1 na imagem da central (esquerda -> direita)
  volatile float cursorY;      // 0..1 (cima -> baixo)
  volatile uint32_t clickSeq;  // aumenta a cada clique; clickX/clickY = onde foi
  volatile float clickX;
  volatile float clickY;
  volatile uint32_t wheelSeq;  // aumenta a cada giro da rodinha; wheel = quanto (+ para cima)
  volatile int32_t wheel;
  // teclado: o app põe wantKeys = 1 enquanto um campo de texto da central está ativo; aí a DLL tira
  // o teclado do jogo e escreve as teclas aqui (keys[keyHead % 64], keyHead aumenta a cada tecla).
  // Cada tecla: o caractere (UTF-16) ou CENTRAL_KEY_VK | código virtual (Backspace, Enter, setas...)
  volatile uint32_t wantKeys;
  volatile uint32_t keyHead;
  volatile uint32_t keys[64];
  // botão "Ampliar" da tela da cabine: 1 = a central também aparece grande no meio do jogo (lupa)
  volatile uint32_t lupa;
  // em qual tela o cursor está (a DLL escreve): 0 = GPS do painel, 1 = segunda tela (celular no suporte)
  volatile uint32_t target;
};
#define CENTRAL_KEY_VK 0x10000u
#pragma pack(pop)
