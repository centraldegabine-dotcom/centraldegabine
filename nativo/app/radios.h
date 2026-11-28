// Central ATS - lista de rádios online do próprio jogo (Documentos\<jogo>\live_streams.sii).
#pragma once

#include <string>

// Devolve {"type":"radios","list":[{"url":..,"name":..,"genre":..,"lang":..,"bitrate":..}]}
std::string LoadGameRadiosJson();
