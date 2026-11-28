#include "lan_server.h"

#include <ws2tcpip.h>

#include <fstream>
#include <sstream>
#include <vector>

#include "json.h"

namespace {

const char *mime(const std::string &path) {
  const size_t dot = path.find_last_of('.');
  const std::string ext = dot == std::string::npos ? "" : path.substr(dot);
  if (ext == ".html") return "text/html; charset=utf-8";
  if (ext == ".js") return "text/javascript; charset=utf-8";
  if (ext == ".css") return "text/css; charset=utf-8";
  if (ext == ".json") return "application/json; charset=utf-8";
  if (ext == ".svg") return "image/svg+xml";
  if (ext == ".png") return "image/png";
  return "application/octet-stream";
}

// endereço do PC na rede local (o primeiro IPv4 que não é o 127.0.0.1)
std::string local_ip() {
  char host[256] = {};
  if (gethostname(host, sizeof(host)) != 0) return "";
  addrinfo hints = {}, *res = nullptr;
  hints.ai_family = AF_INET;
  if (getaddrinfo(host, nullptr, &hints, &res) != 0) return "";
  std::string best;
  for (addrinfo *a = res; a; a = a->ai_next) {
    char ip[64];
    inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in *>(a->ai_addr)->sin_addr, ip, sizeof(ip));
    const std::string s = ip;
    if (s.rfind("127.", 0) == 0 || s.rfind("169.254.", 0) == 0) continue;
    // prefere rede de casa (192.168.x / 10.x)
    if (best.empty() || s.rfind("192.168.", 0) == 0) best = s;
  }
  freeaddrinfo(res);
  return best;
}

void send_all(SOCKET s, const std::string &data) {
  size_t sent = 0;
  while (sent < data.size()) {
    const int n = send(s, data.data() + sent, static_cast<int>((std::min)(data.size() - sent, size_t(1) << 20)), 0);
    if (n <= 0) return;
    sent += n;
  }
}

void reply(SOCKET s, int code, const char *type, const std::string &body) {
  std::ostringstream h;
  h << "HTTP/1.1 " << code << (code == 200 ? " OK" : " Not Found") << "\r\nContent-Type: " << type
    << "\r\nContent-Length: " << body.size() << "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
  send_all(s, h.str() + body);
}

}  // namespace

std::string LanServer::Start(const std::wstring &uiDir, int port) {
  Stop();
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
  uiDir_ = uiDir;
  listen_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listen_ == INVALID_SOCKET) return "";
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<u_short>(port));
  addr.sin_addr.s_addr = INADDR_ANY;
  if (bind(listen_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 || listen(listen_, 8) != 0) {
    closesocket(listen_);
    listen_ = INVALID_SOCKET;
    return "";
  }
  const SOCKET ls = listen_;
  thread_ = std::thread([this, ls] {
    for (;;) {
      SOCKET c = accept(ls, nullptr, nullptr);
      if (c == INVALID_SOCKET) return;  // Stop() fechou
      std::thread([this, c] { Serve(c); }).detach();
    }
  });
  const std::string ip = local_ip();
  return ip.empty() ? "" : "http://" + ip + ":" + std::to_string(port) + "/";
}

void LanServer::Stop() {
  if (listen_ != INVALID_SOCKET) {
    closesocket(listen_);
    listen_ = INVALID_SOCKET;
  }
  if (thread_.joinable()) thread_.join();
}

void LanServer::SetTelemetry(const std::string &json) {
  std::lock_guard<std::mutex> lock(telMutex_);
  telemetry_ = json;
}

void LanServer::Serve(SOCKET s) {
  DWORD timeout = 5000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
  char buf[4096];
  const int n = recv(s, buf, sizeof(buf) - 1, 0);
  if (n > 0) {
    buf[n] = 0;
    // "GET /caminho?x HTTP/1.1"
    std::string line(buf, strcspn(buf, "\r\n"));
    std::string path;
    if (line.rfind("GET ", 0) == 0) {
      const size_t end = line.find(' ', 4);
      path = line.substr(4, end == std::string::npos ? std::string::npos : end - 4);
      path = path.substr(0, path.find('?'));
    }
    if (path == "/api/telemetry") {
      std::string t;
      {
        std::lock_guard<std::mutex> lock(telMutex_);
        t = telemetry_;
      }
      reply(s, 200, "application/json; charset=utf-8", t);
    } else if (path.empty() || path.find("..") != std::string::npos || path.find('\\') != std::string::npos || path.find(':') != std::string::npos) {
      reply(s, 404, "text/plain", "nao encontrado");
    } else {
      if (path == "/") path = "/index.html";
      std::wstring file = uiDir_;
      for (char ch : path) file += ch == '/' ? L'\\' : static_cast<wchar_t>(static_cast<unsigned char>(ch));
      std::ifstream f(file, std::ios::binary);
      if (!f) {
        reply(s, 404, "text/plain", "nao encontrado");
      } else {
        std::ostringstream ss;
        ss << f.rdbuf();
        reply(s, 200, mime(path), ss.str());
      }
    }
  }
  shutdown(s, SD_SEND);
  closesocket(s);
}
