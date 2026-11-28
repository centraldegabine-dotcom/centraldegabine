// Central ATS - música que está tocando no Windows (Spotify, YouTube Music, Apple Music...).
// Usa os controles de mídia do sistema: funciona com conta grátis e não precisa de login aqui.
#pragma once

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

class MediaSession {
 public:
  // A cada mudança, manda `msg` para `target` com um std::string* (JSON) em lParam.
  MediaSession(HWND target, UINT msg);
  ~MediaSession();

  // "playpause", "next", "previous", "seek" (posição em segundos)
  void Command(const std::string &action, double value = 0);

 private:
  void Run();

  HWND target_;
  UINT msg_;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<std::pair<std::string, double>> commands_;
};
