// Central ATS - equalizador da Central: 10 faixas, grave/agudo, loudness, som de cabine e balanço, com
// estilos prontos e a curva desenhada (filtros biquad do Web Audio).
// Vale para o que a Central toca pelo Web Audio (as rádios que permitem mexer no som) e, pelo app, para o
// YouTube do PC (main.cpp, kYouTubeEqScript). O Spotify toca fora da Central e não passa por aqui.
// A tela fica em Ajustes > Som e voz. O toque funciona também na tela da cabine: o clique chega aqui com
// a posição (cabin-input.js), e as barras respondem a clique e a arrastar.
"use strict";

const EQ_FREQS = [31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000];
const EQ_LABELS = ["31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"];
const EQ_STYLES = {
  normal: { name: "Normal", b: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0] },
  rock: { name: "Rock", b: [4, 3, 1, 0, -1, -1, 1, 3, 4, 4] },
  sertanejo: { name: "Sertanejo", b: [2, 2, 1, 0, 1, 2, 3, 3, 2, 1] },
  pop: { name: "Pop", b: [-1, 1, 3, 3, 1, -1, -1, 1, 2, 2] },
  graves: { name: "Mais grave", b: [6, 5, 4, 2, 0, 0, 0, 0, 0, 0] },
  voz: { name: "Voz", b: [-4, -3, -1, 1, 3, 4, 4, 2, 0, -2] },
  estrada: { name: "Estrada", b: [5, 5, 3, 0, -1, 0, 2, 3, 4, 3] },  // compensa o barulho do motor e do vento
};
const EQ_EXTRAS = [
  // chave, nome, mínimo, máximo, passo, unidade
  ["bass", "Grave", -12, 12, 1, "dB"],
  ["treble", "Agudo", -12, 12, 1, "dB"],
  ["loudness", "Loudness", 0, 100, 5, "%"],
  ["cabin", "Som de cabine", 0, 100, 5, "%"],
  ["space", "Som 3D da cabine", 0, 100, 10, "%"],
  ["balance", "Balanço", -100, 100, 10, ""],
];

// ---------- Som 3D da cabine ----------
// Alto-falantes virtuais presos na cabine (portas do painel e dois no sleeper, atrás), com um pouco de
// eco da cabine. A posição da cabeça vem do jogo (Native "head": para onde o motorista olha); virando a
// cabeça, o som muda de lado como se os alto-falantes estivessem parados no caminhão.
// Escrito para a Central (Web Audio: PannerNode HRTF e um eco curto gerado aqui).
// Posições em metros, a partir da cabeça do motorista (x direita, y cima, z trás); motorista à esquerda.
const CAB_SPEAKERS = [
  { ch: 0, pos: [-0.45, -0.25, -0.75], g: 1 },     // porta do motorista
  { ch: 1, pos: [1.05, -0.25, -0.8], g: 1 },       // porta do passageiro
  { ch: 0, pos: [-0.35, 0.15, 1.25], g: 0.45 },    // sleeper, esquerda
  { ch: 1, pos: [0.95, 0.15, 1.25], g: 0.45 },     // sleeper, direita
];
function makeCabSpace(ctx) {
  const input = ctx.createGain(), output = ctx.createGain(), dry = ctx.createGain(), wet = ctx.createGain(), room = ctx.createGain();
  const split = ctx.createChannelSplitter(2);
  input.connect(dry).connect(output);
  input.connect(split);
  const mix = ctx.createGain();
  mix.gain.value = 1.28;  // medido: com isto o volume com o efeito fica igual ao sem efeito
  for (const s of CAB_SPEAKERS) {
    const g = ctx.createGain();
    g.gain.value = s.g;
    const p = ctx.createPanner();
    p.panningModel = "HRTF";
    p.distanceModel = "inverse";
    p.refDistance = 1;
    p.rolloffFactor = 0.6;
    [p.positionX.value, p.positionY.value, p.positionZ.value] = s.pos;
    split.connect(g, s.ch).connect(p).connect(mix);
  }
  mix.connect(wet).connect(output);
  // eco curto da cabine (0,3 s), feito aqui com ruído que some rápido
  const len = Math.floor(ctx.sampleRate * 0.3), ir = ctx.createBuffer(2, len, ctx.sampleRate);
  for (let c = 0; c < 2; c++) {
    const d = ir.getChannelData(c);
    for (let i = 0; i < len; i++) d[i] = (Math.random() * 2 - 1) * Math.pow(1 - i / len, 3.5);
  }
  const conv = ctx.createConvolver();
  conv.buffer = ir;
  mix.connect(conv).connect(room).connect(output);
  const L = ctx.listener;
  return {
    input, output,
    set(amount) {  // 0..1
      const t = ctx.currentTime;
      // mistura de potência igual: o volume não cai no meio do caminho
      dry.gain.setTargetAtTime(Math.cos(amount * Math.PI / 2), t, 0.05);
      wet.gain.setTargetAtTime(Math.sin(amount * Math.PI / 2), t, 0.05);
      room.gain.setTargetAtTime(amount * 0.12, t, 0.05);
    },
    // heading em voltas (positivo = cabeça virada para a esquerda); x/y/z: cabeça fora do lugar (m)
    head(heading, x, y, z) {
      const a = heading * 2 * Math.PI, t = ctx.currentTime;
      const fx = -Math.sin(a), fz = -Math.cos(a);
      if (L.forwardX) {
        L.forwardX.setTargetAtTime(fx, t, 0.03); L.forwardY.setTargetAtTime(0, t, 0.03); L.forwardZ.setTargetAtTime(fz, t, 0.03);
        L.upX.value = 0; L.upY.value = 1; L.upZ.value = 0;
        L.positionX.setTargetAtTime(x, t, 0.03); L.positionY.setTargetAtTime(y, t, 0.03); L.positionZ.setTargetAtTime(z, t, 0.03);
      } else {
        L.setOrientation(fx, 0, fz, 0, 1, 0);
        L.setPosition(x, y, z);
      }
    },
  };
}

const Eq = {
  s: null,
  chains: [],  // { ctx, pre, filters, pan }
  listeners: [],

  load() {
    const def = { on: true, style: "normal", b: EQ_STYLES.normal.b.slice(), bass: 0, treble: 0, loudness: 0, cabin: 0, space: 0, balance: 0 };
    const saved = store.get("eq", null);
    // a versão antiga (só 3 faixas, nas rádios) guardava o estilo em "radioEq"
    const old = store.get("radioEq", null);
    this.s = { ...def, ...(saved || {}) };
    if (!saved && old && EQ_STYLES[old]) this.useStyle(old, false);
    if (!Array.isArray(this.s.b) || this.s.b.length !== 10) this.s.b = def.b;
  },
  save() {
    store.set("eq", this.s);
    this.listeners.forEach((fn) => fn());
    this.sendNative();
  },
  // o YouTube do PC (outra janela de navegador do app) usa a mesma regulagem: o app repassa
  sendNative() {
    if (CABIN || !Native.on) return;
    const cfg = {
      on: !!this.active(),
      g: this.gains().map((v) => Math.round(v * 100) / 100),
      pre: Math.round(Math.pow(10, -Math.max(0, this.peakDb()) / 20) * 1000) / 1000,
      pan: this.s.balance / 100,
      space: this.s.on ? (this.s.space || 0) / 100 : 0,
    };
    Native.send("eq", { cfg: JSON.stringify(cfg) });
  },
  // está mexendo em algo? (desligado ou tudo em zero: o som passa sem o Web Audio, que nem toda rádio aceita)
  active() {
    const s = this.s;
    return s.on && (s.b.some((v) => v) || s.bass || s.treble || s.loudness || s.cabin || s.space || s.balance);
  },
  styleName() {
    return this.s.style === "custom" ? "Meu ajuste" : (EQ_STYLES[this.s.style] || EQ_STYLES.normal).name;
  },
  useStyle(key, save = true) {
    if (!EQ_STYLES[key]) return;
    this.s.style = key;
    this.s.b = EQ_STYLES[key].b.slice();
    this.s.on = true;
    this.apply();
    if (save) this.save();
  },
  // próximo estilo (botão "Som" das rádios)
  nextStyle() {
    const keys = Object.keys(EQ_STYLES);
    const i = keys.indexOf(this.s.style);
    this.useStyle(keys[(i + 1) % keys.length]);
  },
  set(key, value) {
    // "b0".."b9" são as 10 faixas; "bass" e "balance" também começam com b e são ajustes à parte
    const band = /^b(\d)$/.exec(key);
    if (band) {
      this.s.b[Number(band[1])] = value;
      this.s.style = "custom";
    } else this.s[key] = value;
    this.apply();
    this.save();
  },

  // os filtros de uma cadeia, na ordem (os mesmos do motor nativo)
  makeFilters(ctx) {
    const f = (type, freq, q) => {
      const n = ctx.createBiquadFilter();
      n.type = type;
      n.frequency.value = freq;
      if (q) n.Q.value = q;
      return n;
    };
    return [
      ...EQ_FREQS.map((fr) => f("peaking", fr, 1.41)),
      f("lowshelf", 100), f("highshelf", 8000),      // grave, agudo
      f("lowshelf", 90), f("highshelf", 10000),      // loudness
      f("highshelf", 2500), f("peaking", 250, 1.0),  // som de cabine
    ];
  },
  gains() {
    const s = this.s, on = s.on ? 1 : 0, l = s.loudness / 100, c = s.cabin / 100;
    return [...s.b.map((v) => v * on), s.bass * on, s.treble * on, l * 8 * on, l * 5 * on, -c * 14 * on, c * 3 * on];
  },

  // liga um som da Central (MediaElementSource) no equalizador
  attach(ctx, source) {
    const pre = ctx.createGain();
    const filters = this.makeFilters(ctx);
    const pan = ctx.createStereoPanner();
    // proteção contra estouro no fim (as faixas para cima já abaixam a entrada; isto segura os picos)
    const lim = ctx.createDynamicsCompressor();
    lim.threshold.value = -1;
    lim.knee.value = 0;
    lim.ratio.value = 20;
    lim.attack.value = 0.002;
    lim.release.value = 0.1;
    let node = source.connect(pre);
    for (const f of filters) node = node.connect(f);
    const space = makeCabSpace(ctx);
    node.connect(pan).connect(space.input);
    space.output.connect(lim).connect(ctx.destination);
    if (Eq.headPos) space.head(...Eq.headPos);
    const chain = { ctx, pre, filters, pan, space };
    this.chains.push(chain);
    this.applyTo(chain);
    return chain;
  },
  applyTo(chain) {
    const g = this.gains();
    chain.filters.forEach((f, i) => (f.gain.value = g[i]));
    chain.pan.pan.value = this.s.on ? this.s.balance / 100 : 0;
    chain.pre.gain.value = Math.pow(10, -Math.max(0, this.peakDb()) / 20);
    if (chain.space) chain.space.set(this.s.on ? (this.s.space || 0) / 100 : 0);
  },
  apply() {
    this.chains.forEach((c) => this.applyTo(c));
  },

  // curva (dB) nas frequências pedidas, calculada pelos próprios filtros do navegador
  curve(freqs) {
    if (!this._calc) {
      this._calc = new OfflineAudioContext(1, 1, 48000);
      this._calcFilters = this.makeFilters(this._calc);
    }
    const g = this.gains();
    const total = new Float32Array(freqs.length);
    const mag = new Float32Array(freqs.length), ph = new Float32Array(freqs.length);
    this._calcFilters.forEach((f, i) => {
      f.gain.value = g[i];
      f.getFrequencyResponse(freqs, mag, ph);
      for (let k = 0; k < freqs.length; k++) total[k] += 20 * Math.log10(mag[k] || 1e-9);
    });
    return total;
  },
  peakDb() {
    if (!this._peakFreqs) {
      const a = [];
      for (let f = 20; f < 20000; f *= 1.06) a.push(f);
      this._peakFreqs = new Float32Array(a);
    }
    return Math.max(...this.curve(this._peakFreqs));
  },
};

// cabeça do motorista no jogo (o app manda só quando muda): vira o "ouvinte" do som 3D das rádios
if (!CABIN) Native.listen("head", (m) => {
  Eq.headPos = [m.h || 0, m.x || 0, m.y || 0, m.z || 0];
  Eq.chains.forEach((c) => c.space && c.space.head(...Eq.headPos));
});

// ---------- tela (Ajustes > Som e voz) ----------
(() => {
  Eq.load();
  Eq.sendNative();  // o YouTube do PC já começa com a regulagem salva
  const root = $("eq-panel");
  if (!root) return;
  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));

  // uma barra que responde a clique (cabine) e a arrastar (mouse, toque); vertical ou horizontal
  function bar(el, vertical, min, max, step, get, set) {
    const fromEvent = (e) => {
      const r = el.getBoundingClientRect();
      const f = vertical ? 1 - (e.clientY - r.top) / (r.height || 1) : (e.clientX - r.left) / (r.width || 1);
      return clamp(Math.round((min + clamp(f, 0, 1) * (max - min)) / step) * step, min, max);
    };
    let down = false;
    el.addEventListener("pointerdown", (e) => {
      down = true;
      try { el.setPointerCapture(e.pointerId); } catch {}
      set(fromEvent(e));
    });
    el.addEventListener("pointermove", (e) => down && set(fromEvent(e)));
    el.addEventListener("pointerup", () => (down = false));
    el.addEventListener("pointercancel", () => (down = false));
    // a tela da cabine manda pointerdown + click no mesmo ponto: o click só confirma
    el.addEventListener("click", (e) => set(fromEvent(e)));
    const paint = () => {
      const f = (get() - min) / (max - min);
      el.style.setProperty("--f", f.toFixed(3));
      el.style.setProperty("--z", ((0 - min) / (max - min)).toFixed(3));
    };
    return paint;
  }

  const painters = [];
  // estilos prontos
  const styles = $("eq-styles");
  for (const [key, st] of Object.entries(EQ_STYLES)) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "pill eq-style";
    b.dataset.style = key;
    b.textContent = st.name;
    b.addEventListener("click", () => Eq.useStyle(key));
    styles.appendChild(b);
  }
  // 10 faixas
  const bands = $("eq-bands");
  EQ_FREQS.forEach((_, i) => {
    const col = document.createElement("div");
    col.className = "eq-col";
    col.innerHTML = `<b class="eq-val"></b><div class="eq-bar v" role="slider" aria-label="${EQ_LABELS[i]} Hz"><i></i><span></span></div><small>${EQ_LABELS[i]}</small>`;
    bands.appendChild(col);
    const paint = bar(col.querySelector(".eq-bar"), true, -12, 12, 1, () => Eq.s.b[i], (v) => Eq.set("b" + i, v));
    painters.push(() => {
      paint();
      col.querySelector(".eq-val").textContent = (Eq.s.b[i] > 0 ? "+" : "") + Eq.s.b[i];
    });
  });
  // grave, agudo, loudness, cabine, balanço
  const extras = $("eq-extras");
  for (const [key, name, min, max, step, unit] of EQ_EXTRAS) {
    const row = document.createElement("div");
    row.className = "eq-row";
    row.innerHTML = `<span>${name}</span><div class="eq-bar h" role="slider" aria-label="${name}"><i></i><span></span></div><b class="eq-val"></b>`;
    extras.appendChild(row);
    const paint = bar(row.querySelector(".eq-bar"), false, min, max, step, () => Eq.s[key], (v) => Eq.set(key, v));
    painters.push(() => {
      paint();
      const v = Eq.s[key];
      row.querySelector(".eq-val").textContent =
        key === "balance" ? (v === 0 ? "centro" : v < 0 ? `esq. ${-v}` : `dir. ${v}`) : `${v > 0 && unit === "dB" ? "+" : ""}${v}${unit ? " " + unit : ""}`;
    });
  }

  // curva: de 20 Hz a 20 kHz, escala de -15 a +15 dB
  const canvas = $("eq-curve");
  const curveFreqs = (() => {
    const a = [];
    for (let i = 0; i < 120; i++) a.push(20 * Math.pow(1000, i / 119));
    return new Float32Array(a);
  })();
  function drawCurve() {
    const w = (canvas.width = canvas.clientWidth * devicePixelRatio || 600);
    const h = (canvas.height = canvas.clientHeight * devicePixelRatio || 120);
    const g = canvas.getContext("2d");
    const css = getComputedStyle(document.documentElement);
    g.clearRect(0, 0, w, h);
    g.strokeStyle = css.getPropertyValue("--line").trim() || "#444";
    g.lineWidth = 1;
    g.beginPath();
    g.moveTo(0, h / 2);
    g.lineTo(w, h / 2);
    g.stroke();
    const db = Eq.curve(curveFreqs);
    g.strokeStyle = css.getPropertyValue("--accent").trim() || "#8ab4f8";
    g.lineWidth = 2.5 * devicePixelRatio;
    g.beginPath();
    db.forEach((v, i) => {
      const x = (i / (db.length - 1)) * w, y = h / 2 - (clamp(v, -15, 15) / 15) * (h / 2 - 4);
      i ? g.lineTo(x, y) : g.moveTo(x, y);
    });
    g.stroke();
  }

  function render() {
    $("eq-on").checked = Eq.s.on;
    root.classList.toggle("off", !Eq.s.on);
    styles.querySelectorAll(".eq-style").forEach((b) => b.classList.toggle("on", Eq.s.style === b.dataset.style));
    $("eq-style-name").textContent = Eq.styleName();
    painters.forEach((p) => p());
    if (canvas.clientWidth) drawCurve();
  }
  $("eq-on").addEventListener("change", (e) => {
    Eq.s.on = e.target.checked;
    Eq.apply();
    Eq.save();
  });
  $("eq-reset").addEventListener("click", () => {
    Object.assign(Eq.s, { bass: 0, treble: 0, loudness: 0, cabin: 0, balance: 0 });
    Eq.useStyle("normal");
  });
  Eq.listeners.push(render);
  // a curva precisa do tamanho na tela: desenha quando esta parte dos Ajustes aparece
  document.querySelector('#cfg-nav button[data-pane="sound"]')?.addEventListener("click", () => setTimeout(render, 30));
  window.addEventListener("resize", () => canvas.clientWidth && drawCurve());
  render();
})();
