// Central ATS - imagem da "tela da cabine": o app (EXE) escreve, a DLL dentro do jogo lê
// e copia para a textura da tela do GPS do caminhão.
#pragma once

#include <cstdint>

#define CENTRAL_SCREEN_SHM_NAME L"Local\\CentralATS_Screen_v1"
#define CENTRAL_SCREEN_MAGIC 0x43415453u  // "STAC"
// Sobreposição na tela do jogo (HUD, minimapa, avisos): imagem com transparência (alfa).
// No campo "reserved" a DLL escreve o tamanho da tela do jogo (largura << 16 | altura) para o app
// desenhar na mesma proporção.
#define CENTRAL_OVERLAY_SHM_NAME L"Local\\CentralATS_Overlay_v1"
// Segunda tela (GPS de celular ou navegador portátil, acessórios da cabine): outra página da Central.
// "reserved": a DLL escreve o tamanho da tela do acessório (largura << 16 | altura)
// a DLL cria este evento quando acha a tela de um acessório (GPS de celular, navegador portátil):
// o app liga sozinho a página da segunda tela
#define CENTRAL_SCREEN2_SEEN_NAME L"Local\\CentralATS_Screen2_Seen"
#define CENTRAL_SCREEN2_SHM_NAME L"Local\\CentralATS_Screen2_v1"
// Mapa do jogo: o meio da imagem que o próprio jogo desenha no GPS (sem ler os arquivos do jogo).
// Aqui quem escreve é a DLL e quem lê é o app. BGRA, CENTRAL_GAMEMAP_SIZE x CENTRAL_GAMEMAP_SIZE.
#define CENTRAL_GAMEMAP_SHM_NAME L"Local\\CentralATS_GameMap_v1"
#define CENTRAL_GAMEMAP_SIZE 512u

// Auto-orientação da tela (fim do "de cabeça pra baixo" em qualquer caminhão):
// a DLL mostra quatro quadrantes coloridos na tela da cabine e procura essas cores na imagem final do
// jogo (comparando com um quadro em que a tela fica preta); pela posição de uma cor em relação à outra
// descobre se a tela precisa ser virada em X e/ou em Y.
// O resultado aparece em "autoFlip" (bit 1 = virar em X, bit 2 = virar em Y; 0xFFFFFFFF = não mediu)
// e a DLL grava no central_ats_screen.auto.ini só quando mediu. Estados em "calibState":
//   0 = nada; 1 = o app pediu; 2 = DLL medindo; 3 = terminou (ver autoFlip)
#define CENTRAL_CALIB_OFF 0u
#define CENTRAL_CALIB_REQUEST 1u
#define CENTRAL_CALIB_MEASURING 2u
#define CENTRAL_CALIB_DONE 3u

// Tamanho da textura marcada que o mod coloca no lugar do GPS. É um tamanho que nenhuma
// textura do jogo usa: é assim que a DLL reconhece a tela certa entre milhares de texturas.
#define CENTRAL_SCREEN_W 1016u
#define CENTRAL_SCREEN_H 572u
#define CENTRAL_SCREEN_MAX_BYTES (2048u * 2048u * 4u)

#pragma pack(push, 4)
struct CentralScreenHeader {
  uint32_t magic;          // CENTRAL_SCREEN_MAGIC
  volatile uint32_t seq;   // ímpar = escrevendo
  uint64_t updatedTick;    // GetTickCount64() do último quadro
  uint32_t width;
  uint32_t height;
  uint32_t stride;         // bytes por linha
  uint32_t reserved;       // proporção da tela do painel (largura << 16 | altura); a DLL escreve, o app lê
  // auto-orientação (fim do "de cabeça pra baixo" em qualquer caminhão). Campo separado do "reserved"
  // para não atrapalhar a proporção. O app escreve calibState=CENTRAL_CALIB_REQUEST para pedir; a DLL
  // manda a imagem de teste, mede e escreve de volta calibState=CENTRAL_CALIB_DONE + autoFlip.
  // autoFlip: bit 1 = virar em X (espelhada), bit 2 = virar em Y (de cabeça para baixo).
  uint32_t calibState;     // CENTRAL_CALIB_* (ver acima)
  uint32_t autoFlip;       // resultado: bit1 flipX, bit2 flipY
};
#pragma pack(pop)

inline uint8_t *central_screen_pixels(CentralScreenHeader *h) {
  return reinterpret_cast<uint8_t *>(h) + sizeof(CentralScreenHeader);
}
inline const uint8_t *central_screen_pixels(const CentralScreenHeader *h) {
  return reinterpret_cast<const uint8_t *>(h) + sizeof(CentralScreenHeader);
}


