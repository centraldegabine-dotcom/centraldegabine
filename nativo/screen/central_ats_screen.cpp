// Central de Cabine - tela da cabine (EXPERIMENTAL).
// Plugin do SDK que, ao carregar, intercepta duas funções do DirectX 11 do jogo:
//  - ID3D11Device::CreateTexture2D: quando o jogo cria a textura marcada que o mod
//    central_ats_tela.scs colocou no lugar da tela do GPS (tamanho 1016x572), a DLL cria
//    essa textura como "dinâmica" para poder reescrever a imagem dela.
//  - IDXGISwapChain::Present: a cada quadro, copia a imagem mais nova que o CentralATS.exe
//    deixou na memória compartilhada para dentro dessa textura.
// Não usa nada interno do motor do jogo, só a API pública do DirectX.
//
// Log: Documentos\American Truck Simulator\central_ats_screen.log (ou Euro Truck Simulator 2)

#define WIN32_LEAN_AND_MEAN
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <d3d11.h>
#include <dinput.h>
#include <dxgi1_2.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <share.h>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "scssdk_telemetry.h"
#include "amtrucks/scssdk_ats.h"
#include "eurotrucks2/scssdk_eut2.h"

#include "central_ats_screen_shm.h"
#include "central_ats_input_shm.h"
#include "central_ats_shm.h"
#include "screen_logic.h"

namespace {

// ---------- Log ----------
FILE *g_logFile = nullptr;
scs_log_t g_gameLog = nullptr;
std::mutex g_logMutex;

void log(const char *fmt, ...) {
  char buf[600];
  va_list args;
  va_start(args, fmt);
  vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
  va_end(args);
  std::lock_guard<std::mutex> lock(g_logMutex);
  // no máximo 100 linhas por segundo (cabe a lista de telas do .ini ao abrir): algo que se repete a cada quadro
  // não enche o disco nem pesa no jogo
  static ULONGLONG second = 0;
  static int lines = 0;
  const ULONGLONG now = GetTickCount64() / 1000;
  if (now != second) {
    if (lines > 100 && g_logFile) fprintf(g_logFile, "(%d linhas repetidas no ultimo segundo foram omitidas)\n", lines - 100);
    second = now;
    lines = 0;
  }
  if (++lines > 100) return;
  if (g_logFile) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_logFile, "%02d:%02d:%02d %s\n", t.wHour, t.wMinute, t.wSecond, buf);
    fflush(g_logFile);
  }
}

void open_log(const char *gameId) {
  // os testes mandam o relatório para outro lugar (senão apagam o do jogo aberto)
  wchar_t custom[MAX_PATH];
  if (GetEnvironmentVariableW(L"CENTRAL_ATS_SCREEN_LOG", custom, MAX_PATH)) {
    g_logFile = _wfsopen(custom, L"w", _SH_DENYNO);
    return;
  }
  wchar_t *docs = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) return;
  const wchar_t *folder = strcmp(gameId, SCS_GAME_ID_EUT2) == 0 ? L"Euro Truck Simulator 2" : L"American Truck Simulator";
  wchar_t path[MAX_PATH];
  swprintf_s(path, L"%s\\%s", docs, folder);
  CreateDirectoryW(path, nullptr);
  swprintf_s(path, L"%s\\%s\\central_ats_screen.log", docs, folder);
  CoTaskMemFree(docs);
  // compartilhado: dá para ler o relatório com o jogo aberto
  g_logFile = _wfsopen(path, L"w", _SH_DENYNO);
}

// ---------- Memória compartilhada (escrita pelo CentralATS.exe) ----------
HANDLE g_mapping = nullptr;
const CentralScreenHeader *g_frame = nullptr;
ULONGLONG g_lastOpenTry = 0;
uint32_t g_lastSeq = 0;

bool open_frames() {
  if (g_frame) return true;
  const ULONGLONG now = GetTickCount64();
  if (now - g_lastOpenTry < 2000) return false;
  g_lastOpenTry = now;
  // escrita só no campo "reserved" (a proporção da tela do painel, para o app)
  g_mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, CENTRAL_SCREEN_SHM_NAME);
  if (!g_mapping) return false;
  g_frame = static_cast<const CentralScreenHeader *>(
      MapViewOfFile(g_mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(CentralScreenHeader) + CENTRAL_SCREEN_MAX_BYTES));
  if (!g_frame) {
    CloseHandle(g_mapping);
    g_mapping = nullptr;
    return false;
  }
  log("Conectado a imagem do CentralATS.exe");
  return true;
}

// segunda tela (acessório da cabine): mesma ideia, outra memória
HANDLE g_mapping2 = nullptr;
const CentralScreenHeader *g_frame2 = nullptr;
ULONGLONG g_lastOpenTry2 = 0;

bool open_frames2() {
  if (g_frame2) return true;
  const ULONGLONG now = GetTickCount64();
  if (now - g_lastOpenTry2 < 2000) return false;
  g_lastOpenTry2 = now;
  g_mapping2 = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, CENTRAL_SCREEN2_SHM_NAME);
  if (!g_mapping2) return false;
  g_frame2 = static_cast<const CentralScreenHeader *>(
      MapViewOfFile(g_mapping2, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(CentralScreenHeader) + CENTRAL_SCREEN_MAX_BYTES));
  if (!g_frame2) {
    CloseHandle(g_mapping2);
    g_mapping2 = nullptr;
    return false;
  }
  log("Conectado a segunda tela do CentralATS.exe");
  return true;
}

// ---------- Textura da tela ----------
std::mutex g_texMutex;
ID3D11Texture2D *g_screenTex = nullptr;  // com AddRef nosso
D3D11_TEXTURE2D_DESC g_screenDesc = {};
bool g_swapRB = false;                    // textura RGBA (a imagem do app é BGRA)

bool is_fingerprint(const D3D11_TEXTURE2D_DESC &d) {
  // só a textura que o jogo usa para desenhar (não cópias de leitura/staging)
  return d.Width == CENTRAL_SCREEN_W && d.Height == CENTRAL_SCREEN_H && d.ArraySize == 1 && d.SampleDesc.Count == 1 &&
         d.Usage != D3D11_USAGE_STAGING && (d.BindFlags & D3D11_BIND_SHADER_RESOURCE);
}

bool is_rgba8(DXGI_FORMAT f, bool &swapRB) {
  switch (f) {
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
      swapRB = false;
      return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
      swapRB = true;
      return true;
    default:
      return false;
  }
}

// Copia a imagem do app para a textura (com escala simples se o tamanho for diferente)
void upload_frame(ID3D11DeviceContext *ctx) {
  if (!open_frames() || g_frame->magic != CENTRAL_SCREEN_MAGIC) return;
  const uint32_t seq = g_frame->seq;
  if ((seq & 1) || seq == g_lastSeq) return;

  std::lock_guard<std::mutex> lock(g_texMutex);
  if (!g_screenTex) return;
  const uint32_t sw = g_frame->width, sh = g_frame->height, sstride = g_frame->stride;
  if (!sw || !sh || sh * sstride > CENTRAL_SCREEN_MAX_BYTES) return;

  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(ctx->Map(g_screenTex, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
  const uint8_t *src = central_screen_pixels(g_frame);
  const uint32_t tw = g_screenDesc.Width, th = g_screenDesc.Height;
  for (uint32_t y = 0; y < th; ++y) {
    const uint8_t *row = src + (static_cast<uint64_t>(y) * sh / th) * sstride;
    uint8_t *out = static_cast<uint8_t *>(m.pData) + static_cast<size_t>(y) * m.RowPitch;
    if (tw == sw && !g_swapRB) {
      memcpy(out, row, tw * 4);
      continue;
    }
    for (uint32_t x = 0; x < tw; ++x) {
      const uint8_t *p = row + (static_cast<uint64_t>(x) * sw / tw) * 4;
      out[x * 4 + 0] = g_swapRB ? p[2] : p[0];
      out[x * 4 + 1] = p[1];
      out[x * 4 + 2] = g_swapRB ? p[0] : p[2];
      out[x * 4 + 3] = 255;
    }
  }
  ctx->Unmap(g_screenTex, 0);
  // confere se o app não mudou a imagem no meio da cópia; se mudou, copia de novo no próximo quadro
  g_lastSeq = (g_frame->seq == seq) ? seq : 0;
}

// ---------- Telas ao vivo ----------
// O jogo desenha o GPS em tempo real numa superfície própria (render target) e a cabine usa essa
// superfície. Quais superfícies são telas vem de central_ats_screen.ini (uma linha "LARGURAxALTURA").
// Para descobrir, a DLL mede quais superfícies a cabine usa a cada quadro (linhas "uso:" no relatório).
struct LiveTarget {
  ID3D11Texture2D *rt;   // superfície do jogo (AddRef nosso)
  ID3D11Texture2D *src;  // nossa cópia da imagem da Central, mesmo formato
  D3D11_TEXTURE2D_DESC desc;
  bool swapRB;
  uint32_t seq;
  uint32_t cur;          // versão do cursor do "modo tela" já desenhada
  uint8_t screen;        // 0 = tela do painel, 1 = segunda tela (acessório)
  ULONGLONG lastBind;    // última vez que o jogo desenhou nela (sem uso há um tempo = o jogo largou)
  bool ready;            // já recebeu a imagem da Central (antes disso não copiamos nada por cima)
  bool composite;        // tela inteira montada pelo jogo (mapa + barras do carro), veja "tela_inteira"
  bool watch;            // só observa (cópia do jogo): não recebe imagem nenhuma, nem a segunda tela
};
std::vector<LiveTarget> g_live;  // protegido por g_texMutex
std::unordered_set<ID3D11Resource *> g_notScreen;  // superfícies que já vimos que não são tela (g_texMutex)
std::atomic<bool> g_anyLive{false};
bool g_liveHasImage = false;
std::atomic<bool> g_live2HasImage{false};  // a segunda tela tem imagem da Central
thread_local ID3D11Resource *t_liveBound = nullptr;

// Cada tela: tamanho da superfície e a área dela que o painel mostra (em pixels).
// Linha do .ini: "1024x1024" ou "1024x1024 X0 Y0 X1 Y1". A palavra "calibrar" desenha uma grade numerada.
// Cada caminhão põe a tela do GPS num lugar diferente da superfície: a linha pode começar com o nome
// do caminhão ("Western Star 5700XE: 1024x1024 ..."), e vale a linha do caminhão que está sendo dirigido
// (as sem nome valem para os outros).
// "tela_inteira": a superfície é a tela toda do veículo, que o jogo monta com o mapa e a interface dele
// por cima (relógio, barras de ícones, como nos Ford). Tem o mesmo tamanho de outras (o painel de
// instrumentos), então só vale a superfície onde o jogo desenha o mapa do GPS. Com ela, a Central
// cobre a tela toda e o mapa do GPS fica com o jogo. "proporcao=LxA": formato em que a tela aparece
// na cabine (a superfície é esticada), para a Central ser desenhada nele.
struct Size { UINT w, h; UINT x0, y0, x1, y1; bool flipX, flipY; char truck[64]; uint8_t screen; bool composite; UINT pw, ph; };
constexpr int kMaxSizes = 160;  // linhas de tela do .ini (ATS + ETS2 + caminhões de mod calibrados)
Size g_extraSizes[kMaxSizes];
void drop_vehicle_surfaces_taken_as_screen2();  // com g_texMutex
int g_extraCount = 0;
std::unordered_set<ID3D11Resource *> g_composites;  // superfícies onde o jogo desenha o mapa do GPS (g_texMutex)
std::atomic<bool> g_compositeTruck{false};  // o veículo dirigido tem linha "tela_inteira"
thread_local ID3D11Resource *t_curRT = nullptr;  // alvo de desenho atual deste contexto
bool g_calibrate = false;
char g_calTrucks[8][64] = {};  // "Nome do caminhão: calibrar" calibra só nesse caminhão
int g_calTruckCount = 0;
bool g_lastCalib = false;  // a última imagem enviada era a grade
// Auto-medição da tela (área visível + "de cabeça pra baixo", em qualquer caminhão). O app pede pela
// memória compartilhada; a DLL mostra na tela da cabine uma sequência de listras pretas e brancas
// (screen_logic::draw_code_pattern), copia a imagem final do jogo (o que o jogador vê) a cada uma e
// descobre qual pedaço da textura aparece na cabine e em que posição (screen_logic::CodeDecoder).
// Antes lia a superfície do jogo, que nunca recebe a nossa imagem (a Central entra trocando a view na
// hora de desenhar): o resultado era ruído e apagava o flipy certo.
bool g_orientActive = false;      // o app pediu a auto-medição e ainda não terminou
int g_orientPhase = 0;            // 1 = mostrando o quadro g_orientPattern, 2 = esperando a cópia dele
int g_orientPattern = 0;          // qual quadro de listras está na tela (0 preto, 1 branco, 2.. listras)
int g_orientShown = -1;           // o último quadro que upload_live mandou de fato para a textura
ULONGLONG g_orientBegan = 0, g_orientShownAt = 0;
ID3D11Texture2D *g_orientShot = nullptr;  // cópia de leitura da imagem final
void probe_stop();                         // exploração da tela inteira (mais abaixo)
extern bool g_probeActive;
screen_logic::CodeDecoder g_orientDec;
// superfícies que receberam as listras (a área medida vale para elas): largura, altura, tela inteira
struct OrientTarget { UINT w, h; bool composite; };
std::vector<OrientTarget> g_orientTargets;  // g_texMutex
// override por caminhão (lido de "central_ats_screen.auto.ini", gravado pela auto-medição):
// chave = código do caminhão em minúsculas; flip = bit1 flipX / bit2 flipY; áreas medidas por superfície
struct AreaFix { UINT w, h, x0, y0, x1, y1; bool composite; };
struct OrientFix { char truck[64]; uint32_t flip; AreaFix areas[4]; int areaCount; };
OrientFix g_orientFixes[160];
int g_orientFixCount = 0;
wchar_t g_iniPath[MAX_PATH] = {};
FILETIME g_iniTime = {};
char g_truck[200] = {};  // "marca modelo código" do caminhão atual, em minúsculas (da telemetria do plugin)

// ---------- "Modo tela": mexer na central pela tela da cabine ----------
// Uma tecla (padrão Insert; "tecla=0x.." no .ini, código virtual do Windows) liga/desliga.
// Ligado, o mouse do jogo vira um cursor na tela do GPS: o jogo recebe o mouse parado (a câmera
// não gira) e o clique esquerdo toca na central. A rodinha rola a tela.
UINT g_toggleKey = VK_INSERT;
float g_sensitivity = 1.0f;
HANDLE g_inputMapping = nullptr;
CentralInputShm *g_input = nullptr;
std::atomic<uint32_t> g_cursorVer{1};  // muda quando o cursor anda ou o modo liga/desliga
std::atomic<bool> g_mode{false};
// Insert de novo, com o modo tela ligado e um celular no suporte da cabine: o cursor passa para o celular
std::atomic<int> g_target{0};  // 0 = GPS do painel, 1 = segunda tela (celular)
float g_cx = 0.5f, g_cy = 0.5f;
bool g_buttonDown = false;
// rodinha: por padrão rola as listas da central; "rodinha=jogo" no .ini devolve ela para o jogo
// (zoom da cabine, se estiver configurado nos controles)
bool g_wheelToGame = false;
bool g_lupa = false;  // "lupa=1": modo tela também mostra a central grande no meio do jogo
// tela extra presa na cabine: campo de visão vertical da câmera, em graus ("tela_extra_fov=" no .ini)
float g_extraFov = 50.0f;
std::atomic<bool> g_placing{false};  // posicionando a tela extra (F9): o teclado e a rodinha são nossos
std::atomic<LONG> g_placeWheel{0};   // rodinha girada enquanto posiciona (muda o tamanho)
// TruckersMP (multiplayer): a DLL fica parada (não mexe no desenho do jogo online), a menos que o
// .ini tenha "truckersmp=permitir". O app e o plugin de telemetria continuam funcionando.
std::atomic<bool> g_mp{false};
bool g_mpAllowed = false;
// Câmera do retrovisor ("retrovisor=" no .ini, veja mirror_created); "retrovisor_trocar=1" inverte os lados
extern UINT g_mirLeft, g_mirRight;
extern bool g_mirTest, g_mirOn;
bool g_mirSwap = false;
char g_mirTrucks[16][64] = {};  // caminhões que têm câmera (nomes em minúsculas)
int g_mirTruckCount = 0;
bool g_mirAllTrucks = false;
// segurar o botão e arrastar rola as listas (como no celular); clique rápido = toque
float g_pressX = 0, g_pressY = 0, g_dragRest = 0;
bool g_dragged = false;

void open_input() {
  if (g_input) return;
  g_inputMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(CentralInputShm), CENTRAL_INPUT_SHM_NAME);
  if (!g_inputMapping) return;
  g_input = static_cast<CentralInputShm *>(MapViewOfFile(g_inputMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(CentralInputShm)));
  if (g_input) {
    memset(g_input, 0, sizeof(*g_input));
    g_input->magic = CENTRAL_INPUT_MAGIC;
    g_input->cursorX = g_cx;
    g_input->cursorY = g_cy;
  }
}

void set_mode(bool on) {
  if (g_mode == on) return;
  g_mode = on;
  g_buttonDown = false;
  g_target = 0;
  if (g_input) {
    g_input->target = 0;
    g_input->active = on ? 1 : 0;
  }
  ++g_cursorVer;
  log(on ? "Modo tela ligado" : "Modo tela desligado");
}

// movimento do mouse (contagens do DirectInput) -> cursor; cerca de 900 contagens atravessam a tela
void cursor_wheel(LONG z);

void cursor_move(LONG dx, LONG dy) {
  if (!dx && !dy) return;
  const float oldY = g_cy;
  const bool tall = g_target == 1;  // celular: em pé
  g_cx = (std::min)(1.0f, (std::max)(0.0f, g_cx + dx * g_sensitivity / (tall ? 450.0f : 900.0f)));
  g_cy = (std::min)(1.0f, (std::max)(0.0f, g_cy + dy * g_sensitivity / (tall ? 900.0f : 520.0f)));
  if (g_buttonDown) {
    if (!g_dragged && (std::fabs(g_cx - g_pressX) > 0.025f || std::fabs(g_cy - g_pressY) > 0.025f)) g_dragged = true;
    // arrastando: vira rolagem (em "passos" de rodinha: 120 = ~60 px na central)
    if (g_dragged) {
      g_dragRest += (g_cy - oldY) * 788.0f;
      const LONG step = static_cast<LONG>(g_dragRest);
      if (step) {
        g_dragRest -= step;
        cursor_wheel(step);
      }
    }
  }
  if (g_input) {
    g_input->cursorX = g_cx;
    g_input->cursorY = g_cy;
  }
  ++g_cursorVer;
}

void cursor_button(bool down) {
  if (down && !g_buttonDown) {
    g_pressX = g_cx;
    g_pressY = g_cy;
    g_dragged = false;
    g_dragRest = 0;
  } else if (!down && g_buttonDown && !g_dragged && g_input) {
    // soltou sem arrastar: é um toque, onde apertou
    g_input->clickX = g_pressX;
    g_input->clickY = g_pressY;
    MemoryBarrier();
    ++g_input->clickSeq;
  }
  g_buttonDown = down;
}

void cursor_wheel(LONG z) {
  if (!z || !g_input) return;
  g_input->wheel = z;
  MemoryBarrier();
  ++g_input->wheelSeq;
}

// ---------- Teclado do PC na central ----------
// Com o modo tela ligado e um campo de texto ativo na central (o app avisa em wantKeys), as teclas
// vão para a central e o jogo não as recebe (não dá para digitar "w" e o caminhão andar).
// Os caracteres vêm do WM_CHAR da janela do jogo, que já sabe Shift, acentos e o layout do teclado.
bool typing() { return g_mode && g_input && g_input->wantKeys; }
// o jogo não deve receber o teclado: digitando na central ou posicionando a tela extra (W/A/S/D andariam)
bool keys_taken() { return typing() || g_placing; }

void push_key(uint32_t k) {
  const uint32_t h = g_input->keyHead;
  g_input->keys[h % 64] = k;
  MemoryBarrier();
  g_input->keyHead = h + 1;
}

HWND g_gameWnd = nullptr;
WNDPROC g_origWndProc = nullptr;

// tecla apertada vinda do Raw Input (WM_INPUT) do teclado? (soltar passa, para nada ficar preso no jogo)
bool raw_key_press(LPARAM lp) {
  RAWINPUT ri;
  UINT size = sizeof(ri);
  if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) return false;
  return ri.header.dwType == RIM_TYPEKEYBOARD && !(ri.data.keyboard.Flags & RI_KEY_BREAK);
}

LRESULT CALLBACK game_wndproc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (typing()) {
    if (msg == WM_CHAR || msg == WM_SYSCHAR) {
      if (msg == WM_CHAR && wp >= 32 && wp != 127) push_key(static_cast<uint32_t>(wp));
      return 0;
    }
    if (msg == WM_KEYDOWN) {
      switch (wp) {
        case VK_BACK: case VK_RETURN: case VK_TAB: case VK_DELETE: case VK_LEFT: case VK_RIGHT: case VK_HOME: case VK_END:
          push_key(CENTRAL_KEY_VK | static_cast<uint32_t>(wp));
          break;
      }
    }
  }
  // digitando na central: o jogo também não recebe a tecla pelas mensagens da janela nem pelo Raw Input
  // (o DirectInput já é bloqueado em mouse_state/mouse_data). O WM_CHAR já foi gerado antes daqui.
  if (keys_taken()) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) return 0;
    if (msg == WM_INPUT && raw_key_press(lp)) return DefWindowProcW(wnd, msg, wp, lp);
  }
  return CallWindowProcW(g_origWndProc, wnd, msg, wp, lp);
}

// ---------- Teclado de baixo nível (WH_KEYBOARD_LL) ----------
// Desde a 1.62.3 o jogo também lê o teclado por um caminho que as mensagens da janela, o Raw Input e o
// DirectInput acima não pegam: digitando na central, a letra entrava nela e o caminhão também andava.
// O gancho de baixo nível vê a tecla antes de qualquer caminho do jogo; enquanto o teclado é nosso
// (keys_taken), a tecla apertada não segue para o Windows e a gente mesmo converte em caractere
// (ToUnicodeEx, no layout da janela do jogo, com acentos). Soltar sempre passa, para nada ficar preso.
// Ficam com o jogo: a tecla do modo tela e o Esc (o modo tela lê por GetAsyncKeyState), Shift/Ctrl/Alt/Win
// (Alt+Tab, letras maiúsculas) e as travas (Caps Lock).
HHOOK g_llHook = nullptr;
HANDLE g_llThread = nullptr;
DWORD g_llThreadId = 0;
std::atomic<bool> g_llActive{false};
std::atomic<uint8_t> g_keyDown[256] = {};  // estado das teclas visto pelo gancho (inclusive as seguradas)
std::atomic<long> g_llBlocked{0};

bool game_focused() {
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  return pid == GetCurrentProcessId();
}

// a Central (Ctrl+1) esta na frente: as teclas da tela extra valem do mesmo jeito, senao o F8
// parece morto para quem olha a Central por cima do jogo
bool central_foreground() {
  const HWND fg = GetForegroundWindow();
  if (!fg) return false;
  wchar_t cls[64] = {};
  if (!GetClassNameW(fg, cls, 64)) return false;
  return wcscmp(cls, L"CentralATSWindow") == 0;
}

// tecla apertada agora? Com o gancho ligado vale o estado dele: as teclas que ele segura não chegam
// ao GetAsyncKeyState (posicionando a tela extra com W/A/S/D, por exemplo)
bool key_is_down(int vk) {
  if (vk > 0 && vk < 256 && g_llActive) return g_keyDown[vk] != 0;
  return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

bool ll_passes(DWORD vk) {
  switch (vk) {
    case VK_ESCAPE:
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN:
    case VK_CAPITAL: case VK_NUMLOCK: case VK_SCROLL:
      return true;
  }
  return vk == g_toggleKey;
}

void ll_set_down(DWORD vk, bool d) {
  if (vk >= 256) return;
  g_keyDown[vk] = d ? 1 : 0;
  // o genérico (VK_SHIFT, VK_CONTROL, VK_MENU) acompanha o da esquerda/direita
  auto both = [&](int l, int r, int g) { g_keyDown[g] = (g_keyDown[l] || g_keyDown[r]) ? 1 : 0; };
  both(VK_LSHIFT, VK_RSHIFT, VK_SHIFT);
  both(VK_LCONTROL, VK_RCONTROL, VK_CONTROL);
  both(VK_LMENU, VK_RMENU, VK_MENU);
}

// tecla segurada enquanto digita na central: vira caractere (ou tecla de edição) para a central
void ll_type(const KBDLLHOOKSTRUCT &k) {
  switch (k.vkCode) {
    case VK_BACK: case VK_RETURN: case VK_TAB: case VK_DELETE: case VK_LEFT: case VK_RIGHT: case VK_HOME: case VK_END:
      push_key(CENTRAL_KEY_VK | k.vkCode);
      return;
  }
  BYTE state[256] = {};
  for (int vk = 0; vk < 256; ++vk)
    if (g_keyDown[vk]) state[vk] = 0x80;
  if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] |= 1;
  // Ctrl+Alt sozinhos não viram AltGr aqui: Ctrl+letra não é texto
  if (state[VK_CONTROL] && !state[VK_MENU]) return;
  const HKL hkl = GetKeyboardLayout(g_gameWnd ? GetWindowThreadProcessId(g_gameWnd, nullptr) : 0);
  wchar_t out[8] = {};
  // flags 0: o acento "morto" (´ ~ ^) fica guardado nesta thread do gancho e junta com a próxima letra
  const int n = ToUnicodeEx(k.vkCode, k.scanCode, state, out, 8, 0, hkl);
  for (int i = 0; i < n && i < 8; ++i)
    if (out[i] >= 32 && out[i] != 127) push_key(out[i]);
}

LRESULT CALLBACK ll_keyboard(int code, WPARAM wp, LPARAM lp) {
  if (code == HC_ACTION) {
    const auto &k = *reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
    const bool press = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
    ll_set_down(k.vkCode, press);
    if (press && keys_taken() && game_focused() && !ll_passes(k.vkCode)) {
      if (typing()) ll_type(k);
      if (g_llBlocked++ == 0) log("Teclado: teclas seguradas antes de chegar ao jogo (gancho de baixo nivel)");
      return 1;
    }
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}

// o gancho de baixo nível precisa de uma thread com fila de mensagens
DWORD WINAPI ll_thread(LPVOID self) {
  MSG m;
  PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);  // cria a fila antes de avisar que está pronta
  g_llHook = SetWindowsHookExW(WH_KEYBOARD_LL, ll_keyboard, static_cast<HMODULE>(self), 0);
  g_llActive = g_llHook != nullptr;
  log(g_llHook ? "Teclado: gancho de baixo nivel ligado" : "Teclado: nao deu para ligar o gancho de baixo nivel (erro %lu)", GetLastError());
  while (GetMessageW(&m, nullptr, 0, 0) > 0) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  g_llActive = false;
  if (g_llHook) UnhookWindowsHookEx(g_llHook);
  g_llHook = nullptr;
  return 0;
}

void start_ll_keyboard() {
  if (g_llThread) return;
  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&ll_keyboard), &self);
  g_llThread = CreateThread(nullptr, 0, ll_thread, self, 0, &g_llThreadId);
}

void stop_ll_keyboard() {
  if (!g_llThread) return;
  PostThreadMessageW(g_llThreadId, WM_QUIT, 0, 0);
  WaitForSingleObject(g_llThread, 2000);
  CloseHandle(g_llThread);
  g_llThread = nullptr;
  g_llThreadId = 0;
}

void hook_game_window(IDXGISwapChain *swap);

// cursor redondo (branco com borda escura) desenhado por cima da central, em coordenadas da textura
void draw_cursor(uint8_t *out, UINT tw, UINT th, int px, int py, int r) {
  for (int y = py - r - 1; y <= py + r + 1; ++y) {
    if (y < 0 || y >= static_cast<int>(th)) continue;
    for (int x = px - r - 1; x <= px + r + 1; ++x) {
      if (x < 0 || x >= static_cast<int>(tw)) continue;
      const int d2 = (x - px) * (x - px) + (y - py) * (y - py);
      if (d2 > (r + 1) * (r + 1)) continue;
      uint8_t *p = out + (static_cast<size_t>(y) * tw + x) * 4;
      const uint8_t v = d2 > r * r ? 20 : 255;
      p[0] = p[1] = p[2] = v;
      p[3] = 255;
    }
  }
}

// composite = a superfície é a tela inteira montada pelo jogo. Em caminhão em que a tela inteira tem
// o MESMO tamanho do mapa (Scania 2025: 1024x1024), a linha da tela inteira precisa ser a escolhida
// para ela — antes o size_for devolvia a primeira (a do mapa, uma faixa) e a Central saía pequena.
const Size *size_for(const D3D11_TEXTURE2D_DESC &d, bool composite = false) {
  const Size *generic = nullptr, *genericComp = nullptr, *truckFirst = nullptr, *truckComp = nullptr,
             *truckPlain = nullptr;
  for (int i = 0; i < g_extraCount; ++i) {
    const Size &z = g_extraSizes[i];
    if (d.Width != z.w || d.Height != z.h) continue;
    if (!z.truck[0]) {
      if (z.composite) {
        if (!genericComp) genericComp = &z;
      } else if (!generic) {
        generic = &z;
      }
      continue;
    }
    if (g_truck[0] && screen_logic::truck_matches(g_truck,z.truck)) {
      if (!truckFirst) truckFirst = &z;
      if (z.composite) {
        if (!truckComp) truckComp = &z;
      } else if (!truckPlain) {
        truckPlain = &z;
      }
    }
  }
  // tela inteira usa a linha "tela_inteira"; o mapa usa a linha sem ela (mesmo tamanho nos Scania)
  if (composite) return truckComp ? truckComp : (truckPlain ? truckPlain : (truckFirst ? truckFirst : (genericComp ? genericComp : generic)));
  return truckPlain ? truckPlain : (truckFirst ? truckFirst : generic);
}


// grade de calibração: em todos ("calibrar") ou só no caminhão que está sendo dirigido
bool calibrating() {
  if (g_calibrate) return true;
  for (int i = 0; i < g_calTruckCount; ++i)
    if (g_truck[0] && screen_logic::truck_matches(g_truck,g_calTrucks[i])) return true;
  return false;
}
// Grade de calibração: 8x8 casas, cada uma com o número "linha coluna" (00..77)
// flipX/flipY: a imagem é espelhada na hora de subir para a textura (o .ini), então o número é
// desenhado já espelhado — na tela ele aparece de pé e legível
void draw_calibration(uint8_t *out, UINT w, UINT h, bool flipX = false, bool flipY = false) {
  static const char *font[10] = {"111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
                                 "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111"};
  for (UINT y = 0; y < h; ++y) {
    for (UINT x = 0; x < w; ++x) {
      const UINT col = x * 8 / w, row = y * 8 / h;
      uint8_t *p = out + (static_cast<size_t>(y) * w + x) * 4;
      const bool line = (x * 8 % w) < 8 || (y * 8 % h) < 8;
      static const uint8_t pal[8][3] = {{230, 60, 60}, {240, 150, 40}, {230, 210, 40}, {60, 190, 70},
                                        {40, 170, 220}, {60, 90, 230}, {150, 70, 220}, {220, 70, 170}};
      const float shade = 0.45f + 0.55f * (row % 2 ? 0.6f : 1.0f);
      p[0] = line ? 255 : static_cast<uint8_t>(pal[col][0] * shade);
      p[1] = line ? 255 : static_cast<uint8_t>(pal[col][1] * shade);
      p[2] = line ? 255 : static_cast<uint8_t>(pal[col][2] * shade);
      p[3] = 255;
      // número da casa no meio: dois dígitos (linha, coluna), cada pixel da fonte vira um bloco
      const UINT cw = w / 8, ch = h / 8, s = (std::max)(2u, cw / 14);
      const UINT lx = x - col * cw, ly = y - row * ch;
      const UINT tx0 = cw / 2 - 4 * s, ty0 = ch / 2 - 3 * s;
      if (lx >= tx0 && ly >= ty0 && lx < tx0 + 8 * s && ly < ty0 + 5 * s) {
        UINT gx = (lx - tx0) / s, gy = (ly - ty0) / s;
        const UINT digit = gx < 3 ? row : (gx >= 4 && gx < 7 ? col : 99);
        UINT fx = gx < 3 ? gx : gx - 4;
        if (flipY) gy = 4 - gy;
        if (flipX) fx = 2 - fx;
        if (digit < 10 && font[digit][gy * 3 + fx] == '1') p[0] = p[1] = p[2] = 0;
      }
    }
  }
}

// ---------- Auto-medição: override por caminhão gravado pela própria DLL ----------
// Fica em "central_ats_screen.auto.ini", ao lado do .ini gerado (que nunca é tocado). Formato:
//   codigo.do.caminhao [flipx] [flipy] quadro [area=1024x1024:X0,Y0,X1,Y1] [area=1024x1024i:...]
// ("i" depois do tamanho = tela inteira). Uma linha por caminhão. É lido depois do .ini principal e
// sobrescreve o flip e a área desse caminhão. A calibração manual do app apaga a linha do caminhão.
void lower_ascii(char *s);  // definida mais abaixo

void orient_fix_path(wchar_t *out) {
  wcscpy_s(out, MAX_PATH, g_iniPath);
  wchar_t *dot = wcsrchr(out, L'.');
  if (dot) wcscpy_s(dot, MAX_PATH - (dot - out), L".auto.ini");
}

// "area=WxH[i]:X0,Y0,X1,Y1" (várias na mesma linha)
int parse_area_fixes(const char *line, AreaFix (&out)[4]) {
  int n = 0;
  for (const char *p = strstr(line, "area="); p && n < 4; p = strstr(p + 5, "area=")) {
    AreaFix a = {};
    if (sscanf_s(p + 5, "%ux%u", &a.w, &a.h) != 2) continue;
    const char *colon = strchr(p, ':');
    if (!colon) continue;
    a.composite = colon[-1] == 'i';
    if (sscanf_s(colon + 1, "%u,%u,%u,%u", &a.x0, &a.y0, &a.x1, &a.y1) != 4) continue;
    if (!a.w || !a.h || a.x1 <= a.x0 || a.y1 <= a.y0 || a.x1 > a.w || a.y1 > a.h) continue;
    out[n++] = a;
  }
  return n;
}

void load_orientation_fixes() {
  g_orientFixCount = 0;
  wchar_t path[MAX_PATH];
  orient_fix_path(path);
  FILE *f = nullptr;
  if (_wfopen_s(&f, path, L"r") || !f) return;
  char line[400];
  int old = 0;
  while (fgets(line, sizeof(line), f) && g_orientFixCount < 160) {
    char truck[64] = {};
    if (sscanf_s(line, "%63s", truck, static_cast<unsigned>(sizeof(truck))) != 1) continue;
    // só vale o que foi medido na imagem final ("quadro"). As linhas sem essa marca vieram da medição
    // antiga, que lia a superfície errada: valiam como "sem flip" e tiravam o flipy certo do .ini.
    if (!strstr(line, " quadro")) {
      ++old;
      continue;
    }
    lower_ascii(truck);
    OrientFix &fx = g_orientFixes[g_orientFixCount++];
    fx = {};
    strcpy_s(fx.truck, truck);
    if (strstr(line, "flipx")) fx.flip |= 1;
    if (strstr(line, "flipy")) fx.flip |= 2;
    fx.areaCount = parse_area_fixes(line, fx.areas);
  }
  fclose(f);
  if (g_orientFixCount) log("Auto-medicao: %d caminhao(oes) com ajuste medido no .auto.ini", g_orientFixCount);
  if (old) log("Orientacao: ignorando %d ajuste(s) antigo(s) do .auto.ini (medidos do jeito velho); vale o flip do .ini", old);
}

// aplica o override no caminhão atual: devolve true se mudou flipX/flipY de alguma Size dele
bool apply_orientation_fix(uint32_t flip) {
  if (!g_truck[0]) return false;
  bool changed = false;
  for (int i = 0; i < g_extraCount; ++i) {
    Size &z = g_extraSizes[i];
    if (!z.truck[0] || !screen_logic::truck_matches(g_truck,z.truck)) continue;
    const bool fx = (flip & 1) != 0, fy = (flip & 2) != 0;
    if (z.flipX != fx || z.flipY != fy) {
      z.flipX = fx;
      z.flipY = fy;
      changed = true;
    }
  }
  return changed;
}

const char *truck_key() {
  const char *id = strrchr(g_truck, ' ');
  return id ? id + 1 : g_truck;
}

// aplica a área medida: muda as linhas desse caminhão para essa superfície; se o caminhão não tem linha
// própria (caminhão de mod usando a linha geral), cria uma só para ele, com o resto copiado da geral
// A proporção da tela física deste caminhão, se alguma linha dele tem "proporcao=" (a tela do painel é
// a mesma, seja qual for a superfície). A área medida em pixels da textura nem sempre tem a proporção
// da tela: no Scania 2025 a parte do mapa que aparece é 506x345 (1,47) numa tela 16:9, e a Central
// saía esticada para os lados.
bool truck_aspect(UINT &pw, UINT &ph) {
  for (int i = 0; i < g_extraCount; ++i) {
    const Size &z = g_extraSizes[i];
    if (!z.truck[0] || z.screen || !z.pw || !z.ph || !screen_logic::truck_matches(g_truck, z.truck)) continue;
    pw = z.pw;
    ph = z.ph;
    return true;
  }
  return false;
}

bool apply_area_fix(const AreaFix &a) {
  if (!g_truck[0]) return false;
  bool found = false, changed = false;
  UINT apw = 0, aph = 0;
  const bool aspect = truck_aspect(apw, aph);
  for (int i = 0; i < g_extraCount; ++i) {
    Size &z = g_extraSizes[i];
    if (!z.truck[0] || z.screen || z.w != a.w || z.h != a.h || z.composite != a.composite) continue;
    if (!screen_logic::truck_matches(g_truck, z.truck)) continue;
    found = true;
    if (!z.pw && aspect) {
      z.pw = apw;
      z.ph = aph;
      changed = true;
    }
    if (z.x0 != a.x0 || z.y0 != a.y0 || z.x1 != a.x1 || z.y1 != a.y1) {
      z.x0 = a.x0;
      z.y0 = a.y0;
      z.x1 = a.x1;
      z.y1 = a.y1;
      changed = true;
    }
  }
  if (found || g_extraCount >= kMaxSizes) return changed;
  D3D11_TEXTURE2D_DESC d = {};
  d.Width = a.w;
  d.Height = a.h;
  const Size *base = size_for(d, a.composite);
  Size &z = g_extraSizes[g_extraCount++];
  z = base ? *base : Size{};
  z.w = a.w;
  z.h = a.h;
  z.x0 = a.x0;
  z.y0 = a.y0;
  z.x1 = a.x1;
  z.y1 = a.y1;
  z.screen = 0;
  z.composite = a.composite;
  if (!z.pw && aspect) {
    z.pw = apw;
    z.ph = aph;
  }
  strcpy_s(z.truck, truck_key());
  return true;
}

// o caminhão dirigido tem ajuste medido? aplica (chamar depois de ler o .ini e ao trocar de caminhão)
bool apply_fixes_for_truck() {
  if (!g_truck[0]) return false;
  bool changed = false;
  for (int i = 0; i < g_orientFixCount; ++i) {
    const OrientFix &fx = g_orientFixes[i];
    if (strcmp(fx.truck, truck_key()) != 0) continue;
    for (int k = 0; k < fx.areaCount; ++k) changed = apply_area_fix(fx.areas[k]) || changed;
    changed = apply_orientation_fix(fx.flip) || changed;
  }
  return changed;
}

// Grava o resultado da auto-medição no .auto.ini (reescreve o arquivo com a linha do caminhão atual).
// As áreas já medidas de outras superfícies desse caminhão continuam (junta com as novas).
void save_orientation_fix(uint32_t flip, const std::vector<AreaFix> &areas) {
  if (!g_truck[0]) return;
  // o código "marca modelo id" não serve como chave: usa o truckId (última palavra), em minúsculas.
  const char *key = truck_key();
  std::vector<std::string> lines;
  std::vector<AreaFix> all;
  wchar_t path[MAX_PATH];
  orient_fix_path(path);
  FILE *f = nullptr;
  if (_wfopen_s(&f, path, L"r") == 0 && f) {
    char line[400];
    while (fgets(line, sizeof(line), f)) {
      char first[64] = {};
      if (sscanf_s(line, "%63s", first, static_cast<unsigned>(sizeof(first))) != 1) continue;
      lower_ascii(first);
      if (strcmp(first, key) == 0) {  // substitui esta (guardando as áreas medidas antes)
        AreaFix old[4];
        if (strstr(line, " quadro"))
          for (int k = 0, n = parse_area_fixes(line, old); k < n; ++k) all.push_back(old[k]);
        continue;
      }
      lines.push_back(line);
      if (!lines.back().empty() && lines.back().back() != '\n') lines.back() += '\n';
    }
    fclose(f);
  }
  for (const AreaFix &a : areas) {
    all.erase(std::remove_if(all.begin(), all.end(), [&](const AreaFix &o) { return o.w == a.w && o.h == a.h && o.composite == a.composite; }),
              all.end());
    all.push_back(a);
  }
  if (all.size() > 4) all.erase(all.begin(), all.end() - 4);
  std::string nl = key;
  if (flip & 1) nl += " flipx";
  if (flip & 2) nl += " flipy";
  nl += " quadro";  // medido na imagem final (as linhas sem essa marca são ignoradas)
  for (const AreaFix &a : all) {
    char b[80];
    _snprintf_s(b, _TRUNCATE, " area=%ux%u%s:%u,%u,%u,%u", a.w, a.h, a.composite ? "i" : "", a.x0, a.y0, a.x1, a.y1);
    nl += b;
  }
  lines.push_back(nl + "\n");
  if (_wfopen_s(&f, path, L"w") != 0 || !f) return;
  for (const auto &l : lines) fputs(l.c_str(), f);
  fclose(f);
  log("Auto-medicao: gravado no .auto.ini: %s", nl.c_str());
  load_orientation_fixes();
}

void lower_ascii(char *s) {
  for (; *s; ++s) *s = static_cast<char>(tolower(static_cast<unsigned char>(*s)));
}

void load_size_config(HMODULE self) {
  if (self) {
    GetModuleFileNameW(self, g_iniPath, MAX_PATH);
    wchar_t *dot = wcsrchr(g_iniPath, L'.');
    if (dot) wcscpy_s(dot, MAX_PATH - (dot - g_iniPath), L".ini");
  }
  g_extraCount = 0;
  g_calibrate = false;
  g_calTruckCount = 0;
  g_lupa = false;
  g_mirOn = g_mirTest = false;
  g_mirLeft = g_mirRight = 0;
  g_mirSwap = false;
  g_mirTruckCount = 0;
  g_mirAllTrucks = false;
  WIN32_FILE_ATTRIBUTE_DATA fa = {};
  if (GetFileAttributesExW(g_iniPath, GetFileExInfoStandard, &fa)) g_iniTime = fa.ftLastWriteTime;
  FILE *f = nullptr;
  if (_wfopen_s(&f, g_iniPath, L"r") || !f) {
    log("Sem central_ats_screen.ini: so medindo as telas (linhas uso:)");
    return;
  }
  char raw[200];
  int lineNo = 0;
  std::vector<screen_logic::Area> areas;  // para conferir as linhas no fim (avisos no log)
  while (fgets(raw, sizeof(raw), f) && g_extraCount < kMaxSizes) {
    ++lineNo;
    // "Nome do caminhão: 1024x1024 ..." -> separa o nome (antes do ':')
    char truck[64] = {};
    char *line = raw;
    char *colon = strchr(raw, ':');
    const char *eq = strchr(raw, '=');
    if (colon && (!eq || colon < eq) && colon - raw < 63) {
      memcpy(truck, raw, colon - raw);
      for (char *e = truck + strlen(truck); e > truck && e[-1] == ' '; --e) e[-1] = 0;
      lower_ascii(truck);
      line = colon + 1;
      while (*line == ' ') ++line;
    }
    if (strstr(line, "calibrar")) {
      if (!truck[0]) g_calibrate = true;
      else if (g_calTruckCount < 8) strcpy_s(g_calTrucks[g_calTruckCount++], truck);
      continue;
    }
    unsigned key = 0;
    if (sscanf_s(line, "tecla=%x", &key) == 1 && key > 0 && key < 256) {
      g_toggleKey = key;
      continue;
    }
    if (strstr(line, "lupa=1")) {
      g_lupa = true;
      continue;
    }
    UINT ml = 0, mr = 0;
    if (strstr(line, "retrovisor=teste")) {
      g_mirOn = g_mirTest = true;
      continue;
    }
    if (strncmp(line, "retrovisor=", 11) == 0 && sscanf_s(line + 11, "%u %u", &ml, &mr) == 2 && strchr(line, 'x') == nullptr) {
      g_mirOn = true;
      g_mirLeft = ml;
      g_mirRight = mr;
      // "Nome do caminhão: retrovisor=N M" liga só nesse caminhão; sem nome, em todos
      if (!truck[0]) g_mirAllTrucks = true;
      else if (g_mirTruckCount < 16) strcpy_s(g_mirTrucks[g_mirTruckCount++], truck);
      continue;
    }
    if (strstr(line, "retrovisor_trocar=1")) {
      g_mirSwap = true;
      continue;
    }
    if (strstr(line, "rodinha=rolar")) {
      g_wheelToGame = false;
      continue;
    }
    if (strstr(line, "truckersmp=permitir")) {
      g_mpAllowed = true;
      continue;
    }
    if (strstr(line, "rodinha=jogo")) {
      g_wheelToGame = true;
      continue;
    }
    float fov = 0;
    if (sscanf_s(line, "tela_extra_fov=%f", &fov) == 1 && fov > 10 && fov < 150) {
      g_extraFov = fov;
      continue;
    }
    float sens = 0;
    if (sscanf_s(line, "sensibilidade=%f", &sens) == 1 && sens > 0.05f && sens < 20) {
      g_sensitivity = sens;
      continue;
    }
    // "1024x1024 X0 Y0 X1 Y1": "flipy"/"flipx" = a tela do painel mostra a imagem virada; "tela2" =
    // superfície de um acessório (GPS de celular, navegador portátil) que mostra a segunda tela
    screen_logic::Area a;
    if (!screen_logic::parse_area(line, truck, a)) continue;
    a.line = lineNo;
    areas.push_back(a);
    Size &z = g_extraSizes[g_extraCount++];
    z = {a.w, a.h, a.x0, a.y0, a.x1, a.y1, a.flipX, a.flipY, {}, static_cast<uint8_t>(a.screen ? 1 : 0), a.composite, a.pw, a.ph};
    strcpy_s(z.truck, truck);
  }
  fclose(f);
  // linhas que nunca valem (duas para a mesma tela) ou com área inválida: avisa em vez de calar
  for (const std::string &w : screen_logic::validate_areas(areas)) log("AVISO: %s", w.c_str());
  for (int i = 0; i < g_extraCount; ++i) {
    const Size &z = g_extraSizes[i];
    log("Tela configurada: %s%s%ux%u, area %u,%u - %u,%u%s%s%s%s", z.truck, z.truck[0] ? ": " : "", z.w, z.h, z.x0, z.y0, z.x1, z.y1,
        z.flipX ? " flipx" : "", z.flipY ? " flipy" : "", z.screen ? " (segunda tela)" : "", z.composite ? " (tela inteira)" : "");
  }
    if (g_calibrate) log("Modo calibracao: desenhando grade numerada nas telas");
  // ajustes de orientação aprendidos pela auto-orientação (central_ats_screen.auto.ini)
  load_orientation_fixes();
  for (int i = 0; i < g_calTruckCount; ++i)
    log("Modo calibracao so no caminhao: %s (AVISO: a grade fica no lugar da Central ate terminar ou cancelar a calibracao)", g_calTrucks[i]);
  if (g_mirTest) log("Camera do retrovisor: modo teste (o GPS mostra cada superficie com o numero dela)");
  else if (g_mirOn) log("Camera do retrovisor ligada: esquerda %u, direita %u%s, %s", g_mirLeft, g_mirRight, g_mirSwap ? " (lados trocados)" : "",
                        g_mirAllTrucks ? "em todos os caminhoes" : "so nos caminhoes com a linha no .ini");
  for (int i = 0; i < g_mirTruckCount; ++i) log("  com camera: %s", g_mirTrucks[i]);
}

const CentralAtsTelemetry *g_tel = nullptr;  // telemetria do plugin (nome do caminhão, setas)

// A cada 2 s: o .ini mudou? (recarrega sem reiniciar o jogo) e qual caminhão está sendo dirigido
void refresh_config_and_truck() {
  static ULONGLONG last = 0;
  const ULONGLONG now = GetTickCount64();
  if (now - last < 2000) return;
  last = now;
  bool changed = false;
  WIN32_FILE_ATTRIBUTE_DATA fa = {};
  if (g_iniPath[0] && GetFileAttributesExW(g_iniPath, GetFileExInfoStandard, &fa) && CompareFileTime(&fa.ftLastWriteTime, &g_iniTime) != 0) {
    log("central_ats_screen.ini mudou: recarregando");
    load_size_config(nullptr);
    changed = true;
  }
  // nome do caminhão: da memória da telemetria do plugin
  static HANDLE map = nullptr;
  const CentralAtsTelemetry *&tel = g_tel;
  if (!tel) {
    map = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_ATS_SHM_NAME);
    if (map) tel = static_cast<const CentralAtsTelemetry *>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(CentralAtsTelemetry)));
  }
  if (tel) {
    char now_truck[200] = {};
    _snprintf_s(now_truck, _TRUNCATE, "%.63s %.63s %.63s", tel->truckBrand, tel->truckName, tel->truckId);
    lower_ascii(now_truck);
        if (strcmp(now_truck, g_truck) != 0) {
      strcpy_s(g_truck, now_truck);
      log("Caminhao: %s", g_truck);
      // o .auto.ini é lido de novo aqui porque pode ter sido gravado pela auto-medição da sessão anterior
      load_orientation_fixes();
      changed = true;
    }
  }
  if (changed) {
    // área e flip medidos para este caminhão. Também depois de reler o .ini: antes o ajuste só era
    // aplicado ao trocar de caminhão, e qualquer gravação no .ini (calibrar, app) apagava ele até lá
    if (apply_fixes_for_truck()) {
      UINT pw = 0, ph = 0;
      truck_aspect(pw, ph);
      log("Auto-medicao: usando a area/orientacao medida para %s (proporcao da tela %s%ux%u)", truck_key(), pw ? "" : "da area, ", pw, ph);
    }
    ++g_cursorVer;  // redesenha as telas com a área certa
    bool comp = false;
    for (int i = 0; i < g_extraCount; ++i)
      comp = comp || (g_extraSizes[i].composite && g_truck[0] && screen_logic::truck_matches(g_truck,g_extraSizes[i].truck));
    g_compositeTruck = comp;
    std::lock_guard<std::mutex> lock(g_texMutex);
    g_notScreen.clear();  // os tamanhos de tela podem ter mudado
    drop_vehicle_surfaces_taken_as_screen2();
  }
}

bool is_screen_candidate(const D3D11_TEXTURE2D_DESC &d) {
  bool swap = false;
  return (d.BindFlags & D3D11_BIND_RENDER_TARGET) && (d.BindFlags & D3D11_BIND_SHADER_RESOURCE) && d.ArraySize == 1 &&
         d.SampleDesc.Count == 1 && is_rgba8(d.Format, swap) && d.Width >= 128 && d.Width <= 2048 && d.Height >= 64 && d.Height <= 2048;
}

// composite: a superfície é uma das que o jogo usa para montar a tela inteira (só se sabe depois de
// ver o jogo desenhar o mapa do GPS nela; ao ser criada, ainda não)
// O veículo atual monta a tela inteira numa superfície deste tamanho? Os ônibus da DLC (Scania Touring,
// MAN Lion's) e o Volvo VNL/VNR do ATS 1.62 usam 512x256, o mesmo tamanho do navegador portátil
// (segunda tela): nesses, 512x256 é a tela do veículo, não o acessório.
bool truck_composite_size(UINT w, UINT h) {
  if (!g_truck[0]) return false;
  for (int i = 0; i < g_extraCount; ++i) {
    const Size &z = g_extraSizes[i];
    if (z.composite && z.w == w && z.h == h && z.truck[0] && screen_logic::truck_matches(g_truck,z.truck)) return true;
  }
  return false;
}

// O veículo atual também usa este tamanho? Inclui as cópias reduzidas da tela do veículo (metade),
// que não são o acessório da segunda tela: o painel do Bronco, por exemplo, é 512x256, metade do
// console 1024x512, e antes era tomado pelo "GPS de celular" e aparecia com a central duplicada.
bool truck_screen_related_size(UINT w, UINT h) {
  if (!g_truck[0]) return false;
  for (int i = 0; i < g_extraCount; ++i) {
    const Size &z = g_extraSizes[i];
    if (!z.composite || !z.truck[0] || !screen_logic::truck_matches(g_truck,z.truck)) continue;
    if (w == z.w && h == z.h) return true;
    if (w * 2 == z.w && h * 2 == z.h) return true;  // cópia reduzida da tela do veículo
    if (w == z.w && h * 2 == z.h) return true;      // faixa do mesmo painel (ex.: 512x256 num 512x512)
    if (w * 2 == z.w && h == z.h) return true;
  }
  return false;
}

bool is_live_gps(const D3D11_TEXTURE2D_DESC &d, bool composite = false) {
  if (!is_screen_candidate(d)) return false;
  const bool vehicleSurface = truck_composite_size(d.Width, d.Height);
  for (int i = 0; i < g_extraCount; ++i) {
    const Size &z = g_extraSizes[i];
    if (d.Width != z.w || d.Height != z.h) continue;
    if (z.screen && vehicleSurface) continue;  // é a tela do veículo, não a segunda tela
    if (!z.composite || composite) return true;
  }
  return false;
}

void on_live_created(ID3D11Device *dev, const D3D11_TEXTURE2D_DESC &d, ID3D11Texture2D *tex) {
  D3D11_TEXTURE2D_DESC sd = d;
  sd.Usage = D3D11_USAGE_DEFAULT;
  sd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  sd.CPUAccessFlags = 0;
  sd.MiscFlags = 0;
  ID3D11Texture2D *src = nullptr;
  if (FAILED(dev->CreateTexture2D(&sd, nullptr, &src)) || !src) {
    log("Nao consegui preparar a copia da tela ao vivo");
    return;
  }
  LiveTarget t = {tex, src, d, false, 0, 0, 0, GetTickCount64(), false, false, false};
  if (!truck_composite_size(d.Width, d.Height))
    for (int i = 0; i < g_extraCount; ++i)
      if (g_extraSizes[i].w == d.Width && g_extraSizes[i].h == d.Height && g_extraSizes[i].screen) t.screen = 1;
  // o painel do Bronco (512x256) é metade do console (1024x512): é tela do veículo, não o acessório.
  // Fica só como observação (a cópia do jogo que ensina qual é a tela inteira), sem receber imagem.
  if (t.screen && !truck_composite_size(d.Width, d.Height) && truck_screen_related_size(d.Width, d.Height)) t.watch = true;
  is_rgba8(d.Format, t.swapRB);
  tex->AddRef();
  std::lock_guard<std::mutex> lock(g_texMutex);
  t.composite = g_composites.count(tex) != 0;
  g_notScreen.erase(tex);
  g_live.push_back(t);
  g_anyLive = true;
  log("Tela ao vivo encontrada (%ux%u, formato %d, %u niveis)%s. A central vai aparecer nela.", d.Width, d.Height, d.Format, d.MipLevels,
      t.watch ? ", tela do veiculo (sem imagem)" : t.screen ? ", segunda tela" : t.composite ? ", tela inteira" : "");
  // acessório na cabine: avisa o app para abrir a página da segunda tela (o evento vive até o jogo fechar)
  static HANDLE seen = nullptr;
  if (t.screen && !t.watch && !seen) seen = CreateEventW(nullptr, TRUE, TRUE, CENTRAL_SCREEN2_SEEN_NAME);
}

LiveTarget *live_for(ID3D11Resource *res) {
  for (auto &t : g_live)
    if (t.rt == res) return &t;
  return nullptr;
}


// O jogo voltou a desenhar numa tela que tínhamos largado (ou que existia antes do .ini mudar):
// pega de novo. Superfícies que não são telas ficam numa lista para não conferir toda hora.
void adopt_if_screen(ID3D11Resource *res) {
  bool composite = false;
  {
    std::lock_guard<std::mutex> lock(g_texMutex);
    if (live_for(res) || g_notScreen.count(res)) return;
    composite = g_composites.count(res) != 0;
  }
  ID3D11Texture2D *tex = nullptr;
  D3D11_TEXTURE2D_DESC d = {};
  if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&tex))) && tex) tex->GetDesc(&d);
  if (!tex || !is_live_gps(d, composite)) {
    if (tex) tex->Release();
    std::lock_guard<std::mutex> lock(g_texMutex);
    if (g_notScreen.size() > 4096) g_notScreen.clear();
    g_notScreen.insert(res);
    return;
  }
  ID3D11Device *dev = nullptr;
  tex->GetDevice(&dev);
  if (dev) {
    log("Tela em uso de novo: pegando a tela %ux%u", d.Width, d.Height);
    on_live_created(dev, d, tex);
    dev->Release();
  }
  tex->Release();
}
// ---------- Câmera do retrovisor ----------
// O jogo desenha várias imagens por quadro (a cena, os espelhos, reflexos...). Cada superfície de
// desenho ganha um número na ordem em que o jogo cria (é a mesma ordem toda vez que o jogo abre).
// "retrovisor=teste": o GPS mostra uma de cada vez, 4 s cada, com o número em cima, para achar os espelhos.
// "retrovisor=N M": com a seta para a esquerda mostra a N, para a direita a M.
// A imagem vem para a memória por uma cópia de leitura (sem esperar a placa de vídeo) e entra na
// tela do GPS no lugar da Central.
struct MirrorRt { ID3D11Texture2D *tex; D3D11_TEXTURE2D_DESC desc; UINT id; long drawn; };
std::vector<MirrorRt> g_mirrors;  // g_texMutex
UINT g_mirNextId = 0;
long g_presentCount = 0;
ID3D11Texture2D *g_mirStage = nullptr;
ID3D11Texture2D *g_mirStageFor = nullptr;  // de qual superfície é a cópia de leitura
bool g_mirPending = false;
std::vector<uint8_t> g_camBuf;  // BGRA
UINT g_camW = 0, g_camH = 0;
uint32_t g_camSeq = 0;
bool g_camActive = false;
using CreateTexture2D_t = HRESULT(STDMETHODCALLTYPE *)(ID3D11Device *, const D3D11_TEXTURE2D_DESC *, const D3D11_SUBRESOURCE_DATA *, ID3D11Texture2D **);
extern CreateTexture2D_t g_origCreateTexture2D;

// bytes por pixel dos formatos que sabemos converter (0 = não sabe)
UINT cam_bpp(DXGI_FORMAT f) {
  switch (f) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R11G11B10_FLOAT:
      return 4;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_TYPELESS:
      return 8;
    default:
      return 0;
  }
}

float half_to_float(uint16_t h) {
  const uint32_t e = (h >> 10) & 31, m = h & 1023;
  float v = e == 0 ? m / 1024.0f / 16384.0f : e == 31 ? 65504.0f : (1.0f + m / 1024.0f) * std::ldexp(1.0f, static_cast<int>(e) - 15);
  return (h & 0x8000) ? -v : v;
}

// float pequeno (6 bits de mantissa no R/G, 5 no B, expoente de 5 bits)
float small_float(uint32_t bits, int mbits) {
  const uint32_t e = bits >> mbits, m = bits & ((1u << mbits) - 1);
  if (e == 0) return m / static_cast<float>(1u << mbits) / 16384.0f;
  if (e == 31) return 65504.0f;
  return (1.0f + m / static_cast<float>(1u << mbits)) * std::ldexp(1.0f, static_cast<int>(e) - 15);
}

// imagem em cor "linear" (antes do ajuste final do jogo): aproxima com raiz quadrada e corta no branco
uint8_t hdr_to_byte(float v) {
  if (!(v > 0)) return 0;
  v = v / (1.0f + v) * 1.6f;
  return static_cast<uint8_t>((std::min)(1.0f, std::sqrt(v)) * 255.0f);
}

void cam_convert_row(DXGI_FORMAT f, const uint8_t *src, uint8_t *out, UINT w) {
  for (UINT x = 0; x < w; ++x, out += 4) {
    uint8_t r = 0, g = 0, b = 0;
    switch (f) {
      case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_TYPELESS:
      case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        b = src[x * 4]; g = src[x * 4 + 1]; r = src[x * 4 + 2];
        break;
      case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_TYPELESS: {
        uint32_t p; memcpy(&p, src + x * 4, 4);
        r = static_cast<uint8_t>((p & 1023) >> 2); g = static_cast<uint8_t>(((p >> 10) & 1023) >> 2); b = static_cast<uint8_t>(((p >> 20) & 1023) >> 2);
        break;
      }
      case DXGI_FORMAT_R11G11B10_FLOAT: {
        uint32_t p; memcpy(&p, src + x * 4, 4);
        r = hdr_to_byte(small_float(p & 2047, 6)); g = hdr_to_byte(small_float((p >> 11) & 2047, 6)); b = hdr_to_byte(small_float(p >> 22, 5));
        break;
      }
      case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_TYPELESS: {
        uint16_t h[3]; memcpy(h, src + x * 8, 6);
        r = hdr_to_byte(half_to_float(h[0])); g = hdr_to_byte(half_to_float(h[1])); b = hdr_to_byte(half_to_float(h[2]));
        break;
      }
      default:  // RGBA 8 bits
        r = src[x * 4]; g = src[x * 4 + 1]; b = src[x * 4 + 2];
    }
    out[0] = b; out[1] = g; out[2] = r; out[3] = 255;
  }
}

// número grande no canto (modo teste): fonte 3x5
void cam_stamp_number(UINT n) {
  static const char *font[10] = {"111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
                                 "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111"};
  char txt[8];
  sprintf_s(txt, "%u", n);
  const UINT s = (std::max)(4u, g_camH / 22), len = static_cast<UINT>(strlen(txt));
  const UINT bw = (len * 4 + 1) * s, bh = 7 * s;
  for (UINT y = 0; y < bh && y < g_camH; ++y) {
    for (UINT x = 0; x < bw && x < g_camW; ++x) {
      uint8_t *p = g_camBuf.data() + (static_cast<size_t>(y) * g_camW + x) * 4;
      const UINT gx = x / s, gy = y / s;
      bool on = false;
      if (gy >= 1 && gy <= 5 && gx >= 1) {
        const UINT ci = (gx - 1) / 4, cx = (gx - 1) % 4;
        if (ci < len && cx < 3) on = font[txt[ci] - '0'][(gy - 1) * 3 + cx] == '1';
      }
      p[0] = on ? 0 : 0; p[1] = on ? 230 : 0; p[2] = on ? 255 : 0;  // amarelo no preto
    }
  }
}

UINT g_mirLeft = 0, g_mirRight = 0;  // números escolhidos no .ini (0 = nenhum)
bool g_mirTest = false;
bool g_mirOn = false;

void mirror_created(const D3D11_TEXTURE2D_DESC &d, ID3D11Texture2D *tex) {
  if (!(d.BindFlags & D3D11_BIND_RENDER_TARGET) || d.SampleDesc.Count != 1 || d.ArraySize != 1 || !cam_bpp(d.Format) ||
      d.Width < 128 || d.Width > 2048 || d.Height < 64 || d.Height > 2048)
    return;
  std::lock_guard<std::mutex> lock(g_texMutex);
  const UINT id = ++g_mirNextId;  // conta sempre, para o número ser o mesmo com ou sem teste
  if (!g_mirOn) return;
  if (!g_mirTest && id != g_mirLeft && id != g_mirRight) return;
  if (g_mirrors.size() >= 64) return;
  tex->AddRef();
  g_mirrors.push_back({tex, d, id, 0});
  log("retrovisor: superficie %u: %ux%u fmt %d", id, d.Width, d.Height, d.Format);
}

void mirror_drawn(ID3D11Resource *res) {
  for (auto &m : g_mirrors)
    if (m.tex == res) ++m.drawn;
}

// seta: esquerda -1, direita 1, nenhuma (ou pisca-alerta) 0. A luz pisca: segura 1,2 s
int blinker_side() {
  static ULONGLONG leftAt = 0, rightAt = 0;
  if (!g_tel) return 0;
  const ULONGLONG now = GetTickCount64();
  if (g_tel->blinkerLeft) leftAt = now;
  if (g_tel->blinkerRight) rightAt = now;
  const bool l = now - leftAt < 1200, r = now - rightAt < 1200;
  if (l == r) return 0;
  return l ? -1 : 1;
}

// o caminhão dirigido agora tem câmera? (linha com o nome dele no .ini, ou uma sem nome = todos)
bool truck_has_camera() {
  if (g_mirAllTrucks) return true;
  for (int i = 0; i < g_mirTruckCount; ++i)
    if (g_truck[0] && screen_logic::truck_matches(g_truck,g_mirTrucks[i])) return true;
  return false;
}

// modo teste: troca de superfície a cada 4 s, só entre as que o jogo está desenhando
const MirrorRt *test_pick() {
  static ULONGLONG next = 0;
  static size_t at = 0;
  static UINT showing = 0;
  const ULONGLONG now = GetTickCount64();
  if (now >= next) {
    next = now + 4000;
    for (size_t k = 1; k <= g_mirrors.size(); ++k) {
      const MirrorRt &m = g_mirrors[(at + k) % g_mirrors.size()];
      if (m.drawn > 0) {
        at = (at + k) % g_mirrors.size();
        break;
      }
    }
    for (auto &m : g_mirrors) m.drawn = 0;
    if (at < g_mirrors.size() && g_mirrors[at].id != showing) {
      showing = g_mirrors[at].id;
      log("retrovisor teste: mostrando a superficie %u (%ux%u fmt %d)", showing, g_mirrors[at].desc.Width, g_mirrors[at].desc.Height, g_mirrors[at].desc.Format);
    }
  }
  return at < g_mirrors.size() ? &g_mirrors[at] : nullptr;
}

void update_camera(ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  g_presentCount++;
  if (!g_mirOn) {
    g_camActive = false;
    return;
  }
  ID3D11Texture2D *pick = nullptr;
  D3D11_TEXTURE2D_DESC pd = {};
  UINT pickId = 0;
  {
    std::lock_guard<std::mutex> lock(g_texMutex);
    const MirrorRt *m = nullptr;
    if (g_mirTest) {
      m = g_mirrors.empty() ? nullptr : test_pick();
    } else if (const int side = truck_has_camera() ? blinker_side() : 0) {
      const UINT want = ((side > 0) != g_mirSwap) ? g_mirRight : g_mirLeft;
      for (const auto &x : g_mirrors)
        if (x.id == want) m = &x;
    }
    if (m) {
      pick = m->tex;
      pd = m->desc;
      pickId = m->id;
    }
  }
  const bool was = g_camActive;
  if (!pick) {
    if (was) log("retrovisor: desligado");
    g_camActive = false;
    g_mirPending = false;
    return;
  }
  // ~12 vezes por segundo
  static ULONGLONG last = 0;
  const ULONGLONG now = GetTickCount64();
  if (now - last < 80) return;
  last = now;
  // 1) a cópia pedida antes já chegou? lê sem esperar a placa de vídeo
  if (g_mirPending && g_mirStage && g_mirStageFor == pick) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(g_mirStage, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) return;  // ainda copiando
    g_camW = pd.Width;
    g_camH = pd.Height;
    g_camBuf.resize(static_cast<size_t>(g_camW) * g_camH * 4);
    for (UINT y = 0; y < g_camH; ++y)
      cam_convert_row(pd.Format, static_cast<const uint8_t *>(m.pData) + static_cast<size_t>(y) * m.RowPitch,
                      g_camBuf.data() + static_cast<size_t>(y) * g_camW * 4, g_camW);
    ctx->Unmap(g_mirStage, 0);
    if (g_mirTest) cam_stamp_number(pickId);
    ++g_camSeq;
    if (!was && !g_mirTest) log("retrovisor: mostrando a superficie %u", pickId);
    g_camActive = true;
  }
  // 2) pede a próxima cópia
  if (!g_mirStage || g_mirStageFor != pick) {
    D3D11_TEXTURE2D_DESC sd = pd;
    sd.MipLevels = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    D3D11_TEXTURE2D_DESC have = {};
    if (g_mirStage) g_mirStage->GetDesc(&have);
    if (!g_mirStage || have.Width != sd.Width || have.Height != sd.Height || have.Format != sd.Format) {
      if (g_mirStage) g_mirStage->Release();
      g_mirStage = nullptr;
      if (FAILED(g_origCreateTexture2D(dev, &sd, nullptr, &g_mirStage)) || !g_mirStage) {
        log("retrovisor: nao consegui criar a copia de leitura da superficie %u", pickId);
        g_mirStageFor = nullptr;
        g_mirPending = false;
        return;
      }
    }
    g_mirStageFor = pick;
    g_mirPending = false;
  }
  // superfície com vários níveis: copia só o primeiro (a imagem inteira)
  ctx->CopySubresourceRegion(g_mirStage, 0, 0, 0, 0, pick, 0, nullptr);
  g_mirPending = true;
}

// o que define a imagem preparada em buf (para reaproveitar entre telas iguais)
struct BufKey {
  UINT tw, th;
  const void *area;
  UINT mip;
  uint32_t seq, cur;
  bool full, calib, swapRB, cursor;
  bool operator==(const BufKey &o) const {
    return tw == o.tw && th == o.th && area == o.area && mip == o.mip && seq == o.seq && cur == o.cur && full == o.full &&
           calib == o.calib && swapRB == o.swapRB && cursor == o.cursor;
  }
};
BufKey g_bufKey = {};
bool g_bufKeyOk = false;

// Atualiza nossas cópias (todos os níveis) com a imagem mais nova da Central
extern std::atomic<bool> g_wholeActive;  // definida mais abaixo (tela inteira já achada)

void upload_live(ID3D11DeviceContext *ctx) {
  if (!g_anyLive || !open_frames() || g_frame->magic != CENTRAL_SCREEN_MAGIC) return;
  // o app pediu a auto-medição (calibState = CENTRAL_CALIB_REQUEST): começa a mandar as listras
  // (vale também para a tela inteira: a medição é na imagem final, então qualquer tela que apareça na
  // cabine serve; se as listras não aparecerem, nada é gravado)
  if (g_frame->calibState == CENTRAL_CALIB_REQUEST && !g_orientActive) {
    if (g_probeActive) {  // as listras da exploração atrapalhariam a medição
      log("Explorar: parei (o app pediu o Auto-corrigir de novo)");
      probe_stop();
    }
    g_orientActive = true;
    g_orientPhase = 1;
    g_orientPattern = 0;
    g_orientShown = -1;
    g_orientDec.reset();
    g_orientBegan = GetTickCount64();
    {
      std::lock_guard<std::mutex> lock(g_texMutex);
      g_orientTargets.clear();
    }
    const_cast<CentralScreenHeader *>(g_frame)->calibState = CENTRAL_CALIB_MEASURING;
    ++g_cursorVer;
    log("Auto-medicao pedida: listras na tela da cabine, lendo na imagem do jogo (area visivel e orientacao)");
  }
  // Central fechada há mais de 3 s: deixa o GPS normal do jogo
  if (GetTickCount64() - g_frame->updatedTick > 3000) {
    g_liveHasImage = false;
    return;
  }
  const bool cam = g_camActive && !g_camBuf.empty();
  // com a câmera, a "versão" da imagem é a do espelho (bit alto para não confundir com a da Central)
  const uint32_t seq = cam ? (g_camSeq | 0x80000000u) : g_frame->seq;
  if (!cam && (seq & 1)) return;
  const uint32_t sw = cam ? g_camW : g_frame->width, sh = cam ? g_camH : g_frame->height;
  const uint32_t sstride = cam ? g_camW * 4 : g_frame->stride;
  if (!sw || !sh || (!cam && sh * sstride > CENTRAL_SCREEN_MAX_BYTES)) return;
  // no máximo 25 vezes por segundo: isto roda no mesmo processamento que desenha o jogo
  static ULONGLONG lastUpload = 0;
  const ULONGLONG nowMs = GetTickCount64();
  if (nowMs - lastUpload < 40) return;
  const uint8_t *src = cam ? g_camBuf.data() : central_screen_pixels(g_frame);
  static std::vector<uint8_t> buf;
  std::lock_guard<std::mutex> lock(g_texMutex);
  const uint32_t cur = g_cursorVer;
  // veículo com a tela inteira já achada: a Central vai só nela (o mapa do GPS por baixo fica com o jogo)
  bool whole = false;
  if (g_compositeTruck)
    for (const auto &t : g_live) whole = whole || t.composite;
    bool did = false;
  for (auto &t : g_live) {
    if (t.screen) continue;  // a segunda tela é com upload_live2
    if (!g_orientActive && t.seq == seq && t.cur == cur) continue;
    if (t.composite != whole) continue;
    did = true;
    const Size *z = size_for(t.desc, t.composite);
    // primeira vez (ou calibrando, ou sem área): a textura inteira, com o resto preto;
    // depois só a área da tela do painel (bem menos dados para a placa de vídeo a cada quadro)
    const bool calib = calibrating();
    // proporção da área visível (largura << 16 | altura): o app desenha a Central nesse formato
    if (!cam) {
      const uint32_t area = z && z->pw && z->ph ? (z->pw << 16 | z->ph)
                            : z ? ((z->x1 - z->x0) << 16 | (z->y1 - z->y0)) : (t.desc.Width << 16 | t.desc.Height);
      if (g_frame->reserved != area) const_cast<CentralScreenHeader *>(g_frame)->reserved = area;
    }
    // saindo da calibração: manda a textura inteira de novo (apaga a grade fora da área)
    const bool full = calib || g_lastCalib || g_orientActive || !z || (t.seq == 0 && t.cur == 0);
    for (UINT mip = 0; mip < t.desc.MipLevels; ++mip) {
      const UINT tw = (std::max)(1u, t.desc.Width >> mip), th = (std::max)(1u, t.desc.Height >> mip);
      const size_t bytes = static_cast<size_t>(tw) * th * 4;
      if (buf.size() < bytes) buf.resize(bytes);
      // a mesma imagem já foi preparada para outra tela igual (o jogo costuma ter duas ao mesmo tempo): reaproveita
      const BufKey key = {tw, th, z, mip, seq, cur, full, calib, t.swapRB, g_mode && g_target == 0 && !cam};
      const bool reuse = g_bufKeyOk && key == g_bufKey;
      if (full && !reuse) memset(buf.data(), 0, bytes);
      const UINT ax0 = (z ? z->x0 : 0) >> mip, ay0 = (z ? z->y0 : 0) >> mip;
      const UINT ax1 = (std::min)(tw, (std::max)(ax0 + 1, (z ? z->x1 : t.desc.Width) >> mip));
      const UINT ay1 = (std::min)(th, (std::max)(ay0 + 1, (z ? z->y1 : t.desc.Height) >> mip));
      if (reuse) {
        // já está pronta em buf
  } else if (g_orientActive) {
        // auto-medição: o quadro de listras da vez na textura INTEIRA (sem flip e sem área: é isso que se mede)
        screen_logic::draw_code_pattern(buf.data(), tw, th, g_orientPattern);
  } else if (calib) {
        draw_calibration(buf.data(), tw, th, z && z->flipX, z && z->flipY);
  } else {
        // a Central vai só na área que o painel mostra; o resto fica preto
        const UINT aw = ax1 - ax0, ah = ay1 - ay0;
        const bool fx = z && z->flipX, fy = z && z->flipY;
        // redução com média: cada pixel da tela é a média dos pixels da Central que caem nele
        // (bem mais nítido que pegar um pixel só, principalmente nas letras)
        for (UINT y = ay0; y < ay1; ++y) {
          const UINT dy = fy ? (ay1 - 1 - y) : (y - ay0);
          const UINT sy0 = static_cast<UINT>(static_cast<uint64_t>(dy) * sh / ah);
          const UINT sy1 = (std::max)(sy0 + 1, static_cast<UINT>(static_cast<uint64_t>(dy + 1) * sh / ah));
          uint8_t *out = buf.data() + static_cast<size_t>(y) * tw * 4;
          for (UINT x = ax0; x < ax1; ++x) {
            const UINT dx = fx ? (ax1 - 1 - x) : (x - ax0);
            const UINT sx0 = static_cast<UINT>(static_cast<uint64_t>(dx) * sw / aw);
            const UINT sx1 = (std::max)(sx0 + 1, static_cast<UINT>(static_cast<uint64_t>(dx + 1) * sw / aw));
            UINT b = 0, g = 0, r = 0, n = 0;
            for (UINT yy = sy0; yy < sy1 && yy < sh; ++yy) {
              const uint8_t *p = src + static_cast<size_t>(yy) * sstride + static_cast<size_t>(sx0) * 4;
              for (UINT xx = sx0; xx < sx1 && xx < sw; ++xx, p += 4) {
                b += p[0];
                g += p[1];
                r += p[2];
                ++n;
              }
            }
            if (!n) n = 1;
            // a câmera já vem em BGRA, como a Central
            const bool swap = t.swapRB;
            out[x * 4 + 0] = static_cast<uint8_t>((swap ? r : b) / n);
            out[x * 4 + 1] = static_cast<uint8_t>(g / n);
            out[x * 4 + 2] = static_cast<uint8_t>((swap ? b : r) / n);
            out[x * 4 + 3] = 255;
          }
        }
        if (g_mode && g_target == 0 && !cam) {
          const float cx = fx ? 1.0f - g_cx : g_cx, cy = fy ? 1.0f - g_cy : g_cy;
          draw_cursor(buf.data(), tw, th, static_cast<int>(ax0 + cx * aw), static_cast<int>(ay0 + cy * ah),
                      (std::max)(2, static_cast<int>(aw / 70)));
        }
      }
      g_bufKey = key;
      g_bufKeyOk = true;
      if (full) {
        ctx->UpdateSubresource(t.src, mip, nullptr, buf.data(), tw * 4, 0);
      } else {
        D3D11_BOX box = {ax0, ay0, 0, ax1, ay1, 1};
        ctx->UpdateSubresource(t.src, mip, &box, buf.data() + (static_cast<size_t>(ay0) * tw + ax0) * 4, tw * 4, 0);
      }
    }
    t.seq = (cam || g_frame->seq == seq) ? seq : 0;
    t.ready = true;
    t.cur = cur;
    if (g_orientActive) {
      bool known = false;
      for (const auto &o : g_orientTargets) known = known || (o.w == t.desc.Width && o.h == t.desc.Height && o.composite == t.composite);
      if (!known) g_orientTargets.push_back({t.desc.Width, t.desc.Height, t.composite});
    }
  }
  if (did) {
    lastUpload = nowMs;
    g_lastCalib = calibrating();
    // o quadro de listras da vez acabou de ir para a textura: daqui conta o tempo até a cabine mostrar
    if (g_orientActive && g_orientShown != g_orientPattern) {
      g_orientShown = g_orientPattern;
      g_orientShownAt = nowMs;
    }
  }
    if (!g_liveHasImage) log("Primeira imagem da Central enviada para a tela ao vivo");
  g_liveHasImage = true;
}

// Segunda tela: a textura inteira do acessório recebe a outra página da Central (sem cursor nem câmera).
// Central sem a segunda tela aberta: o acessório mostra o GPS normal do jogo.
void upload_live2(ID3D11DeviceContext *ctx) {
  if (!g_anyLive) return;
  bool any = false;
  for (const auto &t : g_live) any = any || (t.screen && !t.watch);
  if (!any || !open_frames2() || g_frame2->magic != CENTRAL_SCREEN_MAGIC) return;
  if (GetTickCount64() - g_frame2->updatedTick > 3000) {
    g_live2HasImage = false;
    return;
  }
  const uint32_t seq = g_frame2->seq;
  if (seq & 1) return;
  const uint32_t sw = g_frame2->width, sh = g_frame2->height, sstride = g_frame2->stride;
  if (!sw || !sh || sh * sstride > CENTRAL_SCREEN_MAX_BYTES) return;
  static ULONGLONG lastUpload = 0;
  const ULONGLONG nowMs = GetTickCount64();
  if (nowMs - lastUpload < 40) return;
  const uint8_t *src = central_screen_pixels(g_frame2);
  static std::vector<uint8_t> buf;
  std::lock_guard<std::mutex> lock(g_texMutex);
  const uint32_t cur = g_cursorVer;
  bool did = false;
  for (auto &t : g_live) {
    if (!t.screen || t.watch || (t.seq == seq && t.cur == cur)) continue;
    did = true;
    const Size *z = size_for(t.desc);
    const bool fx = z && z->flipX, fy = z && z->flipY;
    // só a área que o acessório mostra (o .ini pode recortar: o GPS de celular mostra uma faixa da
    // textura); o app desenha a página no formato dessa área
    const UINT X0 = z ? z->x0 : 0, Y0 = z ? z->y0 : 0;
    const UINT X1 = z && z->x1 > z->x0 ? z->x1 : t.desc.Width, Y1 = z && z->y1 > z->y0 ? z->y1 : t.desc.Height;
    const uint32_t area = ((X1 - X0) << 16) | (Y1 - Y0);
    if (g_frame2->reserved != area) const_cast<CentralScreenHeader *>(g_frame2)->reserved = area;
    for (UINT mip = 0; mip < t.desc.MipLevels; ++mip) {
      const UINT tw = (std::max)(1u, t.desc.Width >> mip), th = (std::max)(1u, t.desc.Height >> mip);
      const size_t bytes = static_cast<size_t>(tw) * th * 4;
      if (buf.size() < bytes) buf.resize(bytes);
      memset(buf.data(), 0, bytes);
      const UINT ax0 = X0 >> mip, ay0 = Y0 >> mip;
      const UINT ax1 = (std::min)(tw, (std::max)(ax0 + 1, X1 >> mip)), ay1 = (std::min)(th, (std::max)(ay0 + 1, Y1 >> mip));
      const UINT aw = ax1 - ax0, ah = ay1 - ay0;
      for (UINT y = ay0; y < ay1; ++y) {
        const UINT dy = fy ? ay1 - 1 - y : y - ay0;
        const UINT sy0 = static_cast<UINT>(static_cast<uint64_t>(dy) * sh / ah);
        const UINT sy1 = (std::max)(sy0 + 1, static_cast<UINT>(static_cast<uint64_t>(dy + 1) * sh / ah));
        uint8_t *out = buf.data() + static_cast<size_t>(y) * tw * 4;
        for (UINT x = ax0; x < ax1; ++x) {
          const UINT dx = fx ? ax1 - 1 - x : x - ax0;
          const UINT sx0 = static_cast<UINT>(static_cast<uint64_t>(dx) * sw / aw);
          const UINT sx1 = (std::max)(sx0 + 1, static_cast<UINT>(static_cast<uint64_t>(dx + 1) * sw / aw));
          UINT b = 0, g = 0, r = 0, n = 0;
          for (UINT yy = sy0; yy < sy1 && yy < sh; ++yy) {
            const uint8_t *p = src + static_cast<size_t>(yy) * sstride + static_cast<size_t>(sx0) * 4;
            for (UINT xx = sx0; xx < sx1 && xx < sw; ++xx, p += 4) {
              b += p[0];
              g += p[1];
              r += p[2];
              ++n;
            }
          }
          if (!n) n = 1;
          out[x * 4 + 0] = static_cast<uint8_t>((t.swapRB ? r : b) / n);
          out[x * 4 + 1] = static_cast<uint8_t>(g / n);
          out[x * 4 + 2] = static_cast<uint8_t>((t.swapRB ? b : r) / n);
          out[x * 4 + 3] = 255;
        }
      }
      if (g_mode && g_target == 1) {  // modo tela no celular
        const float cx = fx ? 1.0f - g_cx : g_cx, cy = fy ? 1.0f - g_cy : g_cy;
        draw_cursor(buf.data(), tw, th, static_cast<int>(ax0 + cx * aw), static_cast<int>(ay0 + cy * ah), (std::max)(2, static_cast<int>(aw / 32)));
      }
      if (calibrating()) draw_calibration(buf.data(), tw, th, fx, fy);  // a grade mostra se a imagem está virada
      ctx->UpdateSubresource(t.src, mip, nullptr, buf.data(), tw * 4, 0);
    }
    t.seq = g_frame2->seq == seq ? seq : 0;
    t.cur = cur;
    t.ready = true;
  }
  if (did) lastUpload = nowMs;
  if (!g_live2HasImage) log("Primeira imagem da segunda tela enviada");
  g_live2HasImage = true;
}

// ---------- Troca na hora de desenhar a cabine ----------
// Quando a cabine vai usar a imagem da tela (o jogo liga a "view" no shader), entregamos a nossa.
struct SrvSwap { ID3D11ShaderResourceView *game; ID3D11ShaderResourceView *ours; uint8_t screen; bool watch; ID3D11Resource *res; };
std::mutex g_srvMutex;
std::vector<SrvSwap> g_srvSwaps;
std::atomic<long> g_statBinds{0}, g_statCopies{0}, g_statSwaps{0}, g_statSrvCreated{0};

void on_srv_created(ID3D11Device *dev, ID3D11Resource *res, const D3D11_SHADER_RESOURCE_VIEW_DESC *desc, ID3D11ShaderResourceView *srv) {
  ID3D11Texture2D *src = nullptr;
  uint8_t screen = 0;
  bool watch = false;
  {
    std::lock_guard<std::mutex> lock(g_texMutex);
    LiveTarget *t = live_for(res);
    if (!t) return;
    src = t->src;
    screen = t->screen;
    watch = t->watch;
    src->AddRef();
  }
  ID3D11ShaderResourceView *ours = nullptr;
  const HRESULT hr = dev->CreateShaderResourceView(src, desc, &ours);  // recurso nosso: o gancho não mexe
  src->Release();
  if (FAILED(hr) || !ours) {
    log("Nao consegui criar a view da Central (0x%08lX)", hr);
    return;
  }
  srv->AddRef();
  std::lock_guard<std::mutex> lock(g_srvMutex);
  g_srvSwaps.push_back({srv, ours, screen, watch, res});
  g_statSrvCreated++;
}

// só troca a tela que tem imagem da Central (a segunda tela pode estar fechada). Com a tela inteira achada,
// o mapa do GPS fica com o jogo: o painel de instrumentos de alguns caminhões mostra esse mapa
// (Volvo FH 2024), e a nossa cópia dele, parada, aparecia preta lá.
std::atomic<bool> g_wholeActive{false};
ID3D11ShaderResourceView *swap_for(ID3D11ShaderResourceView *v) {
  for (const auto &s : g_srvSwaps)
    if (s.game == v) {
      // só observação (tela do próprio veículo tomada como acessório): nunca entra a nossa view,
      // senão a tela do caminhão ficaria preta/parada
      if (s.watch) return nullptr;
      if (!s.screen && g_wholeActive) return nullptr;
      return (s.screen ? g_live2HasImage.load() : g_liveHasImage) ? s.ours : nullptr;
    }
  return nullptr;
}

// Tela inteira (veículos com "tela_inteira", como os Ford): o jogo monta a interface do carro numa
// superfície de rascunho, uma tela de cada vez (o painel de instrumentos, depois a tela do GPS, que
// recebe o mapa), e copia cada uma para a superfície final dela. A final da tela do GPS é a que lê o
// rascunho logo depois de ele receber o mapa; a do painel lê quando ele está com o painel (fica com o jogo).
// Medido na F-150 2023: mapa #13 -> rascunho #7 -> final #14 (tela do meio); rascunho #7 -> #8 (painel).
ID3D11Resource *g_scratch = nullptr;  // rascunho (g_texMutex)
ID3D11Resource *g_scratchFinal = nullptr;  // a final da tela do GPS desse rascunho: só uma (g_texMutex)
// a final foi pega só pela ordem (ao religar o carro): é provisória. Ao religar, o jogo pode montar as
// telas em outra ordem (o painel de instrumentos ficou na posição do GPS no MAN TGX); a confirmação
// pelo mapa (finish_frame_candidate) corrige.
bool g_finalByOrder = false;
std::atomic<bool> g_scratchHasMap{false};  // o rascunho recebeu o mapa e ninguém o leu ainda
// Ao ligar o carro, o jogo recria as telas e só desenha o mapa segundos depois. Enquanto não há tela
// inteira, a DLL anota quem copia o rascunho em cada quadro (na ordem); sabendo de uma vez anterior em
// que posição vem a tela do GPS, pega ela já, sem esperar o mapa. (g_texMutex)
std::atomic<bool> g_waitWhole{false};       // veículo com tela inteira, mas nenhuma achada agora
thread_local bool t_curFull = false;        // o alvo de desenho atual tem o tamanho da tela inteira
ID3D11Resource *g_frameScratch = nullptr;   // o rascunho lido neste quadro
ID3D11Resource *g_frameReaders[4] = {};     // quem copiou dele neste quadro, na ordem
int g_frameReaderCount = 0;
int g_learnedOrder = -1;                    // posição da tela do GPS entre elas (-1: ainda não sabe)
ID3D11Resource *g_frameCandidate = nullptr; // última cópia do rascunho com o mapa neste quadro
UINT diag_id(ID3D11Resource *res);

bool full_screen_size(ID3D11Resource *res) {
  ID3D11Texture2D *tex = nullptr;
  D3D11_TEXTURE2D_DESC d = {};
  if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&tex))) && tex) {
    tex->GetDesc(&d);
    tex->Release();
  }
  // só o tamanho das linhas "tela_inteira" DO VEÍCULO ATUAL (o mapa do GPS, 1024x1024, não é tela inteira).
  // Antes valia o de qualquer veículo: ao religar o ônibus (512x256), uma superfície 512x512 (tamanho do
  // Western Star 5700XE) era pega pela ordem como a tela dele, com a Central virada.
  if (!is_screen_candidate(d)) return false;
  return truck_composite_size(d.Width, d.Height);
}

ULONGLONG g_scratchSeen = 0;  // última vez que o rascunho recebeu o mapa (g_texMutex)

// Só uma tela inteira por vez (com g_texMutex): a nova entra; as outras que já recebiam a Central voltam
// a ser do jogo (param de receber a cópia), senão a Central aparece em duas telas
void keep_only_composite(ID3D11Resource *rt) {
  g_composites.clear();
  g_composites.insert(rt);
  g_scratchFinal = rt;
  g_notScreen.erase(rt);
  // larga as outras de vez (inclusive as "views" trocadas pela nossa, senão a cabine continuaria vendo a Central)
  std::lock_guard<std::mutex> lock2(g_srvMutex);
  for (size_t i = 0; i < g_live.size();) {
    LiveTarget &t = g_live[i];
    if (!t.composite || t.rt == rt) {
      ++i;
      continue;
    }
    for (size_t k = 0; k < g_srvSwaps.size();) {
      if (g_srvSwaps[k].res == t.rt) {
        g_srvSwaps[k].game->Release();
        g_srvSwaps[k].ours->Release();
        g_srvSwaps.erase(g_srvSwaps.begin() + k);
      } else {
        ++k;
      }
    }
    if (t_liveBound == t.rt) t_liveBound = nullptr;
    g_notScreen.insert(t.rt);
    t.rt->Release();
    t.src->Release();
    g_live.erase(g_live.begin() + i);
  }
}

// Superfícies pegas como segunda tela antes de saber o veículo, mas que são a tela dele (ônibus e Volvo
// VNL/VNR com 512x256): solta; o jogo volta a desenhar nelas e elas são pegas de novo do jeito certo.
// Chamar com g_texMutex (a ordem é g_texMutex e depois g_srvMutex).
void drop_vehicle_surfaces_taken_as_screen2() {
  std::lock_guard<std::mutex> lock2(g_srvMutex);
  size_t dropped = 0;
  for (size_t i = 0; i < g_live.size();) {
    LiveTarget &t = g_live[i];
    if (!t.screen || !truck_composite_size(t.desc.Width, t.desc.Height)) {
      ++i;
      continue;
    }
    for (size_t k = 0; k < g_srvSwaps.size();) {
      if (g_srvSwaps[k].res == t.rt) {
        g_srvSwaps[k].game->Release();
        g_srvSwaps[k].ours->Release();
        g_srvSwaps.erase(g_srvSwaps.begin() + k);
      } else {
        ++k;
      }
    }
    if (t_liveBound == t.rt) t_liveBound = nullptr;
    t.rt->Release();
    t.src->Release();
    g_live.erase(g_live.begin() + i);
    ++dropped;
  }
  if (dropped) log("Telas do veiculo que pareciam segunda tela: %zu soltas", dropped);
}

// O jogo leu o mapa do GPS (res, de g_srvSwaps) desenhando em t_curRT: t_curRT é o rascunho.
// Chamar sem g_srvMutex (a ordem dos travamentos é g_texMutex e depois g_srvMutex, como em prune_dead_targets).
void note_map_read(ID3D11Resource *res) {
  ID3D11Resource *rt = t_curRT;
  if (!rt || !res || res == rt) return;
  std::lock_guard<std::mutex> lock(g_texMutex);
  if (g_composites.count(res) || full_screen_size(res)) return;  // é a própria tela inteira sendo lida, não o mapa
  const ULONGLONG now = GetTickCount64();
  if (rt != g_scratch) {
    if (live_for(rt)) return;  // o mapa lido por uma tela nossa / pela cabine
    if (!full_screen_size(rt)) return;  // não tem o tamanho da tela inteira (a cena do jogo, por ex.)
    // o rascunho de antes ainda recebe o mapa: este é outro leitor, não troca (trocar a cada quadro fazia
    // a Central aparecer em duas telas)
    if (g_scratch && now - g_scratchSeen < 1000) return;
    // rascunho novo (o jogo recriou as telas ao desligar e ligar o carro, trocar de câmera...): as telas
    // inteiras antigas não valem mais, e o jogo pode reaproveitar os endereços delas para outras (o painel)
    g_scratch = rt;
    g_scratchFinal = nullptr;
    g_finalByOrder = false;
    g_composites.clear();
    log("Rascunho da tela do veiculo: #%u (o jogo desenha o mapa #%u nele)", diag_id(rt), diag_id(res));
  }
  g_scratchSeen = now;
  g_scratchHasMap = true;
}

// O jogo leu o rascunho desenhando em t_curRT: se o rascunho está com a tela do GPS, t_curRT é a final dela
void note_scratch_read() {
  ID3D11Resource *rt = t_curRT;
  if (!rt || rt == g_scratch || !full_screen_size(rt)) return;  // a cena do jogo também lê o rascunho
  const bool gps = g_scratchHasMap.exchange(false);
  std::lock_guard<std::mutex> lock(g_texMutex);
  // Escolhida pela ordem (religou o carro): ainda não vale só por receber o mapa, porque o painel de
  // instrumentos de alguns caminhões também recebe (DAF 2021, Volvo FH 2024...). Só confirma se for a
  // ÚLTIMA cópia com o mapa no quadro (finish_frame_candidate); por isso ela também vira candidata aqui.
  // Mesmo já escolhida, continua candidata: ao religar, a tela de mídia ainda está ligando e a última
  // cópia com o mapa pode ser o painel de instrumentos; finish_frame_candidate corrige depois.
  if (!gps) return;
  if (const LiveTarget *t = live_for(rt); t && !t->composite) return;  // é outra tela comum
  // Ainda não decide: em alguns caminhões o painel de instrumentos também desenha o mapa (Volvo FH 2024,
  // janela 1440x540 com um quadro de mapa) e é montado antes da tela do GPS no mesmo rascunho. A tela do
  // GPS é a ÚLTIMA cópia com mapa do quadro; quem decide é finish_frame_candidate, no fim do quadro.
  g_frameCandidate = rt;
}

// Já escolhida pelo mapa, mas em quadros seguidos a última cópia com o mapa é outra tela: a escolha foi
// feita cedo demais (religou o caminhão e a tela de mídia ainda estava ligando, então a última com o mapa
// era o painel de instrumentos, como no Volvo FH 2024 da 1.62.3). Com tantos quadros seguidos, troca.
constexpr int kSwitchFrames = 45;
ID3D11Resource *g_otherCandidate = nullptr;  // g_texMutex
int g_otherFrames = 0;

// fim do quadro (com g_texMutex): a última cópia do rascunho com o mapa é a tela do GPS
void finish_frame_candidate() {
  ID3D11Resource *rt = g_frameCandidate;
  g_frameCandidate = nullptr;
  if (!rt) return;
  if (g_scratchFinal && !g_finalByOrder) {
    if (rt == g_scratchFinal || g_composites.count(rt)) {
      g_otherCandidate = nullptr;
      g_otherFrames = 0;
      return;
    }
    if (rt != g_otherCandidate) {
      g_otherCandidate = rt;
      g_otherFrames = 0;
    }
    if (++g_otherFrames < kSwitchFrames) return;
    g_otherCandidate = nullptr;
    g_otherFrames = 0;
    log("Tela inteira do veiculo trocada: #%u era a ultima copia com o mapa em %d quadros seguidos (antes #%u)",
        diag_id(rt), kSwitchFrames, diag_id(g_scratchFinal));
    keep_only_composite(rt);
    return;
  }
  g_otherCandidate = nullptr;
  g_otherFrames = 0;
  // a última cópia com o mapa é a que já recebe a Central: a escolha pela ordem estava certa
  if (g_composites.count(rt)) {
    if (g_finalByOrder) log("Tela inteira do veiculo confirmada: #%u (ultima copia com o mapa)", diag_id(rt));
    g_finalByOrder = false;
    return;
  }
  const bool fix = g_scratchFinal != nullptr;
  keep_only_composite(rt);
  g_finalByOrder = false;
  log(fix ? "Tela inteira do veiculo corrigida: #%u (a da ordem era outra tela; esta recebe o mapa)"
          : "Tela inteira do veiculo encontrada: #%u (ultima copia do rascunho com o mapa no quadro)", diag_id(rt));
  // aprende em que ordem a tela do GPS é copiada do rascunho (para pegar logo ao religar o carro)
  for (int i = 0; i < g_frameReaderCount; ++i)
    if (g_frameReaders[i] == rt && g_learnedOrder != i) {
      g_learnedOrder = i;
      log("Ordem da tela do GPS no rascunho: %d", i + 1);
    }
}

// Esperando a tela inteira: o alvo atual (do tamanho dela) está lendo views; quem lê outra superfície do
// mesmo tamanho está copiando o rascunho. Anota a ordem e, se já sabe a posição da tela do GPS, pega.
void track_full_reads(ID3D11ShaderResourceView *const *views, UINT n) {
  ID3D11Resource *rt = t_curRT;
  if (!rt) return;
  for (UINT i = 0; i < n; ++i) {
    if (!views[i]) continue;
    ID3D11Resource *r = nullptr;
    views[i]->GetResource(&r);
    if (!r) continue;
    r->Release();  // só comparamos o endereço
    if (r == rt || !full_screen_size(r)) continue;
    std::lock_guard<std::mutex> lock(g_texMutex);
    if (r != g_frameScratch) {
      g_frameScratch = r;
      g_frameReaderCount = 0;
    }
    int at = -1;
    for (int k = 0; k < g_frameReaderCount; ++k)
      if (g_frameReaders[k] == rt) at = k;
    if (at < 0 && g_frameReaderCount < 4) {
      at = g_frameReaderCount;
      g_frameReaders[g_frameReaderCount++] = rt;
    }
    if (at < 0 || at != g_learnedOrder || g_composites.count(rt) || live_for(rt)) return;
    // o rascunho de antes ainda está em uso: não troca (só depois de o carro ser religado)
    if (g_scratch && r != g_scratch && GetTickCount64() - g_scratchSeen < 1000) return;
    // rascunho novo (o carro foi religado): a tela do GPS é a que vem nessa posição
    g_scratch = r;
    g_scratchSeen = GetTickCount64();
    keep_only_composite(rt);
    g_finalByOrder = true;
    log("Tela inteira do veiculo encontrada pela ordem: #%u (copia %d do rascunho #%u)", diag_id(rt), at + 1, diag_id(r));
    return;
  }
}

// ---------- Medição: quais superfícies a cabine usa ----------
struct RtInfo { UINT w, h, fmt, mips, id; long ps, rt; ULONGLONG last = 0; };
std::mutex g_diagMutex;
std::unordered_map<ID3D11Resource *, RtInfo> g_rtInfo;
std::unordered_map<ID3D11ShaderResourceView *, ID3D11Resource *> g_srvRes;
UINT g_rtNextId = 1;

void diag_texture_created(const D3D11_TEXTURE2D_DESC &d, ID3D11Texture2D *tex) {
  if (!is_screen_candidate(d)) return;
  std::lock_guard<std::mutex> lock(g_diagMutex);
  g_rtInfo[tex] = {d.Width, d.Height, static_cast<UINT>(d.Format), d.MipLevels, g_rtNextId++, 0, 0};
}

void diag_srv_created(ID3D11Resource *res, ID3D11ShaderResourceView *srv) {
  std::lock_guard<std::mutex> lock(g_diagMutex);
  if (g_rtInfo.count(res)) g_srvRes[srv] = res;
}

void diag_ps_bind(ID3D11ShaderResourceView *const *views, UINT n) {
  std::lock_guard<std::mutex> lock(g_diagMutex);
  if (g_srvRes.empty()) return;
  for (UINT i = 0; i < n; ++i) {
    if (!views[i]) continue;
    auto it = g_srvRes.find(views[i]);
    if (it != g_srvRes.end()) {
      auto r = g_rtInfo.find(it->second);
      if (r != g_rtInfo.end()) {
        r->second.ps++;
        // quem lê quem (uma vez cada par): mostra a corrente de telas, ex. mapa -> tela do carro -> painel
        auto c = t_curRT ? g_rtInfo.find(t_curRT) : g_rtInfo.end();
        static std::unordered_set<uint64_t> seen;
        if (c != g_rtInfo.end() && c->second.id != r->second.id && seen.size() < 80 &&
            seen.insert(static_cast<uint64_t>(c->second.id) << 32 | r->second.id).second)
          log("leitura: #%u (%ux%u) le #%u (%ux%u)", c->second.id, c->second.w, c->second.h, r->second.id, r->second.w, r->second.h);
      }
    }
  }
}

UINT diag_id(ID3D11Resource *res) {
  std::lock_guard<std::mutex> lock(g_diagMutex);
  auto r = g_rtInfo.find(res);
  return r != g_rtInfo.end() ? r->second.id : 0;
}

void diag_rt_bind(ID3D11Resource *res) {
  std::lock_guard<std::mutex> lock(g_diagMutex);
  auto r = g_rtInfo.find(res);
  if (r != g_rtInfo.end()) {
    r->second.rt++;
    r->second.last = GetTickCount64();
  }
}

// A cada 15 s: estado e as superfícies mais usadas pela cabine nesse intervalo
ULONGLONG g_statNext = 0;
int g_statReports = 0;
void maybe_report_stats() {
  const ULONGLONG now = GetTickCount64();
  if (g_statReports >= 12 || now < g_statNext) return;
  if (!g_statNext) { g_statNext = now + 10000; return; }
  g_statNext = now + 15000;
  g_statReports++;
  log("stats: telas %zu, GPS desenhado %ld, copias %ld, trocas na cabine %ld, imagem=%d",
      g_live.size(), g_statBinds.load(), g_statCopies.load(), g_statSwaps.load(), g_liveHasImage ? 1 : 0);
  std::vector<RtInfo> top;
  {
    std::lock_guard<std::mutex> lock(g_diagMutex);
    for (auto &kv : g_rtInfo) {
      if (kv.second.ps || kv.second.rt) top.push_back(kv.second);
      kv.second.ps = kv.second.rt = 0;
    }
  }
  std::sort(top.begin(), top.end(), [](const RtInfo &a, const RtInfo &b) { return a.ps > b.ps; });
  for (size_t i = 0; i < top.size() && i < 14; ++i)
    log("uso: %ux%u fmt %u mips %u  usada %ld  desenhada %ld  (#%u)", top[i].w, top[i].h, top[i].fmt, top[i].mips, top[i].ps, top[i].rt, top[i].id);
}


// ---------- Mapa do jogo para a Central ----------
// O meio da imagem do GPS (o mapa que o próprio jogo desenhou, com a rota dele) vai para a Central
// mostrar na tela de Mapa, ~5 vezes por segundo. A cópia é pedida à placa de vídeo aqui e lida só num
// quadro seguinte (sem esperar), para não travar o jogo.
HANDLE g_gmapMapping = nullptr;
CentralScreenHeader *g_gmap = nullptr;
ID3D11Texture2D *g_gmapStage = nullptr;
bool g_gmapPending = false, g_gmapFlipY = false, g_gmapSwap = false;
ULONGLONG g_gmapAt = 0;

bool gmap_open() {
  if (g_gmap) return true;
  const DWORD size = sizeof(CentralScreenHeader) + CENTRAL_GAMEMAP_SIZE * CENTRAL_GAMEMAP_SIZE * 4;
  g_gmapMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, CENTRAL_GAMEMAP_SHM_NAME);
  if (!g_gmapMapping) return false;
  g_gmap = static_cast<CentralScreenHeader *>(MapViewOfFile(g_gmapMapping, FILE_MAP_ALL_ACCESS, 0, 0, size));
  if (!g_gmap) return false;
  g_gmap->magic = CENTRAL_SCREEN_MAGIC;
  log("Mapa do jogo: pronto para mandar para a Central");
  return true;
}

void gmap_grab(ID3D11DeviceContext *ctx, const LiveTarget &t) {
  const UINT S = CENTRAL_GAMEMAP_SIZE;
  const ULONGLONG now = GetTickCount64();
  if (g_gmapPending || now - g_gmapAt < 200 || t.desc.Width < S || t.desc.Height < S || !gmap_open()) return;
  if (!g_gmapStage) {
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = d.Height = S;
    d.MipLevels = d.ArraySize = 1;
    d.Format = t.desc.Format;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Device *dev = nullptr;
    ctx->GetDevice(&dev);
    if (dev) {
      dev->CreateTexture2D(&d, nullptr, &g_gmapStage);
      dev->Release();
    }
    if (!g_gmapStage) return;
  }
  const UINT x0 = (t.desc.Width - S) / 2, y0 = (t.desc.Height - S) / 2;
  const D3D11_BOX box = {x0, y0, 0, x0 + S, y0 + S, 1};
  ctx->CopySubresourceRegion(g_gmapStage, 0, 0, 0, 0, t.rt, 0, &box);
  const Size *z = size_for(t.desc);
  g_gmapFlipY = z && z->flipY;
  g_gmapSwap = t.swapRB;
  g_gmapPending = true;
  g_gmapAt = now;
}

void gmap_publish(ID3D11DeviceContext *ctx) {
  if (!g_gmapPending || !g_gmap) return;
  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(ctx->Map(g_gmapStage, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) return;  // ainda copiando
  const UINT S = CENTRAL_GAMEMAP_SIZE;
  g_gmap->seq = g_gmap->seq + 1;  // ímpar: escrevendo
  MemoryBarrier();
  g_gmap->width = g_gmap->height = S;
  g_gmap->stride = S * 4;
  uint8_t *dst = central_screen_pixels(g_gmap);
  for (UINT y = 0; y < S; ++y) {
    // a imagem do GPS fica de cabeça para baixo na superfície (flipy): aqui ela vai em pé
    const uint8_t *in = static_cast<const uint8_t *>(m.pData) + static_cast<size_t>(g_gmapFlipY ? S - 1 - y : y) * m.RowPitch;
    uint8_t *out = dst + static_cast<size_t>(y) * S * 4;
    for (UINT x = 0; x < S; ++x, in += 4, out += 4) {
      out[0] = g_gmapSwap ? in[2] : in[0];
      out[1] = in[1];
      out[2] = g_gmapSwap ? in[0] : in[2];
      out[3] = 255;
    }
  }
  ctx->Unmap(g_gmapStage, 0);
  g_gmap->updatedTick = GetTickCount64();
  MemoryBarrier();
  g_gmap->seq = g_gmap->seq + 1;
  g_gmapPending = false;
}
std::atomic<int> g_rtCalls{0};
// exploração da tela inteira (definidas mais abaixo, perto de on_present)
void probe_after_rt(ID3D11DeviceContext *ctx, ID3D11Resource *now);
void probe_request();

void after_set_render_targets(ID3D11DeviceContext *ctx, UINT count, ID3D11RenderTargetView *const *rtvs) {
  if (g_mp) return;
  if (g_rtCalls.fetch_add(1) == 0) log("Primeira troca de alvo de desenho vista");
  ID3D11Resource *first = nullptr;
  if (count && rtvs && rtvs[0]) {
    rtvs[0]->GetResource(&first);
    if (first) first->Release();  // só comparamos o endereço
    diag_rt_bind(first);
  }
  t_curRT = first;
  probe_after_rt(ctx, first);
  t_curFull = g_waitWhole && first && full_screen_size(first);
  if (g_mirOn && first) {
    std::lock_guard<std::mutex> lock(g_texMutex);
    mirror_drawn(first);
  }
  if (first && g_extraCount) adopt_if_screen(first);
  if (!g_anyLive) return;
  ID3D11Resource *nowLive = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_texMutex);
    if (LiveTarget *lt = first ? live_for(first) : nullptr) {
      nowLive = first;
      lt->lastBind = GetTickCount64();
    }
    if (nowLive && nowLive != t_liveBound) g_statBinds++;
    // o jogo terminou de desenhar uma tela: a Central entra por cima
    // o jogo terminou de desenhar o mapa do GPS: antes de a Central cobrir, guarda o mapa para a Central
    if (t_liveBound && t_liveBound != nowLive) {
      LiveTarget *g = live_for(t_liveBound);
      if (g && !g->screen && !g->composite) gmap_grab(ctx, *g);
    }
    if (t_liveBound && t_liveBound != nowLive && (g_liveHasImage || g_live2HasImage)) {
      LiveTarget *t = live_for(t_liveBound);
      // com a tela inteira achada, a Central vai só nela: o mapa do GPS fica como o jogo desenhou
      if (t && t->ready && (t->screen ? g_live2HasImage.load() : g_liveHasImage) && (t->screen || t->composite || !g_wholeActive)) {
        ctx->CopyResource(t->rt, t->src);
        g_statCopies++;
      }
    }
  }
  t_liveBound = nowLive;
}

// ---------- Ganchos do DirectX ----------
using CreateTexture2D_t = HRESULT(STDMETHODCALLTYPE *)(ID3D11Device *, const D3D11_TEXTURE2D_DESC *, const D3D11_SUBRESOURCE_DATA *, ID3D11Texture2D **);
using Present_t = HRESULT(STDMETHODCALLTYPE *)(IDXGISwapChain *, UINT, UINT);
using Present1_t = HRESULT(STDMETHODCALLTYPE *)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);

CreateTexture2D_t g_origCreateTexture2D = nullptr;
Present_t g_origPresent = nullptr;
Present1_t g_origPresent1 = nullptr;
std::atomic<int> g_rtLogged{0};

HRESULT STDMETHODCALLTYPE hook_CreateTexture2D(ID3D11Device *dev, const D3D11_TEXTURE2D_DESC *desc, const D3D11_SUBRESOURCE_DATA *init, ID3D11Texture2D **out) {
  if (desc && out && is_fingerprint(*desc)) {
    bool swapRB = false;
    if (!is_rgba8(desc->Format, swapRB)) {
      log("Textura marcada encontrada, mas com formato %d (esperava BGRA/RGBA 8 bits). Ignorando.", desc->Format);
      return g_origCreateTexture2D(dev, desc, init, out);
    }
    D3D11_TEXTURE2D_DESC d = *desc;
    d.MipLevels = 1;
    d.Usage = D3D11_USAGE_DYNAMIC;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = 0;
    const HRESULT hr = g_origCreateTexture2D(dev, &d, init, out);
    if (SUCCEEDED(hr) && *out) {
      std::lock_guard<std::mutex> lock(g_texMutex);
      if (g_screenTex) g_screenTex->Release();
      g_screenTex = *out;
      g_screenTex->AddRef();
      g_screenDesc = d;
      g_swapRB = swapRB;
      g_lastSeq = 0;
      log("Tela do GPS encontrada (%ux%u, formato %d). A central vai aparecer na cabine.", d.Width, d.Height, d.Format);
    } else {
      log("Falhou ao criar a textura dinamica da tela (0x%08lX)", hr);
    }
    return hr;
  }
  // diagnóstico: registra alvos de renderização de tamanho de tela, para achar a tela se o mod não pegar
  if (desc && (desc->BindFlags & D3D11_BIND_RENDER_TARGET) && desc->Width >= 256 && desc->Width <= 2048 &&
      desc->Height >= 128 && desc->Height <= 2048 && g_rtLogged.fetch_add(1) < 60) {
    log("diag: render target %ux%u fmt %d mips %u", desc->Width, desc->Height, desc->Format, desc->MipLevels);
  }
  const HRESULT hr = g_origCreateTexture2D(dev, desc, init, out);
  if (SUCCEEDED(hr) && desc && out && *out) {
    diag_texture_created(*desc, *out);
    if (is_live_gps(*desc)) on_live_created(dev, *desc, *out);
    else mirror_created(*desc, *out);
  }
  return hr;
}

using CreateSRV_t = HRESULT(STDMETHODCALLTYPE *)(ID3D11Device *, ID3D11Resource *, const D3D11_SHADER_RESOURCE_VIEW_DESC *, ID3D11ShaderResourceView **);
using PSSetSR_t = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT, ID3D11ShaderResourceView *const *);
CreateSRV_t g_origCreateSRV = nullptr;
PSSetSR_t g_origPSSetSR = nullptr;
std::atomic<bool> g_haveSwaps{false};

// A cada 2 s: larga as telas que o jogo já jogou fora. O jogo recria a superfície do GPS ao trocar de
// câmera, entrar na cabine, carregar o mapa...; nós segurávamos as velhas (AddRef) e continuávamos
// desenhando a Central em todas, e o trabalho por quadro crescia sem parar (travadas com o tempo).
// A tela está largada quando o jogo não desenha nela há 5 s E não tem mais nenhuma "view" (o jeito de
// a cabine ler a tela) que não seja só nossa. Ficar fora da cabine não larga: o jogo continua com a view.
// (A contagem de referências da própria superfície não serve: as views do jogo não aparecem nela.)
// Se o jogo voltar a desenhar numa tela largada, adopt_if_screen pega de novo.
ULONG refcount(IUnknown *p) {
  p->AddRef();
  return p->Release();
}

void prune_dead_targets() {
  static ULONGLONG last = 0;
  const ULONGLONG now = GetTickCount64();
  if (now - last < 2000) return;
  last = now;
  std::lock_guard<std::mutex> lock(g_texMutex);
  std::lock_guard<std::mutex> lock2(g_srvMutex);
  // "views" do jogo que só nós seguramos
  for (size_t i = 0; i < g_srvSwaps.size();) {
    if (refcount(g_srvSwaps[i].game) <= 1) {
      g_srvSwaps[i].game->Release();
      g_srvSwaps[i].ours->Release();
      g_srvSwaps.erase(g_srvSwaps.begin() + i);
    } else {
      ++i;
    }
  }
  size_t dropped = 0;
  for (size_t i = 0; i < g_live.size();) {
    LiveTarget &t = g_live[i];
    bool viewAlive = false;
    for (const auto &s : g_srvSwaps) viewAlive = viewAlive || s.res == t.rt;
    if (viewAlive || now - t.lastBind < 5000) {
      ++i;
      continue;
    }
    if (t_liveBound == t.rt) t_liveBound = nullptr;
    // o endereço pode voltar numa superfície nova do jogo, que não é a mesma tela
    g_composites.erase(t.rt);
    if (g_scratchFinal == t.rt) g_scratchFinal = nullptr;
    t.rt->Release();
    t.src->Release();
    g_live.erase(g_live.begin() + i);
    ++dropped;
  }
  if (dropped) log("Telas velhas descartadas: %zu (ficaram %zu)", dropped, g_live.size());
}

HRESULT STDMETHODCALLTYPE hook_CreateSRV(ID3D11Device *dev, ID3D11Resource *res, const D3D11_SHADER_RESOURCE_VIEW_DESC *desc, ID3D11ShaderResourceView **out) {
  const HRESULT hr = g_origCreateSRV(dev, res, desc, out);
  if (SUCCEEDED(hr) && out && *out && res) {
    diag_srv_created(res, *out);
    bool live = false;
    {
      std::lock_guard<std::mutex> lock(g_texMutex);
      live = live_for(res) != nullptr;
    }
    if (live) {
      on_srv_created(dev, res, desc, *out);
      g_haveSwaps = true;
    }
  }
  return hr;
}

void STDMETHODCALLTYPE hook_PSSetSR(ID3D11DeviceContext *ctx, UINT start, UINT n, ID3D11ShaderResourceView *const *views) {
  if (views && n && g_statReports < 12 && !g_mp) diag_ps_bind(views, n);  // medição só nos primeiros minutos
  if (views && n && t_curFull && g_waitWhole && !g_mp) track_full_reads(views, n);
  if (!g_mp && g_haveSwaps && (g_liveHasImage || g_live2HasImage) && views && n && n <= D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT) {
    ID3D11ShaderResourceView *tmp[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT];
    bool changed = false;
    ID3D11Resource *mapRes = nullptr;  // o mapa do GPS está sendo lido (para achar a tela inteira)
    {
      std::lock_guard<std::mutex> lock(g_srvMutex);
      for (UINT i = 0; i < n; ++i) {
        tmp[i] = views[i];
        if (views[i]) {
          if (ID3D11ShaderResourceView *ours = swap_for(views[i])) {
            tmp[i] = ours;
            changed = true;
          }
          // o mapa do GPS sendo lido, trocado ou não: com a tela inteira já ativa o mapa fica com o jogo
          // (swap_for não troca), mas continuamos vendo quem o lê para conferir a escolha da tela inteira
          if (g_compositeTruck && !mapRes)
            for (const auto &s : g_srvSwaps)
              if (s.game == views[i] && !s.screen) mapRes = s.res;
        }
      }
    }
    if (mapRes) note_map_read(mapRes);
    // só no curto intervalo entre o mapa entrar no rascunho e alguém ler o rascunho
    if (g_compositeTruck && g_scratchHasMap && g_scratch) {
      bool reads = false;
      for (UINT i = 0; i < n && !reads; ++i) {
        if (!views[i]) continue;
        ID3D11Resource *r = nullptr;
        views[i]->GetResource(&r);
        if (r) {
          reads = r == g_scratch;
          r->Release();
        }
      }
      if (reads) note_scratch_read();
    }
    if (changed) {
      g_statSwaps++;
      g_origPSSetSR(ctx, start, n, tmp);
      return;
    }
  }
  g_origPSSetSR(ctx, start, n, views);
}

using OMSetRenderTargets_t = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, ID3D11RenderTargetView *const *, ID3D11DepthStencilView *);
using OMSetRTUav_t = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, ID3D11RenderTargetView *const *, ID3D11DepthStencilView *,
                                               UINT, UINT, ID3D11UnorderedAccessView *const *, const UINT *);
OMSetRenderTargets_t g_origOMSetRenderTargets = nullptr;
OMSetRTUav_t g_origOMSetRTUav = nullptr;

void STDMETHODCALLTYPE hook_OMSetRenderTargets(ID3D11DeviceContext *ctx, UINT n, ID3D11RenderTargetView *const *rtvs, ID3D11DepthStencilView *dsv) {
  g_origOMSetRenderTargets(ctx, n, rtvs, dsv);
  after_set_render_targets(ctx, n, rtvs);
}

void STDMETHODCALLTYPE hook_OMSetRTUav(ID3D11DeviceContext *ctx, UINT n, ID3D11RenderTargetView *const *rtvs, ID3D11DepthStencilView *dsv,
                                       UINT uavStart, UINT uavCount, ID3D11UnorderedAccessView *const *uavs, const UINT *counts) {
  g_origOMSetRTUav(ctx, n, rtvs, dsv, uavStart, uavCount, uavs, counts);
  // D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL: o jogo não trocou o alvo
  if (n != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) after_set_render_targets(ctx, n, rtvs);
}

// a tabela de métodos do contexto é de cada dispositivo: liga no do jogo no primeiro quadro
extern ID3D11DeviceContext *g_gameCtx;
void hook_game_context(ID3D11DeviceContext *ctx);
void poll_toggle_key();
void refresh_config_and_truck();

// ---------- Lupa: com o modo tela ligado, a central aparece grande no meio do jogo ----------
// Mais fácil de enxergar e de clicar que a telinha do painel. O cursor e os cliques são os mesmos
// (frações da imagem da central). Liga pelo botão "Ampliar" da tela da cabine (g_input->lupa) ou
// sempre, com "lupa=1" no .ini (g_lupa).
ID3D11Texture2D *g_overlayTex = nullptr;
UINT g_overlayW = 0, g_overlayH = 0;
DXGI_FORMAT g_overlayFmt = DXGI_FORMAT_UNKNOWN;
uint32_t g_overlaySeq = 0, g_overlayCur = 0;

void draw_overlay(IDXGISwapChain *swap, ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  // cursor no celular da cabine: a lupa mostra a página dele
  const CentralScreenHeader *fr = g_target == 1 ? g_frame2 : g_frame;
  if (!fr || fr->magic != CENTRAL_SCREEN_MAGIC || GetTickCount64() - fr->updatedTick > 3000 || !fr->width || !fr->height) return;
  static int lastTarget = -1;
  if (g_target != lastTarget) {
    lastTarget = g_target;
    g_overlaySeq = 1;  // ímpar: nunca é igual a uma versão pronta, então redesenha
  }
  ID3D11Texture2D *back = nullptr;
  if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back))) || !back) return;
  D3D11_TEXTURE2D_DESC bd;
  back->GetDesc(&bd);
  bool swapRB = false;
  if (bd.SampleDesc.Count != 1 || !is_rgba8(bd.Format, swapRB)) {  // só imagem 8 bits por cor, sem MSAA
    back->Release();
    return;
  }
  // no centro, na proporção da página: até 62% da largura e 85% da altura da tela do jogo
  UINT ow = bd.Width * 62 / 100, oh = static_cast<UINT>(static_cast<uint64_t>(ow) * fr->height / fr->width);
  if (oh > bd.Height * 85 / 100) {
    oh = bd.Height * 85 / 100;
    ow = static_cast<UINT>(static_cast<uint64_t>(oh) * fr->width / fr->height);
  }
  if (!ow || oh > bd.Height) {
    back->Release();
    return;
  }
  if (!g_overlayTex || ow != g_overlayW || oh != g_overlayH || bd.Format != g_overlayFmt) {
    if (g_overlayTex) g_overlayTex->Release();
    g_overlayTex = nullptr;
    D3D11_TEXTURE2D_DESC od = {};
    od.Width = ow;
    od.Height = oh;
    od.MipLevels = 1;
    od.ArraySize = 1;
    od.Format = bd.Format;
    od.SampleDesc.Count = 1;
    od.Usage = D3D11_USAGE_DEFAULT;
    if (FAILED(g_origCreateTexture2D ? g_origCreateTexture2D(dev, &od, nullptr, &g_overlayTex) : dev->CreateTexture2D(&od, nullptr, &g_overlayTex))) {
      back->Release();
      return;
    }
    g_overlayW = ow;
    g_overlayH = oh;
    g_overlayFmt = bd.Format;
    g_overlaySeq = 0;
  }
  // só refaz a imagem quando a central ou o cursor mudam
  const uint32_t seq = fr->seq, cur = g_cursorVer;
  if (!(seq & 1) && (seq != g_overlaySeq || cur != g_overlayCur)) {
    const uint32_t sw = fr->width, sh = fr->height, ss = fr->stride;
    if (sw && sh && sh * ss <= CENTRAL_SCREEN_MAX_BYTES) {
      static std::vector<uint8_t> buf;
      buf.resize(static_cast<size_t>(ow) * oh * 4);
      const uint8_t *src = central_screen_pixels(fr);
      for (UINT y = 0; y < oh; ++y) {
        const uint8_t *row = src + static_cast<size_t>(y * sh / oh) * ss;
        uint8_t *out = buf.data() + static_cast<size_t>(y) * ow * 4;
        for (UINT x = 0; x < ow; ++x) {
          const uint8_t *p = row + static_cast<size_t>(x * sw / ow) * 4;
          const bool edge = x < 3 || y < 3 || x >= ow - 3 || y >= oh - 3;  // moldura
          out[x * 4 + 0] = edge ? 90 : (swapRB ? p[2] : p[0]);
          out[x * 4 + 1] = edge ? 90 : p[1];
          out[x * 4 + 2] = edge ? 90 : (swapRB ? p[0] : p[2]);
          out[x * 4 + 3] = 255;
        }
      }
      draw_cursor(buf.data(), ow, oh, static_cast<int>(g_cx * ow), static_cast<int>(g_cy * oh), (std::max)(5, static_cast<int>(ow / 110)));
      if (fr->seq == seq) {
        ctx->UpdateSubresource(g_overlayTex, 0, nullptr, buf.data(), ow * 4, 0);
        g_overlaySeq = seq;
        g_overlayCur = cur;
      }
    }
  }
  ctx->CopySubresourceRegion(back, 0, (bd.Width - ow) / 2, (bd.Height - oh) / 2, 0, g_overlayTex, 0, nullptr);
  back->Release();
}

// ---------- Sobreposição na tela do jogo: HUD, minimapa e avisos ----------
// O CentralATS.exe desenha uma página transparente (PNG com alfa) do tamanho da tela do jogo e
// deixa na memória compartilhada; aqui ela entra por cima da imagem pronta do jogo, com mistura
// por transparência. Para não atrapalhar o jogo, todo o estado do DirectX que mexemos é guardado
// antes e devolvido depois (como fazem os menus que aparecem por cima dos jogos).
HANDLE g_ovMap = nullptr;
CentralScreenHeader *g_ov = nullptr;
ULONGLONG g_ovTry = 0;
ID3D11Device *g_ovDev = nullptr;
ID3D11Texture2D *g_ovTex = nullptr;
ID3D11ShaderResourceView *g_ovSrv = nullptr;
UINT g_ovW = 0, g_ovH = 0;
uint32_t g_ovSeq = 0;
ID3D11VertexShader *g_ovVs = nullptr;
ID3D11PixelShader *g_ovPs = nullptr;
ID3D11BlendState *g_ovBlend = nullptr;
ID3D11SamplerState *g_ovSamp = nullptr;
ID3D11RasterizerState *g_ovRs = nullptr;
ID3D11DepthStencilState *g_ovDs = nullptr;
bool g_ovFailed = false;
bool g_ovHasImage = false;

const char kOverlayHlsl[] =
    "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "O vs(uint id : SV_VertexID) { O o; float2 uv = float2(id & 1, id >> 1); o.uv = uv;\n"
    "  o.p = float4(uv.x * 2 - 1, 1 - uv.y * 2, 0, 1); return o; }\n"
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "float4 ps(O i) : SV_Target { return t.Sample(s, i.uv); }\n";

template <typename T> void release(T *&p) {
  if (p) p->Release();
  p = nullptr;
}

bool ov_open() {
  if (g_ov) return true;
  const ULONGLONG now = GetTickCount64();
  if (now - g_ovTry < 2000) return false;
  g_ovTry = now;
  g_ovMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, CENTRAL_OVERLAY_SHM_NAME);
  if (!g_ovMap) return false;
  g_ov = static_cast<CentralScreenHeader *>(MapViewOfFile(g_ovMap, FILE_MAP_ALL_ACCESS, 0, 0, 0));
  if (!g_ov) {
    CloseHandle(g_ovMap);
    g_ovMap = nullptr;
    return false;
  }
  log("Sobreposicao (HUD/minimapa) conectada");
  return true;
}

// shaders compilados na hora pelo d3dcompiler do Windows (vem em todo Windows 10/11)
bool ov_init(ID3D11Device *dev) {
  using Compile_t = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
  static Compile_t compile = nullptr;
  if (!compile) {
    HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
    compile = m ? reinterpret_cast<Compile_t>(GetProcAddress(m, "D3DCompile")) : nullptr;
    if (!compile) {
      log("Sobreposicao: d3dcompiler_47.dll nao encontrado");
      return false;
    }
  }
  ID3DBlob *vsb = nullptr, *psb = nullptr, *err = nullptr;
  if (FAILED(compile(kOverlayHlsl, sizeof(kOverlayHlsl) - 1, "overlay", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vsb, &err)) ||
      FAILED(compile(kOverlayHlsl, sizeof(kOverlayHlsl) - 1, "overlay", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &psb, &err))) {
    log("Sobreposicao: erro ao compilar o shader: %s", err ? static_cast<const char *>(err->GetBufferPointer()) : "?");
    release(err);
    release(vsb);
    release(psb);
    return false;
  }
  bool ok = SUCCEEDED(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &g_ovVs)) &&
            SUCCEEDED(dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &g_ovPs));
  release(vsb);
  release(psb);
  D3D11_BLEND_DESC bd = {};
  bd.RenderTarget[0].BlendEnable = TRUE;
  bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
  bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
  bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
  bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
  bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  D3D11_SAMPLER_DESC sd = {};
  sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sd.MaxLOD = D3D11_FLOAT32_MAX;
  D3D11_RASTERIZER_DESC rd = {};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = TRUE;
  D3D11_DEPTH_STENCIL_DESC dd = {};
  dd.DepthEnable = FALSE;
  dd.StencilEnable = FALSE;
  ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g_ovBlend)) && SUCCEEDED(dev->CreateSamplerState(&sd, &g_ovSamp)) &&
       SUCCEEDED(dev->CreateRasterizerState(&rd, &g_ovRs)) && SUCCEEDED(dev->CreateDepthStencilState(&dd, &g_ovDs));
  if (!ok) log("Sobreposicao: nao consegui preparar o DirectX");
  else log("Sobreposicao pronta");
  return ok;
}

void ov_release_all() {
  release(g_ovSrv);
  release(g_ovTex);
  release(g_ovVs);
  release(g_ovPs);
  release(g_ovBlend);
  release(g_ovSamp);
  release(g_ovRs);
  release(g_ovDs);
  g_ovW = g_ovH = 0;
  g_ovSeq = 0;
  g_ovHasImage = false;
}

// copia a imagem nova da Central para a nossa textura (só quando muda)
void ov_upload(ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  const uint32_t seq = g_ov->seq;
  if ((seq & 1) || seq == g_ovSeq) return;
  const UINT w = g_ov->width, h = g_ov->height, stride = g_ov->stride;
  if (!w || !h || w > 4096 || h > 4096 || static_cast<uint64_t>(stride) * h > CENTRAL_SCREEN_MAX_BYTES) return;
  if (w != g_ovW || h != g_ovH || !g_ovTex) {
    release(g_ovSrv);
    release(g_ovTex);
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_origCreateTexture2D(dev, &td, nullptr, &g_ovTex)) || FAILED(dev->CreateShaderResourceView(g_ovTex, nullptr, &g_ovSrv))) {
      release(g_ovTex);
      return;
    }
    g_ovW = w;
    g_ovH = h;
  }
  const uint8_t *src = central_screen_pixels(g_ov);
  // a página veio sem transparência (cantos opacos)? então o preto vira transparente (senão cobriria o jogo)
  const auto alphaAt = [&](UINT x, UINT y) { return src[static_cast<size_t>(y) * stride + x * 4 + 3]; };
  const bool keyBlack = alphaAt(0, 0) == 255 && alphaAt(w - 1, 0) == 255 && alphaAt(0, h - 1) == 255 && alphaAt(w - 1, h - 1) == 255;
  static bool warned = false;
  if (keyBlack && !warned) {
    warned = true;
    log("Sobreposicao: imagem sem transparencia, usando o preto como transparente");
  }
  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(ctx->Map(g_ovTex, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
  for (UINT y = 0; y < h; ++y) {
    const uint8_t *in = src + static_cast<size_t>(y) * stride;
    uint8_t *out = static_cast<uint8_t *>(m.pData) + static_cast<size_t>(y) * m.RowPitch;
    if (!keyBlack) {
      memcpy(out, in, w * 4);
      continue;
    }
    for (UINT x = 0; x < w; ++x) {
      const uint8_t b = in[x * 4], g = in[x * 4 + 1], r = in[x * 4 + 2];
      out[x * 4] = b;
      out[x * 4 + 1] = g;
      out[x * 4 + 2] = r;
      out[x * 4 + 3] = static_cast<uint8_t>((std::min)(255, (std::max)({r, g, b}) * 3));
    }
  }
  ctx->Unmap(g_ovTex, 0);
  g_ovSeq = (g_ov->seq == seq) ? seq : 0;
  if (!g_ovHasImage) log("Sobreposicao: primeira imagem (%ux%u)", w, h);
  g_ovHasImage = true;
}

DXGI_FORMAT typed_format(DXGI_FORMAT f) {
  switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return f;
  }
}

// os nossos ganchos não devem ver o que nós mesmos desenhamos: chama as funções originais
void set_rt(ID3D11DeviceContext *ctx, UINT n, ID3D11RenderTargetView *const *v, ID3D11DepthStencilView *d) {
  if (g_origOMSetRenderTargets) g_origOMSetRenderTargets(ctx, n, v, d);
  else ctx->OMSetRenderTargets(n, v, d);
}
void set_srv(ID3D11DeviceContext *ctx, ID3D11ShaderResourceView *const *v) {
  if (g_origPSSetSR) g_origPSSetSR(ctx, 0, 1, v);
  else ctx->PSSetShaderResources(0, 1, v);
}

// Estado do DirectX que desenhar por cima da imagem pronta do jogo mexe: guardado antes, devolvido depois
struct SavedPipeline {
  UINT scN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, vpN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
  D3D11_RECT sc[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
  D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
  ID3D11RasterizerState *rs = nullptr;
  ID3D11BlendState *bs = nullptr;
  FLOAT bf[4] = {};
  UINT sm = 0;
  ID3D11DepthStencilState *ds = nullptr;
  UINT sref = 0;
  ID3D11ShaderResourceView *srv = nullptr;
  ID3D11SamplerState *samp = nullptr;
  ID3D11PixelShader *ps = nullptr;
  ID3D11VertexShader *vs = nullptr;
  ID3D11GeometryShader *gs = nullptr;
  ID3D11HullShader *hs = nullptr;
  ID3D11DomainShader *dsh = nullptr;
  D3D11_PRIMITIVE_TOPOLOGY topo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  ID3D11Buffer *ib = nullptr;
  DXGI_FORMAT ibFmt = DXGI_FORMAT_UNKNOWN;
  UINT ibOff = 0;
  ID3D11Buffer *vb = nullptr;
  UINT vbStride = 0, vbOff = 0;
  ID3D11InputLayout *il = nullptr;
  ID3D11Buffer *vsCb = nullptr, *psCb = nullptr;
  ID3D11RenderTargetView *rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
  ID3D11DepthStencilView *dsv = nullptr;

  void save(ID3D11DeviceContext *ctx) {
    ctx->RSGetScissorRects(&scN, sc);
    ctx->RSGetViewports(&vpN, vp);
    ctx->RSGetState(&rs);
    ctx->OMGetBlendState(&bs, bf, &sm);
    ctx->OMGetDepthStencilState(&ds, &sref);
    ctx->PSGetShaderResources(0, 1, &srv);
    ctx->PSGetSamplers(0, 1, &samp);
    ctx->PSGetShader(&ps, nullptr, nullptr);
    ctx->VSGetShader(&vs, nullptr, nullptr);
    ctx->GSGetShader(&gs, nullptr, nullptr);
    ctx->HSGetShader(&hs, nullptr, nullptr);
    ctx->DSGetShader(&dsh, nullptr, nullptr);
    ctx->IAGetPrimitiveTopology(&topo);
    ctx->IAGetIndexBuffer(&ib, &ibFmt, &ibOff);
    ctx->IAGetVertexBuffers(0, 1, &vb, &vbStride, &vbOff);
    ctx->IAGetInputLayout(&il);
    ctx->VSGetConstantBuffers(0, 1, &vsCb);
    ctx->PSGetConstantBuffers(0, 1, &psCb);
    ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
  }

  void restore(ID3D11DeviceContext *ctx) {
    set_srv(ctx, &srv);
    ctx->PSSetSamplers(0, 1, &samp);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->VSSetShader(vs, nullptr, 0);
    ctx->GSSetShader(gs, nullptr, 0);
    ctx->HSSetShader(hs, nullptr, 0);
    ctx->DSSetShader(dsh, nullptr, 0);
    ctx->IASetPrimitiveTopology(topo);
    ctx->IASetIndexBuffer(ib, ibFmt, ibOff);
    ctx->IASetVertexBuffers(0, 1, &vb, &vbStride, &vbOff);
    ctx->IASetInputLayout(il);
    ctx->VSSetConstantBuffers(0, 1, &vsCb);
    ctx->PSSetConstantBuffers(0, 1, &psCb);
    ctx->OMSetBlendState(bs, bf, sm);
    ctx->OMSetDepthStencilState(ds, sref);
    ctx->RSSetState(rs);
    ctx->RSSetViewports(vpN, vp);
    ctx->RSSetScissorRects(scN, sc);
    set_rt(ctx, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
    for (IUnknown *p : {static_cast<IUnknown *>(rs), static_cast<IUnknown *>(bs), static_cast<IUnknown *>(ds),
                        static_cast<IUnknown *>(srv), static_cast<IUnknown *>(samp), static_cast<IUnknown *>(ps),
                        static_cast<IUnknown *>(vs), static_cast<IUnknown *>(gs), static_cast<IUnknown *>(hs),
                        static_cast<IUnknown *>(dsh), static_cast<IUnknown *>(ib), static_cast<IUnknown *>(vb),
                        static_cast<IUnknown *>(il), static_cast<IUnknown *>(vsCb), static_cast<IUnknown *>(psCb),
                        static_cast<IUnknown *>(dsv)})
      if (p) p->Release();
    for (auto *p : rtvs)
      if (p) p->Release();
  }
};

void draw_game_overlay(IDXGISwapChain *swap, ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  if (g_ovFailed || !ov_open() || g_ov->magic != CENTRAL_SCREEN_MAGIC) return;
  ID3D11Texture2D *back = nullptr;
  if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back))) || !back) return;
  D3D11_TEXTURE2D_DESC bd;
  back->GetDesc(&bd);
  // conta ao app o tamanho da tela do jogo (a página fica na mesma proporção)
  const uint32_t size = (bd.Width << 16) | (bd.Height & 0xffff);
  if (g_ov->reserved != size) g_ov->reserved = size;
  // Central fechada (ou sobreposição desligada lá) há mais de 3 s: nada
  if (GetTickCount64() - g_ov->updatedTick > 3000 || bd.SampleDesc.Count != 1) {
    back->Release();
    return;
  }
  if (dev != g_ovDev) {
    ov_release_all();
    g_ovDev = dev;
    if (!ov_init(dev)) {
      g_ovFailed = true;
      ov_release_all();
      back->Release();
      return;
    }
  }
  ov_upload(dev, ctx);
  if (!g_ovHasImage || !g_ovSrv) {
    back->Release();
    return;
  }
  // a cada quadro: a "vista" de desenho da imagem da tela (não guardamos, senão o jogo não consegue mudar a resolução)
  D3D11_RENDER_TARGET_VIEW_DESC rvd = {};
  rvd.Format = typed_format(bd.Format);
  rvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
  ID3D11RenderTargetView *rtv = nullptr;
  const HRESULT hr = dev->CreateRenderTargetView(back, &rvd, &rtv);
  back->Release();
  if (FAILED(hr) || !rtv) return;

  // ---- guarda o estado do jogo ----
  SavedPipeline old;
  old.save(ctx);

  // ---- desenha a sobreposição na tela inteira ----
  D3D11_VIEWPORT vp = {0, 0, static_cast<float>(bd.Width), static_cast<float>(bd.Height), 0, 1};
  set_rt(ctx, 1, &rtv, nullptr);
  ctx->RSSetViewports(1, &vp);
  ctx->RSSetState(g_ovRs);
  const FLOAT zero[4] = {0, 0, 0, 0};
  ctx->OMSetBlendState(g_ovBlend, zero, 0xffffffff);
  ctx->OMSetDepthStencilState(g_ovDs, 0);
  ctx->IASetInputLayout(nullptr);
  ID3D11Buffer *noBuf = nullptr;
  UINT zeroU = 0;
  ctx->IASetVertexBuffers(0, 1, &noBuf, &zeroU, &zeroU);
  ctx->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  ctx->VSSetShader(g_ovVs, nullptr, 0);
  ctx->PSSetShader(g_ovPs, nullptr, 0);
  ctx->GSSetShader(nullptr, nullptr, 0);
  ctx->HSSetShader(nullptr, nullptr, 0);
  ctx->DSSetShader(nullptr, nullptr, 0);
  set_srv(ctx, &g_ovSrv);
  ctx->PSSetSamplers(0, 1, &g_ovSamp);
  ctx->Draw(4, 0);

  // ---- devolve o estado do jogo ----
  old.restore(ctx);
  rtv->Release();
}

// ---------- Tela extra presa na cabine ----------
// Uma tela a mais com a Central, que o motorista põe onde quiser dentro da cabine (como um tablet num
// suporte). Ela é desenhada por cima da imagem pronta do jogo, em 3D: a posição fica guardada em relação
// à cabeça do motorista na posição padrão e, a cada quadro, vira posição na tela conforme para onde a
// cabeça olha ("truck.head.offset", que o plugin manda). Não tem profundidade: o volante e os braços não
// passam na frente dela.
// F8 liga/desliga. F9 posiciona: a tela fica na frente do olhar; A/D gira, W/S inclina, Q/E aproxima e
// afasta, a rodinha muda o tamanho, Enter fixa, Esc cancela, Alt+Q volta ao lugar padrão.
// Cada caminhão guarda a sua (central_ats_screen_extra.txt, ao lado da DLL).
// Espaço da cabeça (o do jogo): x direita, y cima, z para trás; a câmera olha para -z. Em metros.
struct Vec3 { float x, y, z; };
Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(Vec3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 normalized(Vec3 a) {
  const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
  return l > 1e-6f ? a * (1.0f / l) : Vec3{0, 0, 1};
}
// matriz 3x3 pelas colunas: c[0] = direita, c[1] = cima, c[2] = para trás (a frente da tela)
struct Mat3 { Vec3 c[3]; };
Vec3 mul(const Mat3 &m, Vec3 v) { return m.c[0] * v.x + m.c[1] * v.y + m.c[2] * v.z; }
Mat3 mul(const Mat3 &a, const Mat3 &b) { return {{mul(a, b.c[0]), mul(a, b.c[1]), mul(a, b.c[2])}}; }
Vec3 mul_t(const Mat3 &m, Vec3 v) {  // pela transposta (a inversa de uma rotação)
  return {m.c[0].x * v.x + m.c[0].y * v.y + m.c[0].z * v.z, m.c[1].x * v.x + m.c[1].y * v.y + m.c[1].z * v.z,
          m.c[2].x * v.x + m.c[2].y * v.y + m.c[2].z * v.z};
}
Mat3 rot_y(float a) { return {{{std::cos(a), 0, -std::sin(a)}, {0, 1, 0}, {std::sin(a), 0, std::cos(a)}}}; }  // heading: + para a esquerda
Mat3 rot_x(float a) { return {{{1, 0, 0}, {0, std::cos(a), std::sin(a)}, {0, -std::sin(a), std::cos(a)}}}; }  // pitch: + para cima
Mat3 rot_z(float a) { return {{{std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}}}; }

struct ExtraPose { Vec3 c; Mat3 b; float w; bool on; };

// lugar padrão: à direita e abaixo do olhar, a 75 cm, virada para o motorista
ExtraPose extra_default() {
  ExtraPose p;
  p.c = {0.32f, -0.30f, -0.75f};
  const Vec3 n = normalized(Vec3{0, 0, 0} - p.c);
  const Vec3 r = normalized(cross({0, 1, 0}, n));
  p.b = {{r, cross(n, r), n}};
  p.w = 0.30f;
  p.on = false;
  return p;
}

ExtraPose g_extra = extra_default();
ExtraPose g_extraBefore;           // como estava antes de F9 (Esc devolve)
char g_extraKey[64] = {};          // caminhão da posição carregada
bool g_extraKeyLoaded = false;
float g_placeYaw = 0, g_placePitch = 0, g_placeDist = 0.7f, g_placeW = 0.3f;
Mat3 g_camR = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
Vec3 g_camT = {0, 0, 0};
bool g_camOk = false;

// caminhão atual (o código no fim de g_truck, ex. "vehicle.ford.f150_23")
void extra_truck_key(char *out, size_t size) {
  const char *sp = strrchr(g_truck, ' ');
  strncpy_s(out, size, sp ? sp + 1 : (g_truck[0] ? g_truck : "padrao"), _TRUNCATE);
}

void extra_file(wchar_t *path) {
  wcscpy_s(path, MAX_PATH, g_iniPath);
  if (wchar_t *dot = wcsrchr(path, L'.')) wcscpy_s(dot, MAX_PATH - (dot - path), L"_extra.txt");
}

void extra_load(const char *key) {
  g_extra = extra_default();
  wchar_t path[MAX_PATH];
  extra_file(path);
  FILE *f = nullptr;
  if (_wfopen_s(&f, path, L"r") || !f) return;
  char line[400];
  while (fgets(line, sizeof(line), f)) {
    char k[64] = {};
    int on = 0;
    ExtraPose p;
    Vec3 *b = p.b.c;
    if (sscanf_s(line, "%63[^:]: %d %f %f %f %f %f %f %f %f %f %f %f %f %f", k, static_cast<unsigned>(sizeof(k)), &on, &p.c.x, &p.c.y, &p.c.z,
                 &b[0].x, &b[0].y, &b[0].z, &b[1].x, &b[1].y, &b[1].z, &b[2].x, &b[2].y, &b[2].z, &p.w) == 15 &&
        strcmp(k, key) == 0 && p.w > 0.01f && p.w < 3) {
      p.on = on != 0;
      g_extra = p;
    }
  }
  fclose(f);
}

void extra_save(const char *key) {
  wchar_t path[MAX_PATH];
  extra_file(path);
  std::vector<std::string> keep;
  FILE *f = nullptr;
  if (!_wfopen_s(&f, path, L"r") && f) {
    char line[400];
    const size_t kl = strlen(key);
    while (fgets(line, sizeof(line), f))
      if (!(strncmp(line, key, kl) == 0 && line[kl] == ':')) keep.push_back(line);
    fclose(f);
  }
  if (_wfopen_s(&f, path, L"w") || !f) return;
  for (const auto &l : keep) fputs(l.c_str(), f);
  const ExtraPose &p = g_extra;
  const Vec3 *b = p.b.c;
  fprintf(f, "%s: %d %.4f %.4f %.4f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.4f\n", key, p.on ? 1 : 0, p.c.x, p.c.y, p.c.z, b[0].x, b[0].y,
          b[0].z, b[1].x, b[1].y, b[1].z, b[2].x, b[2].y, b[2].z, p.w);
  fclose(f);
}

// posicionando: a tela fica na frente do olhar, girada/inclinada pelas teclas
ExtraPose extra_placing_pose() {
  ExtraPose p;
  p.c = mul(g_camR, Vec3{0, 0, -g_placeDist}) + g_camT;
  p.b = mul(g_camR, mul(rot_y(g_placeYaw), rot_x(g_placePitch)));
  p.w = g_placeW;
  p.on = true;
  return p;
}

// Cabeça do motorista: memória que o plugin escreve
HANDLE g_headMap = nullptr;
const CentralAtsHead *g_headShm = nullptr;
ULONGLONG g_headTry = 0;

bool read_head(CentralAtsHead &h) {
  if (!g_headShm) {
    const ULONGLONG now = GetTickCount64();
    if (now - g_headTry < 2000) return false;
    g_headTry = now;
    g_headMap = OpenFileMappingW(FILE_MAP_READ, FALSE, CENTRAL_ATS_HEAD_SHM_NAME);
    if (!g_headMap) return false;
    g_headShm = static_cast<const CentralAtsHead *>(MapViewOfFile(g_headMap, FILE_MAP_READ, 0, 0, sizeof(CentralAtsHead)));
    if (!g_headShm) {
      CloseHandle(g_headMap);
      g_headMap = nullptr;
      return false;
    }
    log("Tela extra: lendo a posicao da cabeca do motorista");
  }
  for (int tries = 0; tries < 4; ++tries) {
    const uint32_t s0 = g_headShm->seq;
    if (s0 & 1) continue;
    MemoryBarrier();
    h = *g_headShm;
    MemoryBarrier();
    if (g_headShm->seq == s0) return h.valid && GetTickCount64() - h.updatedTick < 1000;
  }
  return false;
}

// dentro da cabine: o jogo está desenhando a tela do GPS do painel (por fora ele para)
bool cabin_drawn() {
  const ULONGLONG now = GetTickCount64();
  std::lock_guard<std::mutex> lock(g_texMutex);
  for (const auto &t : g_live)
    if (!t.screen && now - t.lastBind < 600) return true;
  return false;
}

// por que a tela extra (não) aparece: vai para o log quando o F8 liga, para não ficar no escuro
const char *extra_state_note() {
  CentralAtsHead head;
  if (!read_head(head)) return "sem a posicao da cabeca: o plugin de telemetria nao esta mandando";
  if (!cabin_drawn()) return "a tela do GPS nao esta sendo desenhada: entre na cabine";
  const CentralScreenHeader *fr = g_frame;
  if (!fr || fr->magic != CENTRAL_SCREEN_MAGIC || GetTickCount64() - fr->updatedTick > 3000)
    return "a Central nao esta aberta (ou esta fechada ha mais de 3 s)";
  return "tudo certo";
}

// teclas (só com a janela do jogo na frente)
void extra_poll_keys() {
  static bool was[8] = {};
  static ULONGLONG last = GetTickCount64();
  const ULONGLONG now = GetTickCount64();
  const float dt = (std::min)(0.1f, (now - last) / 1000.0f);
  last = now;
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  const bool focused = pid == GetCurrentProcessId();
  // F8 liga/desliga mesmo com a Central por cima (Ctrl+1); o resto (posicionar, W/A/S/D) e do jogo
  const bool keysHere = focused || central_foreground();
  const auto down = [&](int vk) { return focused && key_is_down(vk); };
  const auto downHere = [&](int vk) { return keysHere && key_is_down(vk); };
  const auto pressed = [&](int i, bool d) {
    const bool p = d && !was[i];
    was[i] = d;
    return p;
  };
  char key[64];
  extra_truck_key(key, sizeof(key));
  if (!g_extraKeyLoaded || strcmp(key, g_extraKey) != 0) {
    strcpy_s(g_extraKey, key);
    g_extraKeyLoaded = true;
    g_placing = false;
    extra_load(key);
  }
  const bool alt = down(VK_MENU);
  if (pressed(0, downHere(VK_F8))) {
    g_extra.on = !g_extra.on;
    g_placing = false;
    extra_save(g_extraKey);
    if (g_extra.on) log("Tela extra ligada (%s; %s)", g_extraKey, extra_state_note());
    else log("Tela extra desligada (%s)", g_extraKey);
  }
  if (pressed(1, down(VK_F9)) && !g_placing && g_camOk) {
    // começa na distância e no tamanho de agora, de frente para o olhar
    g_extraBefore = g_extra;
    const Vec3 rel = mul_t(g_camR, g_extra.c - g_camT);
    g_placeDist = (std::min)(1.5f, (std::max)(0.25f, -rel.z));
    g_placeW = g_extra.w;
    g_placeYaw = g_placePitch = 0;
    g_placing = true;
    g_placeWheel = 0;
    set_mode(false);  // o mouse fica com o jogo, para olhar e escolher o lugar
    log("Tela extra: posicionando");
  }
  const bool enter = pressed(2, down(VK_RETURN));
  const bool esc = pressed(3, down(VK_ESCAPE));
  const bool altQ = pressed(4, alt && down('Q'));
  if (!g_placing) {
    if (altQ && g_extra.on) {
      const bool on = g_extra.on;
      g_extra = extra_default();
      g_extra.on = on;
      extra_save(g_extraKey);
      log("Tela extra: de volta ao lugar padrao");
    }
    return;
  }
  // girar/inclinar: 50 graus por segundo; aproximar/afastar: 30 cm por segundo
  const float ang = 0.87f * dt, mv = 0.3f * dt;
  if (down('A')) g_placeYaw += ang;
  if (down('D')) g_placeYaw -= ang;
  if (down('W')) g_placePitch += ang;
  if (down('S')) g_placePitch -= ang;
  if (down('Q') && !alt) g_placeDist = (std::max)(0.2f, g_placeDist - mv);
  if (down('E')) g_placeDist = (std::min)(2.0f, g_placeDist + mv);
  const LONG wheel = g_placeWheel.exchange(0);
  if (wheel) g_placeW = (std::min)(1.5f, (std::max)(0.08f, g_placeW * std::pow(1.08f, wheel / 120.0f)));
  if (enter && g_camOk) {
    g_extra = extra_placing_pose();
    g_placing = false;
    extra_save(g_extraKey);
    log("Tela extra: fixada (%.2f m de largura)", g_extra.w);
  } else if (esc || altQ) {
    g_extra = altQ ? extra_default() : g_extraBefore;
    if (altQ) g_extra.on = true;
    g_placing = false;
    if (altQ) extra_save(g_extraKey);
    log("Tela extra: posicionamento cancelado");
  }
}

// --- desenho ---
ID3D11Device *g_exDev = nullptr;
ID3D11VertexShader *g_exVs = nullptr;
ID3D11PixelShader *g_exPs = nullptr;
ID3D11Buffer *g_exCb = nullptr;
ID3D11BlendState *g_exBlend = nullptr;
ID3D11SamplerState *g_exSamp = nullptr;
ID3D11RasterizerState *g_exRs = nullptr;
ID3D11DepthStencilState *g_exDs = nullptr;
ID3D11Texture2D *g_exTex = nullptr;
ID3D11ShaderResourceView *g_exSrv = nullptr;
UINT g_exW = 0, g_exH = 0;
uint32_t g_exSeq = 0, g_exCur = 0;
bool g_exFailed = false;

// os 4 cantos já vêm projetados (x, y, z, w); o pixel arredonda os cantos e desenha uma moldura fina
const char kExtraHlsl[] =
    "cbuffer C : register(b0) { float4 pos[4]; float4 prm; };\n"  // prm: largura/altura, raio do canto, moldura, opacidade
    "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "O vs(uint id : SV_VertexID) { O o; o.uv = float2(id & 1, id >> 1); o.p = pos[id]; return o; }\n"
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "float box(float2 q, float2 h, float r) { float2 d = abs(q) - (h - r); return length(max(d, 0)) + min(max(d.x, d.y), 0) - r; }\n"
    "float4 ps(O i) : SV_Target {\n"
    "  float2 h = float2(prm.x, 1) * 0.5; float2 q = (i.uv - 0.5) * float2(prm.x, 1);\n"
    "  float d = box(q, h, prm.y); float aa = max(fwidth(d), 1e-5);\n"
    "  float2 inner = h - prm.z; float4 c = t.Sample(s, q / inner * 0.5 + 0.5);\n"
    "  float k = saturate(0.5 - box(q, inner, max(prm.y - prm.z, 0.001)) / aa);\n"
    "  float3 col = lerp(float3(0.03, 0.03, 0.035), c.rgb, k);\n"
    "  return float4(col, saturate(0.5 - d / aa) * prm.w); }\n";

bool extra_init(ID3D11Device *dev) {
  using Compile_t = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
  HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
  const auto compile = m ? reinterpret_cast<Compile_t>(GetProcAddress(m, "D3DCompile")) : nullptr;
  if (!compile) {
    log("Tela extra: d3dcompiler_47.dll nao encontrado");
    return false;
  }
  ID3DBlob *vsb = nullptr, *psb = nullptr, *err = nullptr;
  if (FAILED(compile(kExtraHlsl, sizeof(kExtraHlsl) - 1, "extra", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vsb, &err)) ||
      FAILED(compile(kExtraHlsl, sizeof(kExtraHlsl) - 1, "extra", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &psb, &err))) {
    log("Tela extra: erro ao compilar o shader: %s", err ? static_cast<const char *>(err->GetBufferPointer()) : "?");
    release(err);
    release(vsb);
    release(psb);
    return false;
  }
  bool ok = SUCCEEDED(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &g_exVs)) &&
            SUCCEEDED(dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &g_exPs));
  release(vsb);
  release(psb);
  D3D11_BUFFER_DESC cb = {};
  cb.ByteWidth = sizeof(float) * 4 * 5;
  cb.Usage = D3D11_USAGE_DYNAMIC;
  cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  D3D11_BLEND_DESC bd = {};
  bd.RenderTarget[0].BlendEnable = TRUE;
  bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
  bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
  bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
  bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
  bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  D3D11_SAMPLER_DESC sd = {};
  sd.Filter = D3D11_FILTER_ANISOTROPIC;
  sd.MaxAnisotropy = 8;
  sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sd.MaxLOD = D3D11_FLOAT32_MAX;
  D3D11_RASTERIZER_DESC rd = {};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = TRUE;
  D3D11_DEPTH_STENCIL_DESC dd = {};
  ok = ok && SUCCEEDED(dev->CreateBuffer(&cb, nullptr, &g_exCb)) && SUCCEEDED(dev->CreateBlendState(&bd, &g_exBlend)) &&
       SUCCEEDED(dev->CreateSamplerState(&sd, &g_exSamp)) && SUCCEEDED(dev->CreateRasterizerState(&rd, &g_exRs)) &&
       SUCCEEDED(dev->CreateDepthStencilState(&dd, &g_exDs));
  log(ok ? "Tela extra pronta" : "Tela extra: nao consegui preparar o DirectX");
  return ok;
}

void extra_release_all() {
  for (IUnknown **p : {reinterpret_cast<IUnknown **>(&g_exVs), reinterpret_cast<IUnknown **>(&g_exPs), reinterpret_cast<IUnknown **>(&g_exCb),
                       reinterpret_cast<IUnknown **>(&g_exBlend), reinterpret_cast<IUnknown **>(&g_exSamp), reinterpret_cast<IUnknown **>(&g_exRs),
                       reinterpret_cast<IUnknown **>(&g_exDs), reinterpret_cast<IUnknown **>(&g_exSrv), reinterpret_cast<IUnknown **>(&g_exTex)})
    release(*p);
  g_exW = g_exH = 0;
  g_exSeq = 0;
}

// a imagem da Central (a mesma da tela do painel, com o cursor do modo tela), com mipmaps para ficar
// nítida pequena
bool extra_upload(ID3D11Device *dev, ID3D11DeviceContext *ctx, const CentralScreenHeader *fr) {
  const UINT w = fr->width, h = fr->height, stride = fr->stride;
  if (!w || !h || w > 4096 || h > 4096 || static_cast<uint64_t>(stride) * h > CENTRAL_SCREEN_MAX_BYTES) return g_exSrv != nullptr;
  if (w != g_exW || h != g_exH || !g_exTex) {
    release(g_exSrv);
    release(g_exTex);
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 0;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if (FAILED(g_origCreateTexture2D(dev, &td, nullptr, &g_exTex)) || FAILED(dev->CreateShaderResourceView(g_exTex, nullptr, &g_exSrv))) {
      release(g_exTex);
      return false;
    }
    g_exW = w;
    g_exH = h;
    g_exSeq = 0;
  }
  const uint32_t seq = fr->seq, cur = g_cursorVer;
  if ((seq & 1) || (seq == g_exSeq && cur == g_exCur)) return true;
  static std::vector<uint8_t> buf;
  buf.resize(static_cast<size_t>(w) * h * 4);
  const uint8_t *src = central_screen_pixels(fr);
  for (UINT y = 0; y < h; ++y) memcpy(buf.data() + static_cast<size_t>(y) * w * 4, src + static_cast<size_t>(y) * stride, w * 4);
  if (g_mode && g_target == 0) draw_cursor(buf.data(), w, h, static_cast<int>(g_cx * w), static_cast<int>(g_cy * h), (std::max)(4, static_cast<int>(w / 90)));
  if (fr->seq != seq) return true;  // a Central mudou no meio da cópia: tenta no próximo quadro
  ctx->UpdateSubresource(g_exTex, 0, nullptr, buf.data(), w * 4, 0);
  ctx->GenerateMips(g_exSrv);
  g_exSeq = seq;
  g_exCur = cur;
  return true;
}

void draw_extra(IDXGISwapChain *swap, ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  CentralAtsHead head;
  g_camOk = read_head(head);
  if (g_camOk) {
    const float k = 6.2831853f;  // voltas -> radianos
    g_camR = mul(rot_y(head.heading * k), mul(rot_x(head.pitch * k), rot_z(head.roll * k)));
    g_camT = {head.x, head.y, head.z};
  }
  if (g_exFailed || !g_camOk || (!g_extra.on && !g_placing)) return;
  if (!g_placing && !cabin_drawn()) return;  // câmera de fora: sem tela extra
  const CentralScreenHeader *fr = g_frame;
  if (!fr || fr->magic != CENTRAL_SCREEN_MAGIC || GetTickCount64() - fr->updatedTick > 3000 || !fr->width || !fr->height) return;
  ID3D11Texture2D *back = nullptr;
  if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back))) || !back) return;
  D3D11_TEXTURE2D_DESC bd;
  back->GetDesc(&bd);
  if (bd.SampleDesc.Count != 1 || !bd.Width || !bd.Height) {
    back->Release();
    return;
  }
  if (dev != g_exDev) {
    extra_release_all();
    g_exDev = dev;
    if (!extra_init(dev)) {
      g_exFailed = true;
      extra_release_all();
      back->Release();
      return;
    }
  }
  if (!extra_upload(dev, ctx, fr) || !g_exSrv) {
    back->Release();
    return;
  }
  // cantos da tela no espaço da cabeça -> câmera -> projeção (perspectiva da câmera do jogo)
  const ExtraPose p = g_placing ? extra_placing_pose() : g_extra;
  const float hw = p.w * 0.5f, hh = p.w * fr->height / fr->width * 0.5f;
  const Vec3 r = p.b.c[0] * hw, u = p.b.c[1] * hh;
  const Vec3 corners[4] = {p.c - r + u, p.c + r + u, p.c - r - u, p.c + r - u};  // em cima à esquerda, direita, embaixo...
  const float tanV = std::tan(g_extraFov * 0.5f * 3.14159265f / 180.0f), tanH = tanV * bd.Width / bd.Height;
  float data[20];
  bool any = false;
  for (int i = 0; i < 4; ++i) {
    const Vec3 v = mul_t(g_camR, corners[i] - g_camT);
    const float w = -v.z;
    data[i * 4 + 0] = v.x / tanH;
    data[i * 4 + 1] = v.y / tanV;
    data[i * 4 + 2] = w * 0.5f;
    data[i * 4 + 3] = w;
    any = any || w > 0.02f;
  }
  if (!any) {  // atrás da câmera
    back->Release();
    return;
  }
  data[16] = static_cast<float>(fr->width) / fr->height;
  data[17] = 0.07f;                     // raio do canto (em alturas da tela)
  data[18] = 0.025f;                    // moldura
  data[19] = g_placing ? 0.85f : 1.0f;  // posicionando: um pouco transparente, para ver o lugar
  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(ctx->Map(g_exCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
    back->Release();
    return;
  }
  memcpy(m.pData, data, sizeof(data));
  ctx->Unmap(g_exCb, 0);
  D3D11_RENDER_TARGET_VIEW_DESC rvd = {};
  rvd.Format = typed_format(bd.Format);
  rvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
  ID3D11RenderTargetView *rtv = nullptr;
  const HRESULT hr = dev->CreateRenderTargetView(back, &rvd, &rtv);
  back->Release();
  if (FAILED(hr) || !rtv) return;
  SavedPipeline old;
  old.save(ctx);
  D3D11_VIEWPORT vp = {0, 0, static_cast<float>(bd.Width), static_cast<float>(bd.Height), 0, 1};
  set_rt(ctx, 1, &rtv, nullptr);
  ctx->RSSetViewports(1, &vp);
  ctx->RSSetState(g_exRs);
  const FLOAT zero[4] = {0, 0, 0, 0};
  ctx->OMSetBlendState(g_exBlend, zero, 0xffffffff);
  ctx->OMSetDepthStencilState(g_exDs, 0);
  ctx->IASetInputLayout(nullptr);
  ID3D11Buffer *noBuf = nullptr;
  UINT zeroU = 0;
  ctx->IASetVertexBuffers(0, 1, &noBuf, &zeroU, &zeroU);
  ctx->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  ctx->VSSetShader(g_exVs, nullptr, 0);
  ctx->PSSetShader(g_exPs, nullptr, 0);
  ctx->GSSetShader(nullptr, nullptr, 0);
  ctx->HSSetShader(nullptr, nullptr, 0);
  ctx->DSSetShader(nullptr, nullptr, 0);
  ctx->VSSetConstantBuffers(0, 1, &g_exCb);
  ctx->PSSetConstantBuffers(0, 1, &g_exCb);
  set_srv(ctx, &g_exSrv);
  ctx->PSSetSamplers(0, 1, &g_exSamp);
  ctx->Draw(4, 0);
  old.restore(ctx);
  rtv->Release();
}

// o TruckersMP entra no jogo pelos módulos core_atsmp.dll / core_ets2mp.dll
bool truckersmp_running() {
  for (const wchar_t *m : {L"core_atsmp.dll", L"core_ets2mp.dll"})
    if (GetModuleHandleW(m)) return true;
  return false;
}

// ---------- Auto-medição: listras lidas na imagem final do jogo ----------
void orient_release_shots() {
  if (g_orientShot) {
    g_orientShot->Release();
    g_orientShot = nullptr;
  }
}

// volta a mostrar a Central (a tela inteira de novo, para apagar as listras)
void orient_stop() {
  g_orientActive = false;
  g_orientPhase = 0;
  g_orientShown = -1;
  orient_release_shots();
  g_orientDec.reset();
  ++g_cursorVer;
  std::lock_guard<std::mutex> lock(g_texMutex);
  for (auto &lt : g_live) lt.seq = lt.cur = 0;
  g_bufKeyOk = false;
}

void orient_finish(const screen_logic::ScreenMeasure &m) {
  if (m.ok) {
    log("Auto-medicao: %d pontos da tela na imagem, listras batem %.2f / %.2f -> %s", m.points, m.rx, m.ry,
        m.flip == 0 ? "imagem ja em pe (sem flip)" : m.flip == 1 ? "flipx" : m.flip == 2 ? "flipy" : "flipx flipy");
    std::vector<AreaFix> areas;
    {
      std::lock_guard<std::mutex> lock(g_texMutex);
      for (const OrientTarget &o : g_orientTargets) {
        AreaFix a = {o.w, o.h, 0, 0, 0, 0, o.composite};
        a.x0 = static_cast<UINT>(std::lround(m.fx0 * o.w));
        a.x1 = static_cast<UINT>(std::lround(m.fx1 * o.w));
        a.y0 = static_cast<UINT>(std::lround(m.fy0 * o.h));
        a.y1 = static_cast<UINT>(std::lround(m.fy1 * o.h));
        a.x1 = (std::min)(a.x1, o.w);
        a.y1 = (std::min)(a.y1, o.h);
        if (a.x1 <= a.x0 || a.y1 <= a.y0) continue;
        log("Auto-medicao: tela %ux%u%s -> area visivel %u,%u - %u,%u", o.w, o.h, o.composite ? " (tela inteira)" : "", a.x0, a.y0, a.x1,
            a.y1);
        areas.push_back(a);
      }
    }
    save_orientation_fix(m.flip, areas);
    for (const AreaFix &a : areas) apply_area_fix(a);
    apply_orientation_fix(m.flip);
  } else {
    // nada é gravado: um resultado inventado aqui tirava o flip certo do .ini (o caso do Scania S)
    log("AVISO: auto-medicao nao deu (%s). Nada gravado; fica o que o .ini diz. Fique na camera de dentro, olhando o GPS, e tente de novo",
        m.why.c_str());
  }
  CentralScreenHeader *fr = const_cast<CentralScreenHeader *>(g_frame);
  fr->autoFlip = m.ok ? m.flip : 0xFFFFFFFFu;
  MemoryBarrier();
  fr->calibState = CENTRAL_CALIB_DONE;
  orient_stop();
  // caminhão com tela inteira no .ini, mas ela ainda não foi achada (Scania 2025): explora as outras
  // superfícies para descobrir onde o jogo desenha as barras dele
  bool whole = false;
  {
    std::lock_guard<std::mutex> lock(g_texMutex);
    for (const auto &t : g_live) whole = whole || t.composite;
  }
  if (g_compositeTruck && !whole) probe_request();
}

void orient_fail(const char *why) {
  screen_logic::ScreenMeasure m;
  m.why = why;
  orient_finish(m);
}

// copia a imagem final do jogo (o que vai para o monitor) para a textura de leitura
bool orient_shoot(IDXGISwapChain *swap, ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11Texture2D *&shot, std::string &why) {
  ID3D11Texture2D *bb = nullptr;
  if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&bb))) || !bb) {
    why = "nao consegui pegar a imagem do jogo";
    return false;
  }
  D3D11_TEXTURE2D_DESC d = {};
  bb->GetDesc(&d);
  bool rgba = false;
  if (!is_rgba8(d.Format, rgba)) {
    char b[96];
    _snprintf_s(b, _TRUNCATE, "formato %d da imagem do jogo nao suportado", d.Format);
    why = b;
    bb->Release();
    return false;
  }
  ID3D11Texture2D *from = bb, *resolved = nullptr;
  if (d.SampleDesc.Count > 1) {
    // imagem com antisserrilhado (MSAA): junta as amostras antes de copiar
    D3D11_TEXTURE2D_DESC rd = d;
    rd.SampleDesc = {1, 0};
    rd.Usage = D3D11_USAGE_DEFAULT;
    rd.BindFlags = 0;
    rd.CPUAccessFlags = 0;
    rd.MiscFlags = 0;
    DXGI_FORMAT f = d.Format;
    if (f == DXGI_FORMAT_B8G8R8A8_TYPELESS) f = DXGI_FORMAT_B8G8R8A8_UNORM;
    if (f == DXGI_FORMAT_R8G8B8A8_TYPELESS) f = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (FAILED(dev->CreateTexture2D(&rd, nullptr, &resolved)) || !resolved) {
      why = "nao consegui preparar a copia da imagem (MSAA)";
      bb->Release();
      return false;
    }
    ctx->ResolveSubresource(resolved, 0, bb, 0, f);
    from = resolved;
  }
  // a mesma cópia de leitura serve para todos os quadros (só recria se a janela mudou de tamanho)
  if (shot) {
    D3D11_TEXTURE2D_DESC od = {};
    shot->GetDesc(&od);
    if (od.Width != d.Width || od.Height != d.Height || od.Format != d.Format) { shot->Release(); shot = nullptr; }
  }
  bool ok = shot != nullptr;
  if (!ok) {
    D3D11_TEXTURE2D_DESC sd = d;
    sd.SampleDesc = {1, 0};
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    ok = SUCCEEDED(dev->CreateTexture2D(&sd, nullptr, &shot)) && shot;
  }
  if (ok) ctx->CopyResource(shot, from);
  else why = "nao consegui criar a copia de leitura da imagem";
  if (resolved) resolved->Release();
  bb->Release();
  return ok;
}

// Roda a cada quadro, antes de desenharmos qualquer coisa por cima da imagem do jogo
void orient_frame(IDXGISwapChain *swap, ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  if (!g_orientActive || !g_frame) return;
  if (g_frame->calibState == CENTRAL_CALIB_OFF) {  // o app desistiu de esperar
    log("Auto-medicao: o app cancelou");
    orient_stop();
    return;
  }
  const ULONGLONG now = GetTickCount64();
  if (now - g_orientBegan > 15000) {
    orient_fail(g_orientShown < 0 ? "a Central nao estava mandando imagem para a tela (o app esta aberto?)"
                                  : "demorou demais (o jogo esta muito lento?)");
    return;
  }
  // tempo para o quadro novo ir da textura até a imagem da cabine (alguns quadros do jogo)
  constexpr ULONGLONG kShow = 350;
  std::string why;
  if (g_orientPhase == 1) {
    if (g_orientShown != g_orientPattern || now - g_orientShownAt < kShow) return;
    if (!orient_shoot(swap, dev, ctx, g_orientShot, why)) {
      orient_fail(why.c_str());
      return;
    }
    g_orientPhase = 2;
    return;
  }
  if (g_orientPhase != 2 || !g_orientShot) return;
  D3D11_TEXTURE2D_DESC d = {};
  g_orientShot->GetDesc(&d);
  D3D11_MAPPED_SUBRESOURCE mp;
  if (FAILED(ctx->Map(g_orientShot, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mp))) return;  // ainda copiando
  const bool same = g_orientDec.add(g_orientPattern, static_cast<const uint8_t *>(mp.pData), mp.RowPitch, d.Width, d.Height);
  ctx->Unmap(g_orientShot, 0);
  if (!same) {
    orient_fail("a janela do jogo mudou de tamanho no meio");
    return;
  }
  if (g_orientPattern == 1) {
    log("Auto-medicao: imagem %ux%u, %zu pontos acenderam com a tela branca", d.Width, d.Height, g_orientDec.lit());
    if (g_orientDec.lit() < 200) {  // nem adianta mostrar as listras
      orient_finish(g_orientDec.finish());
      return;
    }
  }
  if (++g_orientPattern < screen_logic::kCodePatterns) {
    g_orientPhase = 1;
    ++g_cursorVer;  // upload_live desenha o próximo quadro
    return;
  }
  orient_finish(g_orientDec.finish());
}

// ---------- Exploração: qual superfície a cabine mostra de fato ----------
// Em alguns caminhões (Scania 2025) o jogo monta a tela do GPS em outra superfície: o mapa entra no meio
// e o jogo desenha por cima a barra lateral e a do ar-condicionado. A Central, que vai no mapa, fica
// emoldurada por essas barras. Para achar essa superfície, depois do Auto-corrigir (só em caminhão com
// "tela_inteira" no .ini que ainda não foi achada) a DLL pinta as listras em cada superfície que o jogo
// desenha, uma por vez, logo depois de o jogo terminar de desenhar nela, e lê a imagem final: a que
// acende a tela inteira (barras incluídas) é a que procuramos. Por enquanto só anota no log.
struct ProbeTarget { ID3D11Resource *res; UINT id, w, h, fmt, mips; };
std::vector<ProbeTarget> g_probeList;
int g_probeIdx = -1;
bool g_probeActive = false, g_probeWanted = false;
ID3D11Texture2D *g_probeTex = nullptr, *g_probeShot = nullptr;
int g_probePattern = 0, g_probePhase = 0, g_probeTexPattern = -1;
ULONGLONG g_probeBegan = 0, g_probeShownAt = 0, g_probeTargetBegan = 0;
ID3D11Resource *g_probePrevRT = nullptr;
screen_logic::CodeDecoder g_probeDec;
struct ProbeResult { UINT id, w, h, fmt; int points; bool ok; double fx0, fy0, fx1, fy1; uint32_t flip; };
std::vector<ProbeResult> g_probeResults;

// chamado a cada troca de alvo de desenho: o jogo acabou de desenhar na superfície explorada -> listras nela
void probe_after_rt(ID3D11DeviceContext *ctx, ID3D11Resource *now) {
  if (!g_probeActive || g_probeIdx < 0 || g_probeIdx >= static_cast<int>(g_probeList.size()) || !g_probeTex) {
    g_probePrevRT = now;
    return;
  }
  ID3D11Resource *target = g_probeList[g_probeIdx].res;
  if (g_probePrevRT == target && now != target && g_probeTexPattern == g_probePattern)
    ctx->CopySubresourceRegion(target, 0, 0, 0, 0, g_probeTex, 0, nullptr);
  g_probePrevRT = now;
}

void probe_release_target() {
  if (g_probeTex) {
    g_probeTex->Release();
    g_probeTex = nullptr;
  }
  g_probeTexPattern = -1;
}

void probe_stop() {
  probe_release_target();
  if (g_probeShot) {
    g_probeShot->Release();
    g_probeShot = nullptr;
  }
  for (auto &p : g_probeList) p.res->Release();
  g_probeList.clear();
  g_probeIdx = -1;
  g_probeActive = false;
  g_probeDec.reset();
}

void probe_request() { g_probeWanted = true; }

void probe_start() {
  g_probeWanted = false;
  probe_stop();
  const ULONGLONG now = GetTickCount64();
  {
    std::lock_guard<std::mutex> lock(g_diagMutex);
    for (auto &kv : g_rtInfo) {
      const RtInfo &r = kv.second;
      bool rgba = false;
      // desenhadas no último segundo (então ainda existem) e num formato de 8 bits que dá para pintar
      if (!r.last || now - r.last > 1000 || !is_rgba8(static_cast<DXGI_FORMAT>(r.fmt), rgba) || r.w < 128 || r.h < 128) continue;
      kv.first->AddRef();
      g_probeList.push_back({kv.first, r.id, r.w, r.h, r.fmt, r.mips});
    }
  }
  {
    // as que já recebem a Central já foram medidas pelo Auto-corrigir
    std::lock_guard<std::mutex> lock(g_texMutex);
    for (size_t i = 0; i < g_probeList.size();) {
      if (live_for(g_probeList[i].res)) {
        g_probeList[i].res->Release();
        g_probeList.erase(g_probeList.begin() + i);
      } else {
        ++i;
      }
    }
  }
  std::sort(g_probeList.begin(), g_probeList.end(), [](const ProbeTarget &a, const ProbeTarget &b) { return a.id < b.id; });
  if (g_probeList.size() > 6) {
    for (size_t i = 6; i < g_probeList.size(); ++i) g_probeList[i].res->Release();
    g_probeList.resize(6);
  }
  g_probeResults.clear();
  if (g_probeList.empty()) {
    log("Explorar: nenhuma outra superficie desenhada agora");
    return;
  }
  std::string ids;
  for (const auto &p : g_probeList) ids += " #" + std::to_string(p.id) + "(" + std::to_string(p.w) + "x" + std::to_string(p.h) + ")";
  log("Explorar: procurando a superficie da tela inteira (barras do caminhao) entre:%s. A tela pisca listras por uns %zu s",
      ids.c_str(), g_probeList.size() * 6);
  g_probeActive = true;
  g_probeIdx = 0;
  g_probePattern = 0;
  g_probePhase = 1;
  g_probeBegan = g_probeTargetBegan = now;
}

void probe_next_target() {
  probe_release_target();
  g_probeDec.reset();
  ++g_probeIdx;
  g_probePattern = 0;
  g_probePhase = 1;
  g_probeTargetBegan = GetTickCount64();
  if (g_probeIdx < static_cast<int>(g_probeList.size())) return;
  // fim: a que acendeu mais pontos e mediu é a candidata
  const ProbeResult *best = nullptr;
  for (const auto &r : g_probeResults)
    if (r.ok && (!best || r.points > best->points)) best = &r;
  if (best)
    log("Explorar: a tela da cabine parece ser a #%u (%ux%u fmt %u), area %.0f,%.0f - %.0f,%.0f%s. Mande este log para ajustar o caminhao",
        best->id, best->w, best->h, best->fmt, best->fx0 * best->w, best->fy0 * best->h, best->fx1 * best->w, best->fy1 * best->h,
        best->flip & 2 ? " flipy" : "");
  else
    log("Explorar: nenhuma outra superficie apareceu na tela da cabine");
  probe_stop();
  ++g_cursorVer;
}

void probe_frame(IDXGISwapChain *swap, ID3D11Device *dev, ID3D11DeviceContext *ctx) {
  if (g_probeWanted && !g_orientActive) probe_start();
  if (!g_probeActive) return;
  const ULONGLONG now = GetTickCount64();
  if (now - g_probeBegan > 60000) {
    log("Explorar: demorou demais, parei");
    probe_stop();
    return;
  }
  const ProbeTarget &t = g_probeList[g_probeIdx];
  if (now - g_probeTargetBegan > 9000) {  // o jogo parou de desenhar nela (ou ela sumiu)
    log("Explorar: #%u (%ux%u) nao respondeu a tempo", t.id, t.w, t.h);
    probe_next_target();
    return;
  }
  if (g_probePhase == 1) {
    if (g_probeTexPattern != g_probePattern) {
      if (!g_probeTex) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = t.w;
        d.Height = t.h;
        d.MipLevels = d.ArraySize = 1;
        d.Format = static_cast<DXGI_FORMAT>(t.fmt);
        d.SampleDesc = {1, 0};
        d.Usage = D3D11_USAGE_DEFAULT;
        if (FAILED(dev->CreateTexture2D(&d, nullptr, &g_probeTex)) || !g_probeTex) {
          log("Explorar: #%u formato %u nao deu para pintar", t.id, t.fmt);
          probe_next_target();
          return;
        }
      }
      std::vector<uint8_t> px(static_cast<size_t>(t.w) * t.h * 4);
      screen_logic::draw_code_pattern(px.data(), t.w, t.h, g_probePattern);
      ctx->UpdateSubresource(g_probeTex, 0, nullptr, px.data(), t.w * 4, 0);
      g_probeTexPattern = g_probePattern;
      g_probeShownAt = now;
      return;
    }
    if (now - g_probeShownAt < 350) return;
    std::string why;
    if (!orient_shoot(swap, dev, ctx, g_probeShot, why)) {
      log("Explorar: %s", why.c_str());
      probe_stop();
      return;
    }
    g_probePhase = 2;
    return;
  }
  D3D11_TEXTURE2D_DESC d = {};
  g_probeShot->GetDesc(&d);
  D3D11_MAPPED_SUBRESOURCE mp;
  if (FAILED(ctx->Map(g_probeShot, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mp))) return;
  const bool same = g_probeDec.add(g_probePattern, static_cast<const uint8_t *>(mp.pData), mp.RowPitch, d.Width, d.Height);
  ctx->Unmap(g_probeShot, 0);
  const bool lastPattern = g_probePattern + 1 >= screen_logic::kCodePatterns;
  if (!same || (g_probePattern == 1 && g_probeDec.lit() < 200) || lastPattern) {
    const screen_logic::ScreenMeasure m = g_probeDec.finish();
    log("Explorar: #%u (%ux%u fmt %u, %u niveis): %zu pontos acenderam%s%s", t.id, t.w, t.h, t.fmt, t.mips, g_probeDec.lit(),
        m.ok ? "" : " - ", m.ok ? "" : m.why.c_str());
    if (m.ok)
      log("Explorar: #%u area %.0f,%.0f - %.0f,%.0f, flip %u, listras batem %.2f / %.2f", t.id, m.fx0 * t.w, m.fy0 * t.h, m.fx1 * t.w,
          m.fy1 * t.h, m.flip, m.rx, m.ry);
    g_probeResults.push_back({t.id, t.w, t.h, t.fmt, static_cast<int>(g_probeDec.lit()), m.ok, m.fx0, m.fy0, m.fx1, m.fy1, m.flip});
    probe_next_target();
    return;
  }
  ++g_probePattern;
  g_probePhase = 1;
}

void on_present(IDXGISwapChain *swap) {
  static ULONGLONG lastMpCheck = 0;
  if (!g_mp && !g_mpAllowed && GetTickCount64() - lastMpCheck > 3000) {
    lastMpCheck = GetTickCount64();
    refresh_config_and_truck();  // "truckersmp=permitir" precisa estar lido
    if (truckersmp_running()) {
      g_mp = true;
      set_mode(false);
      log("TruckersMP detectado: a tela da cabine fica desligada (truckersmp=permitir no .ini liga)");
    }
  }
  if (g_mp) return;
  {
    // quadro novo: a ordem das cópias do rascunho começa de novo; ainda falta achar a tela inteira?
    std::lock_guard<std::mutex> lock(g_texMutex);
    finish_frame_candidate();  // antes de zerar a lista de cópias do quadro (ela ensina a ordem)
    g_frameScratch = nullptr;
    g_frameReaderCount = 0;
    bool whole = false;
    for (const auto &t : g_live) whole = whole || t.composite;
    g_waitWhole = g_compositeTruck && !whole;
    g_wholeActive = g_compositeTruck && whole;
  }
  ID3D11Device *dev = nullptr;
  if (FAILED(swap->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void **>(&dev))) || !dev) return;
  ID3D11DeviceContext *ctx = nullptr;
  dev->GetImmediateContext(&ctx);
  if (ctx) {
    hook_game_context(ctx);
    hook_game_window(swap);
    poll_toggle_key();
    refresh_config_and_truck();
    extra_poll_keys();
    maybe_report_stats();
    prune_dead_targets();
    update_camera(dev, ctx);
    upload_frame(ctx);
    upload_live(ctx);
    upload_live2(ctx);
    orient_frame(swap, dev, ctx);  // antes das sobreposições: mede só a imagem do jogo
    probe_frame(swap, dev, ctx);
    gmap_publish(ctx);
    draw_extra(swap, dev, ctx);
    // lupa == 2: QR do pareamento do celular, aparece mesmo fora do modo tela
    if ((g_mode && (g_lupa || (g_input && g_input->lupa))) || (g_input && g_input->lupa == 2)) draw_overlay(swap, dev, ctx);
    draw_game_overlay(swap, dev, ctx);
    ctx->Release();
  }
  dev->Release();
}

HRESULT STDMETHODCALLTYPE hook_Present(IDXGISwapChain *swap, UINT sync, UINT flags) {
  if (!(flags & DXGI_PRESENT_TEST)) on_present(swap);
  return g_origPresent(swap, sync, flags);
}

HRESULT STDMETHODCALLTYPE hook_Present1(IDXGISwapChain1 *swap, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS *params) {
  if (!(flags & DXGI_PRESENT_TEST)) on_present(swap);
  return g_origPresent1(swap, sync, flags, params);
}

// Troca uma entrada da tabela de métodos (vtable) do COM. A tabela é a mesma para todos os
// objetos da classe, então trocar no nosso objeto de teste vale para o do jogo também.
template <typename T>
bool patch_vtable(void *object, int index, void *hook, T &original) {
  void **vtable = *reinterpret_cast<void ***>(object);
  if (vtable[index] == hook) return true;  // já trocado
  DWORD old;
  if (!VirtualProtect(&vtable[index], sizeof(void *), PAGE_EXECUTE_READWRITE, &old)) return false;
  original = reinterpret_cast<T>(vtable[index]);
  vtable[index] = hook;
  VirtualProtect(&vtable[index], sizeof(void *), old, &old);
  FlushInstructionCache(GetCurrentProcess(), &vtable[index], sizeof(void *));
  return true;
}

template <typename T>
void unpatch_vtable(void *object, int index, void *hook, T original) {
  if (!object || !original) return;
  void **vtable = *reinterpret_cast<void ***>(object);
  if (vtable[index] != hook) return;
  DWORD old;
  if (VirtualProtect(&vtable[index], sizeof(void *), PAGE_EXECUTE_READWRITE, &old)) {
    vtable[index] = reinterpret_cast<void *>(original);
    VirtualProtect(&vtable[index], sizeof(void *), old, &old);
  }
}

constexpr int kVtCreateTexture2D = 5;  // IUnknown(3) + CreateBuffer, CreateTexture1D
constexpr int kVtPresent = 8;          // IUnknown(3) + IDXGIObject(4) + GetDevice
constexpr int kVtPresent1 = 22;        // IDXGISwapChain1::Present1
constexpr int kVtOMSetRenderTargets = 33;  // ID3D11DeviceContext (IUnknown 3 + DeviceChild 4 + 26 métodos)
constexpr int kVtOMSetRTUav = 34;
constexpr int kVtCreateSRV = 7;    // ID3D11Device::CreateShaderResourceView
constexpr int kVtPSSetSR = 8;      // ID3D11DeviceContext::PSSetShaderResources
ID3D11DeviceContext *g_dummyCtx = nullptr;

ID3D11DeviceContext *g_gameCtx = nullptr;
void hook_game_context(ID3D11DeviceContext *ctx) {
  if (g_gameCtx || !ctx) return;
  g_gameCtx = ctx;
  g_gameCtx->AddRef();
  const bool ok = patch_vtable(ctx, kVtOMSetRenderTargets, reinterpret_cast<void *>(hook_OMSetRenderTargets), g_origOMSetRenderTargets) &&
                  patch_vtable(ctx, kVtOMSetRTUav, reinterpret_cast<void *>(hook_OMSetRTUav), g_origOMSetRTUav) &&
                  patch_vtable(ctx, kVtPSSetSR, reinterpret_cast<void *>(hook_PSSetSR), g_origPSSetSR);
  log(ok ? "Gancho no contexto de desenho do jogo instalado" : "Falhou ao ligar no contexto de desenho do jogo");
}


// ---------- Mouse do jogo (DirectInput) no "modo tela" ----------
// O ATS lê o mouse pelo DirectInput 8. Trocamos GetDeviceState/GetDeviceData na tabela de métodos
// (igual para todos os dispositivos): com o modo tela ligado, o movimento e os botões do mouse viram
// cursor/clique na central e o jogo recebe o mouse parado. Teclado e volante passam direto.
using GetStateFn = HRESULT(STDMETHODCALLTYPE *)(void *, DWORD, LPVOID);
using GetDataFn = HRESULT(STDMETHODCALLTYPE *)(void *, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
GetStateFn g_origGetStateW = nullptr, g_origGetStateA = nullptr;
GetDataFn g_origGetDataW = nullptr, g_origGetDataA = nullptr;
constexpr int kVtGetDeviceState = 9;  // IUnknown(3) + GetCapabilities, EnumObjects, Get/SetProperty, Acquire, Unacquire
constexpr int kVtGetDeviceData = 10;
IDirectInput8W *g_diW = nullptr;
IDirectInput8A *g_diA = nullptr;
IDirectInputDevice8W *g_dummyMouseW = nullptr;
IDirectInputDevice8A *g_dummyMouseA = nullptr;
std::mutex g_devMutex;
std::unordered_map<void *, BYTE> g_devType;

// tipo do dispositivo (DI8DEVTYPE_MOUSE, _KEYBOARD...): pergunta uma vez e guarda
BYTE dev_type(void *dev) {
  {
    std::lock_guard<std::mutex> lock(g_devMutex);
    auto it = g_devType.find(dev);
    if (it != g_devType.end()) return it->second;
  }
  DIDEVCAPS caps = {sizeof(caps)};
  const BYTE type = SUCCEEDED(static_cast<IDirectInputDevice8W *>(dev)->GetCapabilities(&caps)) ? GET_DIDEVICE_TYPE(caps.dwDevType) : 0;
  std::lock_guard<std::mutex> lock(g_devMutex);
  g_devType[dev] = type;
  return type;
}
bool is_mouse(void *dev) { return dev_type(dev) == DI8DEVTYPE_MOUSE; }

HRESULT mouse_state(GetStateFn orig, void *dev, DWORD size, LPVOID data) {
  const HRESULT hr = orig(dev, size, data);
  // digitando na central: o jogo vê o teclado solto
  if (SUCCEEDED(hr) && data && size == 256 && keys_taken() && dev_type(dev) == DI8DEVTYPE_KEYBOARD) {
    memset(data, 0, 256);
    return hr;
  }
  // posicionando a tela extra: a rodinha muda o tamanho dela (o resto do mouse continua com o jogo, para olhar)
  if (SUCCEEDED(hr) && g_placing && !g_mode && data && (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)) && is_mouse(dev)) {
    auto *m = static_cast<DIMOUSESTATE *>(data);
    g_placeWheel += m->lZ;
    m->lZ = 0;
    return hr;
  }
  if (FAILED(hr) || !g_mode || !data || (size != sizeof(DIMOUSESTATE) && size != sizeof(DIMOUSESTATE2)) || !is_mouse(dev)) return hr;
  auto *m = static_cast<DIMOUSESTATE *>(data);
  cursor_move(m->lX, m->lY);
  if (!g_wheelToGame) cursor_wheel(m->lZ);
  cursor_button((m->rgbButtons[0] & 0x80) != 0);
  // o jogo vê o mouse parado e sem o botão esquerdo; rodinha e os outros botões continuam com ele
  const LONG z = m->lZ;
  m->lX = m->lY = 0;
  m->rgbButtons[0] = 0;
  if (!g_wheelToGame) m->lZ = 0;
  else m->lZ = z;
  return hr;
}

HRESULT mouse_data(GetDataFn orig, void *dev, DWORD size, LPDIDEVICEOBJECTDATA data, LPDWORD count, DWORD flags) {
  const HRESULT hr = orig(dev, size, data, count, flags);
  // digitando na central: o jogo não recebe as teclas apertadas (as soltas passam, para nenhuma
  // tecla que já estava apertada antes ficar presa no jogo)
  if (SUCCEEDED(hr) && data && count && !(flags & DIGDD_PEEK) && g_placing && !g_mode && is_mouse(dev)) {
    // posicionando a tela extra: a rodinha é nossa (tamanho)
    uint8_t *base = reinterpret_cast<uint8_t *>(data);
    DWORD kept = 0;
    for (DWORD i = 0; i < *count; ++i) {
      auto *e = reinterpret_cast<DIDEVICEOBJECTDATA *>(base + static_cast<size_t>(i) * size);
      if (e->dwOfs == DIMOFS_Z) {
        g_placeWheel += static_cast<LONG>(e->dwData);
        continue;
      }
      if (kept != i) memmove(base + static_cast<size_t>(kept) * size, e, size);
      ++kept;
    }
    *count = kept;
    return hr;
  }
  if (SUCCEEDED(hr) && data && count && !(flags & DIGDD_PEEK) && keys_taken() && dev_type(dev) == DI8DEVTYPE_KEYBOARD) {
    uint8_t *base = reinterpret_cast<uint8_t *>(data);
    DWORD kept = 0;
    for (DWORD i = 0; i < *count; ++i) {
      auto *e = reinterpret_cast<DIDEVICEOBJECTDATA *>(base + static_cast<size_t>(i) * size);
      if (e->dwData & 0x80) continue;
      if (kept != i) memmove(base + static_cast<size_t>(kept) * size, e, size);
      ++kept;
    }
    *count = kept;
    return hr;
  }
  if (FAILED(hr) || !g_mode || !data || !count || (flags & DIGDD_PEEK) || !is_mouse(dev)) return hr;
  // fica só o que o jogo ainda deve receber: rodinha (zoom) e os outros botões
  uint8_t *base = reinterpret_cast<uint8_t *>(data);
  DWORD kept = 0;
  for (DWORD i = 0; i < *count; ++i) {
    auto *e = reinterpret_cast<DIDEVICEOBJECTDATA *>(base + static_cast<size_t>(i) * size);
    bool keep = false;
    switch (e->dwOfs) {
      case DIMOFS_X: cursor_move(static_cast<LONG>(e->dwData), 0); break;
      case DIMOFS_Y: cursor_move(0, static_cast<LONG>(e->dwData)); break;
      case DIMOFS_Z:
        if (g_wheelToGame) keep = true;
        else cursor_wheel(static_cast<LONG>(e->dwData));
        break;
      case DIMOFS_BUTTON0: cursor_button((e->dwData & 0x80) != 0); break;
      default: keep = true; break;  // botão direito, do meio...
    }
    if (keep) {
      if (kept != i) memmove(base + static_cast<size_t>(kept) * size, e, size);
      ++kept;
    }
  }
  *count = kept;
  return hr;
}

HRESULT STDMETHODCALLTYPE hook_GetStateW(void *dev, DWORD size, LPVOID data) { return mouse_state(g_origGetStateW, dev, size, data); }
HRESULT STDMETHODCALLTYPE hook_GetStateA(void *dev, DWORD size, LPVOID data) { return mouse_state(g_origGetStateA, dev, size, data); }
HRESULT STDMETHODCALLTYPE hook_GetDataW(void *dev, DWORD size, LPDIDEVICEOBJECTDATA d, LPDWORD n, DWORD f) { return mouse_data(g_origGetDataW, dev, size, d, n, f); }
HRESULT STDMETHODCALLTYPE hook_GetDataA(void *dev, DWORD size, LPDIDEVICEOBJECTDATA d, LPDWORD n, DWORD f) { return mouse_data(g_origGetDataA, dev, size, d, n, f); }

void install_input_hooks() {
  const HINSTANCE inst = GetModuleHandleW(nullptr);
  bool ok = false;
  if (SUCCEEDED(DirectInput8Create(inst, DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void **>(&g_diW), nullptr)) &&
      SUCCEEDED(g_diW->CreateDevice(GUID_SysMouse, &g_dummyMouseW, nullptr))) {
    ok = patch_vtable(g_dummyMouseW, kVtGetDeviceState, reinterpret_cast<void *>(hook_GetStateW), g_origGetStateW) &&
         patch_vtable(g_dummyMouseW, kVtGetDeviceData, reinterpret_cast<void *>(hook_GetDataW), g_origGetDataW);
  }
  // o jogo pode usar a versão "A" (texto ANSI) da interface, que tem outra tabela
  if (SUCCEEDED(DirectInput8Create(inst, DIRECTINPUT_VERSION, IID_IDirectInput8A, reinterpret_cast<void **>(&g_diA), nullptr)) &&
      SUCCEEDED(g_diA->CreateDevice(GUID_SysMouse, &g_dummyMouseA, nullptr))) {
    void **vtA = *reinterpret_cast<void ***>(g_dummyMouseA);
    void **vtW = g_dummyMouseW ? *reinterpret_cast<void ***>(g_dummyMouseW) : nullptr;
    if (vtA != vtW) {
      patch_vtable(g_dummyMouseA, kVtGetDeviceState, reinterpret_cast<void *>(hook_GetStateA), g_origGetStateA);
      patch_vtable(g_dummyMouseA, kVtGetDeviceData, reinterpret_cast<void *>(hook_GetDataA), g_origGetDataA);
    }
  }
  open_input();
  start_ll_keyboard();
  log(ok ? "Modo tela pronto: tecla 0x%02X liga/desliga (mouse vira cursor na tela do GPS)" : "Modo tela indisponivel (DirectInput)", g_toggleKey);
}

void unhook_game_window();

void remove_input_hooks() {
  set_mode(false);
  stop_ll_keyboard();
  unhook_game_window();
  unpatch_vtable(g_dummyMouseW, kVtGetDeviceState, reinterpret_cast<void *>(hook_GetStateW), g_origGetStateW);
  unpatch_vtable(g_dummyMouseW, kVtGetDeviceData, reinterpret_cast<void *>(hook_GetDataW), g_origGetDataW);
  unpatch_vtable(g_dummyMouseA, kVtGetDeviceState, reinterpret_cast<void *>(hook_GetStateA), g_origGetStateA);
  unpatch_vtable(g_dummyMouseA, kVtGetDeviceData, reinterpret_cast<void *>(hook_GetDataA), g_origGetDataA);
  if (g_dummyMouseW) g_dummyMouseW->Release();
  if (g_dummyMouseA) g_dummyMouseA->Release();
  if (g_diW) g_diW->Release();
  if (g_diA) g_diA->Release();
  g_dummyMouseW = nullptr;
  g_dummyMouseA = nullptr;
  g_diW = nullptr;
  g_diA = nullptr;
  if (g_input) UnmapViewOfFile(g_input);
  if (g_inputMapping) CloseHandle(g_inputMapping);
  g_input = nullptr;
  g_inputMapping = nullptr;
}

// tecla do modo tela (só com o jogo em primeiro plano); Esc também desliga
void poll_toggle_key() {
  static bool wasDown = false;
  DWORD pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &pid);
  const bool focused = pid == GetCurrentProcessId();
  const bool down = focused && (GetAsyncKeyState(static_cast<int>(g_toggleKey)) & 0x8000) != 0;
  if (down && !wasDown) {
    if (!g_mode) {
      set_mode(true);
    } else if (g_target == 0 && g_live2HasImage) {
      // tem celular no suporte com a Central: o cursor vai para ele
      g_target = 1;
      g_cx = g_cy = 0.5f;
      if (g_input) {
        g_input->cursorX = g_cx;
        g_input->cursorY = g_cy;
        g_input->target = 1;
      }
      ++g_cursorVer;
      log("Modo tela no celular da cabine");
    } else {
      set_mode(false);
    }
  }
  wasDown = down;
  if (g_mode && (!focused || (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) set_mode(false);
}

ID3D11Device *g_dummyDevice = nullptr;
IDXGISwapChain *g_dummySwap = nullptr;
IDXGISwapChain1 *g_dummySwap1 = nullptr;
HWND g_dummyWindow = nullptr;

// janela do jogo: troca o WndProc para pegar o WM_CHAR quando estiver digitando na central
void hook_game_window(IDXGISwapChain *swap) {
  if (g_gameWnd) return;
  DXGI_SWAP_CHAIN_DESC d = {};
  if (FAILED(swap->GetDesc(&d)) || !d.OutputWindow || d.OutputWindow == g_dummyWindow) return;
  g_gameWnd = d.OutputWindow;
  g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(game_wndproc)));
  log(g_origWndProc ? "Teclado: janela do jogo ligada (digitar na central)" : "Teclado: nao deu para ligar na janela do jogo");
  if (!g_origWndProc) g_gameWnd = nullptr;
}

void unhook_game_window() {
  if (g_gameWnd && g_origWndProc && GetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC) == reinterpret_cast<LONG_PTR>(game_wndproc))
    SetWindowLongPtrW(g_gameWnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origWndProc));
  g_gameWnd = nullptr;
}

bool install_hooks() {
  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"CentralATSScreenDummy";
  RegisterClassExW(&wc);
  g_dummyWindow = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 8, 8, nullptr, nullptr, wc.hInstance, nullptr);

  DXGI_SWAP_CHAIN_DESC sd = {};
  sd.BufferCount = 1;
  sd.BufferDesc.Width = 8;
  sd.BufferDesc.Height = 8;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = g_dummyWindow;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
  ID3D11DeviceContext *ctx = nullptr;
  HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                             &sd, &g_dummySwap, &g_dummyDevice, nullptr, &ctx);
  if (FAILED(hr)) {
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                       &sd, &g_dummySwap, &g_dummyDevice, nullptr, &ctx);
  }
  g_dummyCtx = ctx;
  if (FAILED(hr)) {
    log("Nao consegui criar o DirectX de teste (0x%08lX)", hr);
    return false;
  }

  bool ok = patch_vtable(g_dummyDevice, kVtCreateTexture2D, reinterpret_cast<void *>(hook_CreateTexture2D), g_origCreateTexture2D);
  ok = patch_vtable(g_dummyDevice, kVtCreateSRV, reinterpret_cast<void *>(hook_CreateSRV), g_origCreateSRV) && ok;
  ok = patch_vtable(g_dummySwap, kVtPresent, reinterpret_cast<void *>(hook_Present), g_origPresent) && ok;
  if (SUCCEEDED(g_dummySwap->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void **>(&g_dummySwap1)))) {
    patch_vtable(g_dummySwap1, kVtPresent1, reinterpret_cast<void *>(hook_Present1), g_origPresent1);
  }
  log(ok ? "Ganchos do DirectX 11 instalados" : "Falhou ao instalar os ganchos do DirectX 11");
  install_input_hooks();
  return ok;
}

void remove_hooks() {
  remove_input_hooks();
  if (g_overlayTex) g_overlayTex->Release();
  g_overlayTex = nullptr;
  unpatch_vtable(g_dummyDevice, kVtCreateTexture2D, reinterpret_cast<void *>(hook_CreateTexture2D), g_origCreateTexture2D);
  unpatch_vtable(g_dummySwap, kVtPresent, reinterpret_cast<void *>(hook_Present), g_origPresent);
  unpatch_vtable(g_dummySwap1, kVtPresent1, reinterpret_cast<void *>(hook_Present1), g_origPresent1);
  unpatch_vtable(g_gameCtx, kVtOMSetRenderTargets, reinterpret_cast<void *>(hook_OMSetRenderTargets), g_origOMSetRenderTargets);
  unpatch_vtable(g_gameCtx, kVtOMSetRTUav, reinterpret_cast<void *>(hook_OMSetRTUav), g_origOMSetRTUav);
  unpatch_vtable(g_gameCtx, kVtPSSetSR, reinterpret_cast<void *>(hook_PSSetSR), g_origPSSetSR);
  unpatch_vtable(g_dummyDevice, kVtCreateSRV, reinterpret_cast<void *>(hook_CreateSRV), g_origCreateSRV);
  {
    std::lock_guard<std::mutex> lock(g_srvMutex);
    for (auto &sw : g_srvSwaps) {
      sw.game->Release();
      sw.ours->Release();
    }
    g_srvSwaps.clear();
  }
  if (g_gameCtx) g_gameCtx->Release();
  g_gameCtx = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_texMutex);
    if (g_screenTex) g_screenTex->Release();
    g_screenTex = nullptr;
    for (auto &t : g_live) {
      t.rt->Release();
      t.src->Release();
    }
    g_live.clear();
    g_anyLive = false;
  }
  if (g_dummyCtx) g_dummyCtx->Release();
  g_dummyCtx = nullptr;
  if (g_dummySwap1) g_dummySwap1->Release();
  if (g_dummySwap) g_dummySwap->Release();
  if (g_dummyDevice) g_dummyDevice->Release();
  g_dummySwap1 = nullptr;
  g_dummySwap = nullptr;
  g_dummyDevice = nullptr;
  if (g_dummyWindow) DestroyWindow(g_dummyWindow);
  g_dummyWindow = nullptr;
  if (g_frame) UnmapViewOfFile(g_frame);
  if (g_mapping) CloseHandle(g_mapping);
  g_frame = nullptr;
  g_mapping = nullptr;
}

}  // namespace

SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t *const params) {
  if (version != SCS_TELEMETRY_VERSION_1_01 && version != SCS_TELEMETRY_VERSION_1_00) return SCS_RESULT_unsupported;
  const auto *p = static_cast<const scs_telemetry_init_params_v100_t *>(params);
  g_gameLog = p->common.log;
  open_log(p->common.game_id);
  log("Central de Cabine tela da cabine 0.5 - jogo %s, API %u.%u", p->common.game_id,
      SCS_GET_MAJOR_VERSION(p->common.game_version), SCS_GET_MINOR_VERSION(p->common.game_version));
  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&scs_telemetry_init), &self);
  load_size_config(self);
  if (!install_hooks()) {
    if (g_gameLog) g_gameLog(SCS_LOG_TYPE_warning, "[Central de Cabine] Tela da cabine desligada: nao consegui ligar no DirectX 11");
    return SCS_RESULT_ok;  // não impede o jogo de abrir
  }
  if (g_gameLog) g_gameLog(SCS_LOG_TYPE_message, "[Central de Cabine] Tela da cabine pronta (veja central_ats_screen.log)");
  return SCS_RESULT_ok;
}

SCSAPI_VOID scs_telemetry_shutdown(void) {
  log("Desligando");
  remove_hooks();
  if (g_logFile) fclose(g_logFile);
  g_logFile = nullptr;
  g_gameLog = nullptr;
}
