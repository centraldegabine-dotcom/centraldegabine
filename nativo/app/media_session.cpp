#include "media_session.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <chrono>

#include "json.h"

using namespace winrt;
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;

namespace {

std::string base64(const uint8_t *data, size_t len) {
  static const char *chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((len + 2) / 3 * 4);
  for (size_t i = 0; i < len; i += 3) {
    const uint32_t n = (data[i] << 16) | ((i + 1 < len ? data[i + 1] : 0) << 8) | (i + 2 < len ? data[i + 2] : 0);
    out += chars[(n >> 18) & 63];
    out += chars[(n >> 12) & 63];
    out += i + 1 < len ? chars[(n >> 6) & 63] : '=';
    out += i + 2 < len ? chars[n & 63] : '=';
  }
  return out;
}

std::string read_thumbnail(const IRandomAccessStreamReference &ref) {
  if (!ref) return "";
  try {
    auto stream = ref.OpenReadAsync().get();
    const auto size = static_cast<uint32_t>(stream.Size());
    if (size == 0 || size > 4 * 1024 * 1024) return "";
    DataReader reader(stream);
    reader.LoadAsync(size).get();
    std::string bytes(size, '\0');
    reader.ReadBytes(array_view<uint8_t>(reinterpret_cast<uint8_t *>(bytes.data()), size));
    std::string type = to_string(stream.ContentType());
    if (type.empty()) type = "image/png";
    return "data:" + type + ";base64," + base64(reinterpret_cast<const uint8_t *>(bytes.data()), size);
  } catch (...) {
    return "";
  }
}

// O app do Spotify do PC fica de fora da Central: o Spotify dela é o de dentro (o site oficial). Sem
// isso, tocar no app do PC fazia a Central mostrar e controlar ele (e abaixar o volume dele) como se
// fosse dela. Vale a sessão atual do Windows, se não for o Spotify do PC; senão, outra que não seja.
bool is_spotify_app(const GlobalSystemMediaTransportControlsSession &s) {
  const std::wstring id = s.SourceAppUserModelId().c_str();
  return id.find(L"Spotify") != std::wstring::npos;
}
GlobalSystemMediaTransportControlsSession pick_session(const GlobalSystemMediaTransportControlsSessionManager &manager) {
  GlobalSystemMediaTransportControlsSession cur = manager.GetCurrentSession();
  if (cur && !is_spotify_app(cur)) return cur;
  for (const auto &s : manager.GetSessions())
    if (!is_spotify_app(s)) return s;
  return nullptr;
}

std::string friendly_app(const std::wstring &id) {
  if (id.find(L"Spotify") != std::wstring::npos) return "Spotify";
  if (id.find(L"AppleMusic") != std::wstring::npos || id.find(L"iTunes") != std::wstring::npos) return "Apple Music";
  if (id.find(L"chrome") != std::wstring::npos || id.find(L"Chrome") != std::wstring::npos) return "Chrome";
  if (id.find(L"msedge") != std::wstring::npos || id.find(L"MSEdge") != std::wstring::npos) return "Edge";
  if (id.find(L"firefox") != std::wstring::npos) return "Firefox";
  if (id.find(L"Deezer") != std::wstring::npos) return "Deezer";
  return wide_to_utf8(id);
}

}  // namespace

MediaSession::MediaSession(HWND target, UINT msg) : target_(target), msg_(msg) {
  thread_ = std::thread([this] { Run(); });
}

MediaSession::~MediaSession() {
  stop_ = true;
  wake_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void MediaSession::Command(const std::string &action, double value) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    commands_.emplace_back(action, value);
  }
  wake_.notify_all();
}

void MediaSession::Run() {
  init_apartment(apartment_type::multi_threaded);
  GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
  std::string lastKey, lastThumb, lastSent;

  while (!stop_) {
    try {
      if (!manager) manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();

      // comandos vindos da interface
      std::deque<std::pair<std::string, double>> pending;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        pending.swap(commands_);
      }
      auto session = pick_session(manager);
      for (const auto &[action, value] : pending) {
        if (!session) break;
        if (action == "playpause") session.TryTogglePlayPauseAsync().get();
        else if (action == "next") session.TrySkipNextAsync().get();
        else if (action == "previous") session.TrySkipPreviousAsync().get();
        else if (action == "seek") session.TryChangePlaybackPositionAsync(static_cast<int64_t>(value * 10'000'000)).get();
        else if (action == "shuffle") {
          const auto s = session.GetPlaybackInfo().IsShuffleActive();
          session.TryChangeShuffleActiveAsync(!(s && s.Value())).get();
        } else if (action == "repeat") {
          // desligado -> repetir a lista -> repetir a música -> desligado (como no Spotify)
          using winrt::Windows::Media::MediaPlaybackAutoRepeatMode;
          const auto r = session.GetPlaybackInfo().AutoRepeatMode();
          const auto cur = r ? r.Value() : MediaPlaybackAutoRepeatMode::None;
          const auto next = cur == MediaPlaybackAutoRepeatMode::None ? MediaPlaybackAutoRepeatMode::List
                            : cur == MediaPlaybackAutoRepeatMode::List ? MediaPlaybackAutoRepeatMode::Track
                                                                       : MediaPlaybackAutoRepeatMode::None;
          session.TryChangeAutoRepeatModeAsync(next).get();
        }
      }

      std::string j;
      if (!session) {
        j = R"({"type":"media","active":false})";
      } else {
        const auto props = session.TryGetMediaPropertiesAsync().get();
        const auto info = session.GetPlaybackInfo();
        const auto timeline = session.GetTimelineProperties();
        const std::string title = to_string(props.Title());
        const std::string artist = to_string(props.Artist());
        const std::string album = to_string(props.AlbumTitle());
        const std::string app = friendly_app(session.SourceAppUserModelId().c_str());

        // capa só é lida de novo quando a música muda
        const std::string key = app + "|" + title + "|" + artist;
        if (key != lastKey) {
          lastKey = key;
          lastThumb = read_thumbnail(props.Thumbnail());
        }

        using namespace std::chrono;
        double position = duration<double>(timeline.Position()).count();
        const double length = duration<double>(timeline.EndTime() - timeline.StartTime()).count();
        const bool playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        // a posição do Windows só atualiza de vez em quando: corrige pelo tempo passado
        if (playing) {
          const auto updated = timeline.LastUpdatedTime();
          const auto now = winrt::clock::now();
          if (updated.time_since_epoch().count() > 0 && now > updated) position += duration<double>(now - updated).count();
        }
        if (length > 0 && position > length) position = length;

        j = "{\"type\":\"media\",\"active\":true";
        j += ",\"app\":" + json::str(app);
        j += ",\"title\":" + json::str(title);
        j += ",\"artist\":" + json::str(artist);
        j += ",\"album\":" + json::str(album);
        j += ",\"playing\":" + json::boolean(playing);
        j += ",\"position\":" + json::num(position);
        j += ",\"duration\":" + json::num(length);
        // aleatório e repetir: só aparecem na tela se o app de música deixar mudar pelo Windows
        const auto ctl = info.Controls();
        const auto shuffle = info.IsShuffleActive();
        const auto repeat = info.AutoRepeatMode();
        j += ",\"canShuffle\":" + json::boolean(ctl.IsShuffleEnabled());
        j += ",\"canRepeat\":" + json::boolean(ctl.IsRepeatEnabled());
        j += ",\"shuffle\":" + json::boolean(shuffle && shuffle.Value());
        j += ",\"repeat\":" + std::to_string(repeat ? static_cast<int>(repeat.Value()) : 0);  // 0 não, 1 música, 2 lista
        j += ",\"thumb\":" + json::str(lastThumb) + "}";
      }
      if (j != lastSent) {
        lastSent = j;
        PostMessageW(target_, msg_, 0, reinterpret_cast<LPARAM>(new std::string(j)));
      }
    } catch (...) {
      manager = nullptr;  // tenta de novo na próxima volta
    }

    std::unique_lock<std::mutex> lock(mutex_);
    wake_.wait_for(lock, std::chrono::milliseconds(1000), [this] { return stop_ || !commands_.empty(); });
  }
}
