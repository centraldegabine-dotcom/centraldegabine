// Teste da trava do mapa e do Node portátil.
// Uso: maplock_test.exe [--baixar-node]
//   trava e destrava um arquivo, confere que um byte mexido não abre, e (com --baixar-node) baixa o
//   Node oficial, confere o SHA-256 e roda "node -v".
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#include "map_lock.h"
#include "node_download.h"

int fails = 0;
void check(bool ok, const char *what) {
  printf("%s %s\n", ok ? "ok  " : "ERRO", what);
  if (!ok) ++fails;
}

int wmain(int argc, wchar_t **argv) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring plain = std::wstring(tmp) + L"cats-maplock.txt", locked = plain + L".trava";
  std::string text = "mapa de teste";
  for (int i = 0; i < 20000; ++i) text += static_cast<char>('a' + i % 26);
  std::ofstream(plain, std::ios::binary) << text;

  check(MapLockFile(plain, locked), "trava");
  std::ifstream lf(locked, std::ios::binary);
  std::string raw((std::istreambuf_iterator<char>(lf)), std::istreambuf_iterator<char>());
  lf.close();
  check(raw.compare(0, 4, "CAM2") == 0 && raw.find("mapa de teste") == std::string::npos, "arquivo travado nao mostra o conteudo");
  std::string back;
  check(MapUnlockFile(locked, back) && back == text, "destrava igual ao original");
  raw[raw.size() / 2] ^= 1;
  std::ofstream(locked, std::ios::binary | std::ios::trunc) << raw;
  check(!MapUnlockFile(locked, back), "um byte mexido nao abre");
  DeleteFileW(plain.c_str());
  DeleteFileW(locked.c_str());

  // --travar <mapa aberto> <destino>: trava um mapa gerado à mão (testes do gerador) a este PC
  if (argc > 3 && wcscmp(argv[1], L"--travar") == 0) {
    std::string back2;
    check(MapLockFile(argv[2], argv[3]) && MapUnlockFile(argv[3], back2) && !back2.empty(), "mapa travado e abre de novo");
  }
  // --ver <mapa travado> <saída>: abre o mapa deste PC num arquivo, para conferir o conteúdo aqui mesmo
  // (fica neste PC; apague depois)
  if (argc > 3 && wcscmp(argv[1], L"--ver") == 0) {
    std::string a;
    check(MapUnlockFile(argv[2], a) && !a.empty(), "abre o mapa");
    std::ofstream(argv[3], std::ios::binary).write(a.data(), static_cast<std::streamsize>(a.size()));
    return fails ? 1 : 0;
  }
  // --abrir <cópia de um mapa já gerado>: abre (formato antigo vira o novo no lugar) e abre de novo
  if (argc > 2 && wcscmp(argv[1], L"--abrir") == 0) {
    std::string a, b;
    check(MapUnlockFile(argv[2], a) && !a.empty(), "abre o mapa");
    std::ifstream f(argv[2], std::ios::binary);
    char magic[4] = {};
    f.read(magic, 4);
    f.close();
    check(memcmp(magic, "CAM2", 4) == 0, "ficou no formato novo");
    check(MapUnlockFile(argv[2], b) && a == b, "abre de novo igual");
    printf("  %zu bytes, comeca com %.4s\n", a.size(), a.c_str());
  }
  if (argc > 1 && wcscmp(argv[1], L"--baixar-node") == 0) {
    NodeDownloadStart();
    int pct = 0, last = -1;
    std::string err;
    NodeDl s;
    for (int i = 0; i < 1800 && (s = NodeDownloadState(pct, err)) == NodeDl::Running; ++i) {
      if (pct / 10 != last) {
        last = pct / 10;
        printf("  baixando %d%%\n", pct);
      }
      Sleep(100);
    }
    s = NodeDownloadState(pct, err);
    check(s == NodeDl::Done, s == NodeDl::Failed ? err.c_str() : "node baixado e conferido");
    const std::wstring node = NodeLocalPath();
    check(GetFileAttributesW(node.c_str()) != INVALID_FILE_ATTRIBUTES, "node.exe no lugar");
    std::wstring cmd = L"\"" + node + L"\" -v";
    _wsystem((L"\"" + cmd + L"\"").c_str());
  }
  printf(fails ? "\nFALHOU\n" : "\nTUDO CERTO\n");
  return fails ? 1 : 0;
}
