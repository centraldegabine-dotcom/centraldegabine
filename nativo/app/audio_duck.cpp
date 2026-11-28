#include "audio_duck.h"

#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <psapi.h>
#include <wrl.h>

#include <string>

using Microsoft::WRL::ComPtr;

namespace {

std::wstring process_name(DWORD pid) {
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!p) return L"";
  wchar_t path[MAX_PATH];
  DWORD size = MAX_PATH;
  std::wstring name;
  if (QueryFullProcessImageNameW(p, 0, path, &size)) {
    name = path;
    const size_t slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) name = name.substr(slash + 1);
    for (auto &c : name) c = static_cast<wchar_t>(towlower(c));
  }
  CloseHandle(p);
  return name;
}

// Não abaixa: o jogo, a central, o navegador embutido dela (que fala a voz), programas que processam o
// som do PC inteiro (FxSound, Voicemeeter): abaixar eles abaixa tudo, até a voz. E o app do Spotify do
// PC: ele é independente da Central (o Spotify dela é o de dentro), então ela não mexe no volume dele.
bool keep_volume(DWORD pid) {
  if (pid == 0 || pid == GetCurrentProcessId()) return true;
  const std::wstring n = process_name(pid);
  return n == L"amtrucks.exe" || n == L"eurotrucks2.exe" || n == L"msedgewebview2.exe" || n == L"centralats.exe" ||
         n == L"fxsound.exe" || n.rfind(L"voicemeeter", 0) == 0 || n == L"spotify.exe";
}

template <typename Fn>
void for_each_session(Fn fn) {
  ComPtr<IMMDeviceEnumerator> devices;
  ComPtr<IMMDevice> speaker;
  ComPtr<IAudioSessionManager2> manager;
  ComPtr<IAudioSessionEnumerator> sessions;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) ||
      FAILED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &speaker)) ||
      FAILED(speaker->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(manager.GetAddressOf()))) ||
      FAILED(manager->GetSessionEnumerator(&sessions))) {
    return;
  }
  int count = 0;
  sessions->GetCount(&count);
  for (int i = 0; i < count; ++i) {
    ComPtr<IAudioSessionControl> control;
    ComPtr<IAudioSessionControl2> control2;
    ComPtr<ISimpleAudioVolume> volume;
    if (FAILED(sessions->GetSession(i, &control)) || FAILED(control.As(&control2)) || FAILED(control.As(&volume))) continue;
    DWORD pid = 0;
    control2->GetProcessId(&pid);
    fn(pid, volume.Get());
  }
}

}  // namespace

AudioDuck::AudioDuck() {
  wchar_t buf[MAX_PATH];
  if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH)) file_ = std::wstring(buf) + L"\\CentralATS\\volumes_abaixados.txt";
  // a central fechou no meio de uma fala da outra vez: devolve os volumes que ficaram salvos
  if (FILE *f = file_.empty() ? nullptr : _wfopen(file_.c_str(), L"r")) {
    unsigned long pid = 0;
    float v = 0;
    while (fscanf_s(f, "%lu %f", &pid, &v) == 2)
      if (v > 0 && v <= 1) saved_[pid] = v;
    fclose(f);
    // devolve no primeiro Tick (aqui o COM ainda não foi iniciado: objeto global)
    if (!saved_.empty()) duckedAt_ = 1;
  }
}

AudioDuck::~AudioDuck() {
  speed_ = 1.0f;  // fechando: devolve tudo
  Restore();
}

void AudioDuck::Save() {
  if (file_.empty()) return;
  if (saved_.empty()) {
    DeleteFileW(file_.c_str());
    return;
  }
  if (FILE *f = _wfopen(file_.c_str(), L"w")) {
    for (const auto &[pid, v] : saved_) fprintf(f, "%lu %f\n", static_cast<unsigned long>(pid), v);
    fclose(f);
  }
}

void AudioDuck::Duck(float level) {
  duck_ = level;
  duckedAt_ = GetTickCount64();
  Apply();
}

void AudioDuck::Restore() {
  duck_ = 1.0f;
  duckedAt_ = 0;
  Apply();
}

void AudioDuck::SetSpeedLevel(float level) {
  level = level < 0.3f ? 0.3f : level > 1.0f ? 1.0f : level;
  if (level == speed_) return;
  speed_ = level;
  Apply();
}

void AudioDuck::Apply() {
  const float level = duck_ * speed_;
  if (level >= 0.999f) {
    // nada abaixado: devolve o volume original de cada app e esquece
    if (saved_.empty()) return;
    for_each_session([&](DWORD pid, ISimpleAudioVolume *volume) {
      auto it = saved_.find(pid);
      if (it != saved_.end()) volume->SetMasterVolume(it->second, nullptr);
    });
    saved_.clear();
    Save();
    return;
  }
  for_each_session([&](DWORD pid, ISimpleAudioVolume *volume) {
    if (keep_volume(pid)) return;
    float current = 1.0f;
    volume->GetMasterVolume(&current);
    if (!saved_.count(pid)) saved_[pid] = current;  // não salva o volume já abaixado
    volume->SetMasterVolume(saved_[pid] * level, nullptr);
  });
  Save();
}

void AudioDuck::Tick() {
  // nenhuma fala dura 30 s: se a página não pediu para devolver (recarregou, travou), devolve.
  // (o arquivo da vez anterior também cai aqui: duckedAt_ = 1 no construtor)
  if (duckedAt_ && GetTickCount64() - duckedAt_ > 30000) Restore();
}
