// Central ATS - Node.js portátil para o gerador do mapa. Veja node_download.h.
#include "node_download.h"

#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <urlmon.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "bcrypt.lib")

namespace {

// versão fixa (a mesma em que o gerador do mapa foi testado) e o SHA-256 do zip oficial
// (nodejs.org/dist/v24.18.0/SHASUMS256.txt)
constexpr wchar_t kUrl[] = L"https://nodejs.org/dist/v24.18.0/node-v24.18.0-win-x64.zip";
constexpr char kInside[] = "node-v24.18.0-win-x64/node.exe";
constexpr char kSha256[] = "0ae68406b42d7725661da979b1403ec9926da205c6770827f33aac9d8f26e821";

std::atomic<int> g_state{static_cast<int>(NodeDl::Idle)};
std::atomic<int> g_pct{0};
std::mutex g_errMutex;
std::string g_err;

std::wstring base_dir() {
  PWSTR p = nullptr;
  std::wstring out;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)) && p) out = std::wstring(p) + L"\\CentralATS";
  CoTaskMemFree(p);
  return out;
}

class Progress : public IBindStatusCallback {
 public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
    if (riid == IID_IUnknown || riid == IID_IBindStatusCallback) {
      *ppv = this;
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE OnStartBinding(DWORD, IBinding *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetPriority(LONG *) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE OnLowResource(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnProgress(ULONG done, ULONG total, ULONG, LPCWSTR) override {
    if (total) g_pct = static_cast<int>(static_cast<unsigned long long>(done) * 95 / total);  // os últimos 5%: conferir e soltar
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnStopBinding(HRESULT, LPCWSTR) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetBindInfo(DWORD *, BINDINFO *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnDataAvailable(DWORD, DWORD, FORMATETC *, STGMEDIUM *) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnObjectAvailable(REFIID, IUnknown *) override { return S_OK; }
};

std::string file_sha256(const std::wstring &path) {
  std::ifstream f(path, std::ios::binary);
  BCRYPT_HASH_HANDLE h = nullptr;
  if (!f || BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0) != 0) return "";
  std::vector<char> buf(1 << 20);
  while (f) {
    f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    if (f.gcount() > 0) BCryptHashData(h, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(f.gcount()), 0);
  }
  unsigned char d[32];
  BCryptFinishHash(h, d, 32, 0);
  BCryptDestroyHash(h);
  char hex[65];
  for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", d[i]);
  return hex;
}

void fail(const std::string &why) {
  {
    std::lock_guard<std::mutex> lock(g_errMutex);
    g_err = why;
  }
  g_state = static_cast<int>(NodeDl::Failed);
}

void run() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const std::wstring dir = base_dir();
  if (dir.empty()) return fail("Não achei a pasta do usuário");
  const std::wstring zip = dir + L"\\node-download.zip", tmp = dir + L"\\node-extrair", nodeDir = dir + L"\\node";
  SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
  DeleteFileW(zip.c_str());
  Progress cb;
  const HRESULT hr = URLDownloadToFileW(nullptr, kUrl, zip.c_str(), 0, &cb);
  if (FAILED(hr)) return fail("Não consegui baixar o Node.js (sem internet?)");
  // só usa se for exatamente o arquivo oficial
  if (file_sha256(zip) != kSha256) {
    DeleteFileW(zip.c_str());
    return fail("O arquivo baixado não confere com o oficial do Node.js");
  }
  // o tar do Windows (10/11) abre .zip; tira só o node.exe
  SHCreateDirectoryExW(nullptr, tmp.c_str(), nullptr);
  wchar_t sys[MAX_PATH];
  GetSystemDirectoryW(sys, MAX_PATH);
  std::wstring cmd = L"\"" + std::wstring(sys) + L"\\tar.exe\" -xf \"" + zip + L"\" -C \"" + tmp + L"\" ";
  for (const char *c = kInside; *c; ++c) cmd += static_cast<wchar_t>(*c);
  STARTUPINFOW si = {sizeof(si)};
  PROCESS_INFORMATION pi = {};
  DWORD code = 1;
  if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    WaitForSingleObject(pi.hProcess, 120000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  DeleteFileW(zip.c_str());
  std::wstring got = tmp + L"\\";
  for (const char *c = kInside; *c; ++c) got += *c == '/' ? L'\\' : static_cast<wchar_t>(*c);
  SHCreateDirectoryExW(nullptr, nodeDir.c_str(), nullptr);
  if (code != 0 || !MoveFileExW(got.c_str(), (nodeDir + L"\\node.exe").c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
    return fail("Não consegui soltar o Node.js baixado");
  // apaga a pasta temporária (só sobrou a pasta vazia do zip)
  RemoveDirectoryW((tmp + L"\\node-v24.18.0-win-x64").c_str());
  RemoveDirectoryW(tmp.c_str());
  g_pct = 100;
  g_state = static_cast<int>(NodeDl::Done);
  CoUninitialize();
}

}  // namespace

std::wstring NodeLocalPath() { return base_dir() + L"\\node\\node.exe"; }

void NodeDownloadStart() {
  int expected = static_cast<int>(NodeDl::Running);
  if (g_state == expected) return;
  g_state = expected;
  g_pct = 0;
  std::thread(run).detach();
}

NodeDl NodeDownloadState(int &pct, std::string &err) {
  pct = g_pct;
  const auto s = static_cast<NodeDl>(g_state.load());
  if (s == NodeDl::Failed) {
    std::lock_guard<std::mutex> lock(g_errMutex);
    err = g_err;
  }
  return s;
}
