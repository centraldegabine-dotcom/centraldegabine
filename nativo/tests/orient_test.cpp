// Teste sem o jogo da auto-medição (área visível + orientação) da central_ats_screen.dll, de ponta a ponta:
// um "jogo" tem o GPS 1024x1024 e uma "cabine" que mostra a área 256,384 - 768,640 dele na imagem final,
// às vezes espelhada e/ou de cabeça para baixo (como o modelo 3D de cada caminhão faz). O "app" pede a
// auto-medição pela memória compartilhada e a DLL tem que responder o flip e a área que a cabine mostra.
// Uso: orient_test.exe <pasta com central_ats_screen.dll e um .ini com "1024x1024 256 384 768 640 flipy">
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "scssdk_telemetry.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"
#include "central_ats_screen_shm.h"
#include "central_ats_shm.h"

namespace {
SCSAPI_RESULT reg_event(const scs_event_t, const scs_telemetry_event_callback_t, const scs_context_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT unreg_event(const scs_event_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT reg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t, const scs_u32_t, const scs_telemetry_channel_callback_t, const scs_context_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT unreg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t) { return SCS_RESULT_ok; }
SCSAPI_VOID game_log(const scs_log_type_t, const scs_string_t) {}

constexpr UINT kAx0 = 256, kAy0 = 384, kAx1 = 768, kAy1 = 640, kAw = kAx1 - kAx0, kAh = kAy1 - kAy0;
constexpr UINT kSx = 500, kSy = 300;  // onde a tela do GPS aparece na imagem final
}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) { printf("uso: orient_test.exe pasta\n"); return 2; }

  // a "Central" aberta (o app): uma imagem cinza qualquer, com o relógio andando
  const DWORD size = sizeof(CentralScreenHeader) + CENTRAL_SCREEN_MAX_BYTES;
  HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, CENTRAL_SCREEN_SHM_NAME);
  auto *frame = static_cast<CentralScreenHeader *>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, size));
  frame->magic = CENTRAL_SCREEN_MAGIC;
  frame->width = 800;
  frame->height = 450;
  frame->stride = 800 * 4;
  memset(central_screen_pixels(frame), 120, 800 * 450 * 4);
  frame->updatedTick = GetTickCount64();
  frame->seq = 2;

  // telemetria do plugin: um caminhão de mod sem linha própria no .ini (vale a linha geral)
  HANDLE telMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(CentralAtsTelemetry), CENTRAL_ATS_SHM_NAME);
  auto *tel = static_cast<CentralAtsTelemetry *>(MapViewOfFile(telMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CentralAtsTelemetry)));
  strcpy_s(tel->truckBrand, "Teste");
  strcpy_s(tel->truckName, "Caminhao");
  strcpy_s(tel->truckId, "vehicle.teste.caminhao");
  const std::string dir = argv[1];
  DeleteFileA((dir + "\\central_ats_screen.auto.ini").c_str());

  // o relatório da DLL vai para um arquivo do teste (senão apaga o do jogo); dele sai a área medida
  char logPath[MAX_PATH];
  GetTempPathA(MAX_PATH, logPath);
  strcat_s(logPath, "orient_test_screen.log");
  SetEnvironmentVariableA("CENTRAL_ATS_SCREEN_LOG", logPath);
  // última "area visivel X0,Y0 - X1,Y1" que a DLL escreveu
  // (devolve quantas já escreveu)
  auto last_area = [&](int (&a)[4]) {
    FILE *lf = _fsopen(logPath, "r", _SH_DENYNO);
    if (!lf) return 0;
    char line[400];
    int found = 0;
    while (fgets(line, sizeof(line), lf)) {
      const char *p = strstr(line, "area visivel ");
      if (p && sscanf_s(p + 13, "%d,%d - %d,%d", &a[0], &a[1], &a[2], &a[3]) == 4) ++found;
    }
    fclose(lf);
    return found;
  };
  HMODULE dll = LoadLibraryA((std::string(argv[1]) + "\\central_ats_screen.dll").c_str());
  if (!dll) { printf("FALHOU: carregar a DLL (%lu)\n", GetLastError()); return 1; }
  using init_fn = scs_result_t(SCSAPIFUNC *)(scs_u32_t, const scs_telemetry_init_params_t *);
  auto init = reinterpret_cast<init_fn>(GetProcAddress(dll, "scs_telemetry_init"));
  scs_telemetry_init_params_v101_t params = {};
  params.common.game_name = "American Truck Simulator";
  params.common.game_id = SCS_GAME_ID_ATS;
  params.common.game_version = SCS_TELEMETRY_ATS_GAME_VERSION_CURRENT;
  params.common.log = game_log;
  params.register_for_event = reg_event;
  params.unregister_from_event = unreg_event;
  params.register_for_channel = reg_channel;
  params.unregister_from_channel = unreg_channel;
  if (!init || init(SCS_TELEMETRY_VERSION_1_01, &params) != SCS_RESULT_ok) { printf("FALHOU: init\n"); return 1; }

  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"FakeGameOrient";
  RegisterClassExW(&wc);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"jogo falso", WS_OVERLAPPEDWINDOW, 0, 0, 1280, 720, nullptr, nullptr, wc.hInstance, nullptr);
  DXGI_SWAP_CHAIN_DESC sd = {};
  sd.BufferCount = 1;
  sd.BufferDesc.Width = 1280;
  sd.BufferDesc.Height = 720;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  ID3D11Device *dev = nullptr;
  ID3D11DeviceContext *ctx = nullptr;
  IDXGISwapChain *swap = nullptr;
  if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &swap, &dev, nullptr, &ctx))) {
    printf("FALHOU: DirectX\n");
    return 1;
  }
  ID3D11Texture2D *bb = nullptr;
  swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&bb));
  ID3D11RenderTargetView *bbRtv = nullptr;
  dev->CreateRenderTargetView(bb, nullptr, &bbRtv);
  swap->Present(0, 0);  // a DLL liga os ganchos no primeiro quadro

  D3D11_TEXTURE2D_DESC gd = {};
  gd.Width = gd.Height = 1024;
  gd.MipLevels = gd.ArraySize = 1;
  gd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  gd.SampleDesc.Count = 1;
  gd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  ID3D11Texture2D *gps = nullptr;
  dev->CreateTexture2D(&gd, nullptr, &gps);
  ID3D11RenderTargetView *gpsRtv = nullptr;
  dev->CreateRenderTargetView(gps, nullptr, &gpsRtv);
  ID3D11ShaderResourceView *gpsSrv = nullptr;
  dev->CreateShaderResourceView(gps, nullptr, &gpsSrv);
  // passagem intermediária da "cabine" (vira as linhas primeiro, depois as colunas)
  D3D11_TEXTURE2D_DESC td = gd;
  td.Width = kAw;
  td.Height = kAh;
  td.BindFlags = 0;
  ID3D11Texture2D *tmp = nullptr;
  dev->CreateTexture2D(&td, nullptr, &tmp);

  // modo "explorar": o caminhão também tem uma "tela do painel" 1024x512 desenhada à parte (como as
  // barras do Scania 2025), que a cabine mostra noutro lugar da imagem. A exploração tem que achá-la.
  const bool explore = argc > 2 && strcmp(argv[2], "explorar") == 0;
  ID3D11Texture2D *pan = nullptr;
  ID3D11RenderTargetView *panRtv = nullptr;
  if (explore) {
    D3D11_TEXTURE2D_DESC pd = gd;
    pd.Width = 1024;
    pd.Height = 512;
    dev->CreateTexture2D(&pd, nullptr, &pan);
    dev->CreateRenderTargetView(pan, nullptr, &panRtv);
  }
  // um quadro do jogo: desenha o GPS, a cena e a tela da cabine mostrando o que estiver ligado ao GPS
  auto game_frame = [&](int cabinFlip) {
    const float mapColor[4] = {0.2f, 0.25f, 0.2f, 1};
    const float sky[4] = {0.25f, 0.6f, 0.9f, 1};  // céu azul, para atrapalhar o azul da imagem de teste
    ctx->OMSetRenderTargets(1, &gpsRtv, nullptr);
    ctx->ClearRenderTargetView(gpsRtv, mapColor);
    ctx->OMSetRenderTargets(1, &bbRtv, nullptr);
    ctx->ClearRenderTargetView(bbRtv, sky);
    if (explore) {
      const float panel[4] = {0.35f, 0.35f, 0.4f, 1};
      ctx->OMSetRenderTargets(1, &panRtv, nullptr);
      ctx->ClearRenderTargetView(panRtv, panel);
      ctx->OMSetRenderTargets(1, &bbRtv, nullptr);
      D3D11_BOX pb = {0, 0, 0, 400, 240, 1};
      ctx->CopySubresourceRegion(bb, 0, 40, 420, 0, pan, 0, &pb);
    }
    ctx->PSSetShaderResources(0, 1, &gpsSrv);  // a cabine usa o GPS: aqui a DLL troca pela Central
    ID3D11ShaderResourceView *bound = nullptr;
    ctx->PSGetShaderResources(0, 1, &bound);
    if (bound) {
      ID3D11Resource *shown = nullptr;
      bound->GetResource(&shown);
      for (UINT y = 0; y < kAh; ++y) {
        const UINT sy = (cabinFlip & 2) ? kAy1 - 1 - y : kAy0 + y;
        D3D11_BOX row = {kAx0, sy, 0, kAx1, sy + 1, 1};
        ctx->CopySubresourceRegion(tmp, 0, 0, y, 0, shown, 0, &row);
      }
      for (UINT x = 0; x < kAw; ++x) {
        const UINT sx = (cabinFlip & 1) ? kAw - 1 - x : x;
        D3D11_BOX col = {sx, 0, 0, sx + 1, kAh, 1};
        ctx->CopySubresourceRegion(bb, 0, kSx + x, kSy, 0, tmp, 0, &col);
      }
      shown->Release();
      bound->Release();
    }
    frame->updatedTick = GetTickCount64();
    swap->Present(0, 0);
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    Sleep(25);
  };

  for (int i = 0; i < 20; ++i) game_frame(0);  // a DLL acha a tela e começa a mandar a Central

  if (explore) {
    // um Auto-corrigir; depois a DLL explora sozinha as outras superfícies e diz qual é a do painel
    frame->calibState = CENTRAL_CALIB_REQUEST;
    ULONGLONG t0 = GetTickCount64();
    while (frame->calibState != CENTRAL_CALIB_DONE && GetTickCount64() - t0 < 20000) game_frame(0);
    frame->calibState = CENTRAL_CALIB_OFF;
    std::string verdict;
    t0 = GetTickCount64();
    while (verdict.empty() && GetTickCount64() - t0 < 70000) {
      for (int i = 0; i < 20; ++i) game_frame(0);
      if (FILE *lf = _fsopen(logPath, "r", _SH_DENYNO)) {
        char line[400];
        while (fgets(line, sizeof(line), lf))
          if (strstr(line, "Explorar: a tela da cabine parece") || strstr(line, "Explorar: nenhuma")) verdict = line;
        fclose(lf);
      }
    }
    if (FILE *lf = _fsopen(logPath, "r", _SH_DENYNO)) {
      char line[400];
      while (fgets(line, sizeof(line), lf))
        if (strstr(line, "Explorar")) printf("        %s", line);
      fclose(lf);
    }
    const bool ok = verdict.find("(1024x512") != std::string::npos && verdict.find("area 0,0 - 400,240") != std::string::npos;
    printf("%s exploracao achou a tela do painel 1024x512 (mostrada 0,0 - 400,240)\n", ok ? "  ok  " : "  FALHOU");
    printf(ok ? "OK\n" : "FALHOU (1)\n");
    return ok ? 0 : 1;
  }

  int fails = 0;
  for (int want = 0; want < 4; ++want) {
    int prev[4];
    const int areasBefore = last_area(prev);
    frame->autoFlip = 0xFFFFFFFFu;
    MemoryBarrier();
    frame->calibState = CENTRAL_CALIB_REQUEST;
    const ULONGLONG t0 = GetTickCount64();
    while (frame->calibState != CENTRAL_CALIB_DONE && GetTickCount64() - t0 < 20000) game_frame(want);
    const bool done = frame->calibState == CENTRAL_CALIB_DONE;
    const uint32_t got = frame->autoFlip;
    frame->calibState = CENTRAL_CALIB_OFF;  // o app pega o resultado
    for (int i = 0; i < 5; ++i) game_frame(want);
    int a[4] = {-1, -1, -1, -1};
    if (last_area(a) <= areasBefore) a[0] = a[1] = a[2] = a[3] = -1;  // esta rodada não escreveu área
    // a área visível da cabine é 256,384 - 768,640: a medida pode errar no máximo uma faixa (16 pixels)
    const int want4[4] = {static_cast<int>(kAx0), static_cast<int>(kAy0), static_cast<int>(kAx1), static_cast<int>(kAy1)};
    bool areaOk = true;
    for (int k = 0; k < 4; ++k) areaOk = areaOk && std::abs(a[k] - want4[k]) <= 16;
    const bool ok = done && got == static_cast<uint32_t>(want) && areaOk;
    printf("%s cabine com flip %d -> DLL respondeu %s%d, area %d,%d - %d,%d (%.1f s)\n", ok ? "  ok  " : "  FALHOU", want,
           done ? "" : "(sem resposta) ", got == 0xFFFFFFFFu ? -1 : static_cast<int>(got), a[0], a[1], a[2], a[3],
           (GetTickCount64() - t0) / 1000.0);
    if (!ok) ++fails;
  }

  // câmera de fora (a tela não aparece na imagem): a DLL tem que dizer que não mediu, sem inventar
  {
    frame->autoFlip = 0;
    MemoryBarrier();
    frame->calibState = CENTRAL_CALIB_REQUEST;
    const ULONGLONG t0 = GetTickCount64();
    const float sky[4] = {0.25f, 0.6f, 0.9f, 1};
    while (frame->calibState != CENTRAL_CALIB_DONE && GetTickCount64() - t0 < 20000) {
      ctx->OMSetRenderTargets(1, &bbRtv, nullptr);
      ctx->ClearRenderTargetView(bbRtv, sky);
      frame->updatedTick = GetTickCount64();
      swap->Present(0, 0);
      Sleep(25);
    }
    const bool ok = frame->calibState == CENTRAL_CALIB_DONE && frame->autoFlip == 0xFFFFFFFFu;
    printf("%s sem a tela na imagem -> %s\n", ok ? "  ok  " : "  FALHOU", ok ? "nao mediu (nada gravado)" : "respondeu algo");
    if (!ok) ++fails;
    frame->calibState = CENTRAL_CALIB_OFF;
  }
  // o resultado ficou gravado para o caminhão (o último pedido foi com flip 3) e "nao mediu" não apagou
  {
    std::string text;
    if (FILE *af = _fsopen((dir + "\\central_ats_screen.auto.ini").c_str(), "r", _SH_DENYNO)) {
      char line[400];
      while (fgets(line, sizeof(line), af)) text += line;
      fclose(af);
    }
    const bool ok = text.find("vehicle.teste.caminhao flipx flipy quadro area=1024x1024:256,384,768,640") != std::string::npos;
    printf("%s gravado no .auto.ini: %s", ok ? "  ok  " : "  FALHOU", text.empty() ? "(nada)\n" : text.c_str());
    if (!ok) ++fails;
  }
  // o .ini muda (o app gravou algo): a DLL relê e continua usando a área/flip medidos
  {
    if (FILE *inf = _fsopen((dir + "\\central_ats_screen.ini").c_str(), "a", _SH_DENYNO)) {
      fputs("# mudou\n", inf);
      fclose(inf);
    }
    for (int i = 0; i < 150; ++i) game_frame(3);  // ~4 s: a DLL confere o .ini a cada 2 s
    bool reread = false, used = false;
    if (FILE *lf = _fsopen(logPath, "r", _SH_DENYNO)) {
      char line[400];
      while (fgets(line, sizeof(line), lf)) {
        if (strstr(line, ".ini mudou")) reread = true;
        if (reread && strstr(line, "usando a area/orientacao medida para vehicle.teste.caminhao")) used = true;
      }
      fclose(lf);
    }
    printf("%s depois de reler o .ini, continua com a area medida\n", reread && used ? "  ok  " : "  FALHOU");
    if (!(reread && used)) ++fails;
  }
  printf(fails ? "FALHOU (%d)\n" : "OK\n", fails);
  return fails ? 1 : 0;
}
