// Central ATS - gerador de QR code pequeno (texto curto, como o do pareamento sem fio do Android).
// Modo byte, correção de erro L, versões 1 a 5 (até 106 bytes), máscara 0.
// Segue a especificação ISO 18004 (mesma organização do gerador de Project Nayuki).
"use strict";

const QR = (() => {
  // versão -> [total de códigos, códigos de correção, posição do padrão de alinhamento]
  const VERSIONS = { 1: [26, 7, 0], 2: [44, 10, 18], 3: [70, 15, 22], 4: [100, 20, 26], 5: [134, 26, 30] };

  // Reed-Solomon no corpo GF(256), polinômio 0x11D
  function mul(x, y) {
    let z = 0;
    for (let i = 7; i >= 0; i--) {
      z = (z << 1) ^ ((z >>> 7) * 0x11d);
      z ^= ((y >>> i) & 1) * x;
    }
    return z & 0xff;
  }
  function divisor(degree) {
    const r = new Array(degree).fill(0);
    r[degree - 1] = 1;
    let root = 1;
    for (let i = 0; i < degree; i++) {
      for (let j = 0; j < r.length; j++) {
        r[j] = mul(r[j], root);
        if (j + 1 < r.length) r[j] ^= r[j + 1];
      }
      root = mul(root, 0x02);
    }
    return r;
  }
  function remainder(data, div) {
    const r = div.map(() => 0);
    for (const b of data) {
      const f = b ^ r.shift();
      r.push(0);
      div.forEach((c, i) => (r[i] ^= mul(c, f)));
    }
    return r;
  }

  function make(text) {
    const bytes = [...new TextEncoder().encode(text)];
    let ver = 1;
    while (ver <= 5 && VERSIONS[ver][0] - VERSIONS[ver][1] < bytes.length + 2) ver++;
    if (ver > 5) throw new Error("texto grande demais para o QR");
    const [total, ecc, align] = VERSIONS[ver];
    const dataLen = total - ecc;

    // bits: modo byte (0100), tamanho (8 bits), dados, terminador, completa o byte, preenchimento
    const bits = [];
    const put = (v, n) => { for (let i = n - 1; i >= 0; i--) bits.push((v >>> i) & 1); };
    put(4, 4);
    put(bytes.length, 8);
    bytes.forEach((b) => put(b, 8));
    put(0, Math.min(4, dataLen * 8 - bits.length));
    while (bits.length % 8) bits.push(0);
    const data = [];
    for (let i = 0; i < bits.length; i += 8) data.push(parseInt(bits.slice(i, i + 8).join(""), 2));
    for (let p = 0xec; data.length < dataLen; p ^= 0xec ^ 0x11) data.push(p);
    const codewords = data.concat(remainder(data, divisor(ecc)));

    const size = ver * 4 + 17;
    const mod = Array.from({ length: size }, () => new Array(size).fill(false));
    const fn = Array.from({ length: size }, () => new Array(size).fill(false));
    const set = (x, y, dark) => { mod[y][x] = dark; fn[y][x] = true; };

    // linhas de tempo
    for (let i = 0; i < size; i++) { set(6, i, i % 2 === 0); set(i, 6, i % 2 === 0); }
    // padrões de localização (cantos) com a borda branca
    const finder = (cx, cy) => {
      for (let dy = -4; dy <= 4; dy++)
        for (let dx = -4; dx <= 4; dx++) {
          const x = cx + dx, y = cy + dy;
          if (x < 0 || y < 0 || x >= size || y >= size) continue;
          const d = Math.max(Math.abs(dx), Math.abs(dy));
          set(x, y, d !== 2 && d !== 4);
        }
    };
    finder(3, 3); finder(size - 4, 3); finder(3, size - 4);
    // alinhamento (só um, versões 2 a 5)
    if (align)
      for (let dy = -2; dy <= 2; dy++)
        for (let dx = -2; dx <= 2; dx++) set(align + dx, align + dy, Math.max(Math.abs(dx), Math.abs(dy)) !== 1);
    // informação de formato: correção L (01) + máscara 0, com BCH(15,5)
    const fmtData = (1 << 3) | 0;
    let rem = fmtData;
    for (let i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >>> 9) * 0x537);
    const fmt = ((fmtData << 10) | rem) ^ 0x5412;
    const bit = (i) => ((fmt >>> i) & 1) === 1;
    for (let i = 0; i <= 5; i++) set(8, i, bit(i));
    set(8, 7, bit(6)); set(8, 8, bit(7)); set(7, 8, bit(8));
    for (let i = 9; i < 15; i++) set(14 - i, 8, bit(i));
    for (let i = 0; i < 8; i++) set(size - 1 - i, 8, bit(i));
    for (let i = 8; i < 15; i++) set(8, size - 15 + i, bit(i));
    set(8, size - 8, true); // módulo escuro fixo

    // dados em zigue-zague, de baixo para cima, duas colunas por vez
    let i = 0;
    for (let right = size - 1; right >= 1; right -= 2) {
      if (right === 6) right = 5;
      for (let vert = 0; vert < size; vert++)
        for (let j = 0; j < 2; j++) {
          const x = right - j;
          const up = ((right + 1) & 2) === 0;
          const y = up ? size - 1 - vert : vert;
          if (fn[y][x] || i >= codewords.length * 8) continue;
          mod[y][x] = ((codewords[i >>> 3] >>> (7 - (i & 7))) & 1) === 1;
          i++;
        }
    }
    // máscara 0: inverte onde (linha + coluna) é par
    for (let y = 0; y < size; y++)
      for (let x = 0; x < size; x++) if (!fn[y][x] && (x + y) % 2 === 0) mod[y][x] = !mod[y][x];
    return mod;
  }

  // desenha num canvas, com margem branca de 4 módulos
  function draw(canvas, text, px = 8, light = "#fff", dark = "#000", quiet = 4) {
    const m = make(text);
    const n = m.length + quiet * 2;
    canvas.width = canvas.height = n * px;
    const g = canvas.getContext("2d");
    g.fillStyle = light;
    g.fillRect(0, 0, canvas.width, canvas.height);
    g.fillStyle = dark;
    m.forEach((row, y) => row.forEach((on, x) => on && g.fillRect((x + quiet) * px, (y + quiet) * px, px, px)));
  }

  return { make, draw };
})();
