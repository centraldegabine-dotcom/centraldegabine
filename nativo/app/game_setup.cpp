// Central ATS - instalação nos jogos. Veja game_setup.h.
#include "game_setup.h"

#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

#include "json.h"

namespace {

struct GameKind {
  const wchar_t *name;    // nome mostrado
  const wchar_t *folder;  // pasta na Steam e em Documentos
  const wchar_t *exe;
};
const GameKind kGames[] = {
  {L"American Truck Simulator", L"American Truck Simulator", L"amtrucks.exe"},
  {L"Euro Truck Simulator 2", L"Euro Truck Simulator 2", L"eurotrucks2.exe"},
};
const wchar_t *kDlls[] = {L"central_ats_plugin.dll", L"central_ats_screen.dll"};
const wchar_t kIni[] = L"central_ats_screen.ini";
const wchar_t kMod[] = L"central_ats_tela.scs";

struct Found {
  const GameKind *kind;
  std::wstring dir;  // pasta do jogo (com bin\win_x64)
};

bool exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring lower(std::wstring s) {
  for (auto &c : s) c = static_cast<wchar_t>(towlower(c));
  return s;
}

std::string read_file(const std::wstring &path) {
  std::ifstream in(path, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// mesmo conteúdo, byte a byte
bool same_file(const std::wstring &a, const std::wstring &b) {
  WIN32_FILE_ATTRIBUTE_DATA fa = {}, fb = {};
  if (!GetFileAttributesExW(a.c_str(), GetFileExInfoStandard, &fa) || !GetFileAttributesExW(b.c_str(), GetFileExInfoStandard, &fb)) return false;
  if (fa.nFileSizeLow != fb.nFileSizeLow || fa.nFileSizeHigh != fb.nFileSizeHigh) return false;
  return read_file(a) == read_file(b);
}

std::wstring documents() {
  PWSTR p = nullptr;
  std::wstring out;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p)) && p) out = p;
  CoTaskMemFree(p);
  return out;
}

// pastas das bibliotecas da Steam (a principal e as do libraryfolders.vdf)
std::vector<std::wstring> steam_libraries() {
  std::vector<std::wstring> libs;
  wchar_t buf[MAX_PATH] = {};
  DWORD size = sizeof(buf);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) {
    std::wstring s = buf;
    std::replace(s.begin(), s.end(), L'/', L'\\');
    libs.push_back(s);
  }
  if (libs.empty()) {
    wchar_t pf[MAX_PATH];
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf, MAX_PATH)) libs.push_back(std::wstring(pf) + L"\\Steam");
  }
  if (!libs.empty()) {
    // "path"		"D:\\SteamLibrary"
    const std::string vdf = read_file(libs[0] + L"\\steamapps\\libraryfolders.vdf");
    size_t at = 0;
    while ((at = vdf.find("\"path\"", at)) != std::string::npos) {
      at += 6;
      const size_t q1 = vdf.find('"', at);
      const size_t q2 = q1 == std::string::npos ? q1 : vdf.find('"', q1 + 1);
      if (q2 == std::string::npos) break;
      std::string p = vdf.substr(q1 + 1, q2 - q1 - 1);
      std::string clean;
      for (size_t i = 0; i < p.size(); ++i) {
        if (p[i] == '\\' && i + 1 < p.size() && p[i + 1] == '\\') ++i;
        clean += p[i];
      }
      libs.push_back(utf8_to_wide(clean));
      at = q2 + 1;
    }
  }
  return libs;
}

// pasta do jogo a partir do .exe (<jogo>\bin\win_x64\x.exe)
std::wstring game_root(std::wstring exePath) {
  for (int up = 0; up < 3; ++up) {
    const size_t s = exePath.find_last_of(L'\\');
    if (s == std::wstring::npos) return L"";
    exePath.resize(s);
  }
  return exePath;
}

std::vector<std::wstring> running_exes() {
  std::vector<std::wstring> out;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return out;
  PROCESSENTRY32W e = {sizeof(e)};
  for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
    bool game = false;
    for (const auto &k : kGames) game = game || _wcsicmp(e.szExeFile, k.exe) == 0;
    if (!game) continue;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) {
      wchar_t path[MAX_PATH * 2];
      DWORD n = MAX_PATH * 2;
      if (QueryFullProcessImageNameW(p, 0, path, &n)) out.push_back(path);
      CloseHandle(p);
    }
  }
  CloseHandle(snap);
  return out;
}

std::vector<Found> find_games(const std::wstring &knownAtsDir) {
  std::vector<Found> found;
  const auto add = [&](const GameKind &k, const std::wstring &dir) {
    if (dir.empty() || !exists(dir + L"\\bin\\win_x64\\" + k.exe)) return;
    for (const auto &f : found)
      if (lower(f.dir) == lower(dir)) return;
    found.push_back({&k, dir});
  };
  for (const auto &exe : running_exes())
    for (const auto &k : kGames)
      if (lower(exe).find(lower(k.exe)) != std::wstring::npos) add(k, game_root(exe));
  add(kGames[0], knownAtsDir);
  for (const auto &lib : steam_libraries())
    for (const auto &k : kGames) add(k, lib + L"\\steamapps\\common\\" + k.folder);
  return found;
}

bool is_running(const std::wstring &dir) {
  for (const auto &exe : running_exes())
    if (lower(game_root(exe)) == lower(dir)) return true;
  return false;
}

std::wstring plugins_dir(const std::wstring &dir) { return dir + L"\\bin\\win_x64\\plugins"; }
std::wstring mod_dir(const GameKind &k) { return documents() + L"\\" + k.folder + L"\\mod"; }

// estado de um arquivo instalado em relação ao desta Central
const char *file_state(const std::wstring &mine, const std::wstring &installed) {
  if (!exists(installed)) return "falta";
  return same_file(mine, installed) ? "ok" : "velho";
}

// versão do jogo: a do executável (cada instalação tem a sua; o game.log é um só para todas)
std::string exe_version(const GameKind &k, const std::wstring &dir) {
  const std::wstring exe = dir + L"\\bin\\win_x64\\" + k.exe;
  DWORD h = 0;
  const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &h);
  if (!size) return "";
  std::vector<char> buf(size);
  VS_FIXEDFILEINFO *fi = nullptr;
  UINT len = 0;
  if (!GetFileVersionInfoW(exe.c_str(), 0, size, buf.data()) || !VerQueryValueW(buf.data(), L"\\", reinterpret_cast<void **>(&fi), &len) || !fi)
    return "";
  char v[48];
  snprintf(v, sizeof(v), "%u.%u.%u", HIWORD(fi->dwProductVersionMS), LOWORD(fi->dwProductVersionMS), HIWORD(fi->dwProductVersionLS));
  return v;
}

// se o mod estava ativo, pelo último game.log.txt (só se esse log é desta instalação do jogo)
void read_game_log(const GameKind &k, const std::wstring &dir, std::string &modActive) {
  const std::string log = read_file(documents() + L"\\" + k.folder + L"\\game.log.txt");
  modActive = "?";
  if (log.empty()) return;
  std::string want = wide_to_utf8(dir), cmd = log.substr(0, 4096);
  for (auto &c : want) c = static_cast<char>(tolower(static_cast<unsigned char>(c == '/' ? '\\' : c)));
  for (auto &c : cmd) c = static_cast<char>(tolower(static_cast<unsigned char>(c == '/' ? '\\' : c)));
  if (cmd.find(want + "\\bin") == std::string::npos) return;  // o último jogo aberto foi a outra instalação
  // o log só diz quais mods estão ativos depois de carregar um perfil
  if (log.find("[mods] Active") != std::string::npos || log.find("Active local mod") != std::string::npos)
    modActive = log.find("Active local mod central_ats_tela") != std::string::npos ? "sim" : "nao";
}

// junta as linhas novas do .ini desta Central (caminhões que o jogador ainda não tem) ao instalado,
// sem mexer nas que ele já tem (pode ter calibrado caminhões de mod)
bool merge_ini(const std::wstring &mine, const std::wstring &installed) {
  if (!exists(installed)) return CopyFileW(mine.c_str(), installed.c_str(), FALSE) != 0;
  const std::string have = read_file(installed);
  std::istringstream add(read_file(mine));
  std::string out = have, line, note;
  if (!out.empty() && out.back() != '\n') out += "\r\n";
  bool changed = false;
  while (std::getline(add, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    if (line[0] == '#') {
      note = line;  // o comentário vai junto com a linha que vem depois
      continue;
    }
    const size_t colon = line.find(':');
    if (colon == std::string::npos || line.find('=') != std::string::npos) continue;  // só linhas "caminhão: tela"
    // "caminhão: LxA" (o mesmo caminhão pode ter uma linha por tela, como os Ford)
    const std::string key = line.substr(0, line.find(' ', colon + 2));
    if (have.find("\n" + key) != std::string::npos || have.rfind(key, 0) == 0) continue;
    if (!note.empty()) out += note + "\r\n";
    out += line + "\r\n";
    note.clear();
    changed = true;
  }
  if (!changed) return true;
  std::ofstream f(installed, std::ios::binary | std::ios::trunc);
  f << out;
  return static_cast<bool>(f);
}

}  // namespace

std::string GameSetupJson(const std::wstring &appDir, const std::wstring &knownAtsDir) {
  const std::wstring payload = appDir + L"\\jogo";
  std::string games;
  for (const auto &g : find_games(knownAtsDir)) {
    const std::wstring plug = plugins_dir(g.dir);
    std::string plugins = "ok";
    for (const wchar_t *d : kDlls) {
      const std::string s = file_state(payload + L"\\" + d, plug + L"\\" + d);
      if (s == "falta") plugins = "falta";
      else if (s == "velho" && plugins == "ok") plugins = "velho";
    }
    std::string modActive;
    const std::string version = exe_version(*g.kind, g.dir);
    read_game_log(*g.kind, g.dir, modActive);
    if (!games.empty()) games += ",";
    games += "{\"name\":" + json::str(wide_to_utf8(g.kind->name)) + ",\"dir\":" + json::str(wide_to_utf8(g.dir)) +
             ",\"version\":" + json::str(version) + ",\"running\":" + json::boolean(is_running(g.dir)) +
             ",\"plugins\":" + json::str(plugins) + ",\"ini\":" + json::boolean(exists(plug + L"\\" + kIni)) +
             ",\"mod\":" + json::str(file_state(payload + L"\\" + kMod, mod_dir(*g.kind) + L"\\" + kMod)) +
             ",\"modActive\":" + json::str(modActive) + "}";
  }
  return "{\"type\":\"setup\",\"payload\":" + json::boolean(exists(payload + L"\\central_ats_plugin.dll")) + ",\"games\":[" + games + "]}";
}

bool GameSetupNeedsAttention(const std::wstring &appDir, const std::wstring &knownAtsDir) {
  const std::wstring payload = appDir + L"\\jogo";
  if (!exists(payload + L"\\central_ats_plugin.dll")) return false;
  for (const auto &g : find_games(knownAtsDir))
    for (const wchar_t *d : kDlls)
      if (std::string(file_state(payload + L"\\" + d, plugins_dir(g.dir) + L"\\" + d)) != "ok") return true;
  return false;
}

std::string GameSetupList(const std::wstring &knownAtsDir) {
  std::string out;
  for (const auto &g : find_games(knownAtsDir))
    out += wide_to_utf8(g.kind->name) + "|" + wide_to_utf8(g.dir) + "|" + (is_running(g.dir) ? "1" : "0") + "\r\n";
  return out;
}

void GameSetupRemoveAll(const std::wstring &knownAtsDir) {
  for (const auto &g : find_games(knownAtsDir)) {
    for (const wchar_t *d : kDlls) DeleteFileW((plugins_dir(g.dir) + L"\\" + d).c_str());
    DeleteFileW((mod_dir(*g.kind) + L"\\" + kMod).c_str());
  }
}

std::string GameSetupInstall(const std::wstring &appDir, const std::wstring &gameDir) {
  const std::wstring payload = appDir + L"\\jogo";
  const GameKind *kind = nullptr;
  for (const auto &k : kGames)
    if (exists(gameDir + L"\\bin\\win_x64\\" + k.exe)) kind = &k;
  if (!kind) return "Não achei o jogo nessa pasta";
  if (!exists(payload + L"\\central_ats_plugin.dll")) return "Esta Central veio sem os arquivos do jogo (reinstale a Central)";
  // com o jogo aberto, as DLLs estão em uso e o Windows não deixa trocar
  if (is_running(gameDir)) return "Feche o jogo primeiro";
  const std::wstring plug = plugins_dir(gameDir);
  CreateDirectoryW(plug.c_str(), nullptr);
  for (const wchar_t *d : kDlls)
    if (!CopyFileW((payload + L"\\" + d).c_str(), (plug + L"\\" + d).c_str(), FALSE))
      return "Não consegui copiar " + wide_to_utf8(d) + " para a pasta do jogo (erro " + std::to_string(GetLastError()) + ")";
  if (exists(payload + L"\\" + kIni) && !merge_ini(payload + L"\\" + kIni, plug + L"\\" + kIni))
    return "Não consegui atualizar o central_ats_screen.ini";
  if (exists(payload + L"\\" + kMod)) {
    const std::wstring mods = mod_dir(*kind);
    SHCreateDirectoryExW(nullptr, mods.c_str(), nullptr);
    if (!CopyFileW((payload + L"\\" + kMod).c_str(), (mods + L"\\" + kMod).c_str(), FALSE))
      return "Não consegui copiar o mod da tela para " + wide_to_utf8(mods);
  }
  return "";
}
