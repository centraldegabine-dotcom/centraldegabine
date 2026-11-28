#include "screencast.h"

#include <shlwapi.h>

#include <vector>

#include "json.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

std::vector<BYTE> Base64Decode(const std::string &in) {
  static int table[256];
  static bool ready = false;
  if (!ready) {
    for (int &v : table) v = -1;
    const char *abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i) table[static_cast<unsigned char>(abc[i])] = i;
    ready = true;
  }
  std::vector<BYTE> out;
  out.reserve(in.size() * 3 / 4);
  unsigned bits = 0;
  int count = 0;
  for (unsigned char c : in) {
    const int v = table[c];
    if (v < 0) continue;  // '=', quebras de linha
    bits = (bits << 6) | static_cast<unsigned>(v);
    count += 6;
    if (count >= 8) {
      count -= 8;
      out.push_back(static_cast<BYTE>(bits >> count));
    }
  }
  return out;
}

}  // namespace

void Screencast::Start(ICoreWebView2 *view, const wchar_t *format, int quality, int maxWidth, int maxHeight, FrameHandler onFrame) {
  if (!view) return;
  view_ = view;
  onFrame_ = std::move(onFrame);
  // everyNthFrame 2: no máximo ~30 quadros por segundo (60 pesa no processador junto com o jogo)
  params_ = std::wstring(L"{\"format\":\"") + format + L"\",\"quality\":" + std::to_wstring(quality) +
            L",\"maxWidth\":" + std::to_wstring(maxWidth) + L",\"maxHeight\":" + std::to_wstring(maxHeight) +
            L",\"everyNthFrame\":2}";
  if (!subscribed_) {
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> receiver;
    if (SUCCEEDED(view_->GetDevToolsProtocolEventReceiver(L"Page.screencastFrame", &receiver))) {
      receiver->add_DevToolsProtocolEventReceived(Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
          [this](ICoreWebView2 *sender, ICoreWebView2DevToolsProtocolEventReceivedEventArgs *args) -> HRESULT {
            LPWSTR raw = nullptr;
            if (FAILED(args->get_ParameterObjectAsJson(&raw)) || !raw) return S_OK;
            const std::string params = wide_to_utf8(raw);
            CoTaskMemFree(raw);
            // confirma logo: o navegador só manda o próximo quadro depois disso
            const int session = static_cast<int>(json::get_number(params, "sessionId", -1));
            sender->CallDevToolsProtocolMethod(L"Page.screencastFrameAck",
                                               (L"{\"sessionId\":" + std::to_wstring(session) + L"}").c_str(), nullptr);
            const std::vector<BYTE> image = Base64Decode(json::get_string(params, "data"));
            if (image.empty() || !onFrame_) return S_OK;
            ComPtr<IStream> stream;
            stream.Attach(SHCreateMemStream(image.data(), static_cast<UINT>(image.size())));
            if (!stream) return S_OK;
            lastFrame_ = GetTickCount64();
            ++frames_;
            onFrame_(stream.Get());
            return S_OK;
          }).Get(), nullptr);
      subscribed_ = true;
    }
  }
  view_->CallDevToolsProtocolMethod(L"Page.enable", L"{}", nullptr);
  view_->CallDevToolsProtocolMethod(L"Page.startScreencast", params_.c_str(), nullptr);
}
