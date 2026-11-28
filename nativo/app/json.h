// Central ATS - utilitários mínimos de JSON e texto (sem dependências).
#pragma once

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace json {

// Escapa um texto UTF-8 e devolve entre aspas.
inline std::string str(const std::string &s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out + "\"";
}

inline std::string num(double v) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%.6g", v);
  return buf;
}

inline std::string boolean(bool v) { return v ? "true" : "false"; }

// Lê um campo de texto de um objeto JSON simples: {"cmd":"x"} -> x
inline std::string get_string(const std::string &j, const char *key) {
  const std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  if (p == std::string::npos) return "";
  p = j.find(':', p + k.size());
  if (p == std::string::npos) return "";
  p = j.find('"', p);
  if (p == std::string::npos) return "";
  std::string out;
  auto put_utf8 = [&out](uint32_t cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else { out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
  };
  for (size_t i = p + 1; i < j.size(); ++i) {
    if (j[i] == '\\' && i + 1 < j.size()) {
      const char c = j[++i];
      if (c == 'n') out += '\n';
      else if (c == 't') out += '\t';
      else if (c == 'r') out += '\r';
      else if (c == 'u' && i + 4 < j.size()) {
        uint32_t cp = static_cast<uint32_t>(strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16));
        i += 4;
        // par substituto (emoji etc.)
        if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < j.size() && j[i + 1] == '\\' && j[i + 2] == 'u') {
          const uint32_t lo = static_cast<uint32_t>(strtoul(j.substr(i + 3, 4).c_str(), nullptr, 16));
          cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          i += 6;
        }
        put_utf8(cp);
      } else {
        out += c;
      }
    } else if (j[i] == '"') {
      break;
    } else {
      out += j[i];
    }
  }
  return out;
}

// Lê um campo numérico: {"x":12.5} -> 12.5
inline double get_number(const std::string &j, const char *key, double fallback = 0) {
  const std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  if (p == std::string::npos) return fallback;
  p = j.find(':', p + k.size());
  if (p == std::string::npos) return fallback;
  return strtod(j.c_str() + p + 1, nullptr);
}

inline bool get_bool(const std::string &j, const char *key) {
  const std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  if (p == std::string::npos) return false;
  p = j.find(':', p + k.size());
  return p != std::string::npos && j.compare(j.find_first_not_of(" ", p + 1), 4, "true") == 0;
}

}  // namespace json

inline std::wstring utf8_to_wide(const std::string &s) {
  if (s.empty()) return L"";
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

inline std::string wide_to_utf8(const std::wstring &w) {
  if (w.empty()) return "";
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
