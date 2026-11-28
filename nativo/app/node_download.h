// Central ATS - Node.js portátil para o gerador do mapa (Ajustes > Navegação > Gerar mapa).
// Quem não tem o Node instalado não precisa instalar: a Central baixa o pacote oficial do nodejs.org
// (versão fixa), confere o SHA-256 que está aqui no programa e guarda só o node.exe em
// %LOCALAPPDATA%\CentralATS\node. Nada é instalado no Windows.
#pragma once

#include <string>

// onde fica o node.exe baixado (pode não existir ainda)
std::wstring NodeLocalPath();

// começa a baixar numa thread (se já não estiver baixando)
void NodeDownloadStart();

enum class NodeDl { Idle, Running, Done, Failed };
// estado do download; pct de 0 a 100; err quando Failed
NodeDl NodeDownloadState(int &pct, std::string &err);
