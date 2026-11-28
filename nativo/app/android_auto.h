// Central ATS - apps do celular do jogador (Android, pelo cabo USB), estilo Android Auto.
// Usa o scrcpy (código aberto) para criar no celular uma tela extra, deitada (16:9) e só para apps
// ("virtual display"). Os apps abrem nela, sem a tela inicial do celular; o celular continua livre.
// O scrcpy mostra essa tela numa janela invisível e a Central copia a imagem para a interface
// (painel e tela da cabine). Toques viram "adb shell input -d <tela> tap" nela.
// (Antes era o Desktop Head Unit do Google, mas o Android Auto novo recusa o DHU 2.1: erro 14.)
#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class AndroidAuto {
 public:
  // Tamanho da imagem entregue à interface (16:9) e da tela extra criada no celular
  static constexpr int kW = 1024;
  static constexpr int kH = 576;
  static constexpr int kDisplayW = 1280;
  static constexpr int kDisplayH = 720;

  // onStatus: JSON para a interface (estado, lista de apps); onFrame: há imagem nova em Pixels()
  AndroidAuto(std::function<void(const std::string &)> onStatus, std::function<void()> onFrame);
  ~AndroidAuto();

  void SetEnabled(bool on);
  bool Enabled() const { return enabled_; }
  void Tick();     // a cada ~70 ms: captura a imagem; a cada 3 s: confere o celular
  void Tap(double fx, double fy);  // toque em coordenadas 0..1 da imagem
  void Scroll(double fx, double fy, double notches);  // rodinha no ponto (passos; positivo = sobe a lista)
  void Key(const std::string &name);
  // abre um endereço num app do celular, na tela extra (ex.: a pesquisa no app do YouTube)
  void OpenUrl(const std::string &url, const std::string &package);
  void Night(bool night);
  void CallKey(bool answer);  // atende (botão do fone) ou recusa/desliga a ligação no celular
  void OpenApp(const std::string &package);  // abre o app na tela extra
  // sem fio: mostra um QR code (o celular lê em "Depuração por Wi-Fi > Parear com QR code")
  void StartPairing(const std::string &name = "", const std::string &pass = "");
  // sem fio com código de 6 dígitos ("Parear dispositivo com código de pareamento"): o PC chama o
  // celular direto, funciona mesmo com a rede do Windows como "Pública" (onde o QR não é ouvido)
  void PairWithCode(const std::string &pairAddr, const std::string &code, const std::string &connectAddr);
  // quadros por segundo da imagem (30/60) e tela do celular apagada enquanto usa
  void SetOptions(int fps, bool screenOff);
  void PostApps();                           // manda de novo a lista de apps para a interface
  // Ajustes > Celular: "Desconectar" solta o celular e não reconecta sozinho até "Conectar";
  // "Conectar outro" solta o atual e espera outro aparelho (o pareamento abre pela interface);
  // Select escolhe entre os celulares ligados (id = número de série do aparelho)
  void Disconnect();
  void Connect();
  void ConnectOther();
  void Select(const std::string &id);
  uint8_t *Pixels() { return pixels_; }      // kW*kH*4, RGBA
  void SetPixelTarget(uint8_t *p) { pixels_ = p; }
  std::string StatusJson() const;

 private:
  bool FindSdk();
  bool RunAdb(const std::wstring &args, std::string *out);
  bool RunAdbDev(const std::wstring &args, std::string *out);  // no celular escolhido (-s)
  void QueueStatus(const std::string &json);  // de outra thread: entregue no próximo Tick
  void AdbAsync(const std::wstring &args);  // sem esperar (toques)
  // toques e arrastos rápidos: um "adb shell" que fica aberto (cada comando é uma linha nele)
  void ShellSend(const std::string &line);
  void CloseShell();
  void StartScrcpy();
  void StopScrcpy();
  void ReadDisplayId();
  void LoadApps();
  void PollNotifications();  // mensagens e ligações novas do celular (numa thread)
  void Capture();
  void SetState(const std::string &state, const std::string &detail = "");
  // na thread da checagem: monta a lista de celulares e escolhe um; devolve o serial do adb
  std::wstring ChoosePhone(const std::string &devices);
  void SavePrefs();
  void Release(bool pause);  // fecha a tela do celular e solta a conexão sem fio
  HWND FindScrcpyWindow();

  std::function<void(const std::string &)> onStatus_;
  std::function<void()> onFrame_;
  bool enabled_ = true;
  std::wstring adb_, scrcpy_, scrcpyDir_, logPath_;
  std::atomic<int> displayId_{-1};  // número da tela extra no celular (o scrcpy escreve no log)
  std::mutex serialMutex_;
  std::wstring serial_;  // celular escolhido no "adb devices" (USB ou Wi-Fi)
  struct Phone {
    std::string id, name;  // número de série e modelo do aparelho
    std::wstring adb;      // serial no adb (muda entre cabo e Wi-Fi)
    bool wifi = false;
  };
  std::atomic<bool> paused_{false};  // desconectado pelo jogador
  std::atomic<bool> chosen_{false};  // a última checagem achou um celular para usar
  std::atomic<bool> phonesChanged_{false};
  std::atomic<int> gen_{0};  // muda ao soltar/trocar o celular: checagem antiga é descartada
  int checkGen_ = 0;
  mutable std::mutex phonesMutex_;
  std::vector<Phone> phones_;
  std::string currentId_, preferredId_, skipId_;
  std::map<std::wstring, std::pair<std::string, std::string>> idCache_;  // serial do adb -> (id, modelo)
  int fps_ = 30;
  bool screenOff_ = false;
  std::atomic<bool> pairing_{false};
  std::mutex pairMutex_;
  std::string pairQr_, pairName_, pairPass_;  // QR do pareamento em andamento
  std::mutex queueMutex_;
  std::vector<std::string> queued_;
  std::string state_ = "desligado", detail_;
  // apps instalados que abrem pela tela inicial (pacotes), preenchido numa thread
  std::mutex appsMutex_;
  std::string appsJson_;
  bool appsLoaded_ = false;
  PROCESS_INFORMATION proc_ = {};
  HWND window_ = nullptr;
  ULONGLONG lastCheck_ = 0, startedAt_ = 0;
  // notificações: chave -> texto já visto (a primeira leitura só guarda, não anuncia as antigas)
  std::atomic<bool> notesBusy_{false};
  ULONGLONG lastNotes_ = 0;
  std::map<std::string, std::string> noteSeen_;
  bool notesPrimed_ = false;
  uint8_t *pixels_ = nullptr;
  std::mutex shellMutex_;
  PROCESS_INFORMATION shell_ = {};
  HANDLE shellIn_ = nullptr;
  std::wstring shellSerial_;
  // checagem do celular (adb) numa thread, para não travar a tela
  std::thread checker_;
  std::atomic<bool> checking_{false};
  std::atomic<bool> checkDone_{false};
  std::string checkResult_;
  // captura
  HDC memDc_ = nullptr;
  HBITMAP dib_ = nullptr;
  void *dibBits_ = nullptr;
  int dibW_ = 0, dibH_ = 0;
};
