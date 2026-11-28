// Central de Cabine - aviso de versão nova (só avisa: quem baixa e instala é o jogador).
// A consulta vem de um versao.json público (ou da API de releases do GitHub, quando o repositório
// é público) e nunca instala nada sozinha. Veja o endereço padrão em update_check.cpp.
#pragma once

#include <string>

namespace update {

struct Result {
  bool checked = false;    // a consulta terminou (mesmo quando não havia nada para ler)
  bool available = false;  // existe versão mais nova que a instalada
  std::string version;     // versão encontrada, sem o "v" ("0.8.0")
  std::string url;         // página para baixar
  std::string notes;       // nome/nota curta da versão (pode vir vazio)
};

// Compara versões ("0.7.4-beta" x "0.8.0"): devolve <0, 0 ou >0.
// Só os números decidem; com números iguais, a versão sem sufixo (estável) é mais nova que "-beta".
int CompareVersions(const std::string &a, const std::string &b);

// Consulta o endereço configurado. Bloqueia na rede: chame de uma thread, nunca da janela.
Result Check(const std::string &installed);

}  // namespace update
