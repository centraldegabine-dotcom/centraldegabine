#include "cabin_screen.h"
#include "map_lock.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

// A tela do painel é 2:1 (ex.: 512x256 no International LT). Desenhamos em 1024x512 pixels, com a
// página em escala 1.3 (~790x394 pixels CSS, layout Android Auto com barra lateral): nítido depois de reduzir.

LRESULT CALLBACK CabinProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

void CabinScreen::SetScale(double scale) {
  if (scale < 0.8 || scale > 3.0 || scale == cfg_.scale) return;
  cfg_.scale = scale;
  ComPtr<ICoreWebView2Controller3> c3;
  if (controller_ && SUCCEEDED(controller_.As(&c3))) c3->put_RasterizationScale(scale);
}

bool CabinScreen::Start(HINSTANCE instance, ICoreWebView2Environment *env, const std::wstring &uiFolder) {
  if (window_ || !env) return window_ != nullptr;

  // memória compartilhada que a DLL do jogo lê
  const DWORD size = sizeof(CentralScreenHeader) + CENTRAL_SCREEN_MAX_BYTES;
  mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, cfg_.shmName);
  if (!mapping_) return false;
  frame_ = static_cast<CentralScreenHeader *>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, size));
  if (!frame_) {
    CloseHandle(mapping_);
    mapping_ = nullptr;
    return false;
  }
  frame_->magic = CENTRAL_SCREEN_MAGIC;

  if (!wic_) CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_));

  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = CabinProc;
  wc.hInstance = instance;
  wc.lpszClassName = cfg_.windowClass;
  wc.hbrBackground = CreateSolidBrush(RGB(11, 13, 16));
  RegisterClassExW(&wc);
  // fora da tela, sem botão na barra de tarefas e sem roubar o foco
  window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cfg_.windowClass, L"Central ATS - tela da cabine", WS_POPUP,
                            -32000, -32000, cfg_.width, cfg_.height, nullptr, nullptr, instance, nullptr);
  if (!window_) return false;
  ShowWindow(window_, SW_SHOWNOACTIVATE);

  env->CreateCoreWebView2Controller(window_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
      [this, uiFolder](HRESULT hr, ICoreWebView2Controller *controller) -> HRESULT {
        if (FAILED(hr) || !controller || !window_) return S_OK;
        controller_ = controller;
        controller_->get_CoreWebView2(&view_);
        // desenha em escala 1: 1 pixel CSS = 1 pixel da textura
        ComPtr<ICoreWebView2Controller3> c3;
        if (SUCCEEDED(controller_.As(&c3))) {
          c3->put_ShouldDetectMonitorScaleChanges(FALSE);
          c3->put_RasterizationScale(cfg_.scale);
        }
        ComPtr<ICoreWebView2Controller2> c2;
        if (SUCCEEDED(controller_.As(&c2))) c2->put_DefaultBackgroundColor(cfg_.transparent ? COREWEBVIEW2_COLOR{0, 0, 0, 0} : COREWEBVIEW2_COLOR{255, 11, 13, 16});
        RECT r = {0, 0, cfg_.width, cfg_.height};
        controller_->put_Bounds(r);
        controller_->put_IsVisible(TRUE);
        ComPtr<ICoreWebView2Settings> settings;
        view_->get_Settings(&settings);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        ComPtr<ICoreWebView2_3> v3;
        if (SUCCEEDED(view_.As(&v3))) v3->SetVirtualHostNameToFolderMapping(L"central.ats", uiFolder.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
        MapServe(view_.Get(), uiFolder);  // o mapa travado a este PC, aberto pelo app
        view_->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
              ready_ = true;
              PostBuffer();
              // JPEG bem alto em vez de PNG: quase igual na telinha e bem mais leve para o processador
              // (a sobreposição precisa de PNG: é o único com transparência)
              if (cfg_.transparent)
                view_->CallDevToolsProtocolMethod(L"Emulation.setDefaultBackgroundColorOverride", L"{\"color\":{\"r\":0,\"g\":0,\"b\":0,\"a\":0}}", nullptr);
              cast_.Start(view_.Get(), cfg_.transparent ? L"png" : L"jpeg", 92, cfg_.transparent ? 2560 : 2048, cfg_.transparent ? 1600 : 2048, [this](IStream *png) {
                if (frame_) Publish(png);
              });
              return S_OK;
            }).Get(), nullptr);
        view_->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
              LPWSTR raw = nullptr;
              if (onMessage_ && SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                const int n = WideCharToMultiByte(CP_UTF8, 0, raw, -1, nullptr, 0, nullptr, nullptr);
                std::string utf8(n > 0 ? n - 1 : 0, ' ');
                if (n > 1) WideCharToMultiByte(CP_UTF8, 0, raw, -1, utf8.data(), n, nullptr, nullptr);
                onMessage_(utf8);
              }
              if (raw) CoTaskMemFree(raw);
              return S_OK;
            }).Get(), nullptr);
        view_->Navigate(cfg_.url);
        return S_OK;
      }).Get());
  return true;
}

void CabinScreen::Stop() {
  ready_ = false;
  if (controller_) controller_->Close();
  controller_.Reset();
  view_.Reset();
  if (window_) DestroyWindow(window_);
  window_ = nullptr;
  if (frame_) {
    frame_->updatedTick = 0;
    UnmapViewOfFile(frame_);
  }
  if (mapping_) CloseHandle(mapping_);
  frame_ = nullptr;
  mapping_ = nullptr;
}

void CabinScreen::SetSharedBuffer(ICoreWebView2SharedBuffer *buffer, const std::wstring &meta) {
  buffers_.emplace_back(buffer, meta);
  PostBuffer();
}

void CabinScreen::PostBuffer() {
  ComPtr<ICoreWebView2_17> v17;
  if (!ready_ || !view_ || FAILED(view_.As(&v17))) return;
  for (auto &[buffer, meta] : buffers_) v17->PostSharedBufferToScript(buffer.Get(), COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_ONLY, meta.c_str());
}

void CabinScreen::Post(const std::wstring &json) {
  if (view_ && ready_) view_->PostWebMessageAsJson(json.c_str());
}

void CabinScreen::Resize(int w, int h) {
  cfg_.width = w;
  cfg_.height = h;
  if (window_) SetWindowPos(window_, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  RECT r = {0, 0, w, h};
  if (controller_) controller_->put_Bounds(r);
}

void CabinScreen::Tick() {
  // sobreposição: a DLL diz o tamanho da tela do jogo; a página fica na mesma proporção
  if (cfg_.followGameAspect && frame_ && frame_->reserved && frame_->reserved != aspect_) {
    aspect_ = frame_->reserved;
    const int gw = static_cast<int>(aspect_ >> 16), gh = static_cast<int>(aspect_ & 0xffff);
    // na resolução da tela do jogo (até 2560 de largura): sem esticar, a imagem fica nítida.
    // A página continua com 1280 de largura em pixels CSS (a escala aumenta junto)
    if (gw > 100 && gh > 100) {
      const int w = (std::min)(gw, 2560), h = w * gh / gw;
      ComPtr<ICoreWebView2Controller3> c3;
      if (controller_ && SUCCEEDED(controller_.As(&c3))) c3->put_RasterizationScale(w / 1280.0);
      Resize(w, h);
    }
  }
  // tela do painel: cada caminhão tem a sua proporção (2:1 no International, mais larga no Cascadia).
  // Mais larga que 2:1: a altura fica e a largura cresce. Mais estreita: a largura fica e a altura
  // cresce (assim a página nunca fica estreita demais e mantém a barra lateral do Android Auto)
  if (cfg_.followScreenArea && frame_ && frame_->reserved && frame_->reserved != aspect_) {
    aspect_ = frame_->reserved;
    const int aw = static_cast<int>(aspect_ >> 16), ah = static_cast<int>(aspect_ & 0xffff);
    if (aw > 16 && ah > 16) {
      // em pé (GPS de celular): 512 de largura e a altura acompanha
      int w, h;
      if (aw >= 2 * ah) { w = (std::min)(2048, 512 * aw / ah) & ~1; h = 512; }
      else if (aw >= ah) { w = 1024; h = (std::min)(2048, 1024 * ah / aw) & ~1; }
      else { w = 512; h = (std::min)(2048, 512 * ah / aw) & ~1; }
      if (w != cfg_.width || h != cfg_.height) Resize(w, h);
    }
  }
  // o screencast só manda quadro quando a página muda; parada, tira uma foto de vez em quando

  const ULONGLONG now = GetTickCount64();
  if (now - cast_.LastFrameTick() < 1000 || now - lastPhoto_ < 500) return;
  lastPhoto_ = now;
  if (ready_ && !capturing_) Capture();
}

void CabinScreen::Capture() {
  ComPtr<IStream> stream;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return;
  capturing_ = true;
  ComPtr<IStream> keep = stream;
  const HRESULT hr = view_->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream.Get(),
      Callback<ICoreWebView2CapturePreviewCompletedHandler>([this, keep](HRESULT result) -> HRESULT {
        capturing_ = false;
        if (SUCCEEDED(result) && frame_) Publish(keep.Get());
        return S_OK;
      }).Get());
  if (FAILED(hr)) capturing_ = false;
}

// Decodifica a foto (JPEG) para BGRA e escreve na memória compartilhada
void CabinScreen::Publish(IStream *png) {
  if (!wic_) return;
  LARGE_INTEGER zero = {};
  png->Seek(zero, STREAM_SEEK_SET, nullptr);
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> image;
  ComPtr<IWICFormatConverter> bgra;
  if (FAILED(wic_->CreateDecoderFromStream(png, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
      FAILED(decoder->GetFrame(0, &image)) || FAILED(wic_->CreateFormatConverter(&bgra)) ||
      FAILED(bgra->Initialize(image.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
    return;
  }
  UINT w = 0, h = 0;
  bgra->GetSize(&w, &h);
  const UINT stride = w * 4;
  if (!w || !h || static_cast<UINT64>(stride) * h > CENTRAL_SCREEN_MAX_BYTES) return;
  // imagem igual à anterior (página parada, foto de vez em quando): não manda de novo. Cada imagem
  // nova a DLL copia para a placa de vídeo no meio do quadro do jogo, e isso dava travadinhas.
  // Só o horário muda, para a DLL saber que a Central continua aberta.
  std::vector<uint8_t> &px = next_;
  px.resize(static_cast<size_t>(stride) * h);
  if (FAILED(bgra->CopyPixels(nullptr, stride, static_cast<UINT>(px.size()), px.data()))) return;
  if (w == lastW_ && h == lastH_ && px == last_) {
    frame_->updatedTick = GetTickCount64();
    return;
  }

  frame_->seq = frame_->seq + 1;  // ímpar: escrevendo
  MemoryBarrier();
  frame_->width = w;
  frame_->height = h;
  frame_->stride = stride;
  memcpy(central_screen_pixels(frame_), px.data(), px.size());
  last_.swap(px);
  lastW_ = w;
  lastH_ = h;
  frame_->updatedTick = GetTickCount64();
  MemoryBarrier();
  frame_->seq = frame_->seq + 1;  // par: pronto
}
