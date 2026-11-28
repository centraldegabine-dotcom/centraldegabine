// Teste sem o jogo do "mapa do jogo" da central_ats_screen.dll: um "jogo" desenha o GPS (1024x1024,
// metade de cima verde e de baixo azul, guardado de cabeça para baixo como no ATS) e a DLL tem que
// mandar o meio dele, em pé, para a memória do mapa (CENTRAL_GAMEMAP_SHM_NAME).
// Uso: gmap_test.exe <pasta com central_ats_screen.dll e um .ini com "1024x1024 256 384 768 640 flipy"> [--mp]
// --mp: finge o TruckersMP (carrega a cópia core_atsmp.dll da pasta) e aí a DLL tem que ficar parada
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>

#include <cstdio>
#include <string>
#include <vector>

#include "scssdk_telemetry.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"
#include "central_ats_screen_shm.h"

namespace {
SCSAPI_RESULT reg_event(const scs_event_t, const scs_telemetry_event_callback_t, const scs_context_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT unreg_event(const scs_event_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT reg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t, const scs_u32_t, const scs_telemetry_channel_callback_t, const scs_context_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT unreg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t) { return SCS_RESULT_ok; }
SCSAPI_VOID game_log(const scs_log_type_t, const scs_string_t) {}
}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) { printf("uso: gmap_test.exe pasta [--mp]\n"); return 2; }
  const bool mp = argc > 2 && strcmp(argv[2], "--mp") == 0;
  if (mp && !LoadLibraryA((std::string(argv[1]) + "\\core_atsmp.dll").c_str())) { printf("FALHOU: carregar core_atsmp.dll\n"); return 1; }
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
  wc.lpszClassName = L"FakeGameGmap";
  RegisterClassExW(&wc);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"jogo falso", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
  DXGI_SWAP_CHAIN_DESC sd = {};
  sd.BufferCount = 1;
  sd.BufferDesc.Width = 320;
  sd.BufferDesc.Height = 200;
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

  // o GPS do "jogo": RGBA, 1024x1024, como no ATS
  D3D11_TEXTURE2D_DESC gd = {};
  gd.Width = gd.Height = 1024;
  gd.MipLevels = gd.ArraySize = 1;
  gd.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  gd.SampleDesc.Count = 1;
  gd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  ID3D11Texture2D *gps = nullptr;
  dev->CreateTexture2D(&gd, nullptr, &gps);
  ID3D11RenderTargetView *gpsRtv = nullptr;
  dev->CreateRenderTargetView(gps, nullptr, &gpsRtv);
  // linhas 0-511 da superfície verdes, 512-1023 azuis (guardado de cabeça para baixo: na tela o azul fica em cima)
  std::vector<uint8_t> px(1024 * 1024 * 4);
  for (UINT y = 0; y < 1024; ++y)
    for (UINT x = 0; x < 1024; ++x) {
      uint8_t *p = &px[(y * 1024 + x) * 4];
      p[0] = 0; p[1] = y < 512 ? 200 : 0; p[2] = y < 512 ? 0 : 200; p[3] = 255;
    }
  for (int frame = 0; frame < 12; ++frame) {
    ctx->OMSetRenderTargets(1, &gpsRtv, nullptr);  // o jogo desenha o mapa
    ctx->UpdateSubresource(gps, 0, nullptr, px.data(), 1024 * 4, 0);
    ctx->OMSetRenderTargets(1, &bbRtv, nullptr);   // e passa para a cena: aqui a DLL guarda o mapa
    swap->Present(0, 0);
    Sleep(60);
  }

  HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_GAMEMAP_SHM_NAME);
  const auto *h = map ? static_cast<const CentralScreenHeader *>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0)) : nullptr;
  if (mp) {
    // com o TruckersMP a DLL não mexe no desenho: nenhum quadro do mapa
    if (h && h->seq) { printf("FALHOU: com o TruckersMP a DLL continuou mexendo no desenho\n"); return 1; }
    printf("TruckersMP: a DLL ficou parada\nOK\n");
    return 0;
  }
  if (!h || h->width != CENTRAL_GAMEMAP_SIZE || !h->seq) { printf("FALHOU: o mapa do jogo nao chegou\n"); return 1; }
  const uint8_t *img = central_screen_pixels(h);
  const auto at = [&](UINT x, UINT y) { return img + (y * h->width + x) * 4; };  // BGRA
  const uint8_t *top = at(256, 20), *bottom = at(256, 490);
  printf("mapa %ux%u, versao %u\n", h->width, h->height, h->seq);
  printf("em cima (B,G,R) = %u,%u,%u  (esperado azul: 200,0,0)\n", top[0], top[1], top[2]);
  printf("embaixo (B,G,R) = %u,%u,%u  (esperado verde: 0,200,0)\n", bottom[0], bottom[1], bottom[2]);
  const bool ok = top[0] > 150 && top[1] < 50 && bottom[1] > 150 && bottom[0] < 50;
  printf(ok ? "OK\n" : "FALHOU\n");
  return ok ? 0 : 1;
}
