// Central de Cabine - app principal.
// Mostra a central (HTML/JS em ./ui) numa janela com WebView2, lê a telemetria do plugin do jogo,
// controla a música do Windows e abre o YouTube de verdade numa segunda WebView.
// Ctrl+1 mostra/esconde a central por cima do jogo.

#include <winsock2.h>  // antes do windows.h (segunda tela pelo Wi-Fi)
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <wrl.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#include "android_auto.h"
#include "audio_duck.h"
#include "cabin_screen.h"
#include "game_setup.h"
#include "map_lock.h"
#include "node_download.h"
#include "central_ats_input_shm.h"
#include "central_ats_shm.h"  // CentralAtsHead (cabeça do motorista, publicada pelo plugin)
#include "screencast.h"
#include "radios.h"
#include "json.h"
#include "media_session.h"
#include "voice_command.h"
#include "lan_server.h"
#include "telemetry_reader.h"
#include "update_check.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClassName[] = L"CentralATSWindow";
constexpr wchar_t kTitle[] = L"Central de Cabine";
constexpr wchar_t kVersion[] = L"0.8.3-beta";
constexpr wchar_t kUiHost[] = L"central.ats";
constexpr wchar_t kYouTubeHome[] = L"https://www.youtube.com/";
constexpr UINT WM_APP_MEDIA = WM_APP + 1;
constexpr UINT WM_APP_TRAY = WM_APP + 2;
// "batida" vinda de uma thread própria a cada ~15 ms: faz o papel dos timers do Windows, que não
// disparam quando a central é aberta pelo jogo (o motivo está fora do app; assim não depende deles)
constexpr UINT WM_APP_TICK = WM_APP + 3;
// resposta da checagem de versão nova (vem de uma thread: a rede não pode segurar a janela)
constexpr UINT WM_APP_UPDATE = WM_APP + 4;
constexpr int kHotkeyOverlay = 1;
constexpr UINT_PTR kTimerTelemetry = 1;
constexpr UINT_PTR kTimerCabin = 2;  // fotos da tela da cabine (o mais rápido que der, até ~30 por segundo)
constexpr UINT_PTR kTimerAndroidAuto = 3;  // imagem dos apps do celular (30 ou 60 por segundo)
constexpr UINT kTrayOpen = 100;
constexpr UINT kTrayOverlay = 101;
constexpr UINT kTrayExit = 102;

HINSTANCE g_instance;
HWND g_hwnd;
ComPtr<ICoreWebView2Environment> g_env;
ComPtr<ICoreWebView2Controller> g_uiController;
ComPtr<ICoreWebView2> g_ui;
ComPtr<ICoreWebView2Controller> g_ytController;
HWND g_ytHost = nullptr;  // janela-filha só do YouTube, sempre por cima da interface
ComPtr<ICoreWebView2> g_yt;
bool g_ytCreating = false;
bool g_ytWanted = false;
bool g_spApple = false;  // a janela do Spotify está com o Apple Music (veja kAppleMusicHome)
bool g_spWebActive = false;  // o Spotify/Apple Music da Central tem música carregada (ganha do Windows)
std::string g_lastSmtcJson;  // a última dos controles do Windows (volta quando o site para de valer)
std::string g_lastSpWebJson;
// rodinha na cabine: quantas vieram do jogo, quantas chegaram ao YouTube/Spotify, quantas rolaram a página
int g_cabWheels = 0, g_ytWheels = 0, g_ytScrolled = 0, g_ytClicks = 0;
RECT g_ytRectDip = {};  // área do YouTube dentro da interface, em pixels CSS
// Spotify (site real), na mesma ideia do YouTube
ComPtr<ICoreWebView2> g_sp;
ComPtr<ICoreWebView2Controller> g_spController;
HWND g_spHost = nullptr;
bool g_spCreating = false;
bool g_spWanted = false;
RECT g_spRectDip = {};
// tamanho (px CSS) da área do Spotify na tela da cabine: com o jogo aberto a página é montada nessa
// proporção e num tamanho perto dela, para ficar grande e sem faixas pretas no painel
double g_spCabW = 0, g_spCabH = 0;
TelemetryReader g_telemetry;
std::unique_ptr<MediaSession> g_media;
std::unique_ptr<VoiceCommand> g_voice;  // comando de voz (respostas chegam como WM_APP_MEDIA)
std::string g_lastTelemetry;
LanServer g_lan;  // segunda tela (tablet) pelo Wi-Fi
bool g_overlay = false;
HWND g_returnFocus = nullptr;
WINDOWPLACEMENT g_normalPlacement = {sizeof(WINDOWPLACEMENT)};
NOTIFYICONDATAW g_tray = {sizeof(NOTIFYICONDATAW)};
// aviso de versão nova: só avisa (a bandeja e Ajustes > Instalação); quem baixa é o jogador
std::atomic<bool> g_updateBusy{false};
std::wstring g_updateUrl;  // página da versão nova (clique no balão/na interface)
ULONGLONG g_startedTick = 0;
bool g_updateAutoStarted = false;
// tela da cabine: na proporção da tela do painel de cada caminhão
CabinScreen g_cabin([] {
  CabinScreen::Config c;
  c.followScreenArea = true;
  return c;
}());
// segunda tela: GPS de celular ou navegador portátil (acessórios da cabine), com outra página da Central
CabinScreen g_cabin2([] {
  CabinScreen::Config c;
  c.shmName = CENTRAL_SCREEN2_SHM_NAME;
  c.windowClass = L"CentralATSCabin2";
  c.url = L"https://central.ats/index.html?cabin=1&screen2=1";
  c.width = 512;
  c.height = 1024;
  c.followScreenArea = true;
  return c;
}());
// HUD, minimapa e avisos por cima da imagem do jogo (a DLL desenha com transparência)
CabinScreen g_gameOverlay([] {
  CabinScreen::Config c;
  c.shmName = CENTRAL_OVERLAY_SHM_NAME;
  c.windowClass = L"CentralATSOverlay";
  c.url = L"https://central.ats/index.html?cabin=1&overlay=1";
  c.width = 1280;
  c.height = 720;
  c.scale = 1.0;
  c.transparent = true;
  c.followGameAspect = true;
  return c;
}());
AudioDuck g_duck;
bool g_auto = false;  // aberta pelo plugin junto com o jogo ("--auto")

// Aberta junto com o jogo: fecha uns segundos depois que o jogo fechar
bool GameRunning() {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return true;
  PROCESSENTRY32W e = {sizeof(e)};
  bool found = false;
  for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
    found = _wcsicmp(e.szExeFile, L"amtrucks.exe") == 0 || _wcsicmp(e.szExeFile, L"eurotrucks2.exe") == 0;
  CloseHandle(snap);
  return found;
}
void CloseWithGame();

// "Modo tela" da cabine: a DLL do jogo diz onde clicaram na tela do GPS; repassa para a página
// da cabine, que descobre o que tem ali e pede para a central principal clicar no mesmo lugar
HANDLE g_inputMap = nullptr;
CentralInputShm *g_inputShm = nullptr;
void ForwardCabinInput();
void PollJoysticks();
std::unique_ptr<AndroidAuto> g_aa;
ComPtr<ICoreWebView2SharedBuffer> g_aaBuffer;
const wchar_t *kAaMeta = L"{\"kind\":\"aa\",\"w\":1024,\"h\":576}";  // AndroidAuto::kW x kH

// ---------- YouTube na tela da cabine ----------
// O YouTube é uma WebView separada; a tela da cabine recebe fotos dela por uma memória compartilhada.
// resolução maior: a tela da cabine recorta só o vídeo, então precisa de detalhe
constexpr UINT kYtW = 1280, kYtH = 720;
ULONGLONG g_ytRectAt = 0;

// Onde o vídeo está dentro da página do YouTube (fração da tela), para a cabine recortar só ele
void SendYouTubeVideoRect() {
  const ULONGLONG now = GetTickCount64();
  if (now - g_ytRectAt < 700) return;
  g_ytRectAt = now;
  // a cabine mostrando o Spotify: sem recorte, a página inteira
  if (g_spWanted) {
    g_cabin.Post(L"{\"type\":\"ytRect\",\"r\":null}");
    return;
  }
  if (!g_yt) return;
  // só numa página de vídeo e só o player grande: no Início do YouTube as prévias dos vídeos (que tocam
  // sozinhas) também são <video>, e a cabine dava zoom nelas
  g_yt->ExecuteScript(
      L"(() => { if (!/^.(watch|shorts|live|embed)\\b/.test(location.pathname)) return null;"
      L" const v = [...document.querySelectorAll('video')].find(x => x.offsetWidth > innerWidth * 0.3); if (!v) return null;"
      L" const r = v.getBoundingClientRect();"
      L" return [r.left / innerWidth, r.top / innerHeight, r.width / innerWidth, r.height / innerHeight, v.videoWidth / Math.max(1, v.videoHeight)]; })()",
      Callback<ICoreWebView2ExecuteScriptCompletedHandler>([](HRESULT hr, LPCWSTR result) -> HRESULT {
        if (SUCCEEDED(hr) && result) g_cabin.Post(std::wstring(L"{\"type\":\"ytRect\",\"r\":") + result + L"}");
        return S_OK;
      }).Get());
}
// Clique/rolagem na imagem do YouTube da cabine ("modo tela"): vira mouse de verdade na página do
// YouTube (DevTools Input.dispatchMouseEvent), no mesmo ponto (u, v = frações da página)
void YouTubeInput(const std::string &kind, double u, double v, double delta) {
  // a imagem da cabine é do Spotify quando a aba "Spotify" está aberta; senão, do YouTube
  ComPtr<ICoreWebView2> view = g_spWanted && g_sp ? g_sp : g_yt;
  if (!view || u < 0 || u > 1 || v < 0 || v > 1) return;
  view->ExecuteScript(L"[innerWidth, innerHeight]", Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
      [kind, u, v, delta, view](HRESULT hr, LPCWSTR result) -> HRESULT {
        double w = 0, h = 0;
        if (FAILED(hr) || !result || swscanf_s(result, L"[%lf,%lf]", &w, &h) != 2) return S_OK;
        ICoreWebView2 *g_yt = view.Get();  // (o resto abaixo usa este nome)
        const std::wstring xy = L"\"x\":" + std::to_wstring(u * w) + L",\"y\":" + std::to_wstring(v * h);
        if (kind == "click") {
          g_yt->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent",
              (L"{\"type\":\"mousePressed\",\"button\":\"left\",\"clickCount\":1," + xy + L"}").c_str(), nullptr);
          g_yt->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent",
              (L"{\"type\":\"mouseReleased\",\"button\":\"left\",\"clickCount\":1," + xy + L"}").c_str(), nullptr);
        } else {
          // rola a parte da página que está sob o cursor (a lista do YouTube, a do Spotify...) direto pela
          // página: a "rodinha" do DevTools nem sempre rola com a janela escondida atrás do jogo.
          // Não achou nada que role ali: aí sim manda a rodinha.
          const std::wstring script =
              L"(() => { let e = document.elementFromPoint(" + std::to_wstring(u * w) + L", " + std::to_wstring(v * h) + L");"
              L" const dy = " + std::to_wstring(-delta) + L";"
              L" for (; e && e !== document.body && e !== document.documentElement; e = e.parentElement) {"
              L"   const s = getComputedStyle(e).overflowY;"
              L"   if (/(auto|scroll|overlay)/.test(s) && e.scrollHeight > e.clientHeight + 2) { const t = e.scrollTop; e.scrollBy(0, dy); if (e.scrollTop !== t) return true; } }"
              L" const d = document.scrollingElement || document.documentElement; const t = d.scrollTop; window.scrollBy(0, dy); return d.scrollTop !== t; })()";
          ComPtr<ICoreWebView2> keep = g_yt;
          g_yt->ExecuteScript(script.c_str(), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
              [keep, xy, delta](HRESULT hr2, LPCWSTR r) -> HRESULT {
                if (SUCCEEDED(hr2) && r && wcscmp(r, L"true") == 0) {
                  ++g_ytScrolled;
                  return S_OK;
                }
                keep->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent",
                    (L"{\"type\":\"mouseWheel\",\"deltaX\":0,\"deltaY\":" + std::to_wstring(-delta) + L"," + xy + L"}").c_str(), nullptr);
                return S_OK;
              }).Get());
        }
        return S_OK;
      }).Get());
}
constexpr UINT_PTR kTimerYouTube = 4;
ComPtr<ICoreWebView2SharedBuffer> g_ytBuffer;
BYTE *g_ytPixels = nullptr;
bool g_ytCapturing = false;
ComPtr<IWICImagingFactory> g_wic;
Screencast g_ytCast;  // quadros do YouTube direto do navegador
Screencast g_spCast;  // e do Spotify
int g_ytOk = 0, g_ytFail = 0, g_ytLuma = -1, g_ytLumaMid = -1;
std::wstring DataDir();

void PublishYouTubeFrame(IStream *jpeg) {
  if (!g_ytPixels) return;
  if (!g_wic) CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic));
  if (!g_wic) return;
  LARGE_INTEGER zero = {};
  jpeg->Seek(zero, STREAM_SEEK_SET, nullptr);
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICBitmapScaler> scaler;
  ComPtr<IWICFormatConverter> rgba;
  if (FAILED(g_wic->CreateDecoderFromStream(jpeg, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
      FAILED(decoder->GetFrame(0, &frame)) || FAILED(g_wic->CreateBitmapScaler(&scaler)) ||
      FAILED(scaler->Initialize(frame.Get(), kYtW, kYtH, WICBitmapInterpolationModeLinear)) ||
      FAILED(g_wic->CreateFormatConverter(&rgba)) ||
      FAILED(rgba->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
    return;
  }
  rgba->CopyPixels(nullptr, kYtW * 4, kYtW * kYtH * 4, g_ytPixels);
  g_cabin.Post(L"{\"type\":\"ytFrame\"}");
  // brilho médio (amostrado) da foto e do meio dela, onde fica o vídeo, para o relatório
  unsigned long long sum = 0, mid = 0, n = 0, nm = 0;
  for (UINT y = 0; y < kYtH; y += 8) {
    for (UINT x = 0; x < kYtW; x += 8) {
      const BYTE *p = g_ytPixels + (static_cast<size_t>(y) * kYtW + x) * 4;
      const unsigned l = (p[0] + p[1] + p[2]) / 3;
      sum += l, ++n;
      if (x > kYtW / 4 && x < kYtW * 3 / 4 && y > kYtH / 4 && y < kYtH * 3 / 4) mid += l, ++nm;
    }
  }
  g_ytLuma = static_cast<int>(sum / n);
  g_ytLumaMid = static_cast<int>(mid / nm);
  ++g_ytOk;
}

// relatórios ficam em <pasta da central>\logs (fácil de achar e de mandar)
std::wstring ExeDir();
std::wstring LogPath(const wchar_t *name) {
  const std::wstring dir = ExeDir() + L"\\logs";
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir + L"\\" + name;
}


// Relatório para mandar quando algo dá errado: junta numa pasta da Área de Trabalho os relatórios da
// Central, do celular, da tela da cabine (DLL) e do próprio jogo, mais o estado que a interface manda.
std::wstring DiagReport(const std::string &uiInfo) {
  wchar_t *desk = nullptr, *docs = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desk))) return L"";
  SYSTEMTIME t;
  GetLocalTime(&t);
  wchar_t name[96];
  swprintf_s(name, L"\\Relatorio Central de Cabine %04d-%02d-%02d %02dh%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
  const std::wstring out = std::wstring(desk) + name;
  CoTaskMemFree(desk);
  CreateDirectoryW(out.c_str(), nullptr);
  auto copy = [&out](const std::wstring &from, const wchar_t *as) {
    if (GetFileAttributesW(from.c_str()) != INVALID_FILE_ATTRIBUTES) CopyFileW(from.c_str(), (out + L"\\" + as).c_str(), FALSE);
  };
  for (const wchar_t *f : {L"central.log", L"youtube.log", L"celular.log", L"scrcpy.log"}) copy(ExeDir() + L"\\logs\\" + f, f);
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) {
    const std::wstring game = std::wstring(docs) + L"\\American Truck Simulator\\";
    CoTaskMemFree(docs);
    copy(game + L"central_ats_screen.log", L"tela_da_cabine.log");
    copy(game + L"game.log.txt", L"jogo.log.txt");
  }
  if (FILE *f = _wfsopen((out + L"\\informacoes.txt").c_str(), L"w", _SH_DENYNO)) {
    fprintf(f, "Central de Cabine %ls\nGerado em %04d-%02d-%02d %02d:%02d\nJogo aberto: %s\n\nEstado da interface:\n%s\n", kVersion, t.wYear, t.wMonth,
            t.wDay, t.wHour, t.wMinute, GameRunning() ? "sim" : "nao", uiInfo.c_str());
    fclose(f);
  }
  ShellExecuteW(nullptr, L"open", out.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  return out;
}

// Relatório do YouTube da cabine em logs\youtube.log (a cada 5 s)
FILE *YtLogFile() {
  static FILE *f = nullptr;
  if (!f) f = _wfsopen(LogPath(L"youtube.log").c_str(), L"w", _SH_DENYNO);
  return f;
}
// linha avulsa das páginas (onde caiu a rodinha, em que tela cada uma está)
void YtLogLine(const std::string &what) {
  FILE *f = YtLogFile();
  if (!f || what.empty() || what.size() > 400) return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  fprintf(f, "%02d:%02d:%02d %s\n", t.wHour, t.wMinute, t.wSecond, what.c_str());
  fflush(f);
}
void LogYouTube() {
  static ULONGLONG last = 0;
  const ULONGLONG now = GetTickCount64();
  if (now - last < 5000) return;
  last = now;
  FILE *f = YtLogFile();
  if (!f) return;
  // equalizador em cada site (a cada 10 s)
  static int n = 0;
  if (++n % 2 == 0) {
    auto eqState = [](ICoreWebView2 *view, const char *name) {
      if (!view) return;
      const std::string tag = name;
      view->ExecuteScript(L"window.__centralEqState ? window.__centralEqState() : 'sem script'",
          Callback<ICoreWebView2ExecuteScriptCompletedHandler>([tag](HRESULT hr, LPCWSTR r) -> HRESULT {
            if (SUCCEEDED(hr) && r) YtLogLine("equalizador " + tag + ": " + wide_to_utf8(r));
            return S_OK;
          }).Get());
    };
    eqState(g_yt.Get(), "youtube");
    eqState(g_sp.Get(), g_spApple ? "apple music" : "spotify");
  }
  fprintf(f, "t=%llus cast=%d cabcast=%d quer=%d webview=%d cabine=%d buffer=%d fotos=%d falhas=%d brilho=%d meio=%d janela=%d min=%d"
             " rodinha=%d rodinha_yt=%d rolou=%d toques_yt=%d\n",
          now / 1000, g_ytCast.Frames(), g_cabin.CastFrames(), g_ytWanted, g_yt != nullptr, g_cabin.Running(), g_ytPixels != nullptr, g_ytOk, g_ytFail, g_ytLuma,
          g_ytLumaMid, IsWindowVisible(g_hwnd), IsIconic(g_hwnd), g_cabWheels, g_ytWheels, g_ytScrolled, g_ytClicks);
  fflush(f);
}

// Reserva: se o screencast não mandar quadros (vídeo pausado, página parada), tira foto de vez em quando
void CaptureYouTubeForCabin() {
  LogYouTube();
  ComPtr<ICoreWebView2> view = g_spWanted && g_sp ? g_sp : g_ytWanted ? g_yt : nullptr;
  if (!view || !g_cabin.Running() || g_ytCapturing || !g_ytPixels) return;
  static ULONGLONG lastPhoto = 0;
  const ULONGLONG now = GetTickCount64();
  if (now - (g_spWanted ? g_spCast.LastFrameTick() : g_ytCast.LastFrameTick()) < 1000) {
    SendYouTubeVideoRect();
    return;
  }
  if (now - lastPhoto < 500) return;
  lastPhoto = now;
  SendYouTubeVideoRect();
  ComPtr<IStream> stream;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return;
  g_ytCapturing = true;
  const HRESULT hr = view->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_JPEG, stream.Get(),
      Callback<ICoreWebView2CapturePreviewCompletedHandler>([stream](HRESULT result) -> HRESULT {
        g_ytCapturing = false;
        if (SUCCEEDED(result)) PublishYouTubeFrame(stream.Get());
        else ++g_ytFail;
        return S_OK;
      }).Get());
  if (FAILED(hr)) g_ytCapturing = false;
}

// ---------- Mapa do jogo ----------
// A DLL deixa o meio do mapa do GPS do jogo numa memória compartilhada; daqui ele vai (RGBA) para uma
// memória que as páginas leem direto e cada quadro novo é avisado com "gmapFrame".
void PostToUi(const std::string &json);
ComPtr<ICoreWebView2SharedBuffer> g_gmapBuffer;
BYTE *g_gmapPixels = nullptr;
const wchar_t *kGmapMeta = L"{\"kind\":\"gmap\",\"w\":512,\"h\":512}";  // CENTRAL_GAMEMAP_SIZE

void PollGameMap() {
  static HANDLE mapping = nullptr;
  static const CentralScreenHeader *h = nullptr;
  static uint32_t lastSeq = 0;
  static ULONGLONG lastTry = 0;
  if (!g_gmapPixels) return;
  if (!h) {
    const ULONGLONG now = GetTickCount64();
    if (now - lastTry < 3000) return;  // o jogo (a DLL) cria a memória: até lá, tenta de vez em quando
    lastTry = now;
    mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_GAMEMAP_SHM_NAME);
    if (!mapping) return;
    h = static_cast<const CentralScreenHeader *>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    if (!h) { CloseHandle(mapping); mapping = nullptr; return; }
  }
  const uint32_t seq = h->seq;
  const UINT S = CENTRAL_GAMEMAP_SIZE;
  if ((seq & 1) || seq == lastSeq || h->magic != CENTRAL_SCREEN_MAGIC || h->width != S || h->height != S) return;
  const uint8_t *src = central_screen_pixels(h);
  for (size_t i = 0; i < static_cast<size_t>(S) * S * 4; i += 4) {  // BGRA -> RGBA (o ImageData da página)
    g_gmapPixels[i] = src[i + 2];
    g_gmapPixels[i + 1] = src[i + 1];
    g_gmapPixels[i + 2] = src[i];
    g_gmapPixels[i + 3] = 255;
  }
  if (h->seq != seq) return;  // a DLL escreveu no meio da cópia: pega no próximo
  lastSeq = seq;
  PostToUi(R"({"type":"gmapFrame"})");
}

// ---------- Gerar o mapa completo (Ajustes > Navegação) ----------
// Roda "node mapa\\gerar.js" escondido: lê os arquivos do jogo deste PC e grava ui\\mapa (travado a
// este PC). O andamento vem de logs\\mapa_progresso.json e vai para a página como "mapGen".
HANDLE g_mapGen = nullptr;

// pasta do ATS: pelo amtrucks.exe aberto (guardada para quando o jogo estiver fechado)
std::wstring GameDir() {
  const std::wstring saved = LogPath(L"jogo_pasta.txt");
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap != INVALID_HANDLE_VALUE) {
    PROCESSENTRY32W e = {sizeof(e)};
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
      if (_wcsicmp(e.szExeFile, L"amtrucks.exe") != 0) continue;
      HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
      wchar_t path[MAX_PATH * 2];
      DWORD n = MAX_PATH * 2;
      if (p && QueryFullProcessImageNameW(p, 0, path, &n)) {
        std::wstring dir = path;  // <jogo>\\bin\\win_x64\\amtrucks.exe
        for (int up = 0; up < 3; ++up) dir = dir.substr(0, dir.find_last_of(L'\\'));
        HANDLE f = CreateFileW(saved.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
          const std::string u = wide_to_utf8(dir);
          DWORD w = 0;
          WriteFile(f, u.data(), static_cast<DWORD>(u.size()), &w, nullptr);
          CloseHandle(f);
        }
        CloseHandle(p);
        CloseHandle(snap);
        return dir;
      }
      if (p) CloseHandle(p);
    }
    CloseHandle(snap);
  }
  std::string s;
  HANDLE f = CreateFileW(saved.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f != INVALID_HANDLE_VALUE) {
    char buf[1024];
    DWORD r = 0;
    if (ReadFile(f, buf, sizeof(buf), &r, nullptr)) s.assign(buf, r);
    CloseHandle(f);
  }
  return utf8_to_wide(s);  // vazio: o gerador procura nas bibliotecas da Steam
}

// Node.js: o portátil que a Central baixou, senão um instalado no PC
std::wstring FindNode() {
  const std::wstring mine = NodeLocalPath();
  if (GetFileAttributesW(mine.c_str()) != INVALID_FILE_ATTRIBUTES) return mine;
  wchar_t buf[MAX_PATH];
  if (SearchPathW(nullptr, L"node.exe", nullptr, MAX_PATH, buf, nullptr)) return buf;
  wchar_t pf[MAX_PATH];
  if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH)) {
    const std::wstring p = std::wstring(pf) + L"\\nodejs\\node.exe";
    if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
  }
  return L"";
}

// pasta onde o gerador deixa o mapa aberto antes de o app travar (a mesma do gerar.js)
std::wstring MapWorkDir() {
  wchar_t la[MAX_PATH];
  return GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH) ? std::wstring(la) + L"\\CentralATS\\mapa-trabalho" : L"";
}

void RemoveMapWork() {
  const std::wstring w = MapWorkDir();
  std::error_code ec;
  if (!w.empty()) std::filesystem::remove_all(w, ec);
}

bool g_nodeWait = false;  // baixando o Node para gerar o mapa logo em seguida
std::string g_mapGenKind = "ats";  // de qual jogo é o mapa sendo gerado: "ats" ou "ets2"

// pasta do jogo aberto agora (pelo .exe), ou vazio
std::wstring RunningGameDir(const wchar_t *exe) {
  std::wstring dir;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return dir;
  PROCESSENTRY32W e = {sizeof(e)};
  for (BOOL ok = Process32FirstW(snap, &e); ok && dir.empty(); ok = Process32NextW(snap, &e)) {
    if (_wcsicmp(e.szExeFile, exe) != 0) continue;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) {
      wchar_t path[MAX_PATH * 2];
      DWORD n = MAX_PATH * 2;
      if (QueryFullProcessImageNameW(p, 0, path, &n)) {
        dir = path;  // <jogo>\\bin\\win_x64\\x.exe
        for (int up = 0; up < 3; ++up) dir = dir.substr(0, dir.find_last_of(L'\\'));
      }
      CloseHandle(p);
    }
  }
  CloseHandle(snap);
  return dir;
}

// pasta do jogo que está aberto agora (ATS ou ETS2); sem jogo aberto, a do último jogo usado
std::wstring CurrentGameDir() {
  for (const wchar_t *exe : {L"amtrucks.exe", L"eurotrucks2.exe"}) {
    const std::wstring dir = RunningGameDir(exe);
    if (!dir.empty()) return dir;
  }
  return GameDir();  // só procura o ATS, mas guarda o último jogo aberto
}

// arquivos do mapa de cada jogo, na pasta ui\\mapa
const wchar_t *const *MapFiles(const std::string &kind) {
  static const wchar_t *ats[] = {L"ats.bin", L"locais.json"}, *ets2[] = {L"ets2.bin", L"locais-ets2.json"};
  return kind == "ets2" ? ets2 : ats;
}

// kind: "ats" ou "ets2" (o mapa de cada jogo fica num arquivo próprio)
void StartMapGen(const std::string &kind) {
  if (g_mapGen || g_nodeWait) return;
  g_mapGenKind = kind == "ets2" ? "ets2" : "ats";
  const std::wstring script = ExeDir() + L"\\mapa\\gerar.js";
  if (GetFileAttributesW(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
    PostToUi(R"({"type":"mapGen","state":"erro","text":"O gerador do mapa não veio neste pacote"})");
    return;
  }
  const std::wstring node = FindNode();
  if (node.empty()) {
    // sem Node no PC: pergunta antes de baixar o portátil oficial (~30 MB) — o "mapNode" confirma
    PostToUi(R"({"type":"mapGen","state":"precisaNode"})");
    return;
  }
  DeleteFileW(LogPath(L"mapa_progresso.json").c_str());
  RemoveMapWork();
  std::wstring cmd = L"\"" + node + L"\" \"" + script + L"\" --saida \"" + ExeDir() + L"\\ui\\mapa\"";
  cmd += g_mapGenKind == "ets2" ? L" --tipo ets2" : L" --tipo ats";
  // a pasta do jogo aberto; senão o gerador procura nas bibliotecas da Steam
  const std::wstring game = g_mapGenKind == "ets2" ? RunningGameDir(L"eurotrucks2.exe") : GameDir();
  if (!game.empty()) cmd += L" --jogo \"" + game + L"\"";
  // a saída do Node vai para logs\\mapa.log (entra no relatório de diagnóstico)
  SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
  HANDLE out = CreateFileW(LogPath(L"mapa.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
  STARTUPINFOW si = {sizeof(si)};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = si.hStdError = out;
  PROCESS_INFORMATION pi = {};
  // prioridade mínima ("ociosa"): só usa o processador que o jogo deixar livre (os passos que o gerador
  // abre herdam a mesma prioridade); com o jogo fechado anda na velocidade de sempre
  if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | IDLE_PRIORITY_CLASS, nullptr,
                     (ExeDir() + L"\\mapa").c_str(), &si, &pi)) {
    CloseHandle(pi.hThread);
    g_mapGen = pi.hProcess;
    PostToUi(R"({"type":"mapGen","state":"gerando","step":0,"steps":5,"text":"Começando","seconds":0})");
  } else {
    PostToUi(R"({"type":"mapGen","state":"erro","text":"Não deu para abrir o Node.js"})");
  }
  if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
}

// o gerador terminou: trava os dois arquivos a este PC e grava na Central; a pasta de trabalho (com o
// mapa aberto) é apagada sempre
std::string FinishMapGen() {
  const std::wstring work = MapWorkDir(), dest = ExeDir() + L"\\ui\\mapa";
  CreateDirectoryW(dest.c_str(), nullptr);
  bool ok = !work.empty();
  const wchar_t *const *files = MapFiles(g_mapGenKind);
  for (const wchar_t *f : {files[0], files[1]}) {
    const std::wstring tmp = dest + L"\\" + f + L".novo";
    ok = ok && MapLockFile(work + L"\\" + f, tmp) && MoveFileExW(tmp.c_str(), (dest + L"\\" + f).c_str(), MOVEFILE_REPLACE_EXISTING);
  }
  RemoveMapWork();
  return ok ? R"({"state":"pronto","step":5,"steps":5,"text":"Mapa pronto"})"
            : R"({"state":"erro","text":"Não consegui gravar o mapa na pasta da Central"})";
}

// a cada segundo, enquanto baixa o Node ou gera: manda o andamento para a página
void PollMapGen() {
  static ULONGLONG last = 0;
  if ((!g_mapGen && !g_nodeWait) || GetTickCount64() - last < 1000) return;
  last = GetTickCount64();
  if (g_nodeWait) {
    int pct = 0;
    std::string err;
    switch (NodeDownloadState(pct, err)) {
      case NodeDl::Done:
        g_nodeWait = false;
        StartMapGen(g_mapGenKind);
        return;
      case NodeDl::Failed:
        g_nodeWait = false;
        PostToUi("{\"type\":\"mapGen\",\"state\":\"erro\",\"text\":" + json::str(err) + "}");
        return;
      default:
        PostToUi("{\"type\":\"mapGen\",\"state\":\"baixando\",\"pct\":" + std::to_string(pct) + "}");
        return;
    }
  }
  const bool done = WaitForSingleObject(g_mapGen, 0) == WAIT_OBJECT_0;
  std::string p;
  HANDLE f = CreateFileW(LogPath(L"mapa_progresso.json").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f != INVALID_HANDLE_VALUE) {
    char buf[2048];
    DWORD r = 0;
    if (ReadFile(f, buf, sizeof(buf), &r, nullptr)) p.assign(buf, r);
    CloseHandle(f);
  }
  if (done) {
    CloseHandle(g_mapGen);
    g_mapGen = nullptr;
    if (p.find("\"gerado\"") != std::string::npos) {
      p = FinishMapGen();
    } else {
      RemoveMapWork();
      // terminou sem dizer "gerado" nem "erro" (faltou memória, por exemplo)
      if (p.find("\"erro\"") == std::string::npos)
        p = R"({"state":"erro","text":"O gerador parou no meio (veja logs\\mapa.log). Pode ter faltado memória."})";
    }
  } else if (p.find("\"gerado\"") != std::string::npos) {
    p = R"({"state":"gerando","step":4,"steps":5,"text":"Travando o mapa a este PC"})";
  }
  if (p.size() > 2 && p.front() == '{') PostToUi("{\"type\":\"mapGen\"," + p.substr(1));
}
// ---------- Calibrar a tela do GPS de um caminhão (Ajustes > Na tela do jogo) ----------
// Para caminhões de mod: "<código>: calibrar" no central_ats_screen.ini faz a DLL desenhar uma grade
// 8x8 numerada (linha, coluna) no GPS desse caminhão; a página pergunta os cantos e manda a área
// pronta ("1024x1024 x0 y0 x1 y1 [flipy] [flipx]"), que vira a linha do caminhão no .ini.
std::string CurrentTruckId() {
  HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_ATS_SHM_NAME);
  if (!m) return "";
  std::string id;
  if (auto *t = static_cast<const CentralAtsTelemetry *>(MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(CentralAtsTelemetry)))) {
    id.assign(t->truckId, strnlen(t->truckId, sizeof(t->truckId)));
    UnmapViewOfFile(t);
  }
  CloseHandle(m);
  for (char &c : id) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return id;
}

// o .ini usa "westernstar.5700xe"; a telemetria manda "vehicle.westernstar.5700xe" — sem isso a
// calibração gravava uma linha que não casava e a antiga continuava valendo (parecia não funcionar)
std::string CalibKey(const std::string &truck) {
  const std::string prefix = "vehicle.";
  return truck.rfind(prefix, 0) == 0 ? truck.substr(prefix.size()) : truck;
}

// tira do .ini as linhas desse caminhão (as dessa tela, "1024x1024"..., ou só a "calibrar") e acrescenta add
bool RewriteScreenIni(const std::string &truck, bool onlyCalib, const std::string &add, const std::string &size = "") {
  // o jogo que está aberto (antes usava o GameDir, que só acha o ATS: calibrando no ETS2 gravava
  // a linha no .ini do ATS e a DLL do ETS2 nunca via a grade)
  const std::wstring game = CurrentGameDir();
  if (game.empty()) return false;
  const std::wstring path = game + L"\\bin\\win_x64\\plugins\\central_ats_screen.ini";
  std::ifstream in(path, std::ios::binary);
  // sem abrir para ler, não sobrescreve (o jogo pode estar com o arquivo aberto): evita perder o .ini
  if (!in) return false;
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  std::string out, line;
  std::istringstream lines(text);
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t colon = line.find(':');
    std::string key = colon == std::string::npos ? "" : line.substr(0, colon);
    while (!key.empty() && key.back() == ' ') key.pop_back();
    for (char &c : key) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    const std::string shortTruck = CalibKey(truck);
    // quando o mesmo tamanho serve para o painel e para a tela inteira (Scania 2025: 1024x1024),
    // só apaga a linha do mesmo papel — antes a calibração do painel apagava a linha da tela inteira
    const bool addComposite = add.find("tela_inteira") != std::string::npos;
    const bool lineComposite = line.find("tela_inteira") != std::string::npos;
    const bool sameSize = size.empty() || line.find(": " + size) != std::string::npos;
    const bool mine = (key == truck || key == shortTruck) &&
                      (onlyCalib ? line.find("calibrar") != std::string::npos
                                 : line.find(": calibrar") != std::string::npos ||
                                       (sameSize && lineComposite == addComposite));
    if (!mine) out += line + "\r\n";
  }
  if (!add.empty()) out += add + "\r\n";
  // a DLL relê o .ini a cada 2 s: a escrita pode colidir. Tenta algumas vezes antes de desistir.
  for (int attempt = 0; attempt < 6; ++attempt) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (f) {
      f.write(out.data(), static_cast<std::streamsize>(out.size()));
      f.close();
      if (f) return true;
    }
    Sleep(40);
  }
  return false;
}

// apaga a linha do caminhão no central_ats_screen.auto.ini (gravado pela auto-medição da DLL)
void RemoveAutoFix(const std::string &truck) {
  const std::wstring game = CurrentGameDir();
  if (game.empty()) return;
  const std::wstring path = game + L"\\bin\\win_x64\\plugins\\central_ats_screen.auto.ini";
  std::ifstream in(path, std::ios::binary);
  if (!in) return;
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  std::string out, line;
  bool removed = false;
  std::istringstream lines(text);
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::string first = line.substr(0, line.find_first_of(" \t"));
    for (char &c : first) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (first == truck || first == CalibKey(truck)) {
      removed = true;
      continue;
    }
    if (!line.empty()) out += line + "\n";
  }
  if (!removed) return;
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f.write(out.data(), static_cast<std::streamsize>(out.size()));
}

void Calibrate(const std::string &step, const std::string &area) {
  const std::string truck = CurrentTruckId();
  if (truck.empty()) {
    PostToUi(R"({"type":"calib","state":"erro","text":"Entre num caminhão com o jogo aberto"})");
    return;
  }
  // a área vem da página: números, "x", "flipy/flipx" e o resto da linha ("tela_inteira proporcao=1280x720")
  bool ok = !area.empty() && area.size() < 120;
  for (char c : area)
    ok = ok && (isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '=' || c == '.' || c == '-');
  const std::string key = CalibKey(truck);
  bool done = false;
  if (step == "start") done = RewriteScreenIni(truck, true, key + ": calibrar");
  else if (step == "cancel") done = RewriteScreenIni(truck, true, "");
  else if (step == "save" && ok) {
    // a calibração no olho manda: tira a área/flip medidos pela auto-medição deste caminhão (o
    // .auto.ini é lido depois do .ini e ganharia dela). Antes de gravar o .ini: a DLL relê os dois
    // quando o .ini muda
    RemoveAutoFix(truck);
    done = RewriteScreenIni(truck, false, key + ": " + area, area.substr(0, area.find(' ')));
  }
  // ao começar, manda as telas que esse caminhão tem no .ini (painel, tela inteira, acessório): a
  // página monta a lista "Qual tela" em vez de só oferecer o painel e o suporte de celular
  std::string screens;
  if (step == "start" && done) {
    std::ifstream in(CurrentGameDir() + L"\\bin\\win_x64\\plugins\\central_ats_screen.ini", std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const size_t colon = line.find(':');
      if (colon == std::string::npos) continue;
      std::string k = line.substr(0, colon);
      while (!k.empty() && k.back() == ' ') k.pop_back();
      for (char &c : k) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
      if (k != key && k != truck) continue;
      std::string rest = line.substr(colon + 1);
      while (!rest.empty() && rest.front() == ' ') rest.erase(0, 1);
      if (rest.find('x') == std::string::npos) continue;
      const std::string size = rest.substr(0, rest.find(' '));
      // da linha só interessam as palavras (tela_inteira/proporcao/tela2): as coordenadas e o flip
      // são os que o jogador vai escolher agora — se fossem junto, a área saía duplicada no .ini
      std::string extra;
      {
        std::istringstream ts(rest.size() > size.size() ? rest.substr(size.size() + 1) : "");
        std::string tok;
        int numbers = 0;
        while (ts >> tok) {
          if (tok.find_first_not_of("0123456789") == std::string::npos && numbers < 4) {
            ++numbers;
            continue;
          }
          if (tok == "flipy" || tok == "flipx" || tok == "flip") continue;
          extra += (extra.empty() ? "" : " ") + tok;
        }
      }
      const char *label = extra.find("tela_inteira") != std::string::npos ? "Tela inteira do veiculo"
                          : extra.find("tela2") != std::string::npos     ? "Suporte de celular (acessorio)"
                                                                         : "Painel do caminhao";
      screens += std::string(screens.empty() ? "" : ",") + "{\"size\":" + json::str(size) + ",\"extra\":" +
                 json::str(extra) + ",\"label\":" + json::str(label) + "}";
    }
  }
  const std::string state = !done ? "erro" : step == "start" ? "grade" : step == "save" ? "salvo" : "cancelado";
  PostToUi("{\"type\":\"calib\",\"state\":\"" + state + "\",\"truck\":" + json::str(truck) +
           (done ? "" : ",\"text\":\"Não consegui gravar o central_ats_screen.ini do jogo\"") +
           (screens.empty() ? "" : ",\"screens\":[" + screens + "]") + "}");
}

// ---------- Auto-orientacao (fim do "de cabeca pra baixo" em qualquer caminhao) ----------
// Em vez de calibrar no olho, pede a DLL pela memoria compartilhada: a DLL manda uma imagem de teste,
// mede de volta na superficie do jogo em que canto cada cor caiu e descobre sozinha se a tela precisa
// ser virada em X e/ou Y. A DLL grava o resultado num arquivo "central_ats_screen.auto.ini" ao lado do
// .ini gerado (que nunca e tocado). Aqui so pedimos e esperamos a resposta.
HANDLE g_orientMap = nullptr;
CentralScreenHeader *g_orientView = nullptr;  // mapeada uma vez (antes, cada consulta mapeava de novo e nunca soltava)
ULONGLONG g_orientStarted = 0;
bool g_orientWaiting = false;

CentralScreenHeader *OrientView() {
  if (g_orientView) return g_orientView;
  if (!g_orientMap) g_orientMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, CENTRAL_SCREEN_SHM_NAME);
  if (g_orientMap) g_orientView = static_cast<CentralScreenHeader *>(MapViewOfFile(g_orientMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CentralScreenHeader)));
  return g_orientView;
}

void StartAutoOrient() {
  if (g_orientWaiting) return;
  const std::string truck = CurrentTruckId();
  if (truck.empty()) {
    PostToUi(R"({"type":"autoOrient","state":"erro","text":"Entre num caminhao com o jogo aberto"})");
    return;
  }
  auto *h = OrientView();
  if (!h || h->magic != CENTRAL_SCREEN_MAGIC) {
    PostToUi(R"({"type":"autoOrient","state":"erro","text":"A tela do jogo ainda nao apareceu. Entre no caminhao e espere o mapa aparecer no GPS."})");
    return;
  }
  h->autoFlip = 0xFFFFFFFFu;
  MemoryBarrier();
  h->calibState = CENTRAL_CALIB_REQUEST;
  g_orientStarted = GetTickCount64();
  g_orientWaiting = true;
  PostToUi("{\"type\":\"autoOrient\",\"state\":\"medindo\",\"truck\":" + json::str(truck) + "}");
}

// chamado a cada ~100 ms enquanto espera: le o resultado que a DLL deposita na memoria compartilhada
void PollAutoOrient() {
  if (!g_orientWaiting) return;
  auto *h = OrientView();
  if (!h) {
    g_orientWaiting = false;
    PostToUi(R"({"type":"autoOrient","state":"erro","text":"Perdi a ligacao com a tela do jogo"})");
    return;
  }
  if (h->calibState == CENTRAL_CALIB_DONE) {
    const uint32_t flip = h->autoFlip;
    MemoryBarrier();
    h->calibState = CENTRAL_CALIB_OFF;  // a DLL volta ao normal
    g_orientWaiting = false;
    if (flip == 0xFFFFFFFFu) {
      PostToUi(R"({"type":"autoOrient","state":"erro","text":"Nao achei a tela do GPS na imagem do jogo. Fique na camera de dentro da cabine, olhando o GPS, e tente de novo. Nada foi mudado."})");
    } else {
      std::string msg = "{\"type\":\"autoOrient\",\"state\":\"pronto\",\"flipx\":" + std::string((flip & 1) ? "true" : "false") +
                        ",\"flipy\":" + std::string((flip & 2) ? "true" : "false") + "}";
      PostToUi(msg);
    }
  } else if (GetTickCount64() - g_orientStarted > 20000) {  // a DLL desiste sozinha em 15 s (14 quadros de listras)
    g_orientWaiting = false;
    if (h->calibState != CENTRAL_CALIB_OFF) h->calibState = CENTRAL_CALIB_OFF;
        PostToUi(R"({"type":"autoOrient","state":"erro","text":"A tela nao respondeu. Confira se o mod da tela da cabine esta ativo."})");
  }
}

// Segunda tela: liga sozinha quando a DLL acha o acessório na cabine (a não ser que o jogador
// tenha desligado em Ajustes > Segunda tela)
bool g_s2Allowed = true;
void StartupLog(const char *step);

void PollScreen2() {
  static ULONGLONG last = 0;
  if (!g_s2Allowed || g_cabin2.Running() || GetTickCount64() - last < 3000) return;
  last = GetTickCount64();
  HANDLE e = OpenEventW(SYNCHRONIZE, FALSE, CENTRAL_SCREEN2_SEEN_NAME);
  if (!e) return;
  CloseHandle(e);
  StartupLog("acessorio na cabine: abrindo a segunda tela");
  g_cabin2.Start(g_instance, g_env.Get(), ExeDir() + L"\\ui");
  PostToUi(R"({"type":"screen2Auto"})");
}

void PostAaBufferToUi() {
  ComPtr<ICoreWebView2_17> v17;
  if (g_ui && g_aaBuffer && SUCCEEDED(g_ui.As(&v17)))
    v17->PostSharedBufferToScript(g_aaBuffer.Get(), COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_ONLY, kAaMeta);
  // o mapa do jogo vai junto (a página guarda as duas memórias)
  if (g_ui && g_gmapBuffer && v17)
    v17->PostSharedBufferToScript(g_gmapBuffer.Get(), COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_ONLY, kGmapMeta);
}

std::wstring ExeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  PathRemoveFileSpecW(path);
  return path;
}

std::wstring DataDir();
// passos da abertura em logs\central.log (para achar onde trava)
void StartupLog(const char *step) {
  static FILE *f = nullptr;
  if (!f) f = _wfsopen(LogPath(L"central.log").c_str(), L"w", _SH_DENYNO);
  if (!f) return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  fprintf(f, "%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, step);
  fflush(f);
}

std::wstring DataDir() {
  wchar_t *base = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
    dir = std::wstring(base) + L"\\CentralATS";
    CoTaskMemFree(base);
  } else {
    dir = ExeDir() + L"\\dados";
  }
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}

void PostToUi(const std::string &json) {
  const std::wstring w = utf8_to_wide(json);
  if (g_ui) g_ui->PostWebMessageAsJson(w.c_str());
  g_cabin.Post(w);  // a tela da cabine recebe os mesmos dados
  g_cabin2.Post(w);
  g_gameOverlay.Post(w);
}

float DpiScale() { return GetDpiForWindow(g_hwnd) / 96.0f; }

void LayoutWebViews() {
  RECT client;
  GetClientRect(g_hwnd, &client);
  if (g_uiController) g_uiController->put_Bounds(client);
  if (g_ytHost) {
    const float s = DpiScale();
    const int x = static_cast<int>(g_ytRectDip.left * s), y = static_cast<int>(g_ytRectDip.top * s);
    const int w = static_cast<int>((g_ytRectDip.right - g_ytRectDip.left) * s);
    const int h = static_cast<int>((g_ytRectDip.bottom - g_ytRectDip.top) * s);
    const bool visible = g_ytWanted && w > 0 && h > 0;
    // a janela do YouTube fica acima da WebView da interface (senão aparece só o fundo preto)
    SetWindowPos(g_ytHost, HWND_TOP, x, y, w, h, SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    if (g_ytController) {
      RECT inner = {0, 0, w, h};
      g_ytController->put_Bounds(inner);
      g_ytController->put_IsVisible(visible);
    }
  }
  if (g_spHost) {
    const float s = DpiScale();
    int x = static_cast<int>(g_spRectDip.left * s), y = static_cast<int>(g_spRectDip.top * s);
    int w = static_cast<int>((g_spRectDip.right - g_spRectDip.left) * s);
    int h = static_cast<int>((g_spRectDip.bottom - g_spRectDip.top) * s);
    double zoom = 1.0;
    if (g_cabin.Running() && g_spCabW > 50 && g_spCabH > 30) {
      // página com no mínimo 680 px de largura (menos que isso o Spotify se desmonta) e 1,3x a área da cabine
      const double k = std::max(1.3, 680.0 / g_spCabW);
      w = static_cast<int>(g_spCabW * k * s);
      h = static_cast<int>(g_spCabH * k * s);
      // tem que caber dentro da janela da Central: o que passa da borda dela o Windows corta e não chega
      // na imagem da cabine (sumiam a barra do player embaixo e o painel da direita). Encolhe com zoom:
      // a página continua do mesmo tamanho em px CSS, só desenhada menor.
      if (client.right - x < 200 || client.bottom - y < 150) x = y = 0;
      const double fit = std::min({1.0, (client.right - x) / static_cast<double>(w), (client.bottom - y) / static_cast<double>(h)});
      if (fit > 0.05) {
        w = static_cast<int>(w * fit);
        h = static_cast<int>(h * fit);
        zoom = fit;
      }
    }
    const bool visible = g_spWanted && w > 0 && h > 0;
    SetWindowPos(g_spHost, HWND_TOP, x, y, w, h, SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    if (g_spController) {
      RECT inner = {0, 0, w, h};
      g_spController->put_ZoomFactor(zoom);
      g_spController->put_Bounds(inner);
      // escondido continua tocando (a música não para ao trocar de tela)
      g_spController->put_IsVisible(visible);
    }
  }
}

// Só abre fora do app endereços conhecidos (links da tela de Ajustes, Spotify)
void OpenExternal(const std::wstring &url) {
  if (url.rfind(L"https://", 0) == 0 || url.rfind(L"spotify:", 0) == 0) {
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
}

// ---------- Versão nova (só avisa) ----------

// Balão do ícone da bandeja. Clicar nele abre a página de download (veja WM_APP_TRAY).
void ShowUpdateBalloon(const std::string &version) {
  NOTIFYICONDATAW nid = g_tray;
  nid.uFlags = NIF_INFO;
  nid.dwInfoFlags = NIIF_INFO;
  nid.uTimeout = 10000;
  wcscpy_s(nid.szInfoTitle, kTitle);
  const std::wstring info = L"Nova versão " + utf8_to_wide(version) + L" disponível. Clique para baixar.";
  wcsncpy_s(nid.szInfo, info.c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_MODIFY, &nid);
}

// A consulta é de rede: roda numa thread e volta por WM_APP_UPDATE.
void StartUpdateCheck(bool manual) {
  if (g_updateBusy.exchange(true)) return;
  std::thread([manual] {
    const update::Result r = update::Check(wide_to_utf8(kVersion));
    auto *p = new std::pair<update::Result, bool>(r, manual);
    if (!PostMessageW(g_hwnd, WM_APP_UPDATE, 0, reinterpret_cast<LPARAM>(p))) {
      delete p;
      g_updateBusy = false;
    }
  }).detach();
}

// ---------- Janela normal x sobreposição ----------

void SetOverlay(bool on) {
  if (on == g_overlay && IsWindowVisible(g_hwnd)) return;
  if (on) {
    HWND fg = GetForegroundWindow();
    if (fg && fg != g_hwnd) g_returnFocus = fg;
    if (!g_overlay && IsWindowVisible(g_hwnd)) GetWindowPlacement(g_hwnd, &g_normalPlacement);

    // ocupa ~64% do monitor do jogo, centralizado um pouco abaixo do meio
    HMONITOR mon = MonitorFromWindow(g_returnFocus ? g_returnFocus : g_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    const RECT &m = mi.rcMonitor;
    const int mw = m.right - m.left, mh = m.bottom - m.top;
    int w = mw * 64 / 100;
    int h = w * 9 / 16;
    if (h > mh * 80 / 100) { h = mh * 80 / 100; w = h * 16 / 9; }
    const int x = m.left + (mw - w) / 2;
    const int y = m.top + (mh - h) * 55 / 100;

    SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN);
    SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    SetForegroundWindow(g_hwnd);
    if (g_uiController) g_uiController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
  } else {
    SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN);
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
    SetWindowPlacement(g_hwnd, &g_normalPlacement);
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
  }
  g_overlay = on;
  LayoutWebViews();
  PostToUi(std::string("{\"type\":\"overlay\",\"on\":") + json::boolean(on) + "}");
}

// Esconde a central e devolve o teclado/mouse para o jogo
void HideToGame() {
  if (g_overlay) {
    ShowWindow(g_hwnd, SW_HIDE);
    SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN);
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_HIDEWINDOW);
    SetWindowPlacement(g_hwnd, &g_normalPlacement);
    ShowWindow(g_hwnd, SW_HIDE);
    g_overlay = false;
    PostToUi(R"({"type":"overlay","on":false})");
  } else {
    ShowWindow(g_hwnd, SW_MINIMIZE);
  }
  if (g_returnFocus && IsWindow(g_returnFocus)) SetForegroundWindow(g_returnFocus);
}

void ToggleOverlay() {
  if (g_overlay && IsWindowVisible(g_hwnd)) HideToGame();
  else SetOverlay(true);
}

void ShowNormalWindow() {
  if (g_overlay) SetOverlay(false);
  ShowWindow(g_hwnd, IsIconic(g_hwnd) ? SW_RESTORE : SW_SHOW);
  SetForegroundWindow(g_hwnd);
}

// ---------- YouTube (site real, numa segunda WebView) ----------

// Equalizador da Central também no YouTube do PC: este script entra em toda página da WebView do YouTube
// e passa o som do vídeo pelos mesmos filtros do equalizador da Central (public/eq.js), com a regulagem
// que a Central manda (window.__centralEq). Se o navegador não liberar o som para o Web Audio, o vídeo
// continua tocando normal (só liga quando o AudioContext está rodando, nunca deixa o vídeo mudo).
constexpr wchar_t kYouTubeEqScript[] = LR"JS((() => {
  if (window.__centralEq) return;
  const F = [31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000];
  const T = [...F.map((f) => ["peaking", f, 1.41]), ["lowshelf", 100], ["highshelf", 8000], ["lowshelf", 90], ["highshelf", 10000], ["highshelf", 2500], ["peaking", 250, 1.0]];
  let cfg = null, ctx = null;
  const chains = new Map();
  // volume da Central sobre esta página (velocidade x voz falando; 1 = normal), depois de tudo
  let vol = 1;
  const apply = (c) => {
    const on = !!(cfg && cfg.on);
    c.f.forEach((n, i) => (n.gain.value = on ? cfg.g[i] || 0 : 0));
    c.pre.gain.value = on ? cfg.pre : 1;
    c.pan.pan.value = on ? cfg.pan : 0;
    c.space.set(on ? cfg.space || 0 : 0);
    c.master.gain.setTargetAtTime(vol, c.master.context.currentTime, 0.3);
  };
  // Som 3D da cabine (o mesmo das rádios, em public/eq.js): alto-falantes virtuais nas portas do painel e
  // no sleeper, eco curto da cabine; a cabeça do motorista no jogo (window.__centralHead) vira o ouvinte
  const SPK = [[0, -0.45, -0.25, -0.75, 1], [1, 1.05, -0.25, -0.8, 1], [0, -0.35, 0.15, 1.25, 0.45], [1, 0.95, 0.15, 1.25, 0.45]];
  let head = [0, 0, 0, 0];
  const space = (ctx) => {
    const input = ctx.createGain(), output = ctx.createGain(), dry = ctx.createGain(), wet = ctx.createGain(), room = ctx.createGain();
    const split = ctx.createChannelSplitter(2), mix = ctx.createGain();
    input.connect(dry).connect(output);
    input.connect(split);
    mix.gain.value = 1.28;
    for (const [ch, x, y, z, gv] of SPK) {
      const g = ctx.createGain(), p = ctx.createPanner();
      g.gain.value = gv;
      p.panningModel = "HRTF"; p.distanceModel = "inverse"; p.refDistance = 1; p.rolloffFactor = 0.6;
      p.positionX.value = x; p.positionY.value = y; p.positionZ.value = z;
      split.connect(g, ch).connect(p).connect(mix);
    }
    mix.connect(wet).connect(output);
    const len = Math.floor(ctx.sampleRate * 0.3), ir = ctx.createBuffer(2, len, ctx.sampleRate);
    for (let k = 0; k < 2; k++) { const d = ir.getChannelData(k); for (let i = 0; i < len; i++) d[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / len, 3.5); }
    const conv = ctx.createConvolver();
    conv.buffer = ir;
    mix.connect(conv).connect(room).connect(output);
    return {
      input, output,
      set(a) { const t = ctx.currentTime; dry.gain.setTargetAtTime(Math.cos(a * Math.PI / 2), t, 0.05); wet.gain.setTargetAtTime(Math.sin(a * Math.PI / 2), t, 0.05); room.gain.setTargetAtTime(a * 0.12, t, 0.05); },
    };
  };
  const listen = () => {
    if (!ctx) return;
    const L = ctx.listener, a = head[0] * 2 * Math.PI, t = ctx.currentTime;
    L.forwardX.setTargetAtTime(-Math.sin(a), t, 0.03); L.forwardY.setTargetAtTime(0, t, 0.03); L.forwardZ.setTargetAtTime(-Math.cos(a), t, 0.03);
    L.positionX.setTargetAtTime(head[1], t, 0.03); L.positionY.setTargetAtTime(head[2], t, 0.03); L.positionZ.setTargetAtTime(head[3], t, 0.03);
  };
  window.__centralHead = (h, x, y, z) => { head = [h, x, y, z]; listen(); };
  // som protegido que o navegador não deixa equalizar: o filtro receberia silêncio. Se isso acontecer,
  // o site fica marcado por 30 min e o equalizador não liga nele (a página recarrega com som). Não é para
  // sempre: um trecho quieto de música (ou o fluxo parado) já tinha desligado o equalizador do Spotify.
  const KEY = "centralEqSemSom";
  let blocked = false;
  try {
    const at = Number(localStorage.getItem(KEY)) || 0;  // quando marcou (a marca antiga, "1", vale como vencida)
    blocked = Date.now() - at < 30 * 60 * 1000;
    if (!blocked) localStorage.removeItem(KEY);
  } catch (e) {}
  const media = new Set();
  // som vindo de outro endereço sem permissão (CORS), como as prévias de 30 s do Apple Music: o navegador
  // entrega só silêncio para o Web Audio. Esse não passa pelo equalizador (senão ficaria mudo).
  const tainted = (v) => {
    const s = v.currentSrc || v.src || "";
    if (!s || /^(blob|data|mediastream):/.test(s)) return false;
    try { return new URL(s, location.href).origin !== location.origin && !v.crossOrigin; } catch (e) { return false; }
  };
  let skipped = 0;
  const hook = (v) => {
    media.add(v);
    // liga no Web Audio se o equalizador estiver ligado, ou se a Central precisa abaixar o volume
    if (blocked || chains.has(v) || !((cfg && cfg.on) || vol < 0.999)) return;
    if (tainted(v)) { skipped++; return; }
    if (!ctx) ctx = new AudioContext();
    if (ctx.state !== "running") { ctx.resume().then(() => hook(v)).catch(() => {}); return; }
    try {
      const src = ctx.createMediaElementSource(v), pre = ctx.createGain(), pan = ctx.createStereoPanner(), lim = ctx.createDynamicsCompressor();
      const f = T.map(([t, fr, q]) => { const n = ctx.createBiquadFilter(); n.type = t; n.frequency.value = fr; if (q) n.Q.value = q; return n; });
      lim.threshold.value = -1; lim.knee.value = 0; lim.ratio.value = 20; lim.attack.value = 0.002; lim.release.value = 0.1;
      let n = src.connect(pre);
      f.forEach((x) => (n = n.connect(x)));
      const sp = space(ctx), master = ctx.createGain();
      n.connect(pan).connect(sp.input);
      sp.output.connect(lim).connect(master).connect(ctx.destination);
      master.gain.value = vol;
      listen();
      const c = { pre, f, pan, space: sp, master };
      chains.set(v, c);
      apply(c);
      // vigia: tocando, com volume, o tempo andando, e o filtro só recebe zero por 12 s seguidos = som protegido
      const an = ctx.createAnalyser();
      src.connect(an);
      const buf = new Float32Array(an.fftSize);
      let quiet = 0, lastT = v.currentTime;
      const t = setInterval(() => {
        const moving = v.currentTime !== lastT;
        lastT = v.currentTime;
        if (v.paused || v.muted || v.volume === 0 || v.readyState < 3 || !moving) { quiet = 0; return; }
        an.getFloatTimeDomainData(buf);
        quiet = buf.some((x) => x !== 0) ? -1e9 : quiet + 1;
        if (quiet < 0) clearInterval(t);
        if (quiet >= 24) {
          clearInterval(t);
          try { localStorage.setItem(KEY, String(Date.now())); localStorage.setItem(KEY + "Src", (v.currentSrc || "").slice(0, 60)); } catch (e) {}
          location.reload();
        }
      }, 500);
    } catch (e) {}
  };
  window.__centralEq = (c) => { cfg = c; chains.forEach(apply); document.querySelectorAll("video, audio").forEach(hook); media.forEach(hook); };
  window.__centralVol = (x) => {
    vol = Math.max(0.05, Math.min(1, +x || 1));
    chains.forEach(apply);
    if (vol < 0.999) { document.querySelectorAll("video, audio").forEach(hook); media.forEach(hook); }
  };
  // a Central pergunta se a página está tocando (o Spotify toca num elemento fora da página)
  window.__centralPlaying = () => [...media].some((v) => !v.paused && !v.ended);
  // registro (logs\youtube.log): o que o equalizador está fazendo nesta página
  window.__centralEqState = () => {
    let left = 0;
    try { left = Math.max(0, Math.round((30 * 60 * 1000 - (Date.now() - (Number(localStorage.getItem(KEY)) || 0))) / 1000)); } catch (e) {}
    let from = "";
    try { from = blocked ? " por=" + (localStorage.getItem(KEY + "Src") || "?") : ""; } catch (e) {}
    return `ligado=${!!(cfg && cfg.on)} marcado=${blocked}${blocked ? `(${left}s)` : ""}${from} filtros=${chains.size} midias=${media.size}` +
      ` fora=${skipped} audio=${ctx ? ctx.state : "-"} tocando=${window.__centralPlaying()}`;
  };
  // posição da música (segundos) no elemento que toca: o Apple Music não mostra o tempo num lugar fixo
  window.__centralPos = () => {
    const v = [...media].find((x) => !x.paused) || [...media].pop();
    return v ? [v.currentTime || 0, isFinite(v.duration) ? v.duration : 0] : null;
  };
  // os comandos de mídia que o site registra no navegador (os mesmos das teclas de mídia): a Central
  // usa para tocar/pausar/passar no Apple Music, que não tem os botões do Spotify
  window.__centralMs = {};
  try {
    const ms = navigator.mediaSession, set = ms.setActionHandler.bind(ms);
    ms.setActionHandler = (a, h) => { window.__centralMs[a] = h; return set(a, h); };
  } catch (e) {}
  window.__centralMedia = (a, val) => {
    const h = window.__centralMs[a], v = [...media].find((x) => !x.paused) || [...media].pop();
    if (a === "playpause") return window.__centralMedia(window.__centralPlaying() ? "pause" : "play");
    if (h) { try { h(a === "seekto" ? { action: a, seekTime: val } : { action: a }); return true; } catch (e) {} }
    if (!v) return false;
    if (a === "play") v.play(); else if (a === "pause") v.pause(); else if (a === "seekto") v.currentTime = val; else return false;
    return true;
  };
  document.addEventListener("play", (e) => e.target instanceof HTMLMediaElement && hook(e.target), true);
  // o Spotify toca num elemento fora da página: pega pelo próprio play()
  const play = HTMLMediaElement.prototype.play;
  HTMLMediaElement.prototype.play = function () { try { hook(this); } catch (e) {} return play.apply(this, arguments); };
})();)JS";

// Propaganda na página do YouTube: esconde os quadros de anúncio (início, lista, lado do vídeo, faixa
// de cima) e aperta "Pular" sozinho quando o anúncio do vídeo deixa pular.
constexpr wchar_t kYouTubeAdScript[] = LR"JS((() => {
  if (window.__centralAds) return;
  window.__centralAds = true;
  const css = `ytd-ad-slot-renderer, ytd-in-feed-ad-layout-renderer, ytd-banner-promo-renderer, ytd-statement-banner-renderer,
    ytd-display-ad-renderer, ytd-promoted-sparkles-web-renderer, ytd-promoted-video-renderer, ytd-compact-promoted-video-renderer,
    ytd-action-companion-ad-renderer, ytd-player-legacy-desktop-watch-ads-renderer, ytd-engagement-panel-section-list-renderer[target-id="engagement-panel-ads"],
    #masthead-ad, #player-ads, #panels > ytd-ads-engagement-panel-content-renderer, ytm-promoted-sparkles-web-renderer,
    ytd-rich-item-renderer:has(> #content > ytd-ad-slot-renderer), .ytd-mealbar-promo-renderer, ytd-mealbar-promo-renderer,
    tp-yt-paper-dialog:has(ytd-mealbar-promo-renderer) { display: none !important; }`;
  const addCss = () => {
    if (document.getElementById("central-ads") || !document.documentElement) return;
    const s = document.createElement("style");
    s.id = "central-ads";
    s.textContent = css;
    (document.head || document.documentElement).appendChild(s);
  };
  const skip = () => {
    addCss();
    const b = document.querySelector(".ytp-skip-ad-button, .ytp-ad-skip-button, .ytp-ad-skip-button-modern, .ytp-ad-skip-button-slot button");
    if (b && b.offsetParent) b.click();
    const close = document.querySelector(".ytp-ad-overlay-close-button");
    if (close) close.click();
  };
  addCss();
  setInterval(skip, 500);
})();)JS";

// regulagem do equalizador vinda da Central (JSON com só números, true/false, colchetes e chaves)
std::string g_eqJson;


// volume da música da Central nas páginas (Spotify/Apple Music/YouTube): velocidade x voz falando
float g_pageSpeed = 1.0f, g_pageDuck = 1.0f;
void SendPageVolume() {
  char js[96];
  sprintf_s(js, "window.__centralVol && window.__centralVol(%.3f)", g_pageSpeed * g_pageDuck);
  const std::wstring w = utf8_to_wide(js);
  if (g_yt) g_yt->ExecuteScript(w.c_str(), nullptr);
  if (g_sp) g_sp->ExecuteScript(w.c_str(), nullptr);
}

void SendEqToYouTube() {
  if (!g_eqJson.empty()) {
    const std::wstring js = L"window.__centralEq && window.__centralEq(" + utf8_to_wide(g_eqJson) + L")";
    if (g_yt) g_yt->ExecuteScript(js.c_str(), nullptr);
    if (g_sp) g_sp->ExecuteScript(js.c_str(), nullptr);
  }
  SendPageVolume();  // página nova (ou recarregada): também o volume
}

// host de um endereço https (minúsculo, sem usuário nem porta) e o caminho
bool SplitHttps(const wchar_t *uri, std::wstring &host, std::wstring &path) {
  if (!uri) return false;
  std::wstring u = uri;
  for (auto &c : u) c = static_cast<wchar_t>(towlower(c));
  if (u.rfind(L"https://", 0) != 0) return false;
  const size_t start = 8, end = u.find_first_of(L"/?#", start);
  host = u.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
  if (const size_t at = host.rfind(L'@'); at != std::wstring::npos) host = host.substr(at + 1);
  if (const size_t colon = host.find(L':'); colon != std::wstring::npos) host = host.substr(0, colon);
  path = end == std::wstring::npos ? L"" : u.substr(end);
  return true;
}
bool HostIs(const std::wstring &host, const wchar_t *d) {
  const std::wstring dom = d;
  return host == dom || (host.size() > dom.size() && host.compare(host.size() - dom.size() - 1, std::wstring::npos, L"." + dom) == 0);
}

// A tela do YouTube só abre páginas do próprio YouTube e o login do Google. Clique em propaganda
// (googleadservices, doubleclick, google.com/aclk, /pagead) e sites de fora não abrem: antes eles
// tomavam o lugar do vídeo.
bool YouTubeAllowed(const wchar_t *uri) {
  if (!uri) return false;
  std::wstring u = uri;
  for (auto &c : u) c = static_cast<wchar_t>(towlower(c));
  if (u.rfind(L"https://", 0) != 0) return u.rfind(L"about:", 0) == 0;
  const size_t start = 8, end = u.find_first_of(L"/?#", start);
  std::wstring host = u.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
  if (const size_t at = host.rfind(L'@'); at != std::wstring::npos) host = host.substr(at + 1);  // user@host
  if (const size_t colon = host.find(L':'); colon != std::wstring::npos) host = host.substr(0, colon);
  const std::wstring path = end == std::wstring::npos ? L"" : u.substr(end);
  if (path.rfind(L"/pagead", 0) == 0 || path.rfind(L"/aclk", 0) == 0 || path.rfind(L"/api/stats/ads", 0) == 0) return false;
  auto is = [&](const wchar_t *d) {
    const std::wstring dom = d;
    return host == dom || (host.size() > dom.size() && host.compare(host.size() - dom.size() - 1, std::wstring::npos, L"." + dom) == 0);
  };
  return is(L"youtube.com") || is(L"youtu.be") || host == L"accounts.google.com" || host == L"accounts.google.com.br" ||
         host == L"consent.google.com" || host == L"myaccount.google.com" || (host == L"www.google.com" && path.rfind(L"/accounts", 0) == 0);
}

void CreateYouTube() {
  if (g_ytController || g_ytCreating || !g_env) return;
  g_ytCreating = true;
  if (!g_ytHost) {
    g_ytHost = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0, g_hwnd, nullptr, g_instance, nullptr);
  }
  g_env->CreateCoreWebView2Controller(g_ytHost, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
      [](HRESULT hr, ICoreWebView2Controller *controller) -> HRESULT {
        g_ytCreating = false;
        if (FAILED(hr) || !controller) return S_OK;
        g_ytController = controller;
        g_ytController->get_CoreWebView2(&g_yt);
        ComPtr<ICoreWebView2Settings> settings;
        g_yt->get_Settings(&settings);
        settings->put_AreDefaultContextMenusEnabled(TRUE);
        settings->put_IsStatusBarEnabled(FALSE);
        // links que abririam outra janela: os do YouTube ficam na mesma tela, o resto (propaganda) é ignorado
        g_yt->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2 *sender, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
              LPWSTR uri = nullptr;
              args->get_Uri(&uri);
              args->put_Handled(TRUE);
              if (uri) {
                if (YouTubeAllowed(uri)) sender->Navigate(uri);
                CoTaskMemFree(uri);
              }
              return S_OK;
            }).Get(), nullptr);
        // a página não sai do YouTube sozinha (redirecionamento de propaganda, clique em anúncio)
        g_yt->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
              LPWSTR uri = nullptr;
              args->get_Uri(&uri);
              if (!YouTubeAllowed(uri)) args->put_Cancel(TRUE);
              if (uri) CoTaskMemFree(uri);
              return S_OK;
            }).Get(), nullptr);
        g_yt->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [](ICoreWebView2 *sender, IUnknown *) -> HRESULT {
              LPWSTR title = nullptr;
              sender->get_DocumentTitle(&title);
              if (title) {
                PostToUi("{\"type\":\"youtube\",\"title\":" + json::str(wide_to_utf8(title)) + "}");
                CoTaskMemFree(title);
              }
              return S_OK;
            }).Get(), nullptr);
        // equalizador da Central no som dos vídeos (veja kYouTubeEqScript); a regulagem vai a cada página
        g_yt->AddScriptToExecuteOnDocumentCreated(kYouTubeEqScript, nullptr);
        g_yt->AddScriptToExecuteOnDocumentCreated(kYouTubeAdScript, nullptr);
        // servidores só de propaganda (quadros de anúncio, cliques): a página recebe "bloqueado"
        for (const wchar_t *f : {L"*://*.doubleclick.net/*", L"*://*.googlesyndication.com/*", L"*://*.googleadservices.com/*",
                                 L"*://*.googletagservices.com/*", L"*://*.adservice.google.com/*"})
          g_yt->AddWebResourceRequestedFilter(f, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        g_yt->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
              ComPtr<ICoreWebView2WebResourceResponse> resp;
              if (g_env && SUCCEEDED(g_env->CreateWebResourceResponse(nullptr, 403, L"Blocked", L"", &resp))) args->put_Response(resp.Get());
              return S_OK;
            }).Get(), nullptr);
        g_yt->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
              SendEqToYouTube();
              return S_OK;
            }).Get(), nullptr);
        g_yt->Navigate(kYouTubeHome);
        // vídeo para a cabine: quadros prontos do navegador, até ~30-60 por segundo
        g_ytCast.Start(g_yt.Get(), L"jpeg", 80, kYtW, kYtH, [](IStream *jpeg) {
          if (g_ytWanted && !g_spWanted && g_cabin.Running()) PublishYouTubeFrame(jpeg);
        });
        LayoutWebViews();
        return S_OK;
      }).Get());
}

void YouTubeNav(const std::string &action, double value) {
  if (!g_yt) return;
  // o vídeo principal da página (o maior que está aparecendo)
  const std::wstring video = L"[...document.querySelectorAll('video')].sort((a,b)=>b.offsetWidth-a.offsetWidth)[0]";
  if (action == "back") g_yt->GoBack();
  else if (action == "forward") g_yt->GoForward();
  else if (action == "reload") g_yt->Reload();
  else if (action == "home") g_yt->Navigate(kYouTubeHome);
  else if (action == "pause") g_yt->ExecuteScript(L"document.querySelectorAll('video').forEach(v=>v.pause())", nullptr);
  else if (action == "toggle") g_yt->ExecuteScript((L"(v=>v&&(v.paused?v.play():v.pause()))(" + video + L")").c_str(), nullptr);
  else if (action == "seek" && std::isfinite(value))  // segundos para frente (+) ou para trás (-)
    g_yt->ExecuteScript((L"(v=>v&&(v.currentTime=Math.max(0,v.currentTime+(" + std::to_wstring(value) + L"))))(" + video + L")").c_str(), nullptr);
  else if (action == "seekTo" && value >= 0 && value <= 1)  // ponto do vídeo (0 a 1)
    g_yt->ExecuteScript((L"(v=>v&&v.duration&&(v.currentTime=v.duration*" + std::to_wstring(value) + L"))(" + video + L")").c_str(), nullptr);
  else if (action == "next") g_yt->ExecuteScript(L"(b=>b&&b.click())(document.querySelector('.ytp-next-button'))", nullptr);
  else if (action == "cc") g_yt->ExecuteScript(L"(b=>b&&b.click())(document.querySelector('.ytp-subtitles-button'))", nullptr);
}

// Estado do vídeo para os botões da Central: tocando ou pausado, tempo, se tem legenda
void SendYouTubeState() {
  static ULONGLONG at = 0;
  const ULONGLONG now = GetTickCount64();
  if (!g_yt || now - at < 700) return;
  at = now;
  g_yt->ExecuteScript(
      L"(() => { const v = [...document.querySelectorAll('video')].sort((a,b)=>b.offsetWidth-a.offsetWidth)[0];"
      L" const cc = document.querySelector('.ytp-subtitles-button');"
      L" return { watch: location.pathname === '/watch' || location.pathname.startsWith('/shorts'),"
      L" paused: !v || v.paused, t: v ? v.currentTime : 0, d: v && isFinite(v.duration) ? v.duration : 0,"
      L" cc: !!cc && cc.style.display !== 'none', ccOn: !!cc && cc.getAttribute('aria-pressed') === 'true',"
      L" next: !!document.querySelector('.ytp-next-button') }; })()",
      Callback<ICoreWebView2ExecuteScriptCompletedHandler>([](HRESULT hr, LPCWSTR result) -> HRESULT {
        if (SUCCEEDED(hr) && result && wcscmp(result, L"null") != 0) PostToUi("{\"type\":\"ytState\",\"s\":" + wide_to_utf8(result) + "}");
        return S_OK;
      }).Get());
}

void YouTubeOpen(const std::wstring &url) {
  // só endereços do YouTube
  if (url.rfind(L"https://www.youtube.com/", 0) == 0 || url.rfind(L"https://m.youtube.com/", 0) == 0 ||
      url.rfind(L"https://youtu.be/", 0) == 0 || url.rfind(L"https://music.youtube.com/", 0) == 0 ||
      url.rfind(L"https://accounts.google.com/ServiceLogin", 0) == 0) {
    if (g_yt) g_yt->Navigate(url.c_str());
  }
}

// ---------- Spotify (site real open.spotify.com, numa terceira WebView) ----------
// Igual ao YouTube: a interface manda onde desenhar (#spw-host) e a janela fica por cima. O login é na
// página oficial do Spotify; a Central não lê nada do que é digitado nela.
constexpr wchar_t kSpotifyHome[] = L"https://open.spotify.com/";
// A mesma janela também abre o Apple Music de verdade (site oficial music.apple.com, login na página da
// Apple). A pessoa escolhe qual na aba (a Central guarda a escolha e manda em "spotifyWeb").
constexpr wchar_t kAppleMusicHome[] = L"https://music.apple.com/";
const wchar_t *SpHome() { return g_spApple ? kAppleMusicHome : kSpotifyHome; }
std::wstring g_spPending;  // música pedida antes de a janela do Spotify existir: abre nela ao criar

// login com Google, Facebook ou Apple (pelo próprio Spotify) abre na janelinha deles; o login da Apple
// (do Apple Music) também
bool SpotifyLoginHost(const std::wstring &host) {
  return host == L"accounts.google.com" || HostIs(host, L"facebook.com") || HostIs(host, L"apple.com");
}
bool SpotifyAllowed(const wchar_t *uri) {
  std::wstring host, path;
  if (!SplitHttps(uri, host, path)) return uri && wcsncmp(uri, L"about:", 6) == 0;
  return HostIs(host, L"spotify.com") || SpotifyLoginHost(host);
}

void CreateSpotify() {
  if (g_spController || g_spCreating || !g_env) return;
  g_spCreating = true;
  if (!g_spHost)
    g_spHost = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0, g_hwnd, nullptr, g_instance, nullptr);
  g_env->CreateCoreWebView2Controller(g_spHost, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
      [](HRESULT hr, ICoreWebView2Controller *controller) -> HRESULT {
        g_spCreating = false;
        if (FAILED(hr) || !controller) return S_OK;
        g_spController = controller;
        g_spController->get_CoreWebView2(&g_sp);
        ComPtr<ICoreWebView2Settings> settings;
        g_sp->get_Settings(&settings);
        settings->put_IsStatusBarEnabled(FALSE);
        // janelas novas: login do Google/Facebook/Apple abre na janelinha normal; link do Spotify fica na
        // mesma tela; o resto não abre
        g_sp->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2 *sender, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
              LPWSTR uri = nullptr;
              args->get_Uri(&uri);
              std::wstring host, path;
              const bool https = SplitHttps(uri, host, path);
              // link do próprio site (Spotify, ou music.apple.com) fica na mesma tela; login abre a janelinha
              const bool site = https && (HostIs(host, L"spotify.com") || host == L"music.apple.com");
              if (site || !(https && SpotifyLoginHost(host))) {
                args->put_Handled(TRUE);
                if (site) sender->Navigate(uri);
              }
              if (uri) CoTaskMemFree(uri);
              return S_OK;
            }).Get(), nullptr);
        g_sp->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
              LPWSTR uri = nullptr;
              args->get_Uri(&uri);
              if (!SpotifyAllowed(uri)) args->put_Cancel(TRUE);
              if (uri) CoTaskMemFree(uri);
              return S_OK;
            }).Get(), nullptr);
        g_sp->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [](ICoreWebView2 *sender, IUnknown *) -> HRESULT {
              LPWSTR title = nullptr;
              sender->get_DocumentTitle(&title);
              if (title) {
                PostToUi("{\"type\":\"spotifyWeb\",\"title\":" + json::str(wide_to_utf8(title)) + "}");
                CoTaskMemFree(title);
              }
              return S_OK;
            }).Get(), nullptr);
        g_sp->AddScriptToExecuteOnDocumentCreated(kYouTubeEqScript, nullptr);
        g_sp->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
              SendEqToYouTube();
              PostToUi("{\"type\":\"spotifyWeb\",\"loaded\":true}");
              return S_OK;
            }).Get(), nullptr);
        g_sp->Navigate(g_spPending.empty() ? SpHome() : g_spPending.c_str());
        g_spPending.clear();
        // a página do Spotify para a cabine, pela mesma imagem que o YouTube usa
        g_spCast.Start(g_sp.Get(), L"jpeg", 80, kYtW, kYtH, [](IStream *jpeg) {
          if (g_spWanted && g_cabin.Running()) PublishYouTubeFrame(jpeg);
        });
        LayoutWebViews();
        return S_OK;
      }).Get());
}

// botões da Central: voltar, início, buscar, recarregar; e o teclado da tela digitando na página
// teclado na página de um site (Spotify ou YouTube): texto no campo ativo, teclas especiais, sair do campo
bool PageKey(ICoreWebView2 *view, const std::string &action, const std::string &text) {
  if (!view) return false;
  if (action == "blur") {
    // Esc: sai do campo da página (o teclado do PC volta para o caminhão)
    view->ExecuteScript(L"document.activeElement && document.activeElement.blur()", nullptr);
  } else if (action == "type" && !text.empty() && text.size() <= 64) {
    view->CallDevToolsProtocolMethod(L"Input.insertText", utf8_to_wide("{\"text\":" + json::str(text) + "}").c_str(), nullptr);
  } else if (action == "key" && (text == "Backspace" || text == "Enter" || text == "Tab")) {
    const std::wstring code = text == "Backspace" ? L"8" : text == "Enter" ? L"13" : L"9";
    const std::wstring k = utf8_to_wide(text);
    const std::wstring extra = text == "Enter" ? L",\"text\":\"\r\"" : L"";
    view->CallDevToolsProtocolMethod(L"Input.dispatchKeyEvent",
        (L"{\"type\":\"keyDown\",\"key\":\"" + k + L"\",\"code\":\"" + k + L"\",\"windowsVirtualKeyCode\":" + code + extra + L"}").c_str(), nullptr);
    view->CallDevToolsProtocolMethod(L"Input.dispatchKeyEvent",
        (L"{\"type\":\"keyUp\",\"key\":\"" + k + L"\",\"code\":\"" + k + L"\",\"windowsVirtualKeyCode\":" + code + L"}").c_str(), nullptr);
  } else {
    return false;
  }
  return true;
}

void SpotifyNav(const std::string &action, const std::string &text) {
  if (!g_sp && action == "open") {
    // a janela ainda não existe: guarda e abre quando ela for criada (a aba Spotify vai pedir)
    std::wstring host, path;
    const std::wstring url = utf8_to_wide(text);
    if (SplitHttps(url.c_str(), host, path) && host == L"open.spotify.com" && url.size() < 200) {
      g_spPending = url;
      g_spApple = false;
    }
    return;
  }
  if (!g_sp) return;
  if (PageKey(g_sp.Get(), action, text)) return;
  if (action == "back") g_sp->GoBack();
  else if (action == "forward") g_sp->GoForward();
  else if (action == "home") g_sp->Navigate(SpHome());
  else if (action == "reload") g_sp->Reload();
  else if (action == "open") {
    // uma música/playlist do Spotify (vinda da aba de playlists): só endereços do próprio site
    const std::wstring url = utf8_to_wide(text);
    std::wstring host, path;
    if (SplitHttps(url.c_str(), host, path) && host == L"open.spotify.com" && url.size() < 200) {
      if (g_spApple) {
        g_spApple = false;
        g_spWebActive = false;
        g_lastSpWebJson.clear();
      }
      g_sp->Navigate(url.c_str());
    }
  } else if (action == "search") {
    // busca do próprio site: open.spotify.com/search/<texto> ou music.apple.com/search?term=<texto>
    std::wstring q;
    for (unsigned char c : text) {
      if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') q += static_cast<wchar_t>(c);
      else { wchar_t b[4]; swprintf_s(b, L"%%%02X", c); q += b; }
    }
    if (g_spApple) g_sp->Navigate((std::wstring(kAppleMusicHome) + L"search" + (q.empty() ? L"" : L"?term=" + q)).c_str());
    else g_sp->Navigate((std::wstring(kSpotifyHome) + L"search" + (q.empty() ? L"" : L"/" + q)).c_str());
  }
}

// ---------- "Tocando" da Central controlando o Spotify da Central ----------
// O Spotify do site não aparece nos controles de mídia do Windows (de onde a aba "Tocando" lê a música).
// Então o app lê a música da própria página e manda no mesmo formato; e, enquanto ele é quem toca,
// os botões da Central apertam os botões do player do site.

constexpr wchar_t kSpotifyStateScript[] = LR"JS((() => {
  const m = navigator.mediaSession && navigator.mediaSession.metadata;
  if (!m || !m.title) return null;
  const q = (s) => document.querySelector(s);
  const secs = (s) => { const e = q(s); if (!e) return -1; const p = e.textContent.trim().split(":").map(Number); return p.some(isNaN) ? -1 : p.reduce((a, b) => a * 60 + b, 0); };
  const on = (s) => { const e = q(s); return !!e && e.getAttribute("aria-checked") === "true"; };
  const rp = q('[data-testid="control-button-repeat"]');
  // aleatório: não tem data-testid, é o primeiro botão do grupo do play; ligado = "Desativar..."
  let box = q('[data-testid="control-button-playpause"]');
  for (let i = 0; i < 3 && box; i++) box = box.parentElement;
  const sh = q('[data-testid="control-button-shuffle"]') || (box && [...box.querySelectorAll("button")].find((b) => !b.dataset.testid));
  const art = (m.artwork || []).slice().sort((a, b) => parseInt(b.sizes) - parseInt(a.sizes))[0];
  // tempo: o do Spotify (texto do player); sem ele (Apple Music), o do elemento que toca
  const pos = window.__centralPos ? window.__centralPos() : null;
  const p0 = secs('[data-testid="playback-position"]'), d0 = secs('[data-testid="playback-duration"]');
  return {
    title: m.title, artist: m.artist || "", album: m.album || "",
    playing: window.__centralPlaying ? window.__centralPlaying() : navigator.mediaSession.playbackState === "playing",
    position: Math.round(p0 >= 0 ? p0 : pos ? pos[0] : 0), duration: Math.round(d0 >= 0 ? d0 : pos ? pos[1] : 0),
    shuffle: !!sh && (sh.getAttribute("aria-checked") === "true" || /desativar|disable/i.test(sh.getAttribute("aria-label") || "")),
    repeat: !rp ? 0 : rp.getAttribute("aria-checked") === "mixed" ? 1 : rp.getAttribute("aria-checked") === "true" ? 2 : 0,
    thumb: art && /^https:\/\//.test(art.src) ? art.src : "",
  };
})())JS";

void PollSpotifyWeb() {
  static ULONGLONG at = 0;
  const ULONGLONG now = GetTickCount64();
  if (!g_sp || now - at < 700) return;
  at = now;
  g_sp->ExecuteScript(kSpotifyStateScript, Callback<ICoreWebView2ExecuteScriptCompletedHandler>([](HRESULT hr, LPCWSTR result) -> HRESULT {
    const std::string r = SUCCEEDED(hr) && result ? wide_to_utf8(result) : "null";
    // pausado aqui e outro app tocando pelo Windows (o Spotify do PC, por ex.): vale o outro
    const bool otherPlaying = r.find("\"playing\":true") == std::string::npos &&
                              g_lastSmtcJson.find("\"playing\":true") != std::string::npos;
    if (r == "null" || r.size() < 10 || r.front() != '{' || otherPlaying) {
      if (g_spWebActive) {  // o site parou de ter música: volta o que o Windows diz
        g_spWebActive = false;
        g_lastSpWebJson.clear();
        PostToUi(g_lastSmtcJson.empty() ? R"({"type":"media","active":false})" : g_lastSmtcJson);
      }
      return S_OK;
    }
    g_spWebActive = true;
    // mesmo formato dos controles do Windows (media_session.cpp); aleatório/repetir sempre dá para mudar
    // Apple Music: sem aleatório/repetir pela Central (só os botões do próprio site)
    const std::string j = g_spApple ? "{\"type\":\"media\",\"active\":true,\"app\":\"Apple Music\",\"canShuffle\":false,\"canRepeat\":false," + r.substr(1)
                                    : "{\"type\":\"media\",\"active\":true,\"app\":\"Spotify\",\"canShuffle\":true,\"canRepeat\":true," + r.substr(1);
    if (j != g_lastSpWebJson) {
      g_lastSpWebJson = j;
      PostToUi(j);
    }
    return S_OK;
  }).Get());
}

// botões da Central -> botões do player do site
bool SpotifyWebCommand(const std::string &action, double value) {
  if (!g_sp || !g_spWebActive) return false;
  // Apple Music: pelos comandos de mídia que o próprio site registrou (as teclas de mídia)
  if (g_spApple) {
    const wchar_t *a = action == "playpause" ? L"playpause" : action == "next" ? L"nexttrack" : action == "previous" ? L"previoustrack"
                     : action == "seek" && std::isfinite(value) && value >= 0 ? L"seekto" : nullptr;
    if (!a) return false;
    g_sp->ExecuteScript((std::wstring(L"window.__centralMedia && window.__centralMedia('") + a + L"', " +
                         std::to_wstring(std::isfinite(value) ? value : 0) + L")").c_str(), nullptr);
    g_lastSpWebJson.clear();
    return true;
  }
  const wchar_t *id = action == "playpause" ? L"control-button-playpause"
                      : action == "next"    ? L"control-button-skip-forward"
                      : action == "previous" ? L"control-button-skip-back"
                      : action == "repeat"  ? L"control-button-repeat" : nullptr;
  if (action == "shuffle") {
    g_sp->ExecuteScript(L"(() => { let box = document.querySelector('[data-testid=\"control-button-playpause\"]');"
                        L" for (let i = 0; i < 3 && box; i++) box = box.parentElement;"
                        L" const b = document.querySelector('[data-testid=\"control-button-shuffle\"]') || (box && [...box.querySelectorAll('button')].find((x) => !x.dataset.testid));"
                        L" if (b) b.click(); })()", nullptr);
  } else if (id) {
    g_sp->ExecuteScript((std::wstring(L"(b => b && b.click())(document.querySelector('[data-testid=\"") + id + L"\"]'))").c_str(), nullptr);
  } else if (action == "seek" && std::isfinite(value) && value >= 0) {
    // barra de progresso do site (input range em milissegundos)
    g_sp->ExecuteScript((L"(() => { const i = document.querySelector('[data-testid=\"playback-progressbar\"] input[type=range]'); if (!i) return;"
                         L" const v = Math.min(+i.max, " + std::to_wstring(value) + L" * (+i.max > 3600 ? 1000 : 1));"
                         L" Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(i, v);"
                         L" i.dispatchEvent(new Event('input', { bubbles: true })); i.dispatchEvent(new Event('change', { bubbles: true })); })()").c_str(), nullptr);
  } else {
    return false;
  }
  g_lastSpWebJson.clear();  // manda o estado novo logo
  return true;
}

// Tem um campo de texto ativo na página do Spotify (busca, e-mail, senha)? A cabine usa isso para
// pegar o teclado do PC só enquanto o campo está ativo (como já faz com os campos da Central).
void SendPageFocus(ICoreWebView2 *view, int site) {  // site: 0 = Spotify, 1 = YouTube
  static ULONGLONG at[2] = {};
  static int last[2] = {-1, -1}, repeat[2] = {};
  const ULONGLONG now = GetTickCount64();
  if (!view || now - at[site] < 300) return;
  at[site] = now;
  view->ExecuteScript(
      L"(() => { const e = document.activeElement; if (!e) return false; if (e.isContentEditable) return true;"
      L" return (e.tagName === 'INPUT' && !/^(checkbox|radio|button|submit|range|hidden|file|color)$/.test(e.type)) || e.tagName === 'TEXTAREA'; })()",
      Callback<ICoreWebView2ExecuteScriptCompletedHandler>([site](HRESULT hr, LPCWSTR result) -> HRESULT {
        const int on = SUCCEEDED(hr) && result && wcscmp(result, L"true") == 0 ? 1 : 0;
        // manda sempre que muda e, de vez em quando, de novo (a cabine pode ter recarregado)
        if (on == last[site] && ++repeat[site] < 10) return S_OK;
        repeat[site] = 0;
        last[site] = on;
        const std::string msg = std::string("{\"type\":\"") + (site ? "ytFocus" : "spwFocus") + "\",\"on\":" + (on ? "true" : "false") + "}";
        PostToUi(msg);
        g_cabin.Post(utf8_to_wide(msg));
        return S_OK;
      }).Get());
}

// ---------- Login do Spotify ----------
// Janela própria com a página oficial de login do Spotify (a pessoa digita a senha lá, a Central nunca vê).
// Quando o Spotify volta para o endereço de retorno, a janela pega o código, fecha e entrega para a interface,
// que troca o código pelo acesso (PKCE, sem senha de app).
const wchar_t kSpRedirect[] = L"http://127.0.0.1:8090/spotify-callback";
HWND g_spLogin = nullptr;
ComPtr<ICoreWebView2Controller> g_spLoginCtl;

LRESULT CALLBACK SpLoginProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_SIZE && g_spLoginCtl) {
    RECT r;
    GetClientRect(hwnd, &r);
    g_spLoginCtl->put_Bounds(r);
  } else if (msg == WM_DESTROY) {
    if (g_spLoginCtl) g_spLoginCtl->Close();
    g_spLoginCtl.Reset();
    if (g_spLogin == hwnd) g_spLogin = nullptr;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

void SpotifyLogin(const std::wstring &url) {
  if (!g_env || url.rfind(L"https://accounts.spotify.com/authorize?", 0) != 0) return;
  if (g_spLogin) DestroyWindow(g_spLogin);
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = SpLoginProc;
    wc.hInstance = g_instance;
    wc.lpszClassName = L"CentralATSSpotifyLogin";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(18, 18, 18));
    wc.hIcon = LoadIcon(g_instance, MAKEINTRESOURCE(1));
    RegisterClassExW(&wc);
    registered = true;
  }
  // no meio da janela da Central
  RECT pr = {0, 0, 1280, 800};
  if (g_hwnd) GetWindowRect(g_hwnd, &pr);
  const int w = 520, h = 760;
  const HWND hwnd = CreateWindowExW(0, L"CentralATSSpotifyLogin", L"Entrar no Spotify - Central de Cabine", WS_OVERLAPPEDWINDOW,
                                    (pr.left + pr.right - w) / 2, (std::max)(0L, (pr.top + pr.bottom - h) / 2), w, h, g_hwnd, nullptr,
                                    g_instance, nullptr);
  if (!hwnd) return;
  g_spLogin = hwnd;
  ShowWindow(hwnd, SW_SHOW);
  SetForegroundWindow(hwnd);
  g_env->CreateCoreWebView2Controller(hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
      [hwnd, url](HRESULT hr, ICoreWebView2Controller *controller) -> HRESULT {
        if (FAILED(hr) || !controller || g_spLogin != hwnd) return S_OK;
        g_spLoginCtl = controller;
        RECT r;
        GetClientRect(hwnd, &r);
        controller->put_Bounds(r);
        ComPtr<ICoreWebView2> view;
        controller->get_CoreWebView2(&view);
        view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [hwnd](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
              LPWSTR raw = nullptr;
              args->get_Uri(&raw);
              const std::wstring uri = raw ? raw : L"";
              if (raw) CoTaskMemFree(raw);
              if (uri.rfind(kSpRedirect, 0) == 0) {
                args->put_Cancel(TRUE);
                // só para a central principal (o código não vai para a tela da cabine)
                if (g_ui) g_ui->PostWebMessageAsJson(utf8_to_wide("{\"type\":\"spotifyAuth\",\"url\":" + json::str(wide_to_utf8(uri)) + "}").c_str());
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
              }
              return S_OK;
            }).Get(), nullptr);
        view->Navigate(url.c_str());
        return S_OK;
      }).Get());
}

// Tudo que roda de tempos em tempos, cada um no seu ritmo (chamado pelos timers e pela batida)
std::atomic<bool> g_tickPending{false};
std::atomic<bool> g_tickerStop{false};
std::atomic<int> g_aaInterval{33};  // 33 ms = 30 quadros; 16 ms = 60
// Som 3D da cabine: para onde o motorista olha no jogo (o plugin publica a cabeça). Manda para as
// páginas que tocam (rádios na central, Spotify/Apple Music, YouTube) só quando muda de verdade.
void PollHead() {
  static HANDLE map = nullptr;
  static const CentralAtsHead *head = nullptr;
  static ULONGLONG lastTry = 0;
  static float last[4] = {1e9f, 0, 0, 0};
  if (!head) {
    const ULONGLONG now = GetTickCount64();
    if (now - lastTry < 3000) return;
    lastTry = now;
    map = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_ATS_HEAD_SHM_NAME);
    if (!map) return;
    head = static_cast<const CentralAtsHead *>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(CentralAtsHead)));
    if (!head) { CloseHandle(map); map = nullptr; return; }
  }
  CentralAtsHead h;
  for (int i = 0; i < 3; ++i) {
    const uint32_t s0 = head->seq;
    if (s0 & 1) continue;
    MemoryBarrier();
    h = *head;
    MemoryBarrier();
    if (head->seq == s0) break;
  }
  if (!h.valid || GetTickCount64() - h.updatedTick > 2000) return;
  // menos de ~0,7° e 1 cm: não manda (nada de mensagens à toa)
  if (std::fabs(h.heading - last[0]) < 0.002f && std::fabs(h.x - last[1]) < 0.01f && std::fabs(h.y - last[2]) < 0.01f &&
      std::fabs(h.z - last[3]) < 0.01f)
    return;
  last[0] = h.heading; last[1] = h.x; last[2] = h.y; last[3] = h.z;
  char js[160];
  sprintf_s(js, "%.4f,%.3f,%.3f,%.3f", h.heading, h.x, h.y, h.z);
  const std::string args = js;
  // só a central principal toca as rádios (a da cabine não tem som)
  if (g_ui) {
    char m[200];
    sprintf_s(m, "{\"type\":\"head\",\"h\":%.4f,\"x\":%.3f,\"y\":%.3f,\"z\":%.3f}", h.heading, h.x, h.y, h.z);
    g_ui->PostWebMessageAsJson(utf8_to_wide(m).c_str());
  }
  const std::wstring call = L"window.__centralHead && window.__centralHead(" + utf8_to_wide(args) + L")";
  if (g_yt) g_yt->ExecuteScript(call.c_str(), nullptr);
  if (g_sp) g_sp->ExecuteScript(call.c_str(), nullptr);
}

void RunPeriodic() {
  static ULONGLONG lastAa = 0, lastYt = 0, lastCab = 0, lastTel = 0;
  const ULONGLONG now = GetTickCount64();
  if (now - lastYt >= 33) {
    lastYt = now;
    PollHead();
    CaptureYouTubeForCabin();
    if (g_ytWanted) SendYouTubeState();  // botões do vídeo (tocar/pausar, tempo)
    PollSpotifyWeb();  // música do Spotify da Central para a aba "Tocando"
    // campo ativo no Spotify / YouTube: a cabine pega o teclado do PC para ele
    if (g_cabin.Running()) {
      if (g_spWanted) SendPageFocus(g_sp.Get(), 0);
      else if (g_ytWanted) SendPageFocus(g_yt.Get(), 1);
    }
  }
  if (now - lastAa >= static_cast<ULONGLONG>(g_aaInterval.load())) {
    lastAa = now;
    if (g_aa) g_aa->Tick();
  }
  if (now - lastCab >= 33) {
    lastCab = now;
    g_cabin.Tick();
    g_gameOverlay.Tick();
    g_cabin2.Tick();
  }
  // versão nova: uma consulta por execução, alguns segundos depois de abrir (a janela já está pronta)
  if (!g_updateAutoStarted && g_startedTick && now - g_startedTick > 12000) {
    g_updateAutoStarted = true;
    StartUpdateCheck(false);
  }
  if (now - lastTel >= 100) {
    lastTel = now;
    g_duck.Tick();
    CloseWithGame();
    ForwardCabinInput();
        PollGameMap();
    PollMapGen();
    PollScreen2();
    PollAutoOrient();
    PollJoysticks();
    if (g_ui) {
      std::string t = g_telemetry.ReadJson();
      if (t != g_lastTelemetry) {
        g_lastTelemetry = t;
        if (g_lan.Running()) g_lan.SetTelemetry(t);
        PostToUi("{\"type\":\"telemetry\",\"data\":" + t + "}");
      }
    }
  }
}

void CloseWithGame() {
  static ULONGLONG lastCheck = 0, goneSince = 0;
  if (!g_auto) return;
  const ULONGLONG now = GetTickCount64();
  if (now - lastCheck < 3000) return;
  lastCheck = now;
  if (GameRunning()) {
    goneSince = 0;
  } else if (!goneSince) {
    goneSince = now;
  } else if (now - goneSince > 10000 && !IsWindowVisible(g_hwnd)) {
    DestroyWindow(g_hwnd);  // só se a janela estiver escondida: aberta, quem fecha é o jogador
  }
}

// Botões do volante/controle: cada aperto vai para a interface, que decide o que fazer
// (comando de voz, próxima música, trocar de tela...). Lê pelo winmm, funciona com o jogo em primeiro plano.
void PollJoysticks() {
  static DWORD last[16] = {};
  static bool present[16] = {};
  static ULONGLONG nextScan = 0;
  const ULONGLONG now = GetTickCount64();
  const bool scan = now >= nextScan;
  if (scan) nextScan = now + 5000;
  for (UINT id = 0; id < 16; ++id) {
    if (!present[id] && !scan) continue;
    JOYINFOEX ji = {sizeof(ji), JOY_RETURNBUTTONS};
    if (joyGetPosEx(JOYSTICKID1 + id, &ji) != JOYERR_NOERROR) {
      present[id] = false;
      continue;
    }
    if (!present[id]) last[id] = ji.dwButtons;  // acabou de aparecer: não conta o que já estava apertado
    present[id] = true;
    const DWORD down = ji.dwButtons & ~last[id];
    last[id] = ji.dwButtons;
    for (int b = 0; b < 32; ++b)
      if (down & (1u << b)) PostToUi("{\"type\":\"joy\",\"dev\":" + std::to_string(id) + ",\"button\":" + std::to_string(b + 1) + "}");
  }
}

void ForwardCabinInput() {
  static uint32_t lastClick = 0, lastWheel = 0, lastActive = 2, lastKey = 0, lastTarget = 0;
  if (!g_inputShm) {
    static ULONGLONG lastTry = 0;
    if (GetTickCount64() - lastTry < 2000) return;
    lastTry = GetTickCount64();
    g_inputMap = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, CENTRAL_INPUT_SHM_NAME);
    if (!g_inputMap) return;
    g_inputShm = static_cast<CentralInputShm *>(MapViewOfFile(g_inputMap, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(CentralInputShm)));
    if (!g_inputShm) {
      CloseHandle(g_inputMap);
      g_inputMap = nullptr;
      return;
    }
    lastClick = g_inputShm->clickSeq;
    lastWheel = g_inputShm->wheelSeq;
    lastKey = g_inputShm->keyHead;
  }
  if (g_inputShm->magic != CENTRAL_INPUT_MAGIC) return;
  // o cursor pode estar no GPS do painel ou no celular do suporte (segunda tela): cada página
  // sabe se o modo tela está nela
  const uint32_t target = g_inputShm->target ? 1 : 0;
  CabinScreen &page = target ? g_cabin2 : g_cabin;
  if (g_inputShm->active != lastActive || target != lastTarget) {
    lastActive = g_inputShm->active;
    lastTarget = target;
    const bool on1 = lastActive && !target, on2 = lastActive && target;
    g_cabin.Post(on1 ? L"{\"type\":\"cabinMode\",\"on\":true}" : L"{\"type\":\"cabinMode\",\"on\":false}");
    g_cabin2.Post(on2 ? L"{\"type\":\"cabinMode\",\"on\":true}" : L"{\"type\":\"cabinMode\",\"on\":false}");
  }
  if (g_inputShm->clickSeq != lastClick) {
    lastClick = g_inputShm->clickSeq;
    page.Post(utf8_to_wide("{\"type\":\"cabinTap\",\"x\":" + json::num(g_inputShm->clickX) + ",\"y\":" + json::num(g_inputShm->clickY) + "}"));
  }
  if (g_inputShm->wheelSeq != lastWheel) {
    lastWheel = g_inputShm->wheelSeq;
    ++g_cabWheels;
    page.Post(utf8_to_wide("{\"type\":\"cabinWheel\",\"x\":" + json::num(g_inputShm->cursorX) + ",\"y\":" + json::num(g_inputShm->cursorY) +
                              ",\"d\":" + std::to_string(g_inputShm->wheel) + "}"));
  }
  // teclas digitadas no jogo: as duas páginas aplicam no campo ativo (a cabine mostra, a principal age)
  const uint32_t head = g_inputShm->keyHead;
  if (head - lastKey > 64) lastKey = head - 64;
  for (; lastKey != head; ++lastKey) {
    const uint32_t k = g_inputShm->keys[lastKey % 64];
    const std::wstring j = L"{\"type\":\"cabinKey\",\"k\":" + std::to_wstring(k) + L"}";
    page.Post(j);
    if (g_ui) g_ui->PostWebMessageAsJson(j.c_str());
  }
}

// Mensagens das páginas da cabine (GPS do painel e celular do suporte) com o modo tela: cliques e
// rodinha (a central principal repete), teclado, lupa, celular, YouTube
void CabinInputMessage(const std::string &cmd, const std::string &msg) {
  // uma página da cabine abriu (ou recarregou): manda o estado do celular e a lista de apps para ela também
  if (cmd == "aaStatus") {
    if (g_aa) {
      const std::wstring status = utf8_to_wide(g_aa->StatusJson());
      g_cabin.Post(status);
      g_cabin2.Post(status);
      g_aa->PostApps();
    }
    return;
  }
  if (cmd == "aaPair") {
    if (g_aa) g_aa->StartPairing(json::get_string(msg, "name"), json::get_string(msg, "pass"));
    return;
  }
  // um campo de texto ficou ativo (ou não) na central: o teclado do jogo vai para ela
  if (cmd == "wantKeys") {
    if (g_inputShm) g_inputShm->wantKeys = json::get_bool(msg, "on") ? 1 : 0;
    return;
  }
  // botão "Ampliar" da tela da cabine: a DLL mostra a central grande no meio do jogo
  if (cmd == "lupa") {
    // 2 = mostra mesmo com o modo tela desligado (QR do pareamento do celular)
    if (g_inputShm) g_inputShm->lupa = !json::get_bool(msg, "on") ? 0 : json::get_bool(msg, "force") ? 2 : 1;
    return;
  }
  // tamanho da área do Spotify na tela da cabine
  if (cmd == "spwCabin") {
    const double w = json::get_number(msg, "w"), h = json::get_number(msg, "h");
    if (w > 50 && w < 4000 && h > 30 && h < 4000 && (std::abs(w - g_spCabW) > 2 || std::abs(h - g_spCabH) > 2)) {
      g_spCabW = w;
      g_spCabH = h;
      LayoutWebViews();
    }
    return;
  }
  if (cmd == "cabinDiag") {
    YtLogLine(json::get_string(msg, "what"));
    return;
  }
  // a cabine abriu um app: a central principal abre o mesmo
  if (cmd == "cabinView") {
    YtLogLine("cabine abriu " + json::get_string(msg, "view"));
    if (g_ui) g_ui->PostWebMessageAsJson(utf8_to_wide("{\"type\":\"cabinView\",\"view\":" + json::str(json::get_string(msg, "view")) + "}").c_str());
    return;
  }
  if (cmd == "cabinYt") {
    ++(json::get_string(msg, "kind") == "click" ? g_ytClicks : g_ytWheels);
    YouTubeInput(json::get_string(msg, "kind"), json::get_number(msg, "u", -1), json::get_number(msg, "v", -1),
                 json::get_number(msg, "d"));
    return;
  }
  if ((cmd != "cabinClick" && cmd != "cabinWheel") || !g_ui) return;
  std::string j = msg;
  const size_t k = j.find("\"cmd\"");
  if (k != std::string::npos) j.replace(k, 5, "\"type\"");
  g_ui->PostWebMessageAsJson(utf8_to_wide(j).c_str());
}

// ---------- Mensagens vindas da interface ----------

void OnUiMessage(const std::string &msg) {
  const std::string cmd = json::get_string(msg, "cmd");
  if (cmd == "uiDiag") {
    YtLogLine(json::get_string(msg, "what") + (g_ytWanted ? " (YouTube aberto)" : "") + (g_spWanted ? " (Spotify aberto)" : ""));
    return;
  }
  if (cmd == "media") {
    // o Spotify da Central tocando: os botões vão para ele; senão, para os controles de mídia do Windows
    // com o Spotify da Central aberto, o app do Spotify do PC fica de fora: só manda para os controles do
    // Windows se outro app (não o Spotify do PC, que é ignorado) estiver mostrando música
    if (!SpotifyWebCommand(json::get_string(msg, "action"), json::get_number(msg, "value")) && g_media &&
        (!g_sp || !g_lastSmtcJson.empty()))
      g_media->Command(json::get_string(msg, "action"), json::get_number(msg, "value"));
  } else if (cmd == "youtube") {
    g_ytWanted = json::get_bool(msg, "show");
    if (g_ytWanted) {
      const double x = json::get_number(msg, "x"), y = json::get_number(msg, "y");
      g_ytRectDip = {static_cast<LONG>(x), static_cast<LONG>(y),
                     static_cast<LONG>(x + json::get_number(msg, "w")), static_cast<LONG>(y + json::get_number(msg, "h"))};
      CreateYouTube();
    }
    LayoutWebViews();
  } else if (cmd == "spotifyWeb") {
    // qual site: Spotify ou Apple Music (trocou: a janela vai para o início do outro)
    const std::string svc = json::get_string(msg, "svc");
    if (svc == "apple" || svc == "spotify") {
      const bool apple = svc == "apple";
      if (apple != g_spApple) {
        g_spApple = apple;
        g_spWebActive = false;
        g_lastSpWebJson.clear();
        if (g_sp) g_sp->Navigate(SpHome());
      }
    }
    g_spWanted = json::get_bool(msg, "show");
    if (g_spWanted) {
      const double x = json::get_number(msg, "x"), y = json::get_number(msg, "y");
      g_spRectDip = {static_cast<LONG>(x), static_cast<LONG>(y),
                     static_cast<LONG>(x + json::get_number(msg, "w")), static_cast<LONG>(y + json::get_number(msg, "h"))};
      CreateSpotify();
    }
    LayoutWebViews();
  } else if (cmd == "youtubeKey") {
    PageKey(g_yt.Get(), json::get_string(msg, "action"), json::get_string(msg, "text"));
  } else if (cmd == "spotifyNav") {
    SpotifyNav(json::get_string(msg, "action"), json::get_string(msg, "text"));
  } else if (cmd == "youtubeNav") {
    YouTubeNav(json::get_string(msg, "action"), json::get_number(msg, "value", 0));
  } else if (cmd == "youtubeOpen") {
    YouTubeOpen(utf8_to_wide(json::get_string(msg, "url")));
  } else if (cmd == "hide") {
    HideToGame();
  } else if (cmd == "window") {
    ShowNormalWindow();
  } else if (cmd == "overlay") {
    SetOverlay(true);
  } else if (cmd == "lanServer") {
    // segunda tela: liga/desliga e devolve o endereço para abrir no tablet
    std::string url;
    if (json::get_bool(msg, "on")) {
      url = g_lan.Start(ExeDir() + L"\\ui", 8090);
      if (g_lan.Running()) g_lan.SetTelemetry(g_lastTelemetry.empty() ? R"({"connected":false,"reason":"sem-jogo"})" : g_lastTelemetry);
    } else {
      g_lan.Stop();
    }
    PostToUi(std::string("{\"type\":\"lan\",\"on\":") + (g_lan.Running() ? "true" : "false") + ",\"url\":" + json::str(url) + "}");
  } else if (cmd == "call") {
    if (g_aa) g_aa->CallKey(json::get_bool(msg, "answer"));
  } else if (cmd == "voiceListen") {
    if (g_voice) g_voice->Listen();
  } else if (cmd == "voiceFree") {
    if (g_voice) g_voice->ListenFree(json::get_string(msg, "purpose"));
  } else if (cmd == "speedVolume") {
    // volume da música pela velocidade (1 = normal): vale para a música da própria Central (Spotify,
    // Apple Music, YouTube; as rádios a página já ajusta), não para os outros programas do PC
    const double v = json::get_number(msg, "level", 1);
    g_pageSpeed = v > 0.2 && v <= 1 ? static_cast<float>(v) : 1.0f;
    SendPageVolume();
  } else if (cmd == "duck") {
    // a voz da navegação vai falar: abaixa a música dos outros apps e a do Spotify/YouTube da Central
    if (json::get_bool(msg, "on")) {
      const float level = static_cast<float>(json::get_number(msg, "level", 0.25));
      g_duck.Duck(level);
      g_pageDuck = level > 0.05f && level <= 1 ? level : 0.25f;
    } else {
      g_duck.Restore();
      g_pageDuck = 1.0f;
    }
    SendPageVolume();
  } else if (cmd == "aaTap") {
    if (g_aa) g_aa->Tap(json::get_number(msg, "x", -1), json::get_number(msg, "y", -1));
  } else if (cmd == "aaScroll") {
    if (g_aa) g_aa->Scroll(json::get_number(msg, "x", -1), json::get_number(msg, "y", -1), json::get_number(msg, "n", 0));
  } else if (cmd == "aaUrl") {
    if (g_aa) g_aa->OpenUrl(json::get_string(msg, "url"), json::get_string(msg, "package"));
  } else if (cmd == "aaKey") {
    if (g_aa) g_aa->Key(json::get_string(msg, "name"));
  } else if (cmd == "aaNight") {
    if (g_aa) g_aa->Night(json::get_bool(msg, "on"));
  } else if (cmd == "aaEnable") {
    if (g_aa) g_aa->SetEnabled(json::get_bool(msg, "on"));
  } else if (cmd == "aaStatus") {
    if (g_aa) PostToUi(g_aa->StatusJson());
    if (g_aa) g_aa->PostApps();
    PostAaBufferToUi();
    } else if (cmd == "calib") {
    Calibrate(json::get_string(msg, "step"), json::get_string(msg, "area"));
  } else if (cmd == "autoOrient") {
    StartAutoOrient();
  } else if (cmd == "mapNode") {
    // o jogador confirmou o download do Node portátil (~30 MB) para gerar o mapa
    if (!g_nodeWait && !g_mapGen) {
      g_nodeWait = true;
      NodeDownloadStart();
      PostToUi(R"({"type":"mapGen","state":"baixando","pct":0})");
    }
  } else if (cmd == "mapGenerate") {
    StartMapGen(json::get_string(msg, "game"));
  } else if (cmd == "eq") {
    // regulagem do equalizador (eq.js) para o YouTube do PC; só aceita o que é número/lista/sim-não
    const std::string cfg = json::get_string(msg, "cfg");
    const bool safe = !cfg.empty() && cfg.size() < 2000 && cfg.front() == '{' &&
                      cfg.find_first_not_of("{}[]:,.-+eE0123456789\"onrpagtuflsc") == std::string::npos;
    if (safe) {
      g_eqJson = cfg;
      SendEqToYouTube();
    }
  } else if (cmd == "updateCheck") {
    // Ajustes > Instalação: "Verificar atualização" (a resposta volta como type "update")
    StartUpdateCheck(true);
  } else if (cmd == "setupScan") {
    // Ajustes > Instalação: o que está instalado em cada jogo
    PostToUi(GameSetupJson(ExeDir(), GameDir()));
  } else if (cmd == "setupInstall") {
    const std::string err = GameSetupInstall(ExeDir(), utf8_to_wide(json::get_string(msg, "dir")));
    PostToUi("{\"type\":\"setupDone\",\"dir\":" + json::str(json::get_string(msg, "dir")) + ",\"error\":" + json::str(err) + "}");
    PostToUi(GameSetupJson(ExeDir(), GameDir()));
  } else if (cmd == "aaDisconnect") {
    // Ajustes > Celular: soltar, voltar a conectar, trocar por outro, escolher entre os ligados
    if (g_aa) g_aa->Disconnect();
  } else if (cmd == "aaConnect") {
    if (g_aa) g_aa->Connect();
  } else if (cmd == "aaOther") {
    if (g_aa) g_aa->ConnectOther();
  } else if (cmd == "aaSelect") {
    if (g_aa) g_aa->Select(json::get_string(msg, "id"));
  } else if (cmd == "aaPairCode") {
    if (g_aa) g_aa->PairWithCode(json::get_string(msg, "pair"), json::get_string(msg, "code"), json::get_string(msg, "connect"));
  } else if (cmd == "aaPair") {
    // conectar o celular sem fio: a interface mostra o QR que vem de volta
    if (g_aa) g_aa->StartPairing(json::get_string(msg, "name"), json::get_string(msg, "pass"));
  } else if (cmd == "aaOptions") {
    // quadros por segundo (30/60) e tela do celular apagada
    const int fps = static_cast<int>(json::get_number(msg, "fps", 30));
    if (g_aa) g_aa->SetOptions(fps, json::get_bool(msg, "screenOff"));
    g_aaInterval = fps >= 50 ? 16 : 33;
  } else if (cmd == "aaApp") {
    // abre um app do celular na tela extra (estilo Android Auto)
    if (g_aa) g_aa->OpenApp(json::get_string(msg, "package"));
  } else if (cmd == "dest") {
    // busca de destino no mapa: o destino escolhido no PC vale também na tela da cabine
    // (e o "cancelar" desfaz o destino escolhido, voltando para a entrega)
    const std::wstring m = json::get_bool(msg, "clear")
                               ? std::wstring(L"{\"type\":\"dest\",\"clear\":true}")
                               : utf8_to_wide("{\"type\":\"dest\",\"name\":" + json::str(json::get_string(msg, "name")) +
                                              ",\"x\":" + json::num(json::get_number(msg, "x")) +
                                              ",\"z\":" + json::num(json::get_number(msg, "z")) + "}");
    g_cabin.Post(m);
    g_cabin2.Post(m);
  } else if (cmd == "mirror") {
    // notificações, ligações etc. da central principal aparecem também na tela da cabine
    const std::wstring m = utf8_to_wide("{\"type\":\"mirror\",\"json\":" + json::str(json::get_string(msg, "json")) + "}");
    g_cabin.Post(m);
    g_cabin2.Post(m);
    g_gameOverlay.Post(m);
  } else if (cmd == "radios") {
    PostToUi(LoadGameRadiosJson());
  } else if (cmd == "view") {
    // a tela da cabine acompanha a tela escolhida na central
    g_cabin.Post(utf8_to_wide("{\"type\":\"view\",\"view\":" + json::str(json::get_string(msg, "view")) + "}"));
  } else if (cmd == "gameOverlay") {
    // HUD / minimapa / avisos na tela do jogo
    if (json::get_bool(msg, "on")) g_gameOverlay.Start(g_instance, g_env.Get(), ExeDir() + L"\\ui");
    else g_gameOverlay.Stop();
  } else if (cmd == "cabinScale") {
    // Ajustes > Tamanho na cabine: letras e botões maiores na tela do painel
    g_cabin.SetScale(json::get_number(msg, "v", 1.3));
  } else if (cmd == "screen2") {
    // segunda tela no acessório da cabine (a página escolhe o que mostrar pelo espelho)
    g_s2Allowed = json::get_bool(msg, "on");
    if (g_s2Allowed) {
      // só abre a página se já tiver acessório na cabine (senão, o PollScreen2 abre quando aparecer)
      if (HANDLE e = OpenEventW(SYNCHRONIZE, FALSE, CENTRAL_SCREEN2_SEEN_NAME)) {
        CloseHandle(e);
        g_cabin2.Start(g_instance, g_env.Get(), ExeDir() + L"\\ui");
      }
    } else {
      g_cabin2.Stop();
    }
  } else if (cmd == "cabin") {
    if (json::get_bool(msg, "on")) g_cabin.Start(g_instance, g_env.Get(), ExeDir() + L"\\ui");
    else g_cabin.Stop();
  } else if (cmd == "diag") {
    const std::wstring dir = DiagReport(json::get_string(msg, "info"));
    PostToUi("{\"type\":\"diag\",\"dir\":" + json::str(wide_to_utf8(dir)) + "}");
  } else if (cmd == "spotifyLogin") {
    SpotifyLogin(utf8_to_wide(json::get_string(msg, "url")));
  } else if (cmd == "openExternal") {
    OpenExternal(utf8_to_wide(json::get_string(msg, "url")));
  } else if (cmd == "fullscreen") {
    // tela cheia numa segunda tela/monitor
    HMONITOR mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    const bool isFull = (GetWindowLongPtrW(g_hwnd, GWL_STYLE) & WS_OVERLAPPEDWINDOW) == 0 && !g_overlay;
    if (isFull) {
      SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE);
      SetWindowPlacement(g_hwnd, &g_normalPlacement);
      SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    } else if (!g_overlay) {
      GetWindowPlacement(g_hwnd, &g_normalPlacement);
      SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN | WS_VISIBLE);
      const RECT &m = mi.rcMonitor;
      SetWindowPos(g_hwnd, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    }
  }
}

// ---------- WebView da interface ----------

// Sem o Microsoft Edge WebView2 Runtime a Central não abre (Windows 10 novo, Windows limpo). O instalador
// já instala sozinho; se ainda assim faltar, oferece abrir o download oficial da Microsoft.
void AvisarSemWebView2(const wchar_t *motivo) {
  std::wstring texto = motivo;
  texto += L"\n\nA Central de Cabine precisa do \"Microsoft Edge WebView2 Runtime\" (gratuito, da Microsoft).\n\n"
           L"Abrir o download oficial agora? Depois de instalar, abra a Central de Cabine de novo.";
  if (MessageBoxW(g_hwnd, texto.c_str(), kTitle, MB_ICONERROR | MB_YESNO) == IDYES)
    ShellExecuteW(nullptr, L"open", L"https://go.microsoft.com/fwlink/p/?LinkId=2124703", nullptr, nullptr, SW_SHOWNORMAL);
}

void CreateUi() {
  const std::wstring dataDir = DataDir() + L"\\WebView2";
  // a tela da cabine fica fora da área visível: sem isso o navegador para de desenhar ela
  auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
  // sem "overlay" de vídeo da placa: com ele o vídeo do YouTube não entra na foto (CapturePreview) e a cabine fica preta
  std::wstring args =
      L"--disable-features=CalculateNativeWinOcclusion,DirectCompositionVideoOverlays,DirectCompositionUseNV12DecodeSwapChain"
      L" --disable-direct-composition-video-overlays --disable-backgrounding-occluded-windows --disable-renderer-backgrounding";
  // testes: CENTRAL_ATS_DEBUG_PORT=9222 abre o DevTools remoto
  wchar_t port[16] = {};
  if (GetEnvironmentVariableW(L"CENTRAL_ATS_DEBUG_PORT", port, 16) > 0) args += std::wstring(L" --remote-debugging-port=") + port;
  options->put_AdditionalBrowserArguments(args.c_str());
  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, dataDir.c_str(), options.Get(),
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
            if (FAILED(result) || !env) {
              AvisarSemWebView2(L"Não consegui iniciar o WebView2.");
              PostQuitMessage(1);
              return S_OK;
            }
            g_env = env;
            StartupLog("WebView2 pronto");
            // clique do "modo tela": a página da cabine diz em qual elemento foi; a central principal clica nele
            g_cabin.SetMessageHandler([](const std::string &msg) {
              const std::string cmd = json::get_string(msg, "cmd");
              CabinInputMessage(cmd, msg);
            });
            // segunda tela: ao abrir, pede o estado do celular e a lista de apps (como a cabine); com o modo
            // tela nela (Insert de novo), manda cliques, teclado e lupa como a cabine
            g_cabin2.SetMessageHandler([](const std::string &msg) {
              const std::string cmd = json::get_string(msg, "cmd");
              CabinInputMessage(cmd, msg);
            });
            g_cabin.Start(g_instance, env, ExeDir() + L"\\ui");
            // memória compartilhada com as páginas para a imagem do Android Auto
            ComPtr<ICoreWebView2Environment12> env12;
            if (SUCCEEDED(g_env.As(&env12)) &&
                SUCCEEDED(env12->CreateSharedBuffer(static_cast<UINT64>(AndroidAuto::kW) * AndroidAuto::kH * 4, &g_aaBuffer))) {
              BYTE *pixels = nullptr;
              g_aaBuffer->get_Buffer(&pixels);
              if (g_aa) g_aa->SetPixelTarget(pixels);
              g_cabin.SetSharedBuffer(g_aaBuffer.Get(), kAaMeta);
              g_cabin2.SetSharedBuffer(g_aaBuffer.Get(), kAaMeta);  // a segunda tela também mostra o celular
            }
            if (env12 && SUCCEEDED(env12->CreateSharedBuffer(static_cast<UINT64>(kYtW) * kYtH * 4, &g_ytBuffer))) {
              g_ytBuffer->get_Buffer(&g_ytPixels);
              g_cabin.SetSharedBuffer(g_ytBuffer.Get(), L"{\"kind\":\"yt\",\"w\":1280,\"h\":720}");
            }
            if (env12 && SUCCEEDED(env12->CreateSharedBuffer(static_cast<UINT64>(CENTRAL_GAMEMAP_SIZE) * CENTRAL_GAMEMAP_SIZE * 4, &g_gmapBuffer))) {
              g_gmapBuffer->get_Buffer(&g_gmapPixels);
              g_cabin.SetSharedBuffer(g_gmapBuffer.Get(), kGmapMeta);
              g_cabin2.SetSharedBuffer(g_gmapBuffer.Get(), kGmapMeta);
            }
            env->CreateCoreWebView2Controller(g_hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [](HRESULT hr2, ICoreWebView2Controller *controller) -> HRESULT {
                  if (FAILED(hr2) || !controller) return S_OK;
                  g_uiController = controller;
                  g_uiController->get_CoreWebView2(&g_ui);

                  ComPtr<ICoreWebView2Controller2> c2;
                  if (SUCCEEDED(g_uiController.As(&c2))) c2->put_DefaultBackgroundColor({255, 11, 13, 16});

                  ComPtr<ICoreWebView2Settings> settings;
                  g_ui->get_Settings(&settings);
                  settings->put_AreDefaultContextMenusEnabled(FALSE);
                  settings->put_IsStatusBarEnabled(FALSE);
                  settings->put_IsZoomControlEnabled(FALSE);
#ifdef NDEBUG
                  settings->put_AreDevToolsEnabled(FALSE);
#endif

                  // a pasta ./ui vira https://central.ats/
                  ComPtr<ICoreWebView2_3> view3;
                  if (SUCCEEDED(g_ui.As(&view3))) {
                    view3->SetVirtualHostNameToFolderMapping(kUiHost, (ExeDir() + L"\\ui").c_str(),
                                                             COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
                  }
                  // o mapa travado a este PC: aberto aqui, na memória (https://mapa.central.ats/...)
                  MapServe(g_ui.Get(), ExeDir() + L"\\ui");

                  g_ui->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                      [](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                        LPWSTR raw = nullptr;
                        if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                          OnUiMessage(wide_to_utf8(raw));
                          CoTaskMemFree(raw);
                        }
                        return S_OK;
                      }).Get(), nullptr);

                  // links com target=_blank vão para o navegador padrão
                  g_ui->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                      [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
                        LPWSTR uri = nullptr;
                        args->get_Uri(&uri);
                        args->put_Handled(TRUE);
                        if (uri) {
                          OpenExternal(uri);
                          CoTaskMemFree(uri);
                        }
                        return S_OK;
                      }).Get(), nullptr);

                  // a interface só navega dentro de central.ats
                  g_ui->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
                      [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
                        LPWSTR uri = nullptr;
                        args->get_Uri(&uri);
                        if (uri) {
                          const std::wstring u = uri;
                          CoTaskMemFree(uri);
                          if (u.rfind(L"https://central.ats/", 0) != 0) {
                            args->put_Cancel(TRUE);
                            OpenExternal(u);
                          }
                        }
                        return S_OK;
                      }).Get(), nullptr);

                  g_ui->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                      [](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
                        PostToUi(std::string("{\"type\":\"hello\",\"native\":true,\"version\":") +
                                 json::str(wide_to_utf8(kVersion)) + ",\"overlay\":" + json::boolean(g_overlay) + "}");
                        g_lastTelemetry.clear();
                        PostAaBufferToUi();
                        if (g_aa) PostToUi(g_aa->StatusJson());
                        return S_OK;
                      }).Get(), nullptr);

                  LayoutWebViews();
                  g_ui->Navigate(L"https://central.ats/index.html");
                  return S_OK;
                }).Get());
            return S_OK;
          }).Get());
  if (FAILED(hr)) {
    AvisarSemWebView2(L"O Microsoft Edge WebView2 Runtime não está instalado.");
    PostQuitMessage(1);
  }
}

// ---------- Ícone na bandeja ----------

void AddTrayIcon() {
  g_tray.hWnd = g_hwnd;
  g_tray.uID = 1;
  g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  g_tray.uCallbackMessage = WM_APP_TRAY;
  g_tray.hIcon = LoadIconW(g_instance, L"APPICON");
  if (!g_tray.hIcon) g_tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wcscpy_s(g_tray.szTip, L"Central de Cabine (Ctrl+1 mostra/esconde)");
  Shell_NotifyIconW(NIM_ADD, &g_tray);
}

void ShowTrayMenu() {
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kTrayOverlay, L"Mostrar por cima do jogo\tCtrl+1");
  AppendMenuW(menu, MF_STRING, kTrayOpen, L"Abrir em janela");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kTrayExit, L"Sair");
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(g_hwnd);
  TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, nullptr);
  DestroyMenu(menu);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_SIZE:
      LayoutWebViews();
      return 0;
    case WM_DPICHANGED: {
      const RECT *r = reinterpret_cast<RECT *>(lp);
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_MOVE:
    case WM_MOVING:
      if (g_uiController) g_uiController->NotifyParentWindowPositionChanged();
      if (g_ytController) g_ytController->NotifyParentWindowPositionChanged();
      if (g_spController) g_spController->NotifyParentWindowPositionChanged();
      break;
    case WM_HOTKEY:
      if (wp == kHotkeyOverlay) ToggleOverlay();
      return 0;
    case WM_TIMER:
      RunPeriodic();
      return 0;
    case WM_APP_TICK:
      g_tickPending = false;
      RunPeriodic();
      return 0;
    case WM_APP_MEDIA: {
      std::unique_ptr<std::string> j(reinterpret_cast<std::string *>(lp));
      // música dos controles do Windows: guarda; não passa por cima do Spotify da Central
      if (j->find("\"type\":\"media\"") != std::string::npos) {
        // o app do Spotify do PC fica de fora (o media_session já não escolhe ele; isto é só garantia)
        if (json::get_string(*j, "app").find("Spotify") != std::string::npos) {
          g_lastSmtcJson.clear();
          if (!g_spWebActive) PostToUi(R"({"type":"media","active":false})");
          return 0;
        }
        g_lastSmtcJson = *j;
        if (g_spWebActive) return 0;
      }
      PostToUi(*j);
      return 0;
    }
    case WM_APP_TRAY:
      if (LOWORD(lp) == WM_LBUTTONUP) ShowNormalWindow();
      else if (LOWORD(lp) == WM_RBUTTONUP) ShowTrayMenu();
      else if (LOWORD(lp) == NIN_BALLOONUSERCLICK && !g_updateUrl.empty())
        OpenExternal(g_updateUrl);  // clique no aviso de versão nova
      return 0;
    case WM_APP_UPDATE: {
      std::unique_ptr<std::pair<update::Result, bool>> p(reinterpret_cast<std::pair<update::Result, bool> *>(lp));
      g_updateBusy = false;
      const update::Result &r = p->first;
      if (r.checked && r.available) {
        g_updateUrl = r.url.rfind("https://", 0) == 0 ? utf8_to_wide(r.url) : L"";
        PostToUi("{\"type\":\"update\",\"state\":\"available\",\"version\":" + json::str(r.version) +
                 ",\"url\":" + json::str(r.url) + ",\"notes\":" + json::str(r.notes) + "}");
        ShowUpdateBalloon(r.version);
      } else if (p->second) {
        // pedido na mão: responde mesmo sem novidade (ou sem rede)
        PostToUi(r.checked ? "{\"type\":\"update\",\"state\":\"ok\",\"version\":" + json::str(r.version) + "}"
                           : "{\"type\":\"update\",\"state\":\"erro\"}");
      }
      return 0;
    }
    case WM_COMMAND:
      if (LOWORD(wp) == kTrayOpen) ShowNormalWindow();
      else if (LOWORD(wp) == kTrayOverlay) SetOverlay(true);
      else if (LOWORD(wp) == kTrayExit) DestroyWindow(hwnd);
      return 0;
    case WM_ACTIVATE:
      // clicou no jogo com a central por cima: deixa ela lá, só sem foco
      break;
    case WM_CLOSE:
      // fechar no X sai do app; esconder é Ctrl+1
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd, kTimerTelemetry);
      KillTimer(hwnd, kTimerCabin);
      g_cabin.Stop();
      g_gameOverlay.Stop();
      g_cabin2.Stop();
      g_duck.SetSpeedLevel(1.0f);
      g_duck.Restore();
      KillTimer(hwnd, kTimerAndroidAuto);
      KillTimer(hwnd, kTimerYouTube);
      g_aa.reset();
      UnregisterHotKey(hwnd, kHotkeyOverlay);
      Shell_NotifyIconW(NIM_DELETE, &g_tray);
      g_media.reset();
      g_ytController.Reset();
      g_spController.Reset();
      g_uiController.Reset();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

// Comandos do instalador (CentralATS-Setup.exe), sem janela nenhuma; o resultado vai para um arquivo:
//   --listar-jogos <saida>            jogos achados ("nome|pasta|aberto" por linha)
//   --instalar-jogo <pasta> <saida>   instala plugins, .ini e mod naquele jogo; saida fica vazia se deu certo
//   --remover-jogos                   tira plugins e mod de todos os jogos (desinstalação)
// Devolve -1 se não era nenhum deles (abre a Central normalmente).
int SetupCommand() {
  int argc = 0;
  LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return -1;
  // UTF-8 com BOM: o instalador lê acentos certo ("Não consegui...")
  const auto save = [](const wchar_t *path, const std::string &text) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << "\xEF\xBB\xBF" << text;
  };
  int rc = -1;
  if (argc >= 3 && wcscmp(argv[1], L"--listar-jogos") == 0) {
    save(argv[2], GameSetupList(GameDir()));
    rc = 0;
  } else if (argc >= 4 && wcscmp(argv[1], L"--instalar-jogo") == 0) {
    const std::string err = GameSetupInstall(ExeDir(), argv[2]);
    save(argv[3], err);
    rc = err.empty() ? 0 : 1;
  } else if (argc >= 2 && wcscmp(argv[1], L"--remover-jogos") == 0) {
    GameSetupRemoveAll(GameDir());
    rc = 0;
  }
  LocalFree(argv);
  return rc;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR cmdLine, int show) {
  g_instance = instance;
  if (const int rc = SetupCommand(); rc >= 0) return rc;
  // "--auto": aberta pelo plugin junto com o jogo; começa escondida e fecha quando o jogo fechar
  g_auto = cmdLine && wcsstr(cmdLine, L"--auto") != nullptr;
  if (g_auto) show = SW_HIDE;

  // uma central por vez: se já estiver aberta, só mostra
  HANDLE single = CreateMutexW(nullptr, TRUE, L"CentralATS_SingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (HWND other = FindWindowW(kClassName, nullptr)) {
      ShowWindow(other, SW_SHOW);
      SetForegroundWindow(other);
    }
    return 0;
  }

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = CreateSolidBrush(RGB(11, 13, 16));
  wc.lpszClassName = kClassName;
  wc.hIcon = LoadIconW(instance, L"APPICON");
  RegisterClassExW(&wc);

  g_hwnd = CreateWindowExW(0, kClassName, kTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           CW_USEDEFAULT, CW_USEDEFAULT, 1280, 760, nullptr, nullptr, instance, nullptr);
  if (!g_hwnd) return 1;
  g_startedTick = GetTickCount64();  // quando começar a contar para a checagem de versão
  BOOL dark = TRUE;
  DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
  GetWindowPlacement(g_hwnd, &g_normalPlacement);

  // aberta junto com o jogo: nada de janela de aviso por cima dele
  if (!RegisterHotKey(g_hwnd, kHotkeyOverlay, MOD_CONTROL | MOD_NOREPEAT, '1') && !g_auto) {
    MessageBoxW(g_hwnd, L"Outro programa já usa o atalho Ctrl+1.\nA central abre normalmente, mas o atalho não vai funcionar.", kTitle, MB_ICONWARNING);
  }
  // timers logo depois da janela: se algum passo abaixo demorar (aberta junto com o jogo), celular,
  // cabine e relatórios continuam funcionando (os callbacks já conferem se cada parte existe)
  SetTimer(g_hwnd, kTimerAndroidAuto, 33, nullptr);  // 30 por segundo; 60 se escolher nos Ajustes
  SetTimer(g_hwnd, kTimerYouTube, 33, nullptr);  // cada foto só começa quando a anterior terminou
  SetTimer(g_hwnd, kTimerTelemetry, 100, nullptr);
  SetTimer(g_hwnd, kTimerCabin, 33, nullptr);
  // a batida: uma thread que só avisa a janela (uma mensagem por vez, sem acumular)
  std::thread ticker([] {
    while (!g_tickerStop) {
      Sleep(15);
      if (!g_tickPending.exchange(true)) PostMessageW(g_hwnd, WM_APP_TICK, 0, 0);
    }
  });
  StartupLog(g_auto ? "aberta pelo jogo (--auto); janela, timers e batida prontos" : "aberta pelo atalho; janela, timers e batida prontos");

  // criado antes da WebView: o buffer de imagem é ligado a ele quando o ambiente fica pronto
  g_aa = std::make_unique<AndroidAuto>(
      [](const std::string &status) { PostToUi(status); },
      [] { PostToUi(R"({"type":"aaFrame"})"); });
  StartupLog("icone perto do relogio");
  AddTrayIcon();
  ShowWindow(g_hwnd, show);
  UpdateWindow(g_hwnd);
  // sobra de uma geração do mapa que não terminou (a Central fechou no meio): não deixa o mapa aberto
  RemoveMapWork();
  StartupLog("abrindo o WebView2");
  CreateUi();
  StartupLog("controle de musica (Spotify)");
  g_media = std::make_unique<MediaSession>(g_hwnd, WM_APP_MEDIA);
  g_voice = std::make_unique<VoiceCommand>(g_hwnd, WM_APP_MEDIA);
  StartupLog("pronta");

  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0)) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  g_tickerStop = true;
  ticker.join();
  g_aa.reset();  // fecha o celular agora (scrcpy e o servidor do adb), não só no fim do programa
  CoUninitialize();
  if (single) CloseHandle(single);
  return static_cast<int>(m.wParam);
}
