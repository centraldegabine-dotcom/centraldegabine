#include "voice_command.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Media.SpeechRecognition.h>

#include <chrono>
#include <thread>
#include <vector>

#include "json.h"

using namespace winrt;
using namespace winrt::Windows::Media::SpeechRecognition;

namespace {

// comando -> frases que valem para ele
struct Phrases {
  const wchar_t *cmd;
  std::vector<const wchar_t *> say;
};
const std::vector<Phrases> &commands() {
  static const std::vector<Phrases> list = {
      {L"falta", {L"quanto falta", L"quanto falta para chegar", L"falta muito", L"qual a distância", L"quando eu chego"}},
      {L"next", {L"próxima música", L"próxima", L"pular música", L"pular"}},
      {L"prev", {L"música anterior", L"voltar música", L"anterior"}},
      {L"pause", {L"pausar", L"pausar música", L"parar música", L"pausa"}},
      {L"play", {L"tocar música", L"tocar", L"continuar música", L"soltar música"}},
      {L"map", {L"abrir mapa", L"abrir o mapa", L"mapa", L"navegação"}},
      {L"spotify", {L"abrir spotify", L"abrir o spotify", L"spotify"}},
      {L"youtube", {L"abrir youtube", L"abrir o youtube", L"youtube"}},
      {L"radio", {L"abrir rádio", L"abrir a rádio", L"rádio"}},
      {L"drive", {L"painel", L"abrir painel", L"abrir o painel", L"painel do motorista"}},
      {L"trip", {L"viagem", L"abrir viagem", L"computador de bordo"}},
      {L"home", {L"tela inicial", L"início", L"voltar ao início"}},
      {L"aa", {L"celular", L"abrir celular", L"abrir o celular", L"apps do celular"}},
      {L"whatsapp", {L"abrir whatsapp", L"abrir o whatsapp", L"whatsapp"}},
      {L"gas", {L"próximo posto", L"onde tem posto", L"posto de gasolina", L"posto", L"onde abastecer"}},
      {L"park", {L"onde posso dormir", L"onde dormir", L"próximo estacionamento", L"estacionamento", L"lugar para descansar"}},
      {L"fuel", {L"combustível", L"quanto de combustível", L"dá para chegar", L"autonomia"}},
      {L"rest", {L"descanso", L"quando descansar", L"quando eu durmo", L"sono"}},
      {L"due", {L"prazo", L"vou chegar no prazo", L"estou atrasado", L"quanto tempo de prazo"}},
      {L"eco", {L"nota", L"como estou dirigindo", L"direção econômica", L"minha nota"}},
      {L"summary", {L"resumo", L"como está a viagem", L"resumo da viagem", L"status"}},
      {L"limit", {L"qual o limite", L"limite de velocidade", L"qual a velocidade máxima"}},
      {L"radionext", {L"próxima rádio", L"trocar rádio", L"trocar de rádio", L"outra rádio"}},
      {L"radioprev", {L"rádio anterior", L"voltar rádio"}},
      // estes dois pedem a pesquisa em seguida, em fala livre (ListenFree)
      {L"ytsearch", {L"pesquisar no youtube", L"procurar no youtube", L"buscar no youtube", L"youtube pesquisar"}},
      {L"spsearch", {L"tocar no spotify", L"procurar no spotify", L"pesquisar no spotify", L"quero ouvir", L"tocar uma música"}},
  };
  return list;
}

}  // namespace

void VoiceCommand::Post(const std::string &json) {
  PostMessageW(target_, msg_, 0, reinterpret_cast<LPARAM>(new std::string(json)));
}

void VoiceCommand::Listen() {
  if (busy_.exchange(true)) return;
  std::thread([this] {
    init_apartment(apartment_type::multi_threaded);
    try {
      static SpeechRecognizer recognizer{nullptr};
      if (!recognizer) {
        recognizer = SpeechRecognizer(winrt::Windows::Globalization::Language(L"pt-BR"));
        for (const auto &c : commands()) {
          std::vector<hstring> words;
          for (const wchar_t *s : c.say) words.emplace_back(s);
          recognizer.Constraints().Append(SpeechRecognitionListConstraint(single_threaded_vector(std::move(words)), c.cmd));
        }
        const auto compiled = recognizer.CompileConstraintsAsync().get();
        if (compiled.Status() != SpeechRecognitionResultStatus::Success) {
          recognizer = nullptr;
          Post(R"j({"type":"voiceCmd","state":"erro","detail":"O reconhecimento de fala em português não está instalado no Windows (Configurações → Hora e idioma → Fala)"})j");
          busy_ = false;
          return;
        }
        recognizer.Timeouts().InitialSilenceTimeout(std::chrono::seconds(5));
        recognizer.Timeouts().EndSilenceTimeout(std::chrono::milliseconds(700));
      }
      Post(R"({"type":"voiceCmd","state":"ouvindo"})");
      const auto r = recognizer.RecognizeAsync().get();
      if (r.Status() != SpeechRecognitionResultStatus::Success || r.Confidence() == SpeechRecognitionConfidence::Rejected || !r.Constraint()) {
        Post(R"({"type":"voiceCmd","state":"nada"})");
      } else {
        Post("{\"type\":\"voiceCmd\",\"state\":\"ok\",\"cmd\":" + json::str(wide_to_utf8(r.Constraint().Tag().c_str())) +
             ",\"text\":" + json::str(wide_to_utf8(r.Text().c_str())) + "}");
      }
    } catch (const hresult_error &e) {
      // 0x80045509: privacidade de fala; 0x80070005: microfone bloqueado para apps
      const bool mic = e.code() == hresult(0x80070005);
      Post(std::string("{\"type\":\"voiceCmd\",\"state\":\"erro\",\"detail\":") +
           json::str(mic ? "O Windows bloqueou o microfone: Configurações → Privacidade → Microfone → deixe os apps da área de trabalho usarem"
                         : "Não deu para ouvir: " + wide_to_utf8(e.message().c_str())) + "}");
    } catch (...) {
      Post(R"({"type":"voiceCmd","state":"erro","detail":"Não deu para usar o microfone"})");
    }
    busy_ = false;
  }).detach();
}

void VoiceCommand::ListenFree(const std::string &purpose) {
  if (purpose != "yt" && purpose != "sp") return;
  if (busy_.exchange(true)) return;
  std::thread([this, purpose] {
    init_apartment(apartment_type::multi_threaded);
    const std::string head = "{\"type\":\"voiceFree\",\"purpose\":\"" + purpose + "\",\"state\":";
    try {
      // ditado (frase livre): reconhecedor separado do dos comandos
      static SpeechRecognizer free{nullptr};
      if (!free) {
        free = SpeechRecognizer(winrt::Windows::Globalization::Language(L"pt-BR"));
        free.Constraints().Append(SpeechRecognitionTopicConstraint(SpeechRecognitionScenario::WebSearch, L"pesquisa"));
        const auto compiled = free.CompileConstraintsAsync().get();
        if (compiled.Status() != SpeechRecognitionResultStatus::Success) {
          free = nullptr;
          Post(head + "\"erro\",\"detail\":\"O ditado do Windows não está disponível: ligue o Reconhecimento de fala online (Configurações → Privacidade → Fala)\"}");
          busy_ = false;
          return;
        }
        free.Timeouts().InitialSilenceTimeout(std::chrono::seconds(6));
        free.Timeouts().EndSilenceTimeout(std::chrono::milliseconds(900));
      }
      Post(head + "\"ouvindo\"}");
      const auto r = free.RecognizeAsync().get();
      const std::string text = wide_to_utf8(r.Text().c_str());
      if (r.Status() != SpeechRecognitionResultStatus::Success || text.empty() || r.Confidence() == SpeechRecognitionConfidence::Rejected)
        Post(head + "\"nada\"}");
      else
        Post(head + "\"ok\",\"text\":" + json::str(text) + "}");
    } catch (const hresult_error &e) {
      // 0x80045509: o ditado precisa do "Reconhecimento de fala online" ligado nas configurações de privacidade
      const bool privacy = e.code() == hresult(0x80045509);
      Post(head + "\"erro\",\"detail\":" +
           json::str(privacy ? "Para pesquisar falando, ligue o Reconhecimento de fala online (Configurações → Privacidade e segurança → Fala)"
                             : "Não deu para ouvir: " + wide_to_utf8(e.message().c_str())) + "}");
    } catch (...) {
      Post(head + "\"erro\",\"detail\":\"Não deu para usar o microfone\"}");
    }
    busy_ = false;
  }).detach();
}
