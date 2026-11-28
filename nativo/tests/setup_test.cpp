// Teste da procura dos jogos (Ajustes > Instalação): só lê, não instala nada.
// Uso: setup_test.exe <pasta do app, com jogo\> [pasta do ATS já conhecida]
#include <windows.h>

#include <cstdio>
#include <string>

#include "game_setup.h"

int wmain(int argc, wchar_t **argv) {
  if (argc < 2) {
    printf("uso: setup_test.exe <pasta do app> [pasta do ATS]\n");
    return 2;
  }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const std::string j = GameSetupJson(argv[1], argc > 2 ? argv[2] : L"");
  printf("%s\n", j.c_str());
  printf("precisa atualizar algum jogo: %s\n", GameSetupNeedsAttention(argv[1], argc > 2 ? argv[2] : L"") ? "sim" : "nao");
  // instalar num lugar que não é jogo tem que recusar
  const std::string err = GameSetupInstall(argv[1], L"C:\\Windows");
  printf("instalar em C:\\Windows: %s\n", err.empty() ? "ERRO: aceitou" : err.c_str());
  return err.empty() ? 1 : 0;
}
