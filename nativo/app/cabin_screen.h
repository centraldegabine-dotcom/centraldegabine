// Central ATS - "tela da cabine": uma segunda WebView fora da área visível, do tamanho
// da textura do GPS. O app tira fotos dela várias vezes por segundo e deixa na memória
// compartilhada; a DLL central_ats_screen.dll dentro do jogo copia para a tela do caminhão.
#pragma once

#include <windows.h>
#include <wincodec.h>
#include <wrl.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "WebView2.h"
#include "central_ats_screen_shm.h"
#include "screencast.h"

class CabinScreen {
 public:
  // a tela da cabine e a sobreposição na tela do jogo usam a mesma classe, com ajustes diferentes
  struct Config {
    const wchar_t *shmName = CENTRAL_SCREEN_SHM_NAME;
    const wchar_t *windowClass = L"CentralATSCabin";
    const wchar_t *url = L"https://central.ats/index.html?cabin=1";
    int width = 1024, height = 512;
    double scale = 1.3;
    bool transparent = false;  // fundo transparente e quadros PNG (com alfa)
    bool followGameAspect = false;  // altura acompanha a proporção da tela do jogo (a DLL informa)
    bool followScreenArea = false;  // largura acompanha a proporção da tela do painel do caminhão (a DLL informa)
  };
  CabinScreen() = default;
  explicit CabinScreen(const Config &c) : cfg_(c) {}
  bool Start(HINSTANCE instance, ICoreWebView2Environment *env, const std::wstring &uiFolder);
  void Stop();
  bool Running() const { return window_ != nullptr; }
  void Post(const std::wstring &json);
  void Tick();  // chamado pelo timer do app
  // tamanho das letras e botões: pixels da textura por pixel CSS (maior = tudo maior e mais legível)
  void SetScale(double scale);
  int CastFrames() const { return cast_.Frames(); }
  // imagens compartilhadas com a página (Android Auto, YouTube); "meta" diz qual é qual
  void SetSharedBuffer(ICoreWebView2SharedBuffer *buffer, const std::wstring &meta);
  // mensagens que a página da cabine manda (JSON), ex.: clique do "modo tela"
  void SetMessageHandler(std::function<void(const std::string &)> fn) { onMessage_ = std::move(fn); }

 private:
  void Capture();
  void Publish(IStream *png);

  void Resize(int w, int h);
  Config cfg_;
  uint32_t aspect_ = 0;
  ULONGLONG lastPhoto_ = 0;
  std::vector<uint8_t> last_;  // última imagem publicada: igual não vai de novo para o jogo
  std::vector<uint8_t> next_;  // imagem nova (reaproveitada para não alocar a cada quadro)
  UINT lastW_ = 0, lastH_ = 0;
  HWND window_ = nullptr;
  Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
  Microsoft::WRL::ComPtr<ICoreWebView2> view_;
  Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
  HANDLE mapping_ = nullptr;
  CentralScreenHeader *frame_ = nullptr;
  bool capturing_ = false;
  bool ready_ = false;
  Screencast cast_;
  std::function<void(const std::string &)> onMessage_;  // quadros da página direto do navegador
  std::vector<std::pair<Microsoft::WRL::ComPtr<ICoreWebView2SharedBuffer>, std::wstring>> buffers_;
  void PostBuffer();
};
