// Teste da segunda tela sem o app: serve a pasta ../public na porta 8091 por 20 s
#include "lan_server.h"
#include <cstdio>
int main(int argc, char **argv) {
  LanServer s;
  wchar_t dir[MAX_PATH];
  MultiByteToWideChar(CP_UTF8, 0, argc > 1 ? argv[1] : ".", -1, dir, MAX_PATH);
  const std::string url = s.Start(dir, 8091);
  printf("url=%s running=%d\n", url.c_str(), s.Running() ? 1 : 0);
  fflush(stdout);
  s.SetTelemetry("{\"connected\":true,\"teste\":1}");
  Sleep(20000);
  s.Stop();
  return 0;
}
