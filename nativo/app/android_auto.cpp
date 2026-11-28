#include "android_auto.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <share.h>
#include <fstream>
#include <random>
#include <set>
#include <sstream>

#include "json.h"

namespace {

std::wstring env(const wchar_t *name) {
  wchar_t buf[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
  return n && n < MAX_PATH ? std::wstring(buf) : L"";
}

bool exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring exeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring d = path;
  return d.substr(0, d.find_last_of(L'\\'));
}

// relatório do celular: <pasta da central>\logs\celular.log (o que a central tentou e quando)
void plog(const char *fmt, ...) {
  static FILE *f = nullptr;
  static std::mutex m;
  std::lock_guard<std::mutex> lock(m);
  if (!f) {
    CreateDirectoryW((exeDir() + L"\\logs").c_str(), nullptr);
    const std::wstring path = exeDir() + L"\\logs\\celular.log";
    f = _wfsopen(path.c_str(), L"w", _SH_DENYNO);
    if (!f) return;
  }
  SYSTEMTIME t;
  GetLocalTime(&t);
  fprintf(f, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
  va_list a;
  va_start(a, fmt);
  vfprintf(f, fmt, a);
  va_end(a);
  fputc('\n', f);
  fflush(f);
}

// nome de pacote Android: só letras, números, "." e "_"
bool validPackage(const std::string &p) {
  if (p.empty() || p.size() > 200) return false;
  for (char c : p)
    if (!(isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_')) return false;
  return true;
}

// "1.2.3.4:5678": só números, pontos e dois pontos (vai para a linha de comando do adb)
bool validAddr(const std::string &a) {
  if (a.empty() || a.size() > 40 || a.find(':') == std::string::npos) return false;
  for (char c : a)
    if (!(isdigit(static_cast<unsigned char>(c)) || c == '.' || c == ':')) return false;
  return true;
}

// endereços de "adb mdns services" ("nome<TAB>_adb-tls-connect._tcp<TAB>192.168.0.10:37123");
// com nome, só o desse celular
std::vector<std::pair<std::string, std::string>> mdnsConnect(const std::string &out) {
  std::vector<std::pair<std::string, std::string>> found;
  std::istringstream lines(out);
  std::string line;
  while (std::getline(lines, line)) {
    if (line.find("_adb-tls-connect") == std::string::npos) continue;
    const size_t sp = line.find_last_of(" \t");
    std::string addr = line.substr(sp == std::string::npos ? 0 : sp + 1);
    while (!addr.empty() && (addr.back() == '\r' || addr.back() == ' ')) addr.pop_back();
    const std::string name = line.substr(0, line.find_first_of(" \t"));
    if (validAddr(addr)) found.emplace_back(name, addr);
  }
  return found;
}

// último endereço que funcionou (para reconectar na hora, sem esperar o celular se anunciar na rede)
std::wstring lastAddrPath() { return exeDir() + L"\\logs\\celular_endereco.txt"; }

std::string readLastAddr() {
  std::ifstream f(lastAddrPath());
  std::string a;
  std::getline(f, a);
  return validAddr(a) ? a : "";
}

void saveLastAddr(const std::string &a) {
  if (!validAddr(a) || a == readLastAddr()) return;
  std::ofstream(lastAddrPath()) << a << "\n";
}

// escolha do jogador nos Ajustes: desconectado pela Central, celular preferido e o que foi trocado
std::wstring prefsPath() { return exeDir() + L"\\logs\\celular_escolha.txt"; }

std::string trimmed(std::string s) {
  while (!s.empty() && strchr(" \t\r\n", s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && strchr(" \t\r\n", s[i])) ++i;
  return s.substr(i);
}

}  // namespace

AndroidAuto::AndroidAuto(std::function<void(const std::string &)> onStatus, std::function<void()> onFrame)
    : onStatus_(std::move(onStatus)), onFrame_(std::move(onFrame)) {
  std::ifstream f(prefsPath());
  std::string line;
  while (std::getline(f, line)) {
    line = trimmed(line);
    if (line == "desconectado=1") paused_ = true;
    else if (line.rfind("preferido=", 0) == 0) preferredId_ = line.substr(10);
    else if (line.rfind("pular=", 0) == 0) skipId_ = line.substr(6);
  }
  if (paused_) state_ = "desconectado";
}

void AndroidAuto::SavePrefs() {
  std::lock_guard<std::mutex> lock(phonesMutex_);
  std::ofstream(prefsPath()) << "desconectado=" << (paused_ ? 1 : 0) << "\npreferido=" << preferredId_ << "\npular=" << skipId_ << "\n";
}

// fecha a tela do celular e solta a conexão sem fio (no cabo não dá: só para de usar)
void AndroidAuto::Release(bool pause) {
  paused_ = pause;
  ++gen_;
  StopScrcpy();
  std::wstring s;
  {
    std::lock_guard<std::mutex> lock(serialMutex_);
    s.swap(serial_);
  }
  if (s.find(L':') != std::wstring::npos || s.find(L"_adb-tls-connect") != std::wstring::npos)
    std::thread([this, s] { RunAdb(L"disconnect " + s, nullptr); }).detach();
  DeleteFileW(lastAddrPath().c_str());
  {
    std::lock_guard<std::mutex> lock(phonesMutex_);
    currentId_.clear();
  }
  lastCheck_ = 0;
  SavePrefs();
}

void AndroidAuto::Disconnect() {
  plog("desconectar pela interface");
  Release(true);
  SetState("desconectado", "Toque em Conectar para usar o celular de novo");
  onStatus_(StatusJson());
}

void AndroidAuto::Connect() {
  plog("conectar pela interface");
  paused_ = false;
  SavePrefs();
  lastCheck_ = 0;
  SetState("sem-celular", "Procurando o celular…");
}

void AndroidAuto::ConnectOther() {
  plog("conectar outro celular");
  {
    std::lock_guard<std::mutex> lock(phonesMutex_);
    if (!currentId_.empty()) skipId_ = currentId_;
    preferredId_.clear();
  }
  Release(false);
  SetState("sem-celular", "Conecte o outro celular: cabo USB ou QR code");
  onStatus_(StatusJson());
}

void AndroidAuto::Select(const std::string &id) {
  {
    std::lock_guard<std::mutex> lock(phonesMutex_);
    if (id.empty() || (id == currentId_ && proc_.hProcess)) return;
    preferredId_ = id;
    skipId_.clear();
  }
  plog("trocar para o celular %s", id.c_str());
  Release(false);
  SetState("conectando", "Trocando de celular…");
}

// Lista os celulares do "adb devices" (o mesmo aparelho no cabo e no Wi-Fi conta uma vez) e escolhe:
// o preferido; senão o primeiro sem fio (não precisa de cabo, não esquenta carregando), pulando o
// que o jogador trocou por outro
std::wstring AndroidAuto::ChoosePhone(const std::string &devices) {
  std::vector<Phone> list;
  std::istringstream lines(devices);
  std::string line;
  while (std::getline(lines, line)) {
    const size_t tab = line.find("\tdevice");
    if (tab == std::string::npos) continue;
    Phone p;
    p.adb = utf8_to_wide(line.substr(0, tab));
    p.wifi = p.adb.find(L':') != std::wstring::npos || p.adb.find(L"_adb-tls-connect") != std::wstring::npos;
    auto it = idCache_.find(p.adb);
    if (it == idCache_.end()) {
      std::string id, model;
      RunAdb(L"-s " + p.adb + L" shell getprop ro.serialno", &id);
      RunAdb(L"-s " + p.adb + L" shell getprop ro.product.model", &model);
      id = trimmed(id);
      model = trimmed(model);
      if (id.empty() || id.find(' ') != std::string::npos) id = wide_to_utf8(p.adb);
      if (model.empty() || model.size() > 40) model = "Celular";
      it = idCache_.emplace(p.adb, std::make_pair(id, model)).first;
    }
    p.id = it->second.first;
    p.name = it->second.second;
    auto dup = std::find_if(list.begin(), list.end(), [&](const Phone &q) { return q.id == p.id; });
    if (dup == list.end()) list.push_back(p);
    else if (p.wifi && !dup->wifi) *dup = p;
  }
  std::stable_sort(list.begin(), list.end(), [](const Phone &a, const Phone &b) { return a.wifi && !b.wifi; });
  std::wstring adb;
  bool save = false;
  {
    std::lock_guard<std::mutex> lock(phonesMutex_);
    const Phone *pick = nullptr;
    for (const auto &p : list)
      if (p.id == preferredId_) pick = &p;
    if (!pick)
      for (const auto &p : list)
        if (p.id != skipId_) {
          pick = &p;
          break;
        }
    // ligou o outro celular: ele passa a ser o preferido
    if (pick && !skipId_.empty()) {
      preferredId_ = pick->id;
      skipId_.clear();
      save = true;
    }
    bool changed = list.size() != phones_.size() || (pick ? pick->id : std::string()) != currentId_;
    for (size_t i = 0; !changed && i < list.size(); ++i) changed = list[i].id != phones_[i].id || list[i].wifi != phones_[i].wifi;
    currentId_ = pick ? pick->id : "";
    if (pick) adb = pick->adb;
    phones_ = list;
    if (changed) phonesChanged_ = true;
  }
  chosen_ = !adb.empty();
  if (save) SavePrefs();
  return adb;
}

AndroidAuto::~AndroidAuto() {
  if (checker_.joinable()) checker_.join();
  StopScrcpy();
  // o adb que vem com o scrcpy deixa um servidor rodando em segundo plano; ele ficava aberto depois de a
  // Central fechar e a Steam continuava achando que o jogo estava aberto. O do Android SDK fica (pode ser
  // de outro programa). O pareamento do celular não se perde.
  if (!adb_.empty() && !scrcpyDir_.empty() && adb_.rfind(scrcpyDir_, 0) == 0) RunAdb(L"kill-server", nullptr);
  if (dib_) DeleteObject(dib_);
  if (memDc_) DeleteDC(memDc_);
}

void AndroidAuto::SetEnabled(bool on) {
  plog("ligado pela interface: %d", on);
  enabled_ = on;
  if (!on) {
    StopScrcpy();
    SetState("desligado");
  } else {
    lastCheck_ = 0;
  }
}

std::string AndroidAuto::StatusJson() const {
  std::string phones = "[";
  {
    std::lock_guard<std::mutex> lock(phonesMutex_);
    for (const auto &p : phones_) {
      if (phones.size() > 1) phones += ",";
      phones += "{\"id\":" + json::str(p.id) + ",\"name\":" + json::str(p.name) + ",\"wifi\":" + (p.wifi ? "true" : "false") +
                ",\"on\":" + (p.id == currentId_ ? "true" : "false") + "}";
    }
  }
  phones += "]";
  return "{\"type\":\"aa\",\"state\":" + json::str(state_) + ",\"detail\":" + json::str(detail_) +
         ",\"w\":" + std::to_string(kW) + ",\"h\":" + std::to_string(kH) + ",\"paused\":" + (paused_ ? "true" : "false") +
         ",\"phones\":" + phones + "}";
}

void AndroidAuto::SetState(const std::string &state, const std::string &detail) {
  if (state == state_ && detail == detail_) return;
  plog("estado: %s (%s)", state.c_str(), detail.c_str());
  state_ = state;
  detail_ = detail;
  onStatus_(StatusJson());
}

bool AndroidAuto::FindSdk() {
  if (!scrcpy_.empty()) return true;
  // scrcpy: ao lado do app ou nos dados da Central
  for (const std::wstring &dir : {exeDir() + L"\\scrcpy", env(L"LOCALAPPDATA") + L"\\CentralATS\\scrcpy"}) {
    if (exists(dir + L"\\scrcpy.exe")) {
      scrcpyDir_ = dir;
      scrcpy_ = dir + L"\\scrcpy.exe";
      break;
    }
  }
  if (scrcpy_.empty()) return false;
  // adb do Android SDK, se tiver (um servidor adb só para tudo); senão o que vem com o scrcpy
  for (const std::wstring &r : {env(L"ANDROID_HOME"), env(L"ANDROID_SDK_ROOT"), env(L"LOCALAPPDATA") + L"\\Android\\Sdk"}) {
    if (!r.empty() && exists(r + L"\\platform-tools\\adb.exe")) {
      adb_ = r + L"\\platform-tools\\adb.exe";
      break;
    }
  }
  if (adb_.empty()) adb_ = scrcpyDir_ + L"\\adb.exe";
  CreateDirectoryW((exeDir() + L"\\logs").c_str(), nullptr);
  logPath_ = exeDir() + L"\\logs\\scrcpy.log";
  return true;
}

// Roda o adb e devolve a saída (texto)
bool AndroidAuto::RunAdb(const std::wstring &args, std::string *out) {
  SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
  HANDLE rd = nullptr, wr = nullptr;
  if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
  SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si = {sizeof(si)};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = wr;
  si.hStdError = wr;
  PROCESS_INFORMATION pi = {};
  std::wstring cmd = L"\"" + adb_ + L"\" " + args;
  const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
  CloseHandle(wr);
  if (!ok) {
    CloseHandle(rd);
    return false;
  }
  // não espera o "fim" da saída: na primeira vez o adb liga um serviço em segundo plano que
  // herda a saída e a deixaria aberta para sempre. Espera o adb terminar e lê o que tiver.
  std::string text;
  char buf[512];
  DWORD n = 0, avail = 0;
  const ULONGLONG until = GetTickCount64() + 15000;
  for (;;) {
    const bool done = WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0;
    while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail &&
           ReadFile(rd, buf, avail < sizeof(buf) ? avail : sizeof(buf), &n, nullptr) && n) {
      text.append(buf, n);
    }
    if (done || GetTickCount64() > until) break;
  }
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  CloseHandle(rd);
  if (out) *out = text;
  return true;
}

bool AndroidAuto::RunAdbDev(const std::wstring &args, std::string *out) {
  std::wstring serial;
  {
    std::lock_guard<std::mutex> lock(serialMutex_);
    serial = serial_;
  }
  return RunAdb(serial.empty() ? args : L"-s " + serial + L" " + args, out);
}

void AndroidAuto::AdbAsync(const std::wstring &args) {
  std::thread([this, args] { RunAdbDev(args, nullptr); }).detach();
}

void AndroidAuto::CloseShell() {
  std::lock_guard<std::mutex> lock(shellMutex_);
  if (shellIn_) CloseHandle(shellIn_);  // fechar a entrada encerra o "adb shell"
  shellIn_ = nullptr;
  if (shell_.hProcess) {
    if (WaitForSingleObject(shell_.hProcess, 300) != WAIT_OBJECT_0) TerminateProcess(shell_.hProcess, 0);
    CloseHandle(shell_.hProcess);
    CloseHandle(shell_.hThread);
  }
  shell_ = {};
}

// Manda uma linha para o "adb shell" que fica aberto (abre se precisar, ou se o celular mudou).
// Sem abrir um adb novo a cada toque, e com "cmd input" (sem iniciar um programa Java no celular),
// o toque e o arrastar chegam bem mais rápido.
void AndroidAuto::ShellSend(const std::string &line) {
  std::wstring serial;
  {
    std::lock_guard<std::mutex> lock(serialMutex_);
    serial = serial_;
  }
  std::lock_guard<std::mutex> lock(shellMutex_);
  const bool dead = !shell_.hProcess || WaitForSingleObject(shell_.hProcess, 0) == WAIT_OBJECT_0;
  if (dead || serial != shellSerial_) {
    if (shellIn_) CloseHandle(shellIn_);
    shellIn_ = nullptr;
    if (shell_.hProcess) {
      TerminateProcess(shell_.hProcess, 0);
      CloseHandle(shell_.hProcess);
      CloseHandle(shell_.hThread);
    }
    shell_ = {};
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return;
    SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si = {sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = rd;
    si.hStdOutput = nul;
    si.hStdError = nul;
    std::wstring cmd = L"\"" + adb_ + L"\" " + (serial.empty() ? L"" : L"-s " + serial + L" ") + L"shell";
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &shell_);
    CloseHandle(rd);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
      CloseHandle(wr);
      shell_ = {};
      return;
    }
    shellIn_ = wr;
    shellSerial_ = serial;
  }
  const std::string l = line + "\n";
  DWORD n = 0;
  if (!WriteFile(shellIn_, l.data(), static_cast<DWORD>(l.size()), &n, nullptr)) {
    CloseHandle(shellIn_);
    shellIn_ = nullptr;
  }
}

void AndroidAuto::QueueStatus(const std::string &json) {
  std::lock_guard<std::mutex> lock(queueMutex_);
  queued_.push_back(json);
}

void AndroidAuto::SetOptions(int fps, bool screenOff) {
  fps = fps >= 50 ? 60 : 30;
  if (fps == fps_ && screenOff == screenOff_) return;
  plog("opcoes: %d quadros, tela apagada %d", fps, screenOff);
  fps_ = fps;
  screenOff_ = screenOff;
  // reabre o scrcpy com as opções novas (o Tick abre de novo sozinho)
  if (proc_.hProcess) {
    StopScrcpy();
    lastCheck_ = 0;
  }
}

// Pareamento sem fio (Android 11+): o QR tem "WIFI:T:ADB;S:<nome>;P:<senha>;;". O celular,
// em "Depuração por Wi-Fi > Parear dispositivo com QR code", anuncia na rede (mDNS) um serviço
// _adb-tls-pairing com esse nome; o adb acha, pareia com a senha e depois conecta.
void AndroidAuto::PairWithCode(const std::string &pairAddr, const std::string &code, const std::string &connectAddr) {
  bool codeOk = code.size() == 6;
  for (char c : code) codeOk = codeOk && isdigit(static_cast<unsigned char>(c));
  if (!FindSdk() || !validAddr(pairAddr) || !codeOk || (!connectAddr.empty() && !validAddr(connectAddr))) {
    QueueStatus("{\"type\":\"aaPair\",\"state\":\"erro\",\"detail\":\"Confira o IP:porta e o código de 6 números\"}");
    return;
  }
  std::thread([this, pairAddr, code, connectAddr] {
    auto status = [this](const char *state, const std::string &detail) {
      QueueStatus(std::string("{\"type\":\"aaPair\",\"state\":\"") + state + "\",\"detail\":" + json::str(detail) + "}");
    };
    status("pareando", pairAddr);
    std::string out;
    RunAdb(L"pair " + utf8_to_wide(pairAddr) + L" " + utf8_to_wide(code), &out);
    if (out.find("Successfully") == std::string::npos) {
      status("erro", "Não pareou: " + out.substr(0, 160));
      return;
    }
    // a porta de conexão é outra (aparece no topo da tela "Depuração por Wi-Fi")
    if (!connectAddr.empty()) {
      RunAdb(L"connect " + utf8_to_wide(connectAddr), &out);
      if (out.find("connected") == std::string::npos) {
        status("erro", "Pareou, mas não conectou: " + out.substr(0, 160));
        return;
      }
    }
    status("conectado", connectAddr.empty() ? pairAddr : connectAddr);
    lastCheck_ = 0;
  }).detach();
}

void AndroidAuto::StartPairing(const std::string &wantName, const std::string &wantPass) {
  // a página já gerou o QR (aparece na hora): usa o nome e a senha dela, se vierem no formato certo
  auto digits = [](const std::string &v, size_t n) {
    if (v.size() != n) return false;
    for (char c : v)
      if (!isdigit(static_cast<unsigned char>(c))) return false;
    return true;
  };
  std::string name, pass;
  if (wantName.size() == 6 && wantName.rfind("CA", 0) == 0 && digits(wantName.substr(2), 4) && digits(wantPass, 6)) {
    name = wantName;
    pass = wantPass;
  } else {
    std::random_device rd;  // senha nova a cada pareamento
    char n[32], pw[16];
    sprintf_s(n, "CA%04u", rd() % 10000);
    sprintf_s(pw, "%06u", rd() % 1000000);
    name = n;
    pass = pw;
  }
  // já esperando o celular: sem QR novo, repete o atual; com QR novo, passa a esperar por ele
  if (pairing_ && wantName.empty()) {
    std::lock_guard<std::mutex> lock(pairMutex_);
    if (!pairQr_.empty()) onStatus_("{\"type\":\"aaPair\",\"state\":\"qr\",\"qr\":" + json::str(pairQr_) + "}");
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pairMutex_);
    pairName_ = name;
    pairPass_ = pass;
    pairQr_ = "WIFI:T:ADB;S:" + name + ";P:" + pass + ";;";
    onStatus_("{\"type\":\"aaPair\",\"state\":\"qr\",\"qr\":" + json::str(pairQr_) + "}");
  }
  if (pairing_ || !FindSdk()) return;
  pairing_ = true;
  std::thread([this] {
    auto status = [this](const char *state, const std::string &detail) {
      QueueStatus(std::string("{\"type\":\"aaPair\",\"state\":\"") + state + "\",\"detail\":" + json::str(detail) + "}");
    };
    // "nome<TAB>_adb-tls-pairing._tcp<TAB>192.168.0.10:37123"
    auto find = [this](const std::string &service, const std::string &name) -> std::string {
      std::string out;
      RunAdb(L"mdns services", &out);
      std::istringstream lines(out);
      std::string line;
      while (std::getline(lines, line)) {
        if (line.find(service) == std::string::npos || (!name.empty() && line.find(name) == std::string::npos)) continue;
        const size_t sp = line.find_last_of(" \t");
        std::string addr = line.substr(sp == std::string::npos ? 0 : sp + 1);
        while (!addr.empty() && (addr.back() == '\r' || addr.back() == ' ')) addr.pop_back();
        if (addr.find(':') != std::string::npos) return addr;
      }
      return "";
    };
    const ULONGLONG until = GetTickCount64() + 600000;  // 10 minutos
    std::string addr;
    // nome/senha atuais (a página pode trocar o QR enquanto espera)
    auto current = [this](bool wantPass) {
      std::lock_guard<std::mutex> lock(pairMutex_);
      return wantPass ? pairPass_ : pairName_;
    };
    while (GetTickCount64() < until && (addr = find("_adb-tls-pairing", current(false))).empty()) Sleep(1500);
    if (addr.empty()) {
      status("erro", "O celular não apareceu. Ele está no mesmo Wi-Fi que o PC?");
      pairing_ = false;
      return;
    }
    status("pareando", addr);
    std::string out;
    RunAdb(L"pair " + utf8_to_wide(addr) + L" " + utf8_to_wide(current(true)), &out);
    if (out.find("Successfully") == std::string::npos) {
      status("erro", "Não deu para parear: " + out.substr(0, 120));
      pairing_ = false;
      return;
    }
    // depois de pareado, o celular anuncia o serviço de conexão no mesmo IP
    const std::string ip = addr.substr(0, addr.find(':'));
    std::string conn;
    for (int i = 0; i < 20 && (conn = find("_adb-tls-connect", ip)).empty(); ++i) Sleep(1500);
    if (!conn.empty()) RunAdb(L"connect " + utf8_to_wide(conn), &out);
    status("conectado", conn.empty() ? ip : conn);
    pairing_ = false;
    lastCheck_ = 0;
  }).detach();
}

void AndroidAuto::StartScrcpy() {
  // a saída do scrcpy vai para um arquivo: é lá que ele diz o número da tela extra ("id=N")
  SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
  HANDLE log = CreateFileW(logPath_.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
  STARTUPINFOW si = {sizeof(si)};
  si.dwFlags = STARTF_USESHOWWINDOW | (log != INVALID_HANDLE_VALUE ? STARTF_USESTDHANDLES : 0);
  si.wShowWindow = SW_SHOWNOACTIVATE;
  si.hStdOutput = si.hStdError = log;
  // tela extra 16:9 sem barra/tela inicial do Android; janela sem borda, começa fora da tela
  std::wstring cmd = L"\"" + scrcpy_ + L"\" --window-title=CentralATS-Celular --window-borderless"
                     L" --window-x=-32000 --window-y=-32000"
                     L" --new-display=" + std::to_wstring(kDisplayW) + L"x" + std::to_wstring(kDisplayH) + L"/200"
                     L" --no-vd-system-decorations --max-size=" + std::to_wstring(kW) +
                     L" --max-fps=" + std::to_wstring(fps_) + L" --video-bit-rate=" + (fps_ >= 60 ? L"10M" : L"6M") +
                     L" --stay-awake --no-clipboard-autosync"
                     // som dos apps: copiado de cada app (não da saída inteira, que em alguns celulares, como
                     // os Xiaomi, chegava mudo no PC e ainda calava o celular) e continuando no celular também
                     L" --audio-source=playback --audio-dup"
                     // desenho por software: a imagem de janelas Direct3D sai preta no PrintWindow
                     L" --render-driver=software";
  {
    std::lock_guard<std::mutex> lock(serialMutex_);
    if (!serial_.empty()) cmd += L" -s " + serial_;
  }
  // tela do celular apagada: a tela extra dos apps continua funcionando (economiza bateria)
  if (screenOff_) cmd += L" --turn-screen-off";
  // o scrcpy usa o mesmo adb da Central (variável ADB)
  SetEnvironmentVariableW(L"ADB", adb_.c_str());
  displayId_ = -1;
  plog("abrindo scrcpy: %ls", cmd.c_str());
  if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, scrcpyDir_.c_str(), &si, &proc_)) {
    startedAt_ = GetTickCount64();
    SetState("conectando", "Abrindo os apps do celular…");
  } else {
    plog("CreateProcess do scrcpy falhou: %lu", GetLastError());
    SetState("erro", "Não consegui abrir o scrcpy");
  }
  if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
}

void AndroidAuto::StopScrcpy() {
  CloseShell();  // a conexão rápida dos toques fecha junto (o celular pode ter mudado)
  if (proc_.hProcess) {
    TerminateProcess(proc_.hProcess, 0);
    CloseHandle(proc_.hProcess);
    CloseHandle(proc_.hThread);
  }
  proc_ = {};
  window_ = nullptr;
  displayId_ = -1;
}

// "[server] INFO: New display: 1280x720/200 (id=6)"
void AndroidAuto::ReadDisplayId() {
  std::ifstream f(logPath_);
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string text = ss.str();
  const size_t p = text.find("New display:");
  if (p == std::string::npos) return;
  const size_t id = text.find("(id=", p);
  if (id != std::string::npos) displayId_ = atoi(text.c_str() + id + 4);
}

// Apps que abrem pela tela inicial do celular: a interface escolhe quais mostrar
void AndroidAuto::LoadApps() {
  std::string out;
  RunAdbDev(L"shell cmd package query-activities --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER", &out);
  std::set<std::string> packages;
  std::istringstream lines(out);
  std::string line;
  while (std::getline(lines, line)) {
    const size_t slash = line.find('/');
    if (slash == std::string::npos) continue;
    size_t start = line.find_first_not_of(" \t");
    const std::string pkg = line.substr(start, slash - start);
    if (validPackage(pkg)) packages.insert(pkg);
  }
  std::string json = "{\"type\":\"aaApps\",\"apps\":[";
  bool first = true;
  for (const auto &p : packages) {
    json += (first ? "" : ",") + json::str(p);
    first = false;
  }
  json += "]}";
  std::lock_guard<std::mutex> lock(appsMutex_);
  appsJson_ = json;
}

void AndroidAuto::PostApps() {
  std::lock_guard<std::mutex> lock(appsMutex_);
  if (!appsJson_.empty()) onStatus_(appsJson_);
}

void AndroidAuto::OpenApp(const std::string &package) {
  const int id = displayId_;
  if (!validPackage(package)) return;
  if (id < 0) {
    plog("abrir %s: a tela extra ainda nao esta pronta (scrcpy abrindo)", package.c_str());
    return;
  }
  const std::wstring pkg = utf8_to_wide(package);
  std::thread([this, pkg, id] {
    // descobre a tela principal do app e abre na tela extra
    std::string comp;
    RunAdbDev(L"shell cmd package resolve-activity --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER " + pkg, &comp);
    const size_t end = comp.find_last_not_of(" \r\n\t");
    if (end == std::string::npos) return;
    const size_t start = comp.find_last_of("\r\n", end);
    const std::string c = comp.substr(start == std::string::npos ? 0 : start + 1, end - (start == std::string::npos ? 0 : start + 1) + 1);
    if (c.find('/') == std::string::npos) return;
    for (char ch : c)
      if (!(isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '/' || ch == '$')) return;
    // entre aspas simples: nomes como "Shell$HomeActivity" (YouTube) têm "$", que o shell do celular trocaria.
    // -f 0x18000000 (NEW_TASK | MULTIPLE_TASK): abre uma janela nova na tela extra mesmo se o app já
    // estiver aberto no celular (senão o Android só traz o app para frente onde ele já estava e a tela extra fica preta)
    std::string out;
    RunAdbDev(L"shell am start --display " + std::to_wstring(id) + L" -f 0x18000000 -n '" + utf8_to_wide(c) + L"'", &out);
    for (char &ch : out)
      if (ch == '\r' || ch == '\n') ch = ' ';
    plog("abrir %s na tela %d: %s", c.c_str(), id, out.c_str());
  }).detach();
}

HWND AndroidAuto::FindScrcpyWindow() {
  struct Ctx { DWORD pid; HWND found; } ctx = {proc_.dwProcessId, nullptr};
  EnumWindows([](HWND h, LPARAM lp) -> BOOL {
    auto *c = reinterpret_cast<Ctx *>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    RECT r;
    if (pid == c->pid && IsWindowVisible(h) && GetClientRect(h, &r) && r.right > 200 && r.bottom > 100) {
      c->found = h;
      return FALSE;
    }
    return TRUE;
  }, reinterpret_cast<LPARAM>(&ctx));
  return ctx.found;
}

void AndroidAuto::Tick() {
  {
    std::vector<std::string> q;
    {
      std::lock_guard<std::mutex> lock(queueMutex_);
      q.swap(queued_);
    }
    for (const auto &j : q) onStatus_(j);
  }
  if (!enabled_ || paused_) return;
  const ULONGLONG now = GetTickCount64();

  // scrcpy fechou (celular desconectado...)
  if (proc_.hProcess && WaitForSingleObject(proc_.hProcess, 0) == WAIT_OBJECT_0) {
    StopScrcpy();
    SetState("sem-celular", "O celular desconectou. Tentando de novo…");
    lastCheck_ = 0;  // tenta de novo na hora
  }

  if (!proc_.hProcess) {
    // resultado da checagem que rodou na thread
    if (checkDone_) {
      checker_.join();
      checkDone_ = false;
      checking_ = false;
      // soltou ou trocou de celular enquanto a checagem rodava: confere de novo
      if (checkGen_ != gen_) {
        lastCheck_ = 0;
        return;
      }
      if (phonesChanged_.exchange(false)) onStatus_(StatusJson());
      const std::string devices = checkResult_;
      // "SERIAL\tdevice" = celular liberado; "unauthorized" = falta aceitar no celular
      if (devices.find("\tunauthorized") != std::string::npos) {
        SetState("sem-permissao", "Aceite a depuração USB na tela do celular");
      } else if (devices.find("\tdevice") == std::string::npos || !chosen_) {
        // só o celular que o jogador trocou está ligado: espera o outro
        SetState("sem-celular", devices.find("\tdevice") == std::string::npos ? "Conecte o celular no USB ou pelo Wi-Fi (QR code nos Ajustes)"
                                                                              : "Conecte o outro celular: cabo USB ou QR code");
      } else {
        PostApps();
        StartScrcpy();
      }
      return;
    }
    if (checking_ || now - lastCheck_ < 3000) return;
    lastCheck_ = now;
    if (!FindSdk()) {
      SetState("sem-sdk", "scrcpy não encontrado (pasta scrcpy da Central)");
      return;
    }
    checking_ = true;
    checkGen_ = gen_;
    checker_ = std::thread([this] {
      std::string devices;
      plog("conferindo o celular (adb devices)");
      RunAdb(L"devices", &devices);
      plog("adb devices: %s", devices.c_str());
      // caiu a conexão sem fio: em vez de esperar o adb achar o celular sozinho (pode demorar
      // minutos), conecta de novo no endereço que o celular anuncia agora ou no último que funcionou
      if (devices.find("\tdevice") == std::string::npos) {
        if (devices.find("\toffline") != std::string::npos) RunAdb(L"reconnect offline", nullptr);
        std::string mdns, out;
        RunAdb(L"mdns services", &mdns);
        std::set<std::string> tried;
        for (const auto &s : mdnsConnect(mdns)) tried.insert(s.second);
        const std::string last = readLastAddr();
        if (!last.empty()) tried.insert(last);
        for (const auto &a : tried) {
          RunAdb(L"connect " + utf8_to_wide(a), &out);
          plog("reconectar %s: %s", a.c_str(), out.c_str());
        }
        if (!tried.empty()) {
          RunAdb(L"devices", &devices);
          plog("adb devices: %s", devices.c_str());
        }
      }
      // escolhe o celular (o preferido; senão sem fio primeiro)
      const std::wstring chosen = ChoosePhone(devices);
      {
        std::lock_guard<std::mutex> lock(serialMutex_);
        serial_ = chosen;
      }
      const bool chosenWifi = chosen.find(L':') != std::wstring::npos || chosen.find(L"_adb-tls-connect") != std::wstring::npos;
      const std::wstring wifi = chosenWifi ? chosen : L"";
      // guarda o IP:porta do celular sem fio (o nome "adb-...._adb-tls-connect._tcp" vira endereço pelo mDNS)
      if (!wifi.empty()) {
        const std::string w = wide_to_utf8(wifi);
        if (validAddr(w)) {
          saveLastAddr(w);
        } else {
          std::string mdns;
          RunAdb(L"mdns services", &mdns);
          for (const auto &s : mdnsConnect(mdns))
            if (w.rfind(s.first, 0) == 0) saveLastAddr(s.second);
        }
      }
      if (!chosen.empty()) LoadApps();
      plog("lista de apps pronta");
      checkResult_ = devices;
      checkDone_ = true;
    });
    return;
  }

  if (displayId_ < 0 && now - startedAt_ > 500) ReadDisplayId();

  // janela do scrcpy: fora da tela a imagem sai preta, então fica na tela, mas invisível
  // (transparência 1/255), sem receber cliques, atrás de tudo e fora da barra de tarefas
  if (!window_ || !IsWindow(window_)) {
    window_ = FindScrcpyWindow();
    if (window_) {
      SetWindowLongPtrW(window_, GWL_EXSTYLE,
                        (GetWindowLongPtrW(window_, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT) & ~WS_EX_APPWINDOW);
      SetLayeredWindowAttributes(window_, 0, 1, LWA_ALPHA);
      SetWindowPos(window_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
      SetState("conectado", "Apps do celular");
    } else if (now - startedAt_ > 20000) {
      SetState("conectando", "Desbloqueie o celular e aceite a depuração USB, se ele pedir");
    }
    return;
  }
  if (now - lastNotes_ > 6000) {
    lastNotes_ = now;
    PollNotifications();
  }
  Capture();
}

// Notificações do celular: lê "dumpsys notification" e manda para a interface só as novas,
// dos apps de mensagem e do telefone (a interface mostra no topo e lê em voz alta)
void AndroidAuto::PollNotifications() {
  if (notesBusy_.exchange(true)) return;
  std::thread([this] {
    static const std::set<std::string> watched = {
        "com.whatsapp", "com.whatsapp.w4b", "org.telegram.messenger", "com.google.android.apps.messaging", "com.android.mms",
        "com.facebook.orca", "com.discord", "com.instagram.android", "com.google.android.dialer", "com.android.incallui",
        "com.android.phone", "com.android.server.telecom"};
    std::string out;
    RunAdbDev(L"shell dumpsys notification --noredact", &out);
    // valor de "android.title=String (Maria)": o que está entre o primeiro "(" e o último ")" da linha
    const auto extra = [](const std::string &block, const char *name) -> std::string {
      const size_t p = block.find(name);
      if (p == std::string::npos) return "";
      const size_t eol = block.find('\n', p);
      std::string line = block.substr(p, eol == std::string::npos ? std::string::npos : eol - p);
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      const size_t open = line.find(" (");
      if (open == std::string::npos || line.back() != ')') return "";
      std::string v = line.substr(open + 2, line.size() - open - 3);
      return v == "null" ? "" : v.substr(0, 300);
    };
    const auto field = [](const std::string &head, const char *name) -> std::string {
      const size_t p = head.find(name);
      if (p == std::string::npos) return "";
      const size_t s = p + strlen(name);
      return head.substr(s, head.find_first_of(" :)", s) - s);
    };
    std::map<std::string, std::string> now;
    std::vector<std::string> fresh;
    size_t pos = 0;
    while ((pos = out.find("NotificationRecord(", pos)) != std::string::npos) {
      size_t next = out.find("NotificationRecord(", pos + 1);
      const std::string block = out.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
      pos = pos + 1;
      const std::string head = block.substr(0, block.find('\n'));
      const std::string pkg = field(head, "pkg=");
      if (!watched.count(pkg)) continue;
      const std::string flagsHex = field(head, "flags=0x");
      const unsigned long flags = flagsHex.empty() ? 0 : strtoul(flagsHex.c_str(), nullptr, 16);
      const std::string category = field(head, "category=");
      // resumo de grupo (0x200) não; "em andamento" (0x2) só se for ligação
      if ((flags & 0x200) || ((flags & 0x2) && category != "call")) continue;
      const std::string key = field(head, " key=");
      std::string title = extra(block, "android.title=");
      std::string text = extra(block, "android.text=");
      if (title.empty() && text.empty()) continue;
      const std::string seen = title + "\n" + text;
      now[key] = seen;
      if (!notesPrimed_) continue;
      auto it = noteSeen_.find(key);
      if (it != noteSeen_.end() && it->second == seen) continue;
      fresh.push_back("{\"type\":\"aaNote\",\"pkg\":" + json::str(pkg) + ",\"title\":" + json::str(title) + ",\"text\":" +
                      json::str(text) + ",\"call\":" + (category == "call" ? "true" : "false") + "}");
    }
    // celular respondeu: troca a lista (se a leitura falhou, fica a antiga)
    if (!out.empty()) {
      noteSeen_.swap(now);
      if (!notesPrimed_) plog("notificacoes: %zu guardadas (as antigas nao aparecem)", noteSeen_.size());
      notesPrimed_ = true;
    }
    for (const auto &j : fresh) QueueStatus(j);
    if (!fresh.empty()) plog("notificacoes novas: %zu", fresh.size());
    notesBusy_ = false;
  }).detach();
}

// Copia a janela do scrcpy (a tela extra) para pixels_ (RGBA, kW x kH)
void AndroidAuto::Capture() {
  if (!pixels_ || !window_) return;
  RECT rc;
  GetClientRect(window_, &rc);
  const int w = rc.right, h = rc.bottom;
  if (w <= 0 || h <= 0) return;
  HDC screen = GetDC(nullptr);
  if (!memDc_) memDc_ = CreateCompatibleDC(screen);
  if (w != dibW_ || h != dibH_) {
    if (dib_) DeleteObject(dib_);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    dib_ = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
    SelectObject(memDc_, dib_);
    dibW_ = w;
    dibH_ = h;
  }
  ReleaseDC(nullptr, screen);
  // PW_RENDERFULLCONTENT (2): conteúdo como o Windows compõe na tela
  if (!PrintWindow(window_, memDc_, PW_CLIENTONLY | 2)) return;
  GdiFlush();

  const uint8_t *src = static_cast<const uint8_t *>(dibBits_);
  for (int y = 0; y < kH; ++y) {
    const uint8_t *row = src + static_cast<size_t>(y * h / kH) * w * 4;
    uint8_t *out = pixels_ + static_cast<size_t>(y) * kW * 4;
    for (int x = 0; x < kW; ++x) {
      const uint8_t *p = row + static_cast<size_t>(x * w / kW) * 4;
      out[x * 4 + 0] = p[2];  // BGRA -> RGBA
      out[x * 4 + 1] = p[1];
      out[x * 4 + 2] = p[0];
      out[x * 4 + 3] = 255;
    }
  }
  onFrame_();
}

void AndroidAuto::Tap(double fx, double fy) {
  const int id = displayId_;
  if (fx < 0 || fx > 1 || fy < 0 || fy > 1 || id < 0 || !window_) return;
  const std::string args = " -d " + std::to_string(id) + " tap " + std::to_string(static_cast<int>(fx * kDisplayW)) + " " +
                           std::to_string(static_cast<int>(fy * kDisplayH));
  ShellSend("cmd input" + args + " 2>/dev/null || input" + args);
}

// rodinha na tela extra, no ponto (fx, fy): "notches" passos (positivo = sobe a lista). Vira um
// arrastar de dedo (a rodinha de mouse no Android só rola listas; o topo de um canal do YouTube, por
// ex., só anda com o dedo), feito em passos e parado um instante antes de soltar: assim a lista anda
// só o que a rodinha pediu, sem ser "arremessada".
void AndroidAuto::Scroll(double fx, double fy, double notches) {
  const int id = displayId_;
  if (fx < 0 || fx > 1 || fy < 0 || fy > 1 || !(notches >= -15 && notches <= 15) || id < 0 || !window_) return;
  const int x = static_cast<int>(fx * kDisplayW);
  // um passo = ~11% da altura; o dedo desce (positivo) ou sobe, sem sair da tela
  double dy = notches * 0.11 * kDisplayH;
  double y0 = fy * kDisplayH;
  if (y0 + dy > kDisplayH - 8) y0 = kDisplayH - 8 - dy;
  if (y0 + dy < 8) y0 = 8 - dy;
  y0 = (std::min)(kDisplayH - 8.0, (std::max)(8.0, y0));
  dy = (std::min)(kDisplayH - 8.0, (std::max)(8.0, y0 + dy)) - y0;
  if (std::abs(dy) < 4) return;
  const std::string c = "cmd input -d " + std::to_string(id) + " motionevent ";
  auto at = [&](double f) { return std::to_string(x) + " " + std::to_string(static_cast<int>(y0 + dy * f)); };
  std::string line = c + "DOWN " + at(0);
  for (double f : {0.25, 0.5, 0.75, 1.0}) line += "; " + c + "MOVE " + at(f);
  line += "; sleep 0.08; " + c + "UP " + at(1.0);
  ShellSend(line);
}

void AndroidAuto::Key(const std::string &name) {
  // "back"... vira KEYCODE_BACK do Android (só letras, números e _), na tela extra
  const int id = displayId_;
  if (id < 0) return;
  std::wstring code = L"KEYCODE_";
  for (char c : name) {
    if (!(isalnum(static_cast<unsigned char>(c)) || c == '_')) return;
    code += static_cast<wchar_t>(toupper(static_cast<unsigned char>(c)));
  }
  AdbAsync(L"shell input -d " + std::to_wstring(id) + L" keyevent " + code);
}

// o tema dos apps é do celular; nada a fazer
void AndroidAuto::Night(bool) {}

void AndroidAuto::CallKey(bool answer) {
  // HEADSETHOOK atende como o botão do fone de ouvido (funciona na maioria dos Android); ENDCALL recusa ou desliga
  AdbAsync(answer ? L"shell input keyevent KEYCODE_HEADSETHOOK" : L"shell input keyevent KEYCODE_ENDCALL");
  plog(answer ? "ligacao: atender" : "ligacao: recusar/desligar");
}

void AndroidAuto::OpenUrl(const std::string &url, const std::string &package) {
  const int id = displayId_;
  if (id < 0 || !validPackage(package) || url.size() > 400 || url.rfind("https://", 0) != 0) return;
  // só caracteres de endereço já codificado (sem aspas nem espaços): vai entre aspas simples para o shell do celular
  for (char c : url)
    if (!(isalnum(static_cast<unsigned char>(c)) || strchr("%._~+=?&/:-", c))) return;
  const std::wstring cmd = L"shell am start --display " + std::to_wstring(id) + L" -f 0x18000000 -a android.intent.action.VIEW -d '" +
                           utf8_to_wide(url) + L"' -p " + utf8_to_wide(package);
  std::thread([this, cmd] {
    std::string out;
    RunAdbDev(cmd, &out);
    for (char &ch : out)
      if (ch == '\r' || ch == '\n') ch = ' ';
    plog("abrir endereco: %s", out.c_str());
  }).detach();
}
