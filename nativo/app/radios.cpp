#include "radios.h"

#include <windows.h>
#include <shlobj.h>

#include <fstream>
#include <sstream>
#include <vector>

#include "json.h"

namespace {

std::string read_file(const std::wstring &path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return "";
  std::ostringstream s;
  s << f.rdbuf();
  return s.str();
}

std::vector<std::string> split(const std::string &s, char sep) {
  std::vector<std::string> parts;
  std::string cur;
  for (char c : s) {
    if (c == sep) {
      parts.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  parts.push_back(cur);
  return parts;
}

}  // namespace

std::string LoadGameRadiosJson() {
  wchar_t *docs = nullptr;
  std::string text;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) {
    // ATS primeiro; se não tiver, ETS2
    for (const wchar_t *game : {L"American Truck Simulator", L"Euro Truck Simulator 2"}) {
      text = read_file(std::wstring(docs) + L"\\" + game + L"\\live_streams.sii");
      if (!text.empty()) break;
    }
    CoTaskMemFree(docs);
  }

  // linhas do tipo: stream_data[3]: "http://url|Nome|Gênero|Idioma|128|0"
  std::string j = "{\"type\":\"radios\",\"list\":[";
  bool first = true;
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    if (line.find("stream_data[") == std::string::npos) continue;
    const size_t a = line.find('"');
    const size_t b = line.rfind('"');
    if (a == std::string::npos || b <= a) continue;
    const auto f = split(line.substr(a + 1, b - a - 1), '|');
    if (f.size() < 2 || f[0].rfind("http", 0) != 0) continue;
    if (!first) j += ",";
    first = false;
    j += "{\"url\":" + json::str(f[0]) + ",\"name\":" + json::str(f[1]);
    j += ",\"genre\":" + json::str(f.size() > 2 ? f[2] : "") + ",\"lang\":" + json::str(f.size() > 3 ? f[3] : "");
    j += ",\"bitrate\":" + json::str(f.size() > 4 ? f[4] : "") + "}";
  }
  return j + "]}";
}
