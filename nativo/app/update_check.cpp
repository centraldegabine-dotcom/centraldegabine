// Central de Cabine - checagem de versão nova. Veja update_check.h.
//
// De onde vem a resposta (nesta ordem):
//   1. "central_ats_update.ini" ao lado do CentralATS.exe (url=... / ativo=0), útil para testar;
//   2. o endereço padrão abaixo.
//
// O endereço pode devolver o nosso formato simples:
//   {"version":"0.8.0","url":"https://.../CentralATS-Setup.exe","notes":"o que mudou"}
// ou a resposta da API do GitHub (releases/latest): tag_name + html_url.
//
// O repositório do projeto é privado hoje, então o endereço padrão só responde quando o repositório
// (ou um espelho público do versao.json) estiver aberto. Enquanto não estiver, a checagem falha em
// silêncio no start e avisa "não consegui verificar" quando o jogador pede na mão.
#include "update_check.h"

#include "json.h"

#include <windows.h>
#include <objbase.h>
#include <urlmon.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#pragma comment(lib, "urlmon.lib")

namespace {

constexpr wchar_t kUpdateUrl[] = L"https://raw.githubusercontent.com/centraldegabine-dotcom/centraldegabine/main/versao.json";

std::wstring exe_folder() {
  wchar_t path[MAX_PATH] = {};
  const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
  if (!n || n >= MAX_PATH) return L"";
  std::wstring s(path, n);
  const size_t slash = s.find_last_of(L'\\');
  return slash == std::wstring::npos ? L"" : s.substr(0, slash);
}

// Lê o .ini opcional ao lado do exe. Devolve o endereço (vazio = não checar).
std::wstring update_url() {
  const std::wstring dir = exe_folder();
  if (dir.empty()) return kUpdateUrl;
  const std::wstring ini = dir + L"\\central_ats_update.ini";
  FILE *f = nullptr;
  if (_wfopen_s(&f, ini.c_str(), L"rb") != 0 || !f) return kUpdateUrl;
  std::wstring url = kUpdateUrl;
  char line[1024];
  while (fgets(line, sizeof(line), f)) {
    std::string s(line);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    if (s.empty() || s[0] == '#' || s[0] == ';') continue;
    if (s == "ativo=0" || s == "ativo = 0") {
      url.clear();
      continue;
    }
    if (s.rfind("url=", 0) == 0 || s.rfind("url = ", 0) == 0) {
      const size_t eq = s.find('=');
      std::string v = s.substr(eq + 1);
      while (!v.empty() && (v.front() == ' ' || v.front() == '"')) v.erase(v.begin());
      while (!v.empty() && (v.back() == ' ' || v.back() == '"')) v.pop_back();
      const int n = MultiByteToWideChar(CP_UTF8, 0, v.c_str(), -1, nullptr, 0);
      if (n > 1) {
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, v.c_str(), -1, w.data(), n);
        w.resize(static_cast<size_t>(n - 1));
        url = w;
      }
    }
  }
  fclose(f);
  return url;
}

bool read_text(const std::wstring &path, std::string &out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  // BOM (utf-8) e espaço no começo atrapalham o leitor de JSON
  if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF && static_cast<unsigned char>(out[1]) == 0xBB &&
      static_cast<unsigned char>(out[2]) == 0xBF)
    out.erase(0, 3);
  return !out.empty();
}

void split_version(const std::string &v, std::vector<int> &nums, std::string &tag) {
  nums.clear();
  tag.clear();
  size_t i = 0;
  if (i < v.size() && (v[i] == 'v' || v[i] == 'V')) ++i;
  while (i < v.size()) {
    const unsigned char c = static_cast<unsigned char>(v[i]);
    if (std::isdigit(c)) {
      long n = 0;
      while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) n = n * 10 + (v[i++] - '0');
      nums.push_back(static_cast<int>(n > 100000 ? 100000 : n));
    } else if (v[i] == '.') {
      ++i;
    } else {
      // tudo o que vem depois ('-beta', ' beta', '+x') é sufixo
      tag = v.substr(i + (v[i] == '-' ? 1 : 0));
      break;
    }
  }
  while (nums.size() < 3) nums.push_back(0);
}

}  // namespace

namespace update {

int CompareVersions(const std::string &a, const std::string &b) {
  std::vector<int> na, nb;
  std::string ta, tb;
  split_version(a, na, ta);
  split_version(b, nb, tb);
  for (size_t i = 0; i < na.size() || i < nb.size(); ++i) {
    const int x = i < na.size() ? na[i] : 0, y = i < nb.size() ? nb[i] : 0;
    if (x != y) return x < y ? -1 : 1;
  }
  if (ta == tb) return 0;
  if (ta.empty()) return 1;   // estável ganha de "-beta"
  if (tb.empty()) return -1;
  return ta < tb ? -1 : 1;
}

Result Check(const std::string &installed) {
  Result r;
  const std::wstring url = update_url();
  if (url.empty()) return r;
  if (url.rfind(L"http://", 0) != 0 && url.rfind(L"https://", 0) != 0) return r;

  // URLDownloadToFile usa o cache do Windows: um parâmetro diferente a cada consulta evita a resposta velha
  wchar_t full[2048];
  const bool hasQuery = url.find(L'?') != std::wstring::npos;
  swprintf_s(full, L"%s%ccentral=%llu", url.c_str(), hasQuery ? L'&' : L'?',
             static_cast<unsigned long long>(GetTickCount64()));

  wchar_t tmpDir[MAX_PATH] = {};
  if (!GetTempPathW(MAX_PATH, tmpDir)) return r;
  wchar_t file[MAX_PATH];
  swprintf_s(file, L"%scentral_ats_update_%lu.json", tmpDir, GetCurrentProcessId());
  DeleteFileW(file);

  const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const HRESULT hr = URLDownloadToFileW(nullptr, full, file, 0, nullptr);
  if (SUCCEEDED(init)) CoUninitialize();

  std::string text;
  const bool got = SUCCEEDED(hr) && read_text(file, text);
  DeleteFileW(file);
  if (!got) return r;

  // nosso formato (version/url/notes) ou a API do GitHub (tag_name/html_url/name)
  std::string version = json::get_string(text, "version");
  if (version.empty()) version = json::get_string(text, "tag_name");
  if (version.empty()) return r;
  std::string link = json::get_string(text, "url");
  if (link.empty()) link = json::get_string(text, "html_url");
  if (link.empty()) link = "https://github.com/centraldegabine-dotcom/centraldegabine/releases/latest";
  std::string notes = json::get_string(text, "notes");
  if (notes.empty()) notes = json::get_string(text, "name");
  if (notes.size() > 200) {
    notes.resize(200);
    // não cortar um caractere UTF-8 no meio (o JSON da interface não aceitaria)
    while (!notes.empty() && (static_cast<unsigned char>(notes.back()) & 0xC0) == 0x80) notes.pop_back();
  }

  if (version.size() > 1 && (version[0] == 'v' || version[0] == 'V')) version.erase(0, 1);
  r.checked = true;
  r.version = version;
  r.url = link;
  r.notes = notes;
  r.available = CompareVersions(version, installed) > 0;
  return r;
}

}  // namespace update
