// Central de Cabine - lógica da tela da cabine que não depende do DirectX nem do jogo.
// Fica separada para ser testada sem o jogo (tests/screen_logic_test.cpp):
//  - qual linha do central_ats_screen.ini vale para o caminhão dirigido;
//  - leitura e conferência das linhas de tela do .ini (avisos no log);
//  - auto-medição: listras na tela da cabine lidas na imagem final do jogo (área visível + flip).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace screen_logic {

// ---------- Caminhão da linha do .ini ----------
inline bool key_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

// O código da linha do .ini ("scania.r") vale para o caminhão dirigido ("scania r vehicle.scania.r")?
// "truck" é "marca modelo código" em minúsculas. O código precisa aparecer inteiro: "scania.r" não vale
// para "vehicle.scania.r_2016" e "volvo.vnl" não vale para "vehicle.volvo.vnl2025". Antes era um strstr,
// e a linha do modelo antigo ganhava da do novo conforme a ordem do arquivo (uma calibração gravada no
// fim do .ini perdia para a linha do modelo de nome parecido).
inline bool truck_matches(const char *truck, const char *key) {
  if (!truck || !key || !*truck || !*key) return false;
  const size_t n = strlen(key);
  for (const char *p = strstr(truck, key); p; p = strstr(p + 1, key)) {
    const bool startOk = p == truck || !key_char(p[-1]);
    const bool endOk = !key_char(p[n]) && p[n] != '.';
    if (startOk && endOk) return true;
  }
  return false;
}

// ---------- Linhas de tela do .ini ----------
struct Area {
  std::string truck;  // código do caminhão (vazio: vale para os outros)
  unsigned w = 0, h = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  bool flipX = false, flipY = false, screen = false, composite = false;
  unsigned pw = 0, ph = 0;  // "proporcao=LxA"
  bool areaFixed = false;   // a área escrita era inválida e virou a superfície inteira
  int line = 0;             // número da linha no arquivo (para os avisos)
};

inline void lower_ascii(char *s) {
  for (; *s; ++s) *s = static_cast<char>(tolower(static_cast<unsigned char>(*s)));
}

// "Nome do caminhão: resto" -> truck (minúsculas, sem espaços no fim) e devolve o resto.
// Sem nome (ou ':' depois de um '='), truck fica vazio e devolve a linha toda.
inline const char *split_truck(const char *raw, char (&truck)[64]) {
  truck[0] = 0;
  const char *colon = strchr(raw, ':');
  const char *eq = strchr(raw, '=');
  if (!colon || (eq && eq < colon) || colon - raw >= 63) return raw;
  memcpy(truck, raw, colon - raw);
  truck[colon - raw] = 0;
  for (char *e = truck + strlen(truck); e > truck && (e[-1] == ' ' || e[-1] == '\t'); --e) e[-1] = 0;
  lower_ascii(truck);
  const char *line = colon + 1;
  while (*line == ' ') ++line;
  return line;
}

// "1024x1024 X0 Y0 X1 Y1 [flipx] [flipy] [tela2] [tela_inteira] [proporcao=LxA]"
// Devolve false se a linha não é de tela (comentário, outra opção).
inline bool parse_area(const char *line, const char *truck, Area &a) {
  if (line[0] == '#' || line[0] == ';') return false;
  unsigned w = 0, h = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  const int n = sscanf_s(line, "%ux%u %u %u %u %u", &w, &h, &x0, &y0, &x1, &y1);
  if (n < 2 || !w || !h) return false;
  a = Area{};
  a.truck = truck ? truck : "";
  const bool bad = n >= 6 && (x1 <= x0 || y1 <= y0 || x1 > w || y1 > h);
  if (n < 6 || bad) { x0 = 0; y0 = 0; x1 = w; y1 = h; }
  a.areaFixed = bad;
  a.w = w; a.h = h; a.x0 = x0; a.y0 = y0; a.x1 = x1; a.y1 = y1;
  a.flipX = strstr(line, "flipx") != nullptr;
  a.flipY = strstr(line, "flipy") != nullptr;
  a.screen = strstr(line, "tela2") != nullptr;
  a.composite = strstr(line, "tela_inteira") != nullptr;
  if (const char *p = strstr(line, "proporcao=")) sscanf_s(p + 10, "%ux%u", &a.pw, &a.ph);
  return true;
}

// Confere as linhas de tela e devolve avisos legíveis (vão para o log com "AVISO:").
//  - duas linhas para a mesma superfície do mesmo caminhão: só a primeira vale, a outra nunca é usada
//    (foi o que aconteceu com o Scania S: a calibração e a tela inteira brigavam pela 1024x1024);
//  - área inválida no arquivo (virou a superfície inteira sem ninguém saber).
inline std::vector<std::string> validate_areas(const std::vector<Area> &v) {
  std::vector<std::string> out;
  char msg[320];
  for (size_t i = 0; i < v.size(); ++i) {
    const Area &a = v[i];
    const char *who = a.truck.empty() ? "(sem caminhao)" : a.truck.c_str();
    if (a.areaFixed) {
      _snprintf_s(msg, _TRUNCATE, "%s %ux%u (linha %d): area invalida no .ini, usando a superficie inteira", who, a.w, a.h, a.line);
      out.push_back(msg);
    }
    for (size_t j = 0; j < i; ++j) {
      const Area &b = v[j];
      if (b.truck != a.truck || b.w != a.w || b.h != a.h || b.screen != a.screen || b.composite != a.composite) continue;
      _snprintf_s(msg, _TRUNCATE,
                  "%s tem duas linhas para a tela %ux%u%s: vale a da linha %d (area %u,%u - %u,%u); a da linha %d "
                  "(area %u,%u - %u,%u) nunca e usada",
                  who, a.w, a.h, a.composite ? " (tela inteira)" : "", b.line, b.x0, b.y0, b.x1, b.y1, a.line, a.x0, a.y0, a.x1, a.y1);
      out.push_back(msg);
      break;
    }
  }
  return out;
}

// ---------- Auto-medição da tela (área visível + orientação) ----------
// A DLL mostra na tela da cabine uma sequência de listras pretas e brancas (código Gray, como um scanner
// de luz estruturada): quadro 0 todo preto, quadro 1 todo branco, depois 6 quadros com listras verticais
// e 6 com listras horizontais. Cada um dos 64x64 pedaços da textura tem um código único de 12 bits.
// Na imagem final do jogo (o que o jogador vê), cada pixel que acendeu entre o quadro preto e o branco
// é a tela da cabine; os quadros de listras dizem QUAL pedaço da textura ele mostra. Com isso sai:
//  - a área visível da textura (os pedaços que aparecem): fim da calibração no olho;
//  - a orientação: se o pedaço da direita da textura aparece à esquerda, a tela está espelhada (flipx);
//    se o de baixo aparece em cima, de cabeça para baixo (flipy).
// Preto e branco (e não cores): não depende de RGBA/BGRA nem da cor da luz da cabine.
constexpr int kCodeBits = 6;
constexpr unsigned kCodeCells = 1u << kCodeBits;  // 64 faixas em cada direção
constexpr int kCodePatterns = 2 + 2 * kCodeBits;  // preto, branco, 6 de X, 6 de Y

inline unsigned code_cell(unsigned v, unsigned size) {
  return size ? (std::min)(kCodeCells - 1, static_cast<unsigned>(static_cast<uint64_t>(v) * kCodeCells / size)) : 0;
}

// o pedaço (cx, cy) fica branco no quadro p?
inline bool code_bit(int p, unsigned cx, unsigned cy) {
  if (p <= 0) return false;
  if (p == 1) return true;
  const int k = p - 2;
  const unsigned c = k < kCodeBits ? cx : cy;
  const int bit = kCodeBits - 1 - (k % kCodeBits);
  return ((c ^ (c >> 1)) >> bit) & 1u;
}

inline unsigned gray_to_binary(unsigned g) {
  for (unsigned s = g >> 1; s; s >>= 1) g ^= s;
  return g;
}

// out: tw x th pixels de 4 bytes (cinza: serve para RGBA e BGRA)
inline void draw_code_pattern(uint8_t *out, unsigned tw, unsigned th, int p) {
  for (unsigned y = 0; y < th; ++y) {
    const unsigned cy = code_cell(y, th);
    uint8_t *row = out + static_cast<size_t>(y) * tw * 4;
    for (unsigned x = 0; x < tw; ++x) {
      const uint8_t v = code_bit(p, code_cell(x, tw), cy) ? 255 : 0;
      row[x * 4 + 0] = v;
      row[x * 4 + 1] = v;
      row[x * 4 + 2] = v;
      row[x * 4 + 3] = 255;
    }
  }
}

struct ScreenMeasure {
  bool ok = false;
  uint32_t flip = 0;                          // bit 1 = flipX, bit 2 = flipY
  double fx0 = 0, fy0 = 0, fx1 = 1, fy1 = 1;  // área visível, em fração da textura (0..1)
  int points = 0;                             // pixels da imagem do jogo que são a tela
  double rx = 0, ry = 0;                      // quanto as listras batem com a posição (1 = perfeito)
  std::string why;                            // por que não deu (vazio se ok)
};

// Junta os quadros da imagem final (na ordem 0, 1, 2...) e mede no fim.
class CodeDecoder {
 public:
  void reset() { *this = CodeDecoder(); }
  size_t lit() const { return idx_.size(); }

  // img: w x h pixels de 4 bytes (RGBA ou BGRA, tanto faz). false = tamanho mudou no meio.
  bool add(int p, const uint8_t *img, size_t pitch, unsigned w, unsigned h) {
    if (p == 0) {
      w_ = w;
      h_ = h;
      black_.assign(static_cast<size_t>(w) * h, 0);
      for (unsigned y = 0; y < h; ++y) {
        const uint8_t *row = img + y * pitch;
        for (unsigned x = 0; x < w; ++x) black_[static_cast<size_t>(y) * w + x] = lum(row + x * 4);
      }
      idx_.clear();
      mid_.clear();
      return true;
    }
    if (w != w_ || h != h_) return false;
    if (p == 1) {
      if (black_.empty()) return false;
      // acendeu do preto para o branco = é a tela. O limiar acompanha o brilho da própria tela (os 10%
      // pixels mais fortes), para não pegar o brilho fraco que ela espalha em volta (bloom do jogo)
      std::vector<uint32_t> cand;
      std::vector<uint8_t> diff;
      size_t histo[256] = {};
      for (unsigned y = 0; y < h; ++y) {
        const uint8_t *row = img + y * pitch;
        for (unsigned x = 0; x < w; ++x) {
          const size_t i = static_cast<size_t>(y) * w + x;
          const int d = lum(row + x * 4) - black_[i];
          if (d < 20) continue;
          cand.push_back(static_cast<uint32_t>(i));
          diff.push_back(static_cast<uint8_t>(d));
          ++histo[d];
        }
      }
      int p90 = 0;
      size_t seen = 0;
      for (int v = 255; v >= 0; --v) {
        seen += histo[v];
        if (seen * 10 >= cand.size()) {
          p90 = v;
          break;
        }
      }
      const int minDiff = (std::max)(25, p90 * 4 / 10);
      for (size_t k = 0; k < cand.size(); ++k) {
        if (diff[k] < minDiff) continue;
        idx_.push_back(cand[k]);
        mid_.push_back(static_cast<uint8_t>(black_[cand[k]] + diff[k] / 2));
      }
      gx_.assign(idx_.size(), 0);
      gy_.assign(idx_.size(), 0);
      black_.clear();
      black_.shrink_to_fit();
      return true;
    }
    const int k = p - 2;
    if (k < 0 || k >= 2 * kCodeBits) return true;
    std::vector<uint8_t> &g = k < kCodeBits ? gx_ : gy_;
    const uint8_t bit = static_cast<uint8_t>(1u << (kCodeBits - 1 - (k % kCodeBits)));
    for (size_t n = 0; n < idx_.size(); ++n) {
      const uint32_t i = idx_[n];
      if (lum(img + (i / w) * pitch + static_cast<size_t>(i % w) * 4) > mid_[n]) g[n] |= bit;
    }
    return true;
  }

  ScreenMeasure finish() const {
    ScreenMeasure m;
    m.points = static_cast<int>(idx_.size());
    if (idx_.size() < 200) {
      char b[160];
      _snprintf_s(b, _TRUNCATE, "nao achei a tela do GPS na imagem do jogo (so %d pontos acenderam)", m.points);
      m.why = b;
      return m;
    }
    if (idx_.size() > static_cast<size_t>(w_) * h_ / 2) {
      m.why = "metade da imagem do jogo mudou junto (a camera mexeu ou a luz mudou?)";
      return m;
    }
    int hx[kCodeCells] = {}, hy[kCodeCells] = {};
    for (size_t n = 0; n < idx_.size(); ++n) {
      ++hx[gray_to_binary(gx_[n])];
      ++hy[gray_to_binary(gy_[n])];
    }
    int sx0 = 0, sx1 = 0, sy0 = 0, sy1 = 0;
    double ax0 = 0, ax1 = 0, ay0 = 0, ay1 = 0;
    if (!visible_run(hx, sx0, sx1, ax0, ax1) || !visible_run(hy, sy0, sy1, ay0, ay1)) {
      m.why = "as listras nao formaram uma area (a tela demorou para trocar a imagem? tente de novo)";
      return m;
    }
    if (sx1 - sx0 < 3 || sy1 - sy0 < 3) {
      m.why = "a tela aparece pequena demais na imagem do jogo (chegue a camera mais perto do GPS)";
      return m;
    }
    // correlação entre a posição na imagem do jogo e o pedaço da textura (só os pixels dentro da área)
    double n = 0, Sx = 0, Sy = 0, Sxx = 0, Syy = 0, Su = 0, Sv = 0, Suu = 0, Svv = 0, Sxu = 0, Syv = 0, Syu = 0, Sxv = 0;
    for (size_t k = 0; k < idx_.size(); ++k) {
      const int u = static_cast<int>(gray_to_binary(gx_[k])), v = static_cast<int>(gray_to_binary(gy_[k]));
      if (u < sx0 || u > sx1 || v < sy0 || v > sy1) continue;
      const double x = idx_[k] % w_, y = idx_[k] / w_;
      n += 1;
      Sx += x; Sy += y; Sxx += x * x; Syy += y * y;
      Su += u; Sv += v; Suu += u * u; Svv += v * v;
      Sxu += x * u; Syv += y * v; Syu += y * u; Sxv += x * v;
    }
    auto corr = [&](double Sa, double Saa, double Sb, double Sbb, double Sab) {
      const double va = n * Saa - Sa * Sa, vb = n * Sbb - Sb * Sb;
      return va > 0 && vb > 0 ? (n * Sab - Sa * Sb) / std::sqrt(va * vb) : 0.0;
    };
    m.rx = corr(Sx, Sxx, Su, Suu, Sxu);
    m.ry = corr(Sy, Syy, Sv, Svv, Syv);
    const double rxy = corr(Sy, Syy, Su, Suu, Syu), ryx = corr(Sx, Sxx, Sv, Svv, Sxv);
    if (std::fabs(rxy) > std::fabs(m.rx) || std::fabs(ryx) > std::fabs(m.ry)) {
      m.why = "a imagem aparece girada de lado na cabine (nao sei corrigir isso com flip)";
      return m;
    }
    if (std::fabs(m.rx) < 0.6 || std::fabs(m.ry) < 0.6) {
      char b[220];
      _snprintf_s(b, _TRUNCATE,
                  "as listras nao bateram (%.2f / %.2f): a tela demorou para trocar a imagem ou a camera mexeu; tente de novo", m.rx,
                  m.ry);
      m.why = b;
      return m;
    }
    m.flip = (m.rx < 0 ? 1u : 0u) | (m.ry < 0 ? 2u : 0u);
    m.fx0 = ax0 / kCodeCells;
    m.fx1 = ax1 / kCodeCells;
    m.fy0 = ay0 / kCodeCells;
    m.fy1 = ay1 / kCodeCells;
    // a menos de 1% da borda da textura: é a borda (a última faixa sai um pouco menor pela estimativa)
    if (m.fx0 < 0.01) m.fx0 = 0;
    if (m.fy0 < 0.01) m.fy0 = 0;
    if (m.fx1 > 0.99) m.fx1 = 1;
    if (m.fy1 > 0.99) m.fy1 = 1;
    m.ok = true;
    return m;
  }

 private:
  static uint8_t lum(const uint8_t *p) { return static_cast<uint8_t>((p[0] + p[1] + p[2]) / 3); }

  // As faixas que aparecem: a maior sequência de faixas com bastante pontos (pode faltar uma no meio).
  // As pontas costumam aparecer só em parte: a fração visível é estimada pela vizinha inteira.
  // s0..s1 = faixas (inclusive); a0..a1 = bordas em unidades de faixa (com fração).
  static bool visible_run(const int (&h)[kCodeCells], int &s0, int &s1, double &a0, double &a1) {
    std::vector<int> vals;
    for (int c : h)
      if (c > 0) vals.push_back(c);
    if (vals.size() < 2) return false;
    std::sort(vals.begin(), vals.end());
    const int ref = vals[vals.size() * 3 / 4];
    const int minc = (std::max)(2, ref * 15 / 100);
    int bestS = -1, bestE = -1, curS = -1, gap = 0;
    for (int c = 0; c < static_cast<int>(kCodeCells); ++c) {
      if (h[c] >= minc) {
        if (curS < 0) curS = c;
        gap = 0;
        if (bestS < 0 || c - curS > bestE - bestS) {
          bestS = curS;
          bestE = c;
        }
      } else if (curS >= 0 && ++gap > 1) {
        curS = -1;
        gap = 0;
      }
    }
    if (bestS < 0) return false;
    s0 = bestS;
    s1 = bestE;
    auto frac = [&](int edge, int inner) {
      return inner >= s0 && inner <= s1 && h[inner] > 0 ? (std::min)(1.0, static_cast<double>(h[edge]) / h[inner]) : 1.0;
    };
    a0 = s0 + 1 - frac(s0, s0 + 1);
    a1 = s1 + frac(s1, s1 - 1);
    return true;
  }

  unsigned w_ = 0, h_ = 0;
  std::vector<uint8_t> black_;
  std::vector<uint32_t> idx_;  // pixels da imagem do jogo que são a tela (y * w + x)
  std::vector<uint8_t> mid_;   // limiar de cada um (meio entre preto e branco)
  std::vector<uint8_t> gx_, gy_;
};

}  // namespace screen_logic
