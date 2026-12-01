// Teste sem o jogo da lógica da tela da cabine (screen/screen_logic.h):
//  - qual linha do .ini vale para cada caminhão (nomes parecidos: scania.r x scania.r_2016);
//  - o central_ats_screen.ini que vai no pacote não tem linhas brigando pela mesma tela;
//  - a auto-medição (listras) acha a área visível e a orientação numa imagem "da cabine" simulada,
//    em perspectiva, escurecida, com brilho em volta, e não inventa resultado sem a tela.
// Uso: screen_logic_test.exe [caminho do central_ats_screen.ini]
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "screen_logic.h"

using namespace screen_logic;

namespace {
int g_fail = 0;
void check(bool ok, const char *what) {
  printf("%s %s\n", ok ? "  ok  " : "  FALHOU", what);
  if (!ok) ++g_fail;
}

// "Imagem final do jogo" (BGRA w x h): cenário fixo + a tela da cabine num retângulo, mostrando a
// textura "tex" (tw x th, BGRA) mapeada com flipX/flipY, escurecida por "light" (0..1).
struct Frame {
  unsigned w, h;
  std::vector<uint8_t> px;
  Frame(unsigned w_, unsigned h_) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_ * 4) {}
  uint8_t *at(unsigned x, unsigned y) { return px.data() + (static_cast<size_t>(y) * w + x) * 4; }
};

void scene(Frame &f) {
  for (unsigned y = 0; y < f.h; ++y)
    for (unsigned x = 0; x < f.w; ++x) {
      uint8_t *p = f.at(x, y);
      if (y < f.h / 3) { p[0] = 235; p[1] = 150; p[2] = 60; }        // céu azul (BGRA)
      else { p[0] = 70; p[1] = 80; p[2] = 90; }                       // painel cinza
      if (x > f.w * 3 / 4 && y > f.h / 2 && y < f.h * 3 / 5) { p[0] = 30; p[1] = 30; p[2] = 220; }  // placa vermelha
      p[3] = 255;
    }
}

// A cabine mostra a parte ax0..ax1 x ay0..ay1 da textura num quadrilátero da imagem (perspectiva: a
// borda de baixo é mais larga que a de cima), virada conforme flip, escurecida por light. glow = brilho
// fraco que a tela espalha em volta (bloom do jogo).
struct Cabin {
  unsigned ax0, ay0, ax1, ay1;   // parte da textura que aparece
  unsigned sx, sy, sw, sh;       // onde aparece na imagem (retângulo de baixo)
  unsigned skew;                 // quanto a borda de cima é mais estreita (cada lado)
  int flip;
  float light;
  bool glow;
};

void render(Frame &f, const std::vector<uint8_t> &tex, unsigned tw, unsigned th, const Cabin &c) {
  scene(f);
  for (unsigned y = 0; y < c.sh; ++y) {
    const float t = static_cast<float>(y) / c.sh;
    const float inset = c.skew * (1 - t);
    const float left = c.sx + inset, width = c.sw - 2 * inset;
    for (unsigned x = 0; x < c.sw; ++x) {
      const float fx = (c.sx + x - left) / width;
      if (fx < 0 || fx >= 1) continue;
      unsigned u = static_cast<unsigned>(fx * (c.ax1 - c.ax0)), v = y * (c.ay1 - c.ay0) / c.sh;
      if (c.flip & 1) u = (c.ax1 - c.ax0) - 1 - u;
      if (c.flip & 2) v = (c.ay1 - c.ay0) - 1 - v;
      const uint8_t *tp = tex.data() + (static_cast<size_t>(c.ay0 + v) * tw + c.ax0 + u) * 4;
      uint8_t *p = f.at(c.sx + x, c.sy + y);
      p[0] = static_cast<uint8_t>(20 + tp[0] * c.light);
      p[1] = static_cast<uint8_t>(20 + tp[1] * c.light * 0.95f);  // a cabine tinge um pouco
      p[2] = static_cast<uint8_t>(20 + tp[2] * c.light * 0.9f);
    }
  }
  if (c.glow) {
    // halo de 6 pixels em volta da tela, proporcional ao quanto a tela está acesa no geral
    long sum = 0;
    for (size_t i = 0; i < tex.size(); i += 4 * 97) sum += tex[i];
    const int add = static_cast<int>(sum * 4 * 97 / static_cast<long>(tex.size()) * c.light * 0.18f);
    for (unsigned y = c.sy - 6; y < c.sy + c.sh + 6; ++y)
      for (unsigned x = c.sx - 6; x < c.sx + c.sw + 6; ++x) {
        if (x >= c.sx && x < c.sx + c.sw && y >= c.sy && y < c.sy + c.sh) continue;
        uint8_t *p = f.at(x, y);
        for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>((std::min)(255, p[k] + add));
      }
  }
}

ScreenMeasure measure(unsigned tw, unsigned th, const Cabin &c, int stale = -1) {
  CodeDecoder dec;
  std::vector<uint8_t> tex(static_cast<size_t>(tw) * th * 4);
  for (int p = 0; p < kCodePatterns; ++p) {
    // stale: a cabine ainda mostrava o quadro anterior quando a foto foi tirada
    draw_code_pattern(tex.data(), tw, th, p == stale ? p - 1 : p);
    Frame f(1280, 720);
    render(f, tex, tw, th, c);
    dec.add(p, f.px.data(), f.w * 4, f.w, f.h);
  }
  return dec.finish();
}

void test_measure() {
  printf("Auto-medicao (listras) na imagem final:\n");
  const unsigned cell = 1024 / kCodeCells;  // a área sai com erro de no máximo uma faixa
  auto close_to = [&](double f, unsigned want, unsigned size) { return std::fabs(f * size - want) <= cell; };
  struct Case { const char *name; unsigned tw, th; Cabin c; };
  const Case cases[] = {
      {"Scania 2025 (faixa 0,0-1024,576)", 1024, 1024, {0, 0, 1024, 576, 540, 380, 320, 180, 20, 0, 1.0f, true}},
      {"area fora da grade (200,300-900,700)", 1024, 1024, {200, 300, 900, 700, 500, 300, 260, 150, 12, 0, 0.45f, false}},
      {"tela pequena na imagem (180x100)", 1024, 1024, {128, 296, 896, 728, 620, 430, 180, 100, 6, 0, 0.6f, true}},
      {"superficie 512x256 inteira", 512, 256, {0, 0, 512, 256, 400, 200, 300, 150, 0, 0, 1.0f, false}},
  };
  for (const Case &k : cases)
    for (int flip = 0; flip < 4; ++flip) {
      Cabin c = k.c;
      c.flip = flip;
      const ScreenMeasure m = measure(k.tw, k.th, c);
      const bool areaOk = close_to(m.fx0, c.ax0, k.tw) && close_to(m.fx1, c.ax1, k.tw) && close_to(m.fy0, c.ay0, k.th) && close_to(m.fy1, c.ay1, k.th);
      char what[300];
      _snprintf_s(what, _TRUNCATE, "%s, flip %d -> %s flip %u area %.0f,%.0f-%.0f,%.0f %s", k.name, flip, m.ok ? "mediu" : "nao mediu", m.flip,
                  m.fx0 * k.tw, m.fy0 * k.th, m.fx1 * k.tw, m.fy1 * k.th, m.why.c_str());
      check(m.ok && m.flip == static_cast<uint32_t>(flip) && areaOk, what);
    }
  {
    // sem a tela na imagem (câmera de fora): não pode inventar resultado
    CodeDecoder dec;
    for (int p = 0; p < kCodePatterns; ++p) {
      Frame f(1280, 720);
      scene(f);
      dec.add(p, f.px.data(), f.w * 4, f.w, f.h);
    }
    check(!dec.finish().ok, "sem a tela na imagem: nao inventa resultado");
  }
  {
    // tela girada de lado: avisa em vez de gravar um flip errado
    CodeDecoder dec;
    std::vector<uint8_t> tex(1024 * 1024 * 4);
    for (int p = 0; p < kCodePatterns; ++p) {
      draw_code_pattern(tex.data(), 1024, 1024, p);
      Frame f(1280, 720);
      scene(f);
      for (unsigned y = 0; y < 200; ++y)
        for (unsigned x = 0; x < 120; ++x) {
          const unsigned u = y * 1024 / 200, v = x * 1024 / 120;  // transposta
          const uint8_t *t = tex.data() + (static_cast<size_t>(v) * 1024 + u) * 4;
          uint8_t *q = f.at(500 + x, 300 + y);
          q[0] = t[0]; q[1] = t[1]; q[2] = t[2];
        }
      dec.add(p, f.px.data(), f.w * 4, f.w, f.h);
    }
    const ScreenMeasure m = dec.finish();
    check(!m.ok, (std::string("tela girada de lado: nao grava (") + m.why + ")").c_str());
  }
  {
    // a cabine atrasou um quadro das listras grandes: o resultado não pode sair inventado
    Cabin c = {0, 0, 1024, 576, 540, 380, 320, 180, 20, 2, 1.0f, false};
    const ScreenMeasure m = measure(1024, 1024, c, 2);
    const bool areaOk = close_to(m.fx0, 0, 1024) && close_to(m.fx1, 1024, 1024) && close_to(m.fy0, 0, 1024) && close_to(m.fy1, 576, 1024);
    check(!m.ok || (m.flip == 2 && areaOk), (std::string("quadro atrasado: ou nao mede ou acerta (") + (m.ok ? "mediu" : m.why) + ")").c_str());
  }
  {
    // código Gray: listras vizinhas mudam um bit só, e a volta para binário bate com a faixa
    bool ok = true;
    for (unsigned c = 0; c < kCodeCells; ++c) ok = ok && gray_to_binary(c ^ (c >> 1)) == c;
    check(ok, "codigo Gray volta para o numero da faixa");
  }
}

void test_truck_matches() {
  printf("Linha do .ini x caminhao dirigido:\n");
  check(truck_matches("scania r vehicle.scania.r", "scania.r"), "scania.r vale para o Scania R");
  check(!truck_matches("scania r 2016 vehicle.scania.r_2016", "scania.r"), "scania.r NAO vale para o Scania R 2016");
  check(truck_matches("scania r 2016 vehicle.scania.r_2016", "scania.r_2016"), "scania.r_2016 vale para o Scania R 2016");
  check(!truck_matches("volvo vnl 2025 vehicle.volvo.vnl2025", "volvo.vnl"), "volvo.vnl NAO vale para o VNL 2025");
  check(truck_matches("volvo vnl vehicle.volvo.vnl", "volvo.vnl"), "volvo.vnl vale para o VNL");
  check(!truck_matches("daf xf electric vehicle.daf.xf_electric", "daf.xf"), "daf.xf NAO vale para o XF Electric");
  check(truck_matches("scania s vehicle.scania.s_2016", "vehicle.scania.s_2016"), "codigo com vehicle. tambem vale");
  check(!truck_matches("", "scania.r"), "sem caminhao: nenhuma linha de caminhao vale");
}

void test_ini(const char *path) {
  printf("central_ats_screen.ini do pacote (%s):\n", path);
  FILE *f = nullptr;
  if (fopen_s(&f, path, "r") || !f) {
    check(false, "abrir o .ini");
    return;
  }
  std::vector<Area> areas;
  char raw[300];
  int lineNo = 0, ignoredCalib = 0;
  while (fgets(raw, sizeof(raw), f)) {
    ++lineNo;
    char truck[64];
    const char *line = split_truck(raw, truck);
    if (strstr(line, "calibrar")) { ++ignoredCalib; continue; }
    Area a;
    if (!parse_area(line, truck, a)) continue;
    a.line = lineNo;
    areas.push_back(a);
  }
  fclose(f);
  char what[200];
  _snprintf_s(what, _TRUNCATE, "%zu linhas de tela lidas", areas.size());
  check(areas.size() > 50, what);
  check(ignoredCalib == 0, "nenhum caminhao com \"calibrar\" esquecido no pacote");
  const auto warns = validate_areas(areas);
  for (const auto &w : warns) printf("        AVISO: %s\n", w.c_str());
  check(warns.empty(), "nenhuma linha brigando pela mesma tela nem area invalida");
  // o aviso aparece quando tem briga (o caso do Scania S de 29/11)
  std::vector<Area> s;
  Area a1, a2;
  parse_area("1024x1024 0 0 1024 576 flipy tela_inteira", "scania.s_2016", a1);
  parse_area("1024x1024 256 384 768 768 flipy tela_inteira", "scania.s_2016", a2);
  a1.line = 10;
  a2.line = 80;
  s = {a1, a2};
  check(validate_areas(s).size() == 1, "duas areas na mesma tela do mesmo caminhao geram aviso");
  Area bad;
  parse_area("1024x1024 900 0 100 512", "x.y", bad);
  check(bad.areaFixed && bad.x1 == 1024, "area invalida vira a superficie inteira e fica marcada");
}
}  // namespace

int main(int argc, char **argv) {
  test_truck_matches();
  test_measure();
  test_ini(argc > 1 ? argv[1] : "screen/central_ats_screen.ini");
  printf(g_fail ? "\n%d teste(s) falharam\n" : "\nTudo certo\n", g_fail);
  return g_fail ? 1 : 0;
}
