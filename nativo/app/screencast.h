// Central ATS - recebe os quadros de uma WebView pelo "screencast" do DevTools (Page.startScreencast).
// O navegador manda um quadro novo a cada vez que a página muda de imagem (até ~60 por segundo),
// bem mais rápido que tirar fotos com CapturePreview.
#pragma once

#include <windows.h>
#include <wrl.h>

#include <functional>
#include <string>

#include "WebView2.h"

class Screencast {
 public:
  // onFrame recebe a imagem (JPEG ou PNG) já decodificada do base64, num IStream
  using FrameHandler = std::function<void(IStream *image)>;
  void Start(ICoreWebView2 *view, const wchar_t *format, int quality, int maxWidth, int maxHeight, FrameHandler onFrame);
  // tempo (GetTickCount64) do último quadro recebido; 0 = nenhum ainda
  ULONGLONG LastFrameTick() const { return lastFrame_; }
  int Frames() const { return frames_; }

 private:
  Microsoft::WRL::ComPtr<ICoreWebView2> view_;
  std::wstring params_;
  FrameHandler onFrame_;
  ULONGLONG lastFrame_ = 0;
  int frames_ = 0;
  bool subscribed_ = false;
};
