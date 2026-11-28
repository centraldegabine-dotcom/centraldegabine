// Central ATS - trava do mapa gerado a este PC. Veja map_lock.h.
// Formato: "CAM2" + versão (u32 = 2) + nonce (12 bytes) + etiqueta (16) + conteúdo cifrado (AES-256-GCM).
// Chave: SHA-256 de um segredo do programa + o MachineGuid do Windows. Copiado para outro PC, o
// arquivo não abre (a etiqueta não confere). Lê também o formato antigo ("CAMX", embaralhado).
#include "map_lock.h"

#include <windows.h>
#include <bcrypt.h>
#include <shlwapi.h>
#include <wrl.h>

#include <cstring>
#include <fstream>
#include <vector>

#include "WebView2.h"

#pragma comment(lib, "bcrypt.lib")

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

std::string machine_guid() {
  wchar_t guid[64] = {};
  DWORD size = sizeof(guid);
  RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, guid, &size);
  std::string s;
  for (const wchar_t *p = guid; *p; ++p) s += static_cast<char>(towlower(*p));
  return s;
}

bool sha256(const void *data, size_t n, unsigned char out[32]) {
  return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<PUCHAR>(const_cast<void *>(data)), static_cast<ULONG>(n), out, 32) == 0;
}

// o segredo não fica como texto no programa (montado na hora)
void derive_key(unsigned char key[32]) {
  static const unsigned char mix[] = {0x5b, 0x13, 0xa7, 0x42, 0xe9, 0x0c, 0x77, 0x3d, 0xc1, 0x88, 0x26, 0xf4, 0x91, 0x6e, 0x0b, 0xd5,
                                      0x38, 0xaf, 0x64, 0x1c, 0xfa, 0x57, 0x83, 0x2e, 0x49, 0xb6, 0x0d, 0x72, 0xe3, 0x95, 0x1a, 0xc8};
  std::string material(reinterpret_cast<const char *>(mix), sizeof(mix));
  for (size_t i = 0; i < material.size(); ++i) material[i] = static_cast<char>(material[i] ^ static_cast<char>(0x6d + i * 7));
  material += "|" + machine_guid() + "|central-ats-mapa-2";
  sha256(material.data(), material.size(), key);
  SecureZeroMemory(material.data(), material.size());
}

bool aes_gcm(bool encrypt, const unsigned char *in, size_t n, unsigned char *out, const unsigned char nonce[12], unsigned char tag[16]) {
  unsigned char key[32];
  derive_key(key);
  BCRYPT_KEY_HANDLE k = nullptr;
  bool ok = BCryptGenerateSymmetricKey(BCRYPT_AES_GCM_ALG_HANDLE, &k, nullptr, 0, key, sizeof(key), 0) == 0;
  SecureZeroMemory(key, sizeof(key));
  if (!ok) return false;
  BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
  BCRYPT_INIT_AUTH_MODE_INFO(info);
  info.pbNonce = const_cast<PUCHAR>(nonce);
  info.cbNonce = 12;
  info.pbTag = tag;
  info.cbTag = 16;
  ULONG done = 0;
  const NTSTATUS st = encrypt ? BCryptEncrypt(k, const_cast<PUCHAR>(in), static_cast<ULONG>(n), &info, nullptr, 0, out, static_cast<ULONG>(n), &done, 0)
                              : BCryptDecrypt(k, const_cast<PUCHAR>(in), static_cast<ULONG>(n), &info, nullptr, 0, out, static_cast<ULONG>(n), &done, 0);
  BCryptDestroyKey(k);
  return st == 0 && done == n;
}

std::string read_all(const std::wstring &path) {
  std::ifstream f(path, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// formato antigo (CAMX): embaralhado com xoshiro128**; só para abrir mapas gerados antes
bool unlock_old(const std::string &in, std::string &out) {
  const std::string id = machine_guid() + "|central-ats-mapa";
  unsigned char h[32];
  if (!sha256(id.data(), id.size(), h)) return false;
  uint32_t s[4];
  memcpy(s, h, 16);
  if (!(s[0] | s[1] | s[2] | s[3])) s[0] = 1;
  const auto rotl = [](uint32_t x, int k) { return (x << k) | (x >> (32 - k)); };
  out.assign(in, 8, std::string::npos);
  for (size_t i = 0; i < out.size(); i += 4) {
    const uint32_t r = rotl(s[1] * 5, 7) * 9, t = s[1] << 9;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 11);
    for (size_t b = 0; b < 4 && i + b < out.size(); ++b) out[i + b] = static_cast<char>(out[i + b] ^ static_cast<char>(r >> (8 * b)));
  }
  if (out.compare(0, 4, "OKOK") != 0) return false;
  out.erase(0, 4);
  return true;
}

bool lock_buffer(const std::string &plain, const std::wstring &dst);

}  // namespace

bool MapLockFile(const std::wstring &src, const std::wstring &dst) { return lock_buffer(read_all(src), dst); }

namespace {
bool lock_buffer(const std::string &plain, const std::wstring &dst) {
  if (plain.empty()) return false;
  std::string out(36 + plain.size(), '\0');
  memcpy(out.data(), "CAM2", 4);
  const uint32_t ver = 2;
  memcpy(out.data() + 4, &ver, 4);
  unsigned char *nonce = reinterpret_cast<unsigned char *>(out.data() + 8), *tag = nonce + 12;
  if (BCryptGenRandom(nullptr, nonce, 12, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return false;
  if (!aes_gcm(true, reinterpret_cast<const unsigned char *>(plain.data()), plain.size(), reinterpret_cast<unsigned char *>(out.data() + 36), nonce, tag))
    return false;
  std::ofstream f(dst, std::ios::binary | std::ios::trunc);
  f.write(out.data(), static_cast<std::streamsize>(out.size()));
  return static_cast<bool>(f);
}
}  // namespace

bool MapUnlockFile(const std::wstring &path, std::string &out) {
  const std::string in = read_all(path);
  if (in.size() < 8) return false;
  if (in.compare(0, 4, "CAMX") == 0) {
    if (!unlock_old(in, out)) return false;
    // mapa gerado antes: passa para o formato novo (cifra forte) no lugar
    const std::wstring tmp = path + L".novo";
    if (lock_buffer(out, tmp)) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    return true;
  }
  if (in.compare(0, 4, "CAM2") != 0 || in.size() < 36) return false;
  unsigned char nonce[12], tag[16];
  memcpy(nonce, in.data() + 8, 12);
  memcpy(tag, in.data() + 20, 16);
  out.assign(in.size() - 36, '\0');
  if (out.empty()) return true;
  if (!aes_gcm(false, reinterpret_cast<const unsigned char *>(in.data() + 36), out.size(), reinterpret_cast<unsigned char *>(out.data()), nonce, tag)) {
    out.clear();
    return false;
  }
  return true;
}

void MapServe(ICoreWebView2 *view, const std::wstring &uiDir) {
  if (!view) return;
  view->AddWebResourceRequestedFilter(L"https://mapa.central.ats/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
  ComPtr<ICoreWebView2_2> v2;
  ComPtr<ICoreWebView2Environment> env;
  if (FAILED(view->QueryInterface(IID_PPV_ARGS(&v2))) || FAILED(v2->get_Environment(&env))) return;
  view->add_WebResourceRequested(
      Callback<ICoreWebView2WebResourceRequestedEventHandler>([env, uiDir](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
        ComPtr<ICoreWebView2WebResourceRequest> req;
        LPWSTR uri = nullptr;
        if (FAILED(args->get_Request(&req)) || FAILED(req->get_Uri(&uri)) || !uri) return S_OK;
        std::wstring u = uri;
        CoTaskMemFree(uri);
        const size_t slash = u.find_last_of(L'/');
        std::wstring name = slash == std::wstring::npos ? L"" : u.substr(slash + 1);
        if (const size_t q = name.find_first_of(L"?#"); q != std::wstring::npos) name.resize(q);
        // só os arquivos do mapa de cada jogo (ATS e ETS2), nada de caminhos
        std::string body;
        const bool known = name == L"ats.bin" || name == L"locais.json" || name == L"ets2.bin" || name == L"locais-ets2.json";
        const bool ok = known && MapUnlockFile(uiDir + L"\\mapa\\" + name, body);
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(body.data()), static_cast<UINT>(body.size())));
        SecureZeroMemory(body.data(), body.size());
        ComPtr<ICoreWebView2WebResourceResponse> resp;
        env->CreateWebResourceResponse(ok ? stream.Get() : nullptr, ok ? 200 : 404, ok ? L"OK" : L"Not Found",
                                       L"Content-Type: application/octet-stream\r\nAccess-Control-Allow-Origin: https://central.ats\r\nCache-Control: no-store",
                                       &resp);
        if (resp) args->put_Response(resp.Get());
        return S_OK;
      }).Get(),
      nullptr);
}
