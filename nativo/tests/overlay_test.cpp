// Teste sem o jogo da sobreposição (HUD/minimapa) da central_ats_screen.dll: faz o papel do app
// (escreve uma imagem com transparência na memória compartilhada) e do jogo (DirectX 11 com a tela
// azul e um estado de desenho próprio). Confere a mistura na tela e se o estado do "jogo" voltou igual.
// Uso: overlay_test.exe central_ats_screen.dll
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>

#include <cstdio>
#include <cstring>

#include "scssdk_telemetry.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"
#include "central_ats_screen_shm.h"

namespace {
SCSAPI_RESULT reg_event(const scs_event_t, const scs_telemetry_event_callback_t, const scs_context_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT unreg_event(const scs_event_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT reg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t, const scs_u32_t, const scs_telemetry_channel_callback_t, const scs_context_t) { return SCS_RESULT_ok; }
SCSAPI_RESULT unreg_channel(const scs_string_t, const scs_u32_t, const scs_value_type_t) { return SCS_RESULT_ok; }
SCSAPI_VOID game_log(const scs_log_type_t, const scs_string_t msg) { printf("  [log do jogo] %s\n", msg); }
}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) { printf("uso: overlay_test.exe central_ats_screen.dll\n"); return 2; }
  const UINT W = 320, H = 200;
  // 1) o "app": imagem 320x200 transparente, com um quadrado vermelho meio transparente e um verde opaco
  const DWORD size = sizeof(CentralScreenHeader) + CENTRAL_SCREEN_MAX_BYTES;
  HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, CENTRAL_OVERLAY_SHM_NAME);
  auto *hdr = static_cast<CentralScreenHeader *>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, size));
  if (!hdr) { printf("FALHOU: memoria\n"); return 1; }
  hdr->magic = CENTRAL_SCREEN_MAGIC;
  hdr->width = W;
  hdr->height = H;
  hdr->stride = W * 4;
  uint8_t *px = central_screen_pixels(hdr);
  memset(px, 0, W * H * 4);
  for (UINT y = 50; y < 150; ++y)
    for (UINT x = 50; x < 150; ++x) { uint8_t *p = px + (y * W + x) * 4; p[0] = 0; p[1] = 0; p[2] = 255; p[3] = 128; }
  for (UINT y = 50; y < 100; ++y)
    for (UINT x = 200; x < 250; ++x) { uint8_t *p = px + (y * W + x) * 4; p[0] = 0; p[1] = 255; p[2] = 0; p[3] = 255; }
  hdr->seq = 2;

  // 2) carrega a DLL como o jogo faz
  HMODULE dll = LoadLibraryA(argv[1]);
  if (!dll) { printf("FALHOU: carregar a DLL\n"); return 1; }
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

  // 3) o "jogo": janela, DirectX (modelo antigo, que guarda a imagem depois do Present para conferirmos)
  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"FakeGameOverlay";
  RegisterClassExW(&wc);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"jogo falso", WS_OVERLAPPEDWINDOW, 0, 0, W, H, nullptr, nullptr, wc.hInstance, nullptr);
  DXGI_SWAP_CHAIN_DESC sd = {};
  sd.BufferCount = 1;
  sd.BufferDesc.Width = W;
  sd.BufferDesc.Height = H;
  sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
  ID3D11Device *dev = nullptr;
  ID3D11DeviceContext *ctx = nullptr;
  IDXGISwapChain *swap = nullptr;
  if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &swap, &dev, nullptr, &ctx))) {
    printf("FALHOU: DirectX\n");
    return 1;
  }
  ID3D11Texture2D *back = nullptr;
  swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back));
  ID3D11RenderTargetView *rtv = nullptr;
  dev->CreateRenderTargetView(back, nullptr, &rtv);
  const float blue[4] = {0, 0, 1, 1};
  D3D11_VIEWPORT gameVp = {3, 4, 10, 10, 0, 1};  // estado "do jogo" que tem que voltar igual
  for (int frame = 0; frame < 8; ++frame) {
    hdr->updatedTick = GetTickCount64();
    ctx->ClearRenderTargetView(rtv, blue);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->RSSetViewports(1, &gameVp);
    swap->Present(0, 0);
    Sleep(30);
  }
  printf("tamanho da tela informado ao app: %ux%u\n", hdr->reserved >> 16, hdr->reserved & 0xffff);

  // 4) confere
  UINT n = 1;
  D3D11_VIEWPORT vp = {};
  ctx->RSGetViewports(&n, &vp);
  ID3D11RenderTargetView *bound = nullptr;
  ctx->OMGetRenderTargets(1, &bound, nullptr);
  const bool stateOk = vp.TopLeftX == 3 && vp.Width == 10 && bound == rtv;
  if (bound) bound->Release();
  D3D11_TEXTURE2D_DESC td;
  back->GetDesc(&td);
  td.Usage = D3D11_USAGE_STAGING;
  td.BindFlags = 0;
  td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ID3D11Texture2D *stage = nullptr;
  dev->CreateTexture2D(&td, nullptr, &stage);
  ctx->CopyResource(stage, back);
  D3D11_MAPPED_SUBRESOURCE m;
  ctx->Map(stage, 0, D3D11_MAP_READ, 0, &m);
  const auto at = [&](UINT x, UINT y) { return static_cast<const uint8_t *>(m.pData) + y * m.RowPitch + x * 4; };
  const uint8_t *red = at(100, 100), *green = at(225, 75), *none = at(10, 180);
  printf("vermelho 50%% sobre azul: B=%u G=%u R=%u (esperado ~127, 0, ~128)\n", red[0], red[1], red[2]);
  printf("verde opaco: B=%u G=%u R=%u (esperado 0, 255, 0)\n", green[0], green[1], green[2]);
  printf("sem sobreposicao: B=%u G=%u R=%u (esperado 255, 0, 0)\n", none[0], none[1], none[2]);
  const bool mixOk = red[0] > 100 && red[0] < 160 && red[2] > 100 && red[2] < 160 && green[1] > 240 && green[0] < 15 && none[0] > 240 && none[2] < 15;
  ctx->Unmap(stage, 0);
  printf("estado do jogo devolvido: %s\n", stateOk ? "sim" : "NAO");
  printf(mixOk && stateOk ? "OK\n" : "FALHOU\n");
  return mixOk && stateOk ? 0 : 1;
}
