// Central ATS - trava do mapa gerado a este PC.
// O mapa (ats.bin, locais.json) sai dos arquivos do jogo e das DLCs de quem gerou: ele fica cifrado no
// disco com uma chave deste PC, e só o CentralATS.exe abre, na memória, para entregar às páginas da
// Central (https://mapa.central.ats/<arquivo>). As páginas nunca veem a chave nem o arquivo travado.
#pragma once

#include <string>

struct ICoreWebView2;

// Trava o arquivo src (o mapa recém-gerado, aberto) e grava em dst. Apaga nada.
bool MapLockFile(const std::wstring &src, const std::wstring &dst);

// Abre um arquivo do mapa travado a este PC (também os do formato antigo). false: não existe, é de
// outro PC ou está estragado.
bool MapUnlockFile(const std::wstring &path, std::string &out);

// Liga numa página da Central: https://mapa.central.ats/ats.bin, /locais.json (ATS), /ets2.bin e
// /locais-ets2.json (ETS2) vêm de <uiDir>\mapa, abertos aqui.
void MapServe(ICoreWebView2 *view, const std::wstring &uiDir);
