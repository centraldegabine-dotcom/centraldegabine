// Teste sem o jogo da DLL central_ats_screen.dll: faz o papel do jogo (cria um DirectX 11,
// cria a textura marcada 1016x572 e chama Present) e confere se a DLL escreveu a imagem
// da central dentro da textura. Salva o resultado num .bmp para ver.
// Uso: screen_test.exe central_ats_screen.dll saida.bmp [--app]
//   --app  usa a imagem do CentralATS.exe aberto (senão o teste gera uma imagem própria)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>

#include <cstdio>
#include <cstring>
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
SCSAPI_VOID game_log(const scs_log_type_t, const scs_string_t msg) { printf("  [log do jogo] %s\n", msg); }

void save_bmp(const char *file, const uint8_t *bgra, UINT w, UINT h, UINT pitch) {
  BITMAPFILEHEADER fh = {};
  BITMAPINFOHEADER ih = {};
  ih.biSize = sizeof(ih);
  ih.biWidth = static_cast<LONG>(w);
  ih.biHeight = -static_cast<LONG>(h);  // de cima para baixo
  ih.biPlanes = 1;
  ih.biBitCount = 32;
  fh.bfType = 0x4D42;
  fh.bfOffBits = sizeof(fh) + sizeof(ih);
  fh.bfSize = fh.bfOffBits + w * h * 4;
  FILE *f = nullptr;
  fopen_s(&f, file, "wb");
  if (!f) return;
  fwrite(&fh, sizeof(fh), 1, f);
  fwrite(&ih, sizeof(ih), 1, f);
  for (UINT y = 0; y < h; ++y) fwrite(bgra + static_cast<size_t>(y) * pitch, 4, w, f);
  fclose(f);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    printf("uso: screen_test.exe central_ats_screen.dll saida.bmp [--app]\n");
    return 2;
  }
  const bool useApp = argc >= 4 && strcmp(argv[3], "--app") == 0;

  // 1) imagem de teste na memória compartilhada (como o CentralATS.exe faria)
  HANDLE mapping = nullptr;
  CentralScreenHeader *fakeFrame = nullptr;  // a "Central" do teste (o relógio dela tem que andar)
  if (!useApp) {
    const DWORD size = sizeof(CentralScreenHeader) + CENTRAL_SCREEN_MAX_BYTES;
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, CENTRAL_SCREEN_SHM_NAME);
    auto *frame = static_cast<CentralScreenHeader *>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, size));
    frame->magic = CENTRAL_SCREEN_MAGIC;
    frame->width = 800;
    frame->height = 450;
    frame->stride = 800 * 4;
    uint8_t *px = central_screen_pixels(frame);
    for (UINT y = 0; y < 450; ++y)
      for (UINT x = 0; x < 800; ++x) {
        uint8_t *p = px + y * 3200 + x * 4;
        p[0] = static_cast<uint8_t>(x * 255 / 800);  // B
        p[1] = static_cast<uint8_t>(y * 255 / 450);  // G
        p[2] = 200;                                  // R
        p[3] = 255;
      }
    frame->updatedTick = GetTickCount64();
    frame->seq = 2;
    fakeFrame = frame;
  }

  // 2) carrega a DLL como o jogo faria
  HMODULE dll = LoadLibraryA(argv[1]);
  if (!dll) { printf("FALHOU: nao carregou a DLL (%lu)\n", GetLastError()); return 1; }
  using init_fn = scs_result_t(SCSAPIFUNC *)(scs_u32_t, const scs_telemetry_init_params_t *);
  using shutdown_fn = void(SCSAPIFUNC *)();
  auto init = reinterpret_cast<init_fn>(GetProcAddress(dll, "scs_telemetry_init"));
  auto shutdown = reinterpret_cast<shutdown_fn>(GetProcAddress(dll, "scs_telemetry_shutdown"));
  scs_telemetry_init_params_v101_t params = {};
  params.common.game_name = "American Truck Simulator";
  params.common.game_id = SCS_GAME_ID_ATS;
  params.common.game_version = SCS_TELEMETRY_ATS_GAME_VERSION_CURRENT;
  params.common.log = game_log;
  params.register_for_event = reg_event;
  params.unregister_from_event = unreg_event;
  params.register_for_channel = reg_channel;
  params.unregister_from_channel = unreg_channel;
  if (!init || !shutdown || init(SCS_TELEMETRY_VERSION_1_01, &params) != SCS_RESULT_ok) { printf("FALHOU: init\n"); return 1; }

  // 3) o "jogo" cria seu DirectX e a textura marcada do mod
  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"FakeGame";
  RegisterClassExW(&wc);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"jogo falso", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
  DXGI_SWAP_CHAIN_DESC sd = {};
  sd.BufferCount = 2;
  sd.BufferDesc.Width = 320;
  sd.BufferDesc.Height = 200;
  sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;  // modelo moderno, como jogos atuais
  ID3D11Device *dev = nullptr;
  ID3D11DeviceContext *ctx = nullptr;
  IDXGISwapChain *swap = nullptr;
  if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &swap, &dev, nullptr, &ctx))) {
    printf("FALHOU: DirectX do jogo falso\n");
    return 1;
  }

  D3D11_TEXTURE2D_DESC td = {};
  td.Width = CENTRAL_SCREEN_W;
  td.Height = CENTRAL_SCREEN_H;
  td.MipLevels = 1;
  td.ArraySize = 1;
  td.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_IMMUTABLE;  // como uma textura carregada de arquivo
  td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  std::vector<uint8_t> gray(CENTRAL_SCREEN_W * CENTRAL_SCREEN_H * 4, 40);
  D3D11_SUBRESOURCE_DATA init_data = {gray.data(), CENTRAL_SCREEN_W * 4, 0};
  ID3D11Texture2D *tex = nullptr;
  HRESULT hr = dev->CreateTexture2D(&td, &init_data, &tex);
  D3D11_TEXTURE2D_DESC got = {};
  if (tex) tex->GetDesc(&got);
  printf("textura criada: hr=0x%08lX usage=%d (2=DYNAMIC significa que a DLL pegou)\n", hr, got.Usage);
  ID3D11ShaderResourceView *srv = nullptr;
  if (tex) dev->CreateShaderResourceView(tex, nullptr, &srv);
  printf("shader resource view (o jogo usaria para desenhar): %s\n", srv ? "ok" : "FALHOU");

  // 4) alguns quadros
  const int frames = useApp ? 120 : 5;
  for (int i = 0; i < frames; ++i) {
    swap->Present(0, 0);
    Sleep(useApp ? 50 : 30);
  }

  // 5) lê a textura de volta
  D3D11_TEXTURE2D_DESC sdsc = got;
  sdsc.Usage = D3D11_USAGE_STAGING;
  sdsc.BindFlags = 0;
  sdsc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  sdsc.MiscFlags = 0;
  ID3D11Texture2D *staging = nullptr;
  dev->CreateTexture2D(&sdsc, nullptr, &staging);
  ctx->CopyResource(staging, tex);
  D3D11_MAPPED_SUBRESOURCE m;
  int fails = 0;
  if (SUCCEEDED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &m))) {
    const uint8_t *c = static_cast<const uint8_t *>(m.pData) + (CENTRAL_SCREEN_H / 2) * m.RowPitch + (CENTRAL_SCREEN_W / 2) * 4;
    printf("pixel do meio (B,G,R) = %u,%u,%u  (cinza 40,40,40 = nao mudou)\n", c[0], c[1], c[2]);
    if (c[0] == 40 && c[1] == 40 && c[2] == 40) ++fails;
    if (!useApp && c[2] != 200) ++fails;
    save_bmp(argv[2], static_cast<const uint8_t *>(m.pData), CENTRAL_SCREEN_W, CENTRAL_SCREEN_H, m.RowPitch);
    ctx->Unmap(staging, 0);
    printf("imagem salva em %s\n", argv[2]);
  } else {
    ++fails;
  }
  if (got.Usage != D3D11_USAGE_DYNAMIC) ++fails;
  if (!srv) ++fails;

  // 6) tela do GPS ao vivo: o "jogo" desenha o GPS (vermelho) numa superfície 750x422 com 2 níveis,
  //    troca de alvo, e a DLL deve ter colocado a imagem da Central por cima
  if (!useApp) {
    D3D11_TEXTURE2D_DESC ld = {};
    ld.Width = 750;
    ld.Height = 422;
    ld.MipLevels = 2;
    ld.ArraySize = 1;
    ld.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    ld.SampleDesc.Count = 1;
    ld.Usage = D3D11_USAGE_DEFAULT;
    ld.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D *gps = nullptr;
    dev->CreateTexture2D(&ld, nullptr, &gps);
    ID3D11RenderTargetView *gpsRtv = nullptr, *bbRtv = nullptr;
    dev->CreateRenderTargetView(gps, nullptr, &gpsRtv);
    ID3D11Texture2D *bb = nullptr;
    swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&bb));
    dev->CreateRenderTargetView(bb, nullptr, &bbRtv);
    swap->Present(0, 0);  // a DLL prepara a cópia da imagem
    for (int frame = 0; frame < 2; ++frame) {
      const float red[4] = {1, 0, 0, 1};
      ctx->OMSetRenderTargets(1, &gpsRtv, nullptr);   // jogo começa a desenhar o GPS
      ctx->ClearRenderTargetView(gpsRtv, red);        // "mapa do jogo"
      ctx->OMSetRenderTargets(1, &bbRtv, nullptr);    // jogo passa a desenhar a cena (cabine)
      swap->Present(0, 0);
    }
    D3D11_TEXTURE2D_DESC sd2 = ld;
    sd2.Usage = D3D11_USAGE_STAGING;
    sd2.BindFlags = 0;
    sd2.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *st2 = nullptr;
    dev->CreateTexture2D(&sd2, nullptr, &st2);
    ctx->CopyResource(st2, gps);
    D3D11_MAPPED_SUBRESOURCE m2;
    if (st2 && SUCCEEDED(ctx->Map(st2, 0, D3D11_MAP_READ, 0, &m2))) {
      const uint8_t *c = static_cast<const uint8_t *>(m2.pData) + 211 * m2.RowPitch + 375 * 4;
      printf("tela ao vivo, pixel do meio (R,G,B) = %u,%u,%u  (255,0,0 = ficou o GPS do jogo)\n", c[0], c[1], c[2]);
      if (c[0] == 255 && c[1] == 0 && c[2] == 0) ++fails;
      if (c[0] != 200) ++fails;  // vermelho da imagem de teste da Central
      // salva a tela ao vivo (RGBA -> BGRA) para ver a imagem/grade
      std::vector<uint8_t> bgra(750 * 422 * 4);
      for (UINT y = 0; y < 422; ++y)
        for (UINT x = 0; x < 750; ++x) {
          const uint8_t *q = static_cast<const uint8_t *>(m2.pData) + y * m2.RowPitch + x * 4;
          uint8_t *o = bgra.data() + (y * 750 + x) * 4;
          o[0] = q[2]; o[1] = q[1]; o[2] = q[0]; o[3] = 255;
        }
      std::string live = std::string(argv[2]) + ".ao_vivo.bmp";
      save_bmp(live.c_str(), bgra.data(), 750, 422, 750 * 4);
      ctx->Unmap(st2, 0);
    } else {
      ++fails;
    }
    if (st2) st2->Release();

    // 7) a cabine usa a imagem do GPS: a DLL deve entregar a view da Central no lugar
    ID3D11ShaderResourceView *gpsSrv = nullptr;
    dev->CreateShaderResourceView(gps, nullptr, &gpsSrv);
    ctx->PSSetShaderResources(3, 1, &gpsSrv);
    ID3D11ShaderResourceView *bound = nullptr;
    ctx->PSGetShaderResources(3, 1, &bound);
    ID3D11Resource *boundRes = nullptr;
    if (bound) bound->GetResource(&boundRes);
    const bool swapped = bound && bound != gpsSrv && boundRes != gps;
    printf("cabine usando a tela: %s\n", swapped ? "trocada pela imagem da Central" : "FICOU a do jogo");
    if (!swapped) ++fails;
    if (boundRes) boundRes->Release();
    if (bound) bound->Release();

    // 8) o jogo joga a tela fora (troca de câmera, carregou o mapa...): a DLL tem que soltar também,
    //    senão ela fica viva para sempre e a DLL continua desenhando nela (travadas com o tempo)
    struct Watch : IUnknown {
      LONG n = 1;
      bool *gone;
      explicit Watch(bool *g) : gone(g) {}
      HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (id == __uuidof(IUnknown)) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
      }
      ULONG STDMETHODCALLTYPE AddRef() override { return ++n; }
      ULONG STDMETHODCALLTYPE Release() override {
        const LONG left = --n;
        if (!left) { *gone = true; delete this; }
        return left;
      }
    };
    bool gpsGone = false;
    static const GUID kWatch = {0x7d1c2a51, 0x3f0e, 0x4c8a, {0x9b, 0x21, 0x5e, 0x44, 0x10, 0x6a, 0x2b, 0x77}};
    auto *watch = new Watch(&gpsGone);
    if (gps) gps->SetPrivateDataInterface(kWatch, watch);  // a textura segura o "vigia" até ser destruída
    watch->Release();

    // 7b) como no jogo de verdade: ele solta o ponteiro da superfície e fica só com as views, mas
    //     continua desenhando o GPS. A Central tem que continuar lá (a primeira versão da limpeza largava)
    if (gps) gps->Release();
    gps = nullptr;
    for (int i = 0; i < 16; ++i) {
      const float red[4] = {1, 0, 0, 1};
      ctx->OMSetRenderTargets(1, &gpsRtv, nullptr);
      ctx->ClearRenderTargetView(gpsRtv, red);
      ctx->OMSetRenderTargets(1, &bbRtv, nullptr);
      ctx->PSSetShaderResources(3, 1, &gpsSrv);
      if (fakeFrame) fakeFrame->updatedTick = GetTickCount64();  // a Central continua aberta
      swap->Present(0, 0);
      Sleep(500);
    }
    {
      const float red[4] = {1, 0, 0, 1};
      ctx->OMSetRenderTargets(1, &gpsRtv, nullptr);
      ctx->ClearRenderTargetView(gpsRtv, red);
      ctx->OMSetRenderTargets(1, &bbRtv, nullptr);  // aqui a DLL copia a Central por cima
      ID3D11Resource *still = nullptr;
      gpsRtv->GetResource(&still);
      ID3D11Texture2D *st3 = nullptr;
      dev->CreateTexture2D(&sd2, nullptr, &st3);
      bool central = false;
      if (st3 && still) {
        ctx->CopyResource(st3, still);
        D3D11_MAPPED_SUBRESOURCE m3;
        if (SUCCEEDED(ctx->Map(st3, 0, D3D11_MAP_READ, 0, &m3))) {
          const uint8_t *c = static_cast<const uint8_t *>(m3.pData) + 211 * m3.RowPitch + 375 * 4;
          central = c[0] == 200;
          ctx->Unmap(st3, 0);
        }
      }
      if (st3) st3->Release();
      if (still) still->Release();
      printf("jogo so com as views, 8 s desenhando: %s\n", central ? "a Central continua" : "a Central SUMIU");
      if (!central) ++fails;
    }
    ctx->PSSetShaderResources(3, 0, nullptr);
    ID3D11ShaderResourceView *none = nullptr;
    ctx->PSSetShaderResources(3, 1, &none);
    ctx->OMSetRenderTargets(1, &bbRtv, nullptr);
    if (gpsSrv) gpsSrv->Release();
    if (gpsRtv) gpsRtv->Release();
    if (gps) gps->Release();
    gps = nullptr;
    for (int i = 0; i < 16; ++i) {  // a DLL espera 5 s sem uso antes de soltar
      Sleep(500);
      swap->Present(0, 0);
    }
    ctx->Flush();
    printf("tela jogada fora pelo jogo: %s\n", gpsGone ? "a DLL soltou" : "a DLL AINDA SEGURA");
    if (!gpsGone) ++fails;
    if (bbRtv) bbRtv->Release();
    if (bb) bb->Release();
  }

  if (srv) srv->Release();
  if (staging) staging->Release();
  if (tex) tex->Release();
  shutdown();
  swap->Release();
  ctx->Release();
  dev->Release();
  FreeLibrary(dll);
  if (mapping) CloseHandle(mapping);
  printf(fails ? "\nFALHOU (%d)\n" : "\nTUDO CERTO\n", fails);
  return fails ? 1 : 0;
}
