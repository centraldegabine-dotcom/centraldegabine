// Teste da comparação de versões do aviso de atualização (só comparação: não usa a rede).
// Uso: update_test.exe
#include <windows.h>

#include <cstdio>
#include <string>

#include "update_check.h"

namespace {

int failures = 0;

void expect(int got, int want, const char *what) {
  const bool ok = (got < 0 && want < 0) || (got > 0 && want > 0) || (got == 0 && want == 0);
  printf("%-52s %s\n", what, ok ? "ok" : "FALHOU");
  if (!ok) ++failures;
}

}  // namespace

int main(int argc, char **argv) {
  using update::CompareVersions;
  // consulta de verdade (precisa de "central_ats_update.ini" ao lado deste .exe):
  //   update_test.exe --check [versao instalada]
  if (argc > 1 && std::string(argv[1]) == "--check") {
    const char *installed = argc > 2 ? argv[2] : "0.7.4-beta";
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const update::Result r = update::Check(installed);
    printf("consultou: %s\nversao: %s\ndisponivel: %s\nurl: %s\nnotas: %s\n", r.checked ? "sim" : "nao",
           r.version.c_str(), r.available ? "sim" : "nao", r.url.c_str(), r.notes.c_str());
    CoUninitialize();
    return r.checked && r.available ? 0 : 1;
  }
  expect(CompareVersions("0.7.4-beta", "0.7.4-beta"), 0, "0.7.4-beta x 0.7.4-beta");
  expect(CompareVersions("0.7.4-beta", "0.7.3"), 1, "0.7.4-beta x 0.7.3 (instalada mais nova)");
  expect(CompareVersions("0.8.0", "0.7.4-beta"), 1, "0.8.0 x 0.7.4-beta (tem versão nova)");
  expect(CompareVersions("0.7.4", "0.7.4-beta"), 1, "estável ganha de -beta com os mesmos números");
  expect(CompareVersions("0.7.4-beta", "0.7.4"), -1, "-beta perde da estável");
  expect(CompareVersions("v0.8.0", "0.7.4"), 1, "v0.8.0 x 0.7.4 (o 'v' do GitHub não atrapalha)");
  expect(CompareVersions("0.7.10", "0.7.9"), 1, "0.7.10 x 0.7.9 (número, não texto)");
  expect(CompareVersions("1.0", "0.99.99"), 1, "1.0 x 0.99.99 (componente que falta vale 0)");
  expect(CompareVersions("0.8.0-beta", "0.8.0-beta"), 0, "0.8.0-beta x 0.8.0-beta");
  printf("\n%s\n", failures ? "FALHOU" : "tudo certo");
  return failures ? 1 : 0;
}
