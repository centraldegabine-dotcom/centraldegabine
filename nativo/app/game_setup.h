// Central ATS - instalação nos jogos (Ajustes > Instalação).
// Acha o ATS e o ETS2 (bibliotecas da Steam, jogo aberto, pasta já usada), diz o que está instalado
// em cada um (plugins, mod da tela da cabine, mod ativado no jogo) e instala ou atualiza com um clique.
// O que vai para os jogos fica na pasta "jogo" ao lado do CentralATS.exe (o instalador põe lá).
#pragma once

#include <string>

// {"type":"setup","payload":true,"games":[{"name","dir","version","running","plugins","ini","mod","modActive"}]}
// plugins/mod: "ok" (iguais aos desta Central), "velho" (outra versão) ou "falta"; modActive: "sim", "nao", "?"
std::string GameSetupJson(const std::wstring &appDir, const std::wstring &knownAtsDir);

// Instala/atualiza no jogo dessa pasta. Devolve "" se deu certo, ou o motivo (jogo aberto, sem permissão...).
std::string GameSetupInstall(const std::wstring &appDir, const std::wstring &gameDir);

// Algum jogo achado está sem os plugins desta Central, ou com outra versão? (para avisar ao abrir)
bool GameSetupNeedsAttention(const std::wstring &appDir, const std::wstring &knownAtsDir);

// Para o instalador (CentralATS-Setup.exe), sem janela:
// jogos achados, um por linha: "nome|pasta|aberto" (aberto = 1 se o jogo está rodando), em UTF-8
std::string GameSetupList(const std::wstring &knownAtsDir);
// tira os plugins e o mod da tela de todos os jogos achados (o .ini fica: pode ter calibrações)
void GameSetupRemoveAll(const std::wstring &knownAtsDir);
