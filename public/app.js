// Central de Cabine - interface
"use strict";

const $ = (id) => document.getElementById(id);

// ---------- Preferências (só neste navegador) ----------
const store = {
  get(key, fallback) {
    try {
      const v = localStorage.getItem("central-ats:" + key);
      return v === null ? fallback : JSON.parse(v);
    } catch { return fallback; }
  },
  set(key, value) {
    if (CABIN) return; // a tela da cabine só lê; quem salva é a central principal
    try { localStorage.setItem("central-ats:" + key, JSON.stringify(value)); } catch {}
  },
};

const settings = {
  units: store.get("units", "auto"),
  currency: store.get("currency", "auto"), // auto = US$ no ATS, € no ETS2
  mapmod: store.get("mapmod", false),      // mapa de mod (ProMods/RBR): mapa do jogo, sem manobras da Central
  rate: store.get("rate", 250),
  demo: store.get("demo", false),
  theme: store.get("theme", "auto"),
  voice: store.get("voice", true),
  speedAlert: store.get("speedAlert", true),
  duck: store.get("duck", true),
  calls: store.get("calls", true),
  clicks: store.get("clicks", true),
  speedTol: store.get("speedTol", 5),     // aviso a partir de quanto acima do limite (mph ou km/h)
  overBeep: store.get("overBeep", false), // bip contínuo acima do limite
  chip: store.get("chip", true),          // velocidade por cima dos outros apps
  warnFuel: store.get("warnFuel", true),
  warnRest: store.get("warnRest", true),
  warnLate: store.get("warnLate", true),
  voiceVol: store.get("voiceVol", 100),
  voiceRate: store.get("voiceRate", 1.02),
  fuelPrice: store.get("fuelPrice", 4.5), // $ por galão
  accent: store.get("accent", "auto"),
  bright: store.get("bright", 100),       // brilho da tela da cabine (%)
  startView: store.get("startView", "last"),
  phoneNotes: store.get("phoneNotes", true), // mensagens e ligações do celular no topo
  readNotes: store.get("readNotes", true),   // e a voz lê
  junction: store.get("junction", true),     // mapa aproxima nos cruzamentos
  places: store.get("places", true),         // postos e estacionamentos no mapa
  voiceCmd: store.get("voiceCmd", true),     // microfone = comando de voz
  home1: store.get("home1", "media"),        // cartões da tela inicial
  home2: store.get("home2", "info"),
  aaHome: store.get("aaHome", true),         // celular na tela inicial quando conectado
};
// tolerância do limite em km/h (a telemetria é em km/h)
const speedTolKmh = (imp) => settings.speedTol * (imp ? 1.609 : 1);

// ---------- Navegação entre telas ----------
let currentView = null;
// a tela está aparecendo (sozinha ou como um dos lados da tela dividida, split.js)
function viewOn(v) {
  return currentView === v || (currentView === "split" && typeof Split !== "undefined" && Split.has(v));
}
function show(view) {
  if (view === currentView) return;
  currentView = view;
  document.querySelectorAll(".view").forEach((v) => v.classList.toggle("active", v.id === "view-" + view));
  document.querySelectorAll(".app, .rail-btn[data-view]").forEach((b) => b.classList.toggle("active", b.dataset.view === view));
  if (typeof Split !== "undefined") Split.apply();
  mediaViewChanged(view);
  store.set("view", view);
  // a tela da cabine acompanha, mas não a de Ajustes (lá ela é um cartão pequeno com fundo escuro)
  if (!CABIN && view !== "settings") Native.send("view", { view });
  // tocou num app na cabine: a central principal abre o mesmo (o YouTube e o Spotify de verdade só
  // existem lá; antes dependia do clique repetido lá, que nem sempre acha o mesmo botão)
  else if (!SCREEN2 && !show.fromMain) Native.send("cabinView", { view });

  requestAnimationFrame(() => { bigMap.resize(); miniMap.resize(); });
}
document.querySelectorAll("[data-view]").forEach((b) => b.addEventListener("click", () => show(b.dataset.view)));
document.querySelectorAll("[data-open]").forEach((b) => b.addEventListener("click", () => show(b.dataset.open)));

// ---------- Relógio real ----------
function tickClock() {
  const d = new Date();
  $("clock-real").textContent = d.toLocaleTimeString("pt-BR", { hour: "2-digit", minute: "2-digit" });
}
setInterval(tickClock, 5000);
tickClock();

// ---------- Unidades e formatação ----------
const BASE_TIME = Date.parse("0001-01-01T00:00:00Z");
const DAYS = ["Seg", "Ter", "Qua", "Qui", "Sex", "Sáb", "Dom"];

function imperial(t) {
  if (settings.units === "imperial") return true;
  if (settings.units === "metric") return false;
  return !t || !t.game || t.game.gameName !== "ETS2";
}
const speedOf = (kmh, imp) => Math.round(Math.abs(kmh || 0) * (imp ? 0.621371 : 1));
const distOf = (km, imp) => (km || 0) * (imp ? 0.621371 : 1);

// setas da navegação (caminhos SVG 24x24) e o texto de cada manobra
const TURN_PATH = {
  straight: "M12 20V5M6 11l6-6 6 6",
  right: "M7 20v-7a4 4 0 0 1 4-4h8M15 5l4 4-4 4",
  left: "M17 20v-7a4 4 0 0 0-4-4H5M9 5 5 9l4 4",
  "slight-right": "M9 20v-6l7-7M11 7h5v5",
  "slight-left": "M15 20v-6L8 7M13 7H8v5",
  uturn: "M16 20V9a4 4 0 0 0-8 0v7M4 13l4 4 4-4",
  roundabout: "M12 21v-5M9.2 14.8a4 4 0 1 1 5.6 0M14.8 9.2 19 5M15 5h4v4",
  arrive: "M12 21s-6-5.5-6-10a6 6 0 0 1 12 0c0 4.5-6 10-6 10zM12 13a2 2 0 1 0 0-4 2 2 0 0 0 0 4z",
};
const TURN_TEXT = {
  right: "Vire à direita", left: "Vire à esquerda", "slight-right": "Mantenha-se à direita",
  "slight-left": "Mantenha-se à esquerda", uturn: "Faça o retorno", arrive: "Destino", roundabout: "Na rotatória",
};
// texto da manobra (a rotatória diz qual saída pegar)
function turnText(man) {
  if (!man) return "";
  if (man.kind === "roundabout")
    return { straight: "Na rotatória, siga em frente", right: "Na rotatória, saia à direita", left: "Na rotatória, saia à esquerda",
             uturn: "Na rotatória, faça o retorno" }[man.dir] || "Entre na rotatória";
  return TURN_TEXT[man.kind] || "Siga em frente";
}

function fmtDist(meters, imp) {
  const v = distOf(meters / 1000, imp);
  const u = imp ? "mi" : "km";
  // como nos GPS americanos: pés só bem perto, depois décimos de milha
  if (imp && v < 0.2) return `${Math.round(v * 5280 / 50) * 50} ft`;
  if (imp && v < 1) return `${v.toFixed(1)} mi`;
  if (v < 1) return `${Math.round(v * 1000 / 10) * 10} m`;
  return `${v < 10 ? v.toFixed(1) : Math.round(v)} ${u}`;
}
// Tempos chegam em minutos (app/plugin) ou como datas a partir de 0001-01-01 (servidor Funbit)
function minutesOf(iso) {
  if (typeof iso === "number") return Math.round(iso);
  const t = Date.parse(iso);
  return isNaN(t) ? null : Math.round((t - BASE_TIME) / 60000);
}
function fmtDuration(iso) {
  const m = minutesOf(iso);
  if (m === null || m <= 0) return "--";
  const h = Math.floor(m / 60);
  const mm = m % 60;
  if (h >= 24) return `${Math.floor(h / 24)}d ${h % 24}h`;
  return h ? `${h}h ${String(mm).padStart(2, "0")}` : `${mm} min`;
}
function fmtGameTime(iso) {
  const m = minutesOf(iso);
  if (m === null) return "--";
  const day = DAYS[Math.floor(m / 1440) % 7];
  const h = Math.floor((m % 1440) / 60);
  return `${day} ${String(h).padStart(2, "0")}:${String(m % 60).padStart(2, "0")}`;
}
// Moeda: "automática" segue o jogo (ATS = dólar, ETS2 = euro) e os Ajustes podem fixar uma.
const CURRENCIES = {
  usd: { sym: "$", name: "dólares" },
  eur: { sym: "€", name: "euros" },
  gbp: { sym: "£", name: "libras" },
  brl: { sym: "R$", name: "reais" },
};
let gameKindNow = ""; // "ATS" ou "ETS2", da telemetria
function currencyNow() {
  const pick = settings.currency !== "auto" ? settings.currency : gameKindNow === "ETS2" ? "eur" : "usd";
  return CURRENCIES[pick] || CURRENCIES.usd;
}
function moneySep(sym) {
  return sym.length > 1 ? " " : "";
}
function fmtMoney(v) {
  const c = currencyNow();
  return c.sym + moneySep(c.sym) + Math.round(v || 0).toLocaleString("pt-BR");
}
function fmtMoneySpoken(v) {
  const c = currencyNow();
  // sem separador de milhar: a voz leria "1.234" como "um ponto dois três quatro"
  return `${Math.round(Math.abs(v || 0))} ${c.name}`;
}
// unidade do diesel: galão no ATS, litro no ETS2 (segue a mesma regra de unidades do resto)
function imperialNow() {
  if (settings.units === "imperial") return true;
  if (settings.units === "metric") return false;
  return gameKindNow !== "ETS2";
}
function updateMoneyLabel() {
  const el = document.getElementById("set-price-unit");
  if (!el) return;
  const c = currencyNow();
  el.textContent = `(${c.sym} por ${imperialNow() ? "galão" : "litro"})`;
}
// Ajustes > Viagem > Moeda
const currencySelect = document.getElementById("set-currency");
if (currencySelect) {
  currencySelect.value = settings.currency;
  currencySelect.onchange = () => {
    settings.currency = currencySelect.value;
    store.set("currency", settings.currency);
    updateMoneyLabel();
    if (lastShownT) render(lastShownT);
  };
}
function gearText(truck) {
  const g = truck.displayedGear;
  if (g > 0) return String(g);
  if (g < 0) return "R" + (g < -1 ? -g : "");
  return "N";
}

// ---------- Mapa (rastro do caminhão) ----------
// Ainda não há imagem do mapa do ATS: desenhamos o caminho que o caminhão já percorreu.
// O rastro do jogo e o da demonstração ficam separados para não se misturarem.
const trail = {
  source: "live",
  points: store.get("trail", []),
  use(source) {
    if (source === this.source) return;
    this.save();
    this.source = source;
    this.points = source === "live" ? store.get("trail", []) : [];
  },
  add(x, z) {
    const p = this.points[this.points.length - 1];
    // ignora teleportes (balsa, viagem rápida, troca de save)
    if (p && Math.hypot(p[0] - x, p[1] - z) > 3000) this.points.push(null);
    if (!p || Math.hypot(p[0] - x, p[1] - z) > 25) {
      this.points.push([Math.round(x), Math.round(z)]);
      if (this.points.length > 8000) this.points.splice(0, this.points.length - 8000);
    }
  },
  save() { if (this.source === "live") store.set("trail", this.points); },
  clear() { this.points = []; this.save(); },
};
setInterval(() => trail.save(), 10000);

// Cores do mapa lidas do tema (claro/escuro)
const mapColors = {};
// a tela do GPS no painel mostra a Central bem menor: ruas, rota, setas e nomes ficam mais grossos lá
const MAP_K = typeof CABIN !== "undefined" && CABIN ? 2 : 1;
function readMapColors() {
  const css = getComputedStyle(document.documentElement);
  const v = (n) => css.getPropertyValue(n).trim();
  Object.assign(mapColors, {
    bg: v("--map-bg"), grid: v("--map-grid"), trail: v("--map-trail"), muted: v("--muted"), surface: v("--surface"),
    road: v("--map-road"), roadMajor: v("--map-road-major"), roadHwy: v("--map-road-hwy"), roadEdge: v("--map-road-edge"),
    route: v("--map-route"), routeEdge: v("--map-route-edge"), label: v("--map-label"),
  });
}
readMapColors();

// ---------- Tema dia/noite ----------
let currentTheme = null;
function applyTheme(t) {
  let theme = settings.theme;
  if (theme === "auto") {
    const m = minutesOf(t.game && t.game.time);
    const hour = m === null ? 12 : (m % 1440) / 60;
    const night = hour < 6.5 || hour >= 19 || (t.truck && t.truck.lightsBeamLowOn && hour < 8) || (t.truck && t.truck.lightsBeamLowOn && hour >= 17);
    theme = night ? "dark" : "light";
  }
  if (theme === currentTheme) return;
  currentTheme = theme;
  document.documentElement.dataset.theme = theme;
  readMapColors();
  bigMap.draw();
  miniMap.draw();
}

class MapView {
  constructor(canvas, opts = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext("2d");
    this.zoom = opts.zoom || 0.12; // pixels por metro
    this.rotate = false;
    this.follow = true;
    this.center = null;
    this.truck = null;
    this.resize();
    if (opts.interactive) this.enablePan();
  }
  resize() {
    const dpr = window.devicePixelRatio || 1;
    // tamanho sem a inclinação 3D (getBoundingClientRect já viria deformado)
    const r = { width: this.canvas.clientWidth, height: this.canvas.clientHeight };
    if (!r.width) return;
    this.w = r.width;
    this.h = r.height;
    this.canvas.width = Math.round(r.width * dpr);
    this.canvas.height = Math.round(r.height * dpr);
    this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    this.draw();
  }
  enablePan() {
    let drag = null;
    this.canvas.addEventListener("pointerdown", (e) => {
      drag = { x: e.clientX, y: e.clientY };
      this.canvas.setPointerCapture(e.pointerId);
    });
    this.canvas.addEventListener("pointermove", (e) => {
      if (!drag || !this.center) return;
      const dx = (e.clientX - drag.x) / this.zoom;
      const dy = (e.clientY - drag.y) / this.zoom;
      drag = { x: e.clientX, y: e.clientY };
      // desfaz a rotação para mover no espaço do mundo
      const a = this.rotate && this.truck ? this.truck.heading * 2 * Math.PI : 0;
      const cos = Math.cos(a), sin = Math.sin(a);
      this.center = [this.center[0] - (dx * cos + dy * sin), this.center[1] - (-dx * sin + dy * cos)];
      this.setFollow(false);
      this.draw();
    });
    this.canvas.addEventListener("pointerup", () => (drag = null));
    this.canvas.addEventListener("wheel", (e) => {
      e.preventDefault();
      this.setZoom(this.zoom * (e.deltaY < 0 ? 1.2 : 1 / 1.2));
    }, { passive: false });
  }
  setZoom(z) {
    this.zoom = Math.min(2, Math.max(0.004, z));
    this.manualZoomAt = Date.now(); // o zoom automático espera um pouco depois de mexer na mão
    this.draw();
  }
  // zoom automático como no Waze: longe na estrada rápida, perto chegando numa curva
  autoZoom(speed) {
    if (!this.auto || !this.follow || Date.now() - (this.manualZoomAt || 0) < 60000) return;
    const v = Math.abs(speed || 0) * 3.6; // km/h
    // três alturas fixas (cidade, estrada, rodovia), não uma por velocidade: acelerar e frear não
    // fica mexendo no mapa. Só troca de faixa depois de 6 s nela, com uma folga entre as faixas.
    const band = this.band ?? 0;
    const want = v > (band === 2 ? 70 : 82) ? 2 : v > (band >= 1 ? 40 : 52) ? 1 : 0;
    if (want !== band) {
      if (this.bandWant !== want) { this.bandWant = want; this.bandSince = Date.now(); }
      if (Date.now() - this.bandSince > 6000) this.band = want;
    } else {
      this.bandWant = want;
    }
    let target = [0.36, 0.2, 0.12][this.band ?? 0];
    const m = typeof GameMap !== "undefined" && GameMap.maneuver;
    if (m && m.kind !== "arrive" && m.dist < 500) target = Math.max(target, 0.34 - m.dist * 0.0004);
    // visão do cruzamento: chegando na curva ou saída, aproxima bem (como no Google Maps)
    if (settings.junction && m && m.kind !== "arrive" && m.dist < 350) target = Math.max(target, 0.75 - m.dist * 0.0011);
    // "mais perto": cada mapa tem seu multiplicador (o pequeno da tela inicial fica bem mais perto)
    target *= this.zoomBoost || 1;
    target = Math.min(0.9, Math.max(0.1, target));
    this.zoom += (target - this.zoom) * 0.04;  // devagar, sem pulo
  }
  setFollow(on) {
    this.follow = on;
    if (this.onFollowChange) this.onFollowChange(on);
    this.draw();
  }
  update(truck) {
    this.truck = truck;
    this.autoZoom(truck.speed);
    if (this.follow || !this.center) this.center = [truck.x, truck.z];
    // mapa escondido (outra tela aberta): não desenha à toa; desenha de novo ao aparecer (resize)
    if (this.canvas.offsetParent === null && !this.always) return;
    this.draw();
  }
  draw() {
    const { ctx, w, h } = this;
    if (!w) return;
    ctx.fillStyle = mapColors.bg;
    ctx.fillRect(0, 0, w, h);
    if (!this.center) {
      ctx.fillStyle = mapColors.muted;
      ctx.font = "15px system-ui";
      ctx.textAlign = "center";
      ctx.fillText("Aguardando posição do caminhão…", w / 2, h / 2);
      return;
    }
    const a = this.rotate && this.truck ? this.truck.heading * 2 * Math.PI : 0;
    // caminhão um pouco abaixo do centro quando segue com rotação, para ver mais à frente
    // no 3D o canvas é mais alto que a tela: o caminhão fica embaixo, vendo bem mais à frente
    const cy = this.tilt ? h * 0.76 : this.rotate && this.follow ? h * 0.66 : h / 2;

    ctx.save();
    ctx.translate(w / 2, cy);
    ctx.rotate(a);
    ctx.scale(this.zoom, this.zoom);
    ctx.translate(-this.center[0], -this.center[1]);

    ctx.lineJoin = ctx.lineCap = "round";
    const hasMap = typeof GameMap !== "undefined" && GameMap.ready;
    if (hasMap) this.drawRoads(cy);
    else this.drawGrid(a, cy);

    // rota até a entrega (azul forte, com borda), só daqui para a frente, como no Waze
    // desenha pela forma da rota (segue as curvas da estrada); mapa sem ela: de nó em nó
    const R = hasMap && GameMap.route;
    const route = R && R.pts && (R.shape || R.pts);
    const nodeAt = (i) => (R.shape ? R.shapeAt[i] : i);
    if (route && route.length >= 4) {
      const from = nodeAt(Math.min(R.pts.length / 2 - 1, (R.progress || 0) + 1));
      const path = () => {
        ctx.beginPath();
        if (this.truck) ctx.moveTo(this.truck.x, this.truck.z); else ctx.moveTo(route[from * 2], route[from * 2 + 1]);
        for (let i = from * 2; i < route.length; i += 2) ctx.lineTo(route[i], route[i + 1]);
      };
      path();
      ctx.strokeStyle = mapColors.routeEdge;
      ctx.lineWidth = (13 * MAP_K) / this.zoom;
      ctx.stroke();
      ctx.strokeStyle = mapColors.route;
      ctx.lineWidth = (9 * MAP_K) / this.zoom;
      ctx.stroke();
      this.drawTurnArrow(route, nodeAt);
    } else if (!hasMap) {
      // sem o mapa do jogo: mostra o caminho já percorrido
      ctx.strokeStyle = mapColors.trail;
      ctx.lineWidth = 6 / this.zoom;
      ctx.beginPath();
      let pen = false;
      for (const p of trail.points) {
        if (!p) { pen = false; continue; }
        if (pen) ctx.lineTo(p[0], p[1]); else { ctx.moveTo(p[0], p[1]); pen = true; }
      }
      if (this.truck && pen) ctx.lineTo(this.truck.x, this.truck.z);
      ctx.stroke();
    }
    ctx.restore();

    if (hasMap) this.drawLabels(a, cy);
    if (hasMap && settings.places && typeof Places !== "undefined") Places.draw(this, a, cy);
    if (this.truck) this.drawTruck(a, cy);
  }
  // seta branca em cima da rota, no ponto da próxima curva (entra 35 m antes, sai 35 m depois)
  drawTurnArrow(route, nodeAt) {
    const m = GameMap.maneuver;
    if (!m || m.kind === "arrive" || m.at == null || m.dist > 1500) return;
    const { ctx } = this;
    const n = route.length / 2;
    const walk = (i, step, len) => {
      const pts = [[route[i * 2], route[i * 2 + 1]]];
      let acc = 0;
      while (i + step >= 0 && i + step < n && acc < len) {
        const nx = route[(i + step) * 2], nz = route[(i + step) * 2 + 1];
        const [px, pz] = pts[pts.length - 1];
        const d = Math.hypot(nx - px, nz - pz);
        if (acc + d > len) { const f = (len - acc) / d; pts.push([px + (nx - px) * f, pz + (nz - pz) * f]); break; }
        pts.push([nx, nz]);
        acc += d;
        i += step;
      }
      return pts;
    };
    const len = (14 * MAP_K) / this.zoom * 2.5; // ~35 px na tela (70 na cabine), em metros
    // rotatória: a seta vai do meio dela (entre a entrada e a saída), por dentro do anel
    const mid = m.out != null ? nodeAt(m.at) + ((nodeAt(m.out) - nodeAt(m.at)) >> 1) : nodeAt(m.at);
    const pts = [...walk(mid, -1, m.out != null ? len * 1.6 : len).reverse(), ...walk(mid, 1, m.out != null ? len * 1.6 : len).slice(1)];
    if (pts.length < 2) return;
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = (5 * MAP_K) / this.zoom;
    ctx.beginPath();
    pts.forEach(([x, z], i) => (i ? ctx.lineTo(x, z) : ctx.moveTo(x, z)));
    ctx.stroke();
    // ponta da seta
    const [ax, az] = pts[pts.length - 2], [bx, bz] = pts[pts.length - 1];
    const ang = Math.atan2(bz - az, bx - ax), s = (9 * MAP_K) / this.zoom;
    ctx.fillStyle = "#fff";
    ctx.beginPath();
    ctx.moveTo(bx + Math.cos(ang) * s, bz + Math.sin(ang) * s);
    ctx.lineTo(bx + Math.cos(ang + 2.4) * s, bz + Math.sin(ang + 2.4) * s);
    ctx.lineTo(bx + Math.cos(ang - 2.4) * s, bz + Math.sin(ang - 2.4) * s);
    ctx.closePath();
    ctx.fill();
  }
  // área do mundo visível (com folga para a rotação)
  viewBox(cy) {
    const r = Math.hypot(this.w, Math.max(cy, this.h - cy) * 2) / this.zoom;
    const [cx, cz] = this.center;
    return [cx - r, cz - r, cx + r, cz + r];
  }
  drawRoads(cy) {
    const { ctx } = this;
    const [x0, z0, x1, z1] = this.viewBox(cy);
    const far = this.zoom < 0.025;      // longe: só rodovias
    // largura em px da tela: nunca menos que o mínimo (de longe as ruas sumiam), e mais grossa na cabine
    const px = MAP_K / this.zoom;
    const style = [
      { c: mapColors.road, w: 3.5 },        // local
      { c: mapColors.roadMajor, w: 5 },     // dividida
      { c: mapColors.roadHwy || mapColors.roadMajor, w: 6.5 },  // rodovia
      { c: mapColors.road, w: 3.5 },        // cruzamento
    ];
    // um caminho por tipo; cada um é desenhado duas vezes: contorno escuro e a rua por cima
    const paths = [new Path2D(), new Path2D(), new Path2D(), new Path2D()];
    GameMap.linesIn(x0, z0, x1, z1, (l) => {
      if (l.type > 3 || (far && (l.type === 0 || l.type === 3))) return;
      const p = l.pts, path = paths[l.type];
      path.moveTo(p[0], p[1]);
      for (let i = 2; i < p.length; i += 2) path.lineTo(p[i], p[i + 1]);
    });
    const order = [0, 3, 1, 2];
    const width = (pass) => style[pass].w * px * (far ? 0.75 : 1);
    if (mapColors.roadEdge) {
      ctx.strokeStyle = mapColors.roadEdge;
      for (const pass of order) {
        ctx.lineWidth = width(pass) + 2.2 * px;
        ctx.stroke(paths[pass]);
      }
    }
    for (const pass of order) {
      ctx.strokeStyle = style[pass].c;
      ctx.lineWidth = width(pass);
      ctx.stroke(paths[pass]);
    }
  }
  // nomes das cidades, sempre de pé (não giram com o mapa)
  drawLabels(a, cy) {
    if (this.zoom < 0.004) return;
    const { ctx, w } = this;
    const [x0, z0, x1, z1] = this.viewBox(cy);
    const cos = Math.cos(a), sin = Math.sin(a);
    ctx.font = `700 ${13 * MAP_K}px system-ui`;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    for (const c of GameMap.cities) {
      if (c.x < x0 || c.x > x1 || c.z < z0 || c.z > z1) continue;
      const dx = (c.x - this.center[0]) * this.zoom, dz = (c.z - this.center[1]) * this.zoom;
      const sx = w / 2 + dx * cos - dz * sin, sy = cy + dx * sin + dz * cos;
      ctx.lineWidth = 4 * MAP_K;
      ctx.strokeStyle = mapColors.bg;
      ctx.strokeText(c.name, sx, sy);
      ctx.fillStyle = mapColors.label;
      ctx.fillText(c.name, sx, sy);
    }
  }
  drawGrid(a, cy) {
    const { ctx, w, h } = this;
    // passo da grade: ~1 km, ajustado ao zoom
    let step = 1000;
    while (step * this.zoom < 60) step *= 2;
    while (step * this.zoom > 180) step /= 2;
    const r = Math.hypot(w, h) / this.zoom;
    const [cx, cz] = this.center;
    ctx.strokeStyle = mapColors.grid;
    ctx.lineWidth = 1 / this.zoom;
    ctx.beginPath();
    for (let x = Math.floor((cx - r) / step) * step; x < cx + r; x += step) { ctx.moveTo(x, cz - r); ctx.lineTo(x, cz + r); }
    for (let z = Math.floor((cz - r) / step) * step; z < cz + r; z += step) { ctx.moveTo(cx - r, z); ctx.lineTo(cx + r, z); }
    ctx.stroke();
  }
  drawTruck(a, cy) {
    const { ctx, w } = this;
    const t = this.truck;
    const sx = (t.x - this.center[0]) * this.zoom;
    const sy = (t.z - this.center[1]) * this.zoom;
    ctx.save();
    ctx.translate(w / 2, cy);
    ctx.rotate(a);
    ctx.translate(sx, sy);
    ctx.rotate(-t.heading * 2 * Math.PI);
    if (MAP_K > 1) ctx.scale(1.5, 1.5);  // cabine: seta do caminhão maior
    // seta de navegação
    ctx.shadowColor = "rgba(0,0,0,.5)";
    ctx.shadowBlur = 10;
    ctx.fillStyle = "#fff";
    ctx.beginPath();
    ctx.arc(0, 0, 17, 0, Math.PI * 2);
    ctx.fill();
    ctx.shadowBlur = 0;
    ctx.fillStyle = mapColors.trail;
    ctx.beginPath();
    ctx.moveTo(0, -11);
    ctx.lineTo(8, 9);
    ctx.lineTo(0, 4);
    ctx.lineTo(-8, 9);
    ctx.closePath();
    ctx.fill();
    ctx.restore();

    if (this.round) return; // minimapa redondo: sem bússola no canto (ficaria cortada)
    // bússola
    ctx.save();
    ctx.translate(this.w - 34, 34);
    ctx.rotate(a);
    ctx.fillStyle = mapColors.surface;
    ctx.beginPath(); ctx.arc(0, 0, 18, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = "#ea4335";
    ctx.font = "bold 13px system-ui";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillText("N", 0, -6);
    ctx.restore();
  }
}

// mapa pequeno da tela inicial: perto e girando com o caminhão, com zoom automático (como o Google Maps)
const miniMap = new MapView($("mini-map"), { zoom: 0.4 });
miniMap.rotate = true;
miniMap.auto = true;
miniMap.zoomBoost = 1.7;
const bigMap = new MapView($("big-map"), { zoom: 0.12, interactive: true });
bigMap.rotate = store.get("mapRotate", true);
bigMap.auto = true;
bigMap.zoomBoost = 1.3;
// mapa em 3D (inclinado, olhando para a frente) quando segue o caminhão girando junto
function syncMap3d() {
  bigMap.tilt = bigMap.rotate && bigMap.follow;
  $("big-map").classList.toggle("map-3d", bigMap.tilt);
  requestAnimationFrame(() => bigMap.resize());
}
syncMap3d();
$("map-rotate").classList.toggle("on", bigMap.rotate);
bigMap.onFollowChange = (on) => { $("map-follow").classList.toggle("on", on); syncMap3d(); };
$("zoom-in").onclick = () => bigMap.setZoom(bigMap.zoom * 1.5);
// + e − do mapa pequeno da tela inicial (sem abrir a tela do mapa)
$("mini-zoom-in").onclick = (e) => { e.stopPropagation(); miniMap.setZoom(miniMap.zoom * 1.5); };
$("mini-zoom-out").onclick = (e) => { e.stopPropagation(); miniMap.setZoom(miniMap.zoom / 1.5); };
$("zoom-out").onclick = () => bigMap.setZoom(bigMap.zoom / 1.5);
$("map-follow").onclick = () => { bigMap.setFollow(true); if (bigMap.truck) bigMap.update(bigMap.truck); };
$("map-rotate").onclick = () => {
  bigMap.rotate = !bigMap.rotate;
  store.set("mapRotate", bigMap.rotate);
  $("map-rotate").classList.toggle("on", bigMap.rotate);
  syncMap3d();
  bigMap.draw();
};
window.addEventListener("resize", () => { bigMap.resize(); miniMap.resize(); });

// ---------- Ajustes ----------
$("set-units").value = settings.units;
$("set-rate").value = String(settings.rate);
$("set-demo").checked = settings.demo;
$("set-units").onchange = (e) => { settings.units = e.target.value; store.set("units", settings.units); };
$("set-rate").onchange = (e) => { settings.rate = Number(e.target.value); store.set("rate", settings.rate); };
$("set-demo").onchange = (e) => { settings.demo = e.target.checked; store.set("demo", settings.demo); trail.clear(); };
$("set-theme").value = settings.theme;
$("set-theme").onchange = (e) => { settings.theme = e.target.value; store.set("theme", settings.theme); currentTheme = null; };
// liga/desliga simples
for (const [id, key] of [["set-voice", "voice"], ["set-speed-alert", "speedAlert"], ["set-duck", "duck"], ["set-calls", "calls"], ["set-clicks", "clicks"],
  ["set-over-beep", "overBeep"], ["set-chip", "chip"], ["set-warn-fuel", "warnFuel"], ["set-warn-rest", "warnRest"], ["set-warn-late", "warnLate"],
  ["set-phone-notes", "phoneNotes"], ["set-read-notes", "readNotes"], ["set-junction", "junction"], ["set-places", "places"], ["set-voice-cmd", "voiceCmd"]]) {
  $(id).checked = settings[key];
  $(id).onchange = (e) => { settings[key] = e.target.checked; store.set(key, settings[key]); };
}
$("clear-trail").onclick = () => { trail.clear(); bigMap.draw(); miniMap.draw(); };
$("fullscreen").onclick = () => {
  if (Native.on) return Native.send("fullscreen");
  if (document.fullscreenElement) document.exitFullscreen();
  else document.documentElement.requestFullscreen?.().catch(() => {});
};
$("open-overlay").onclick = () => Native.send("overlay");
$("back-to-game").onclick = () => Native.send("hide");
Native.listen("overlay", (m) => ($("back-to-game").hidden = !m.on));
Native.listen("hello", (m) => {
  $("row-overlay").hidden = false;
  $("row-cabin").hidden = false;
  $("set-version").textContent = `Central de Cabine ${m.version} · app para Windows`;
  $("back-to-game").hidden = !m.overlay;
  if (!settings.cabin) Native.send("cabin", { on: false });
});
settings.cabin = store.get("cabin", true);
$("set-cabin").checked = settings.cabin;
$("set-cabin").onchange = (e) => {
  settings.cabin = e.target.checked;
  store.set("cabin", settings.cabin);
  Native.send("cabin", { on: settings.cabin });
};
Native.listen("view", (m) => {
  if (!CABIN || SCREEN2) return;
  show.fromMain = true;
  try { show(m.view); } finally { show.fromMain = false; }
});
Native.listen("cabinView", (m) => !CABIN && m.view && m.view !== "settings" && document.getElementById("view-" + m.view) && show(m.view));
// (a tela dividida também tem a sua seção, vazia: os lados são as outras telas)
// a cabine pode abrir depois (ou recarregar) e voltar sozinha para a última tela dela: aí mostrava o
// YouTube preto, porque o YouTube de verdade só existe com a central principal nele. A principal repete.
if (Native.on && !CABIN) setInterval(() => currentView && Native.send("view", { view: currentView }), 3000);
// registro (logs\youtube.log): em que tela a central principal está, e a da cabine
if (Native.on && !SCREEN2) setInterval(() => Native.send(CABIN ? "cabinDiag" : "uiDiag", { what: `${CABIN ? "cabine" : "principal"} tela=${currentView}` }), 10000);

// ---------- Atualização da tela ----------
function setLimit(el, valEl, limitKmh, speedKmh, imp) {
  if (!limitKmh || limitKmh <= 0) { el.hidden = true; return; }
  el.hidden = false;
  valEl.textContent = speedOf(limitKmh, imp);
  el.classList.toggle("metric", !imp);
  el.classList.toggle("over", isOver(limitKmh, speedKmh, imp));
}
function isOver(limitKmh, speedKmh, imp) {
  return limitKmh > 0 && Math.abs(speedKmh || 0) > limitKmh + Math.max(1, speedTolKmh(imp));
}

function render(t) {
  const imp = imperial(t);
  const tr = t.truck || {};
  const job = t.job || {};
  const nav = t.navigation || {};
  const game = t.game || {};
  const speedUnit = imp ? "mph" : "km/h";
  const speed = speedOf(tr.speed, imp);
  const hasJob = !!job.destinationCity;

  // Início
  $("h-speed").textContent = speed;
  $("h-speed-unit").textContent = speedUnit;
  setLimit($("h-limit"), $("h-limit-val"), nav.speedLimit, tr.speed, imp);
  $("h-gear").textContent = gearText(tr);
  $("h-cruise").hidden = !tr.cruiseControlOn;
  $("h-cruise-val").textContent = speedOf(tr.cruiseControlSpeed, imp);
  $("h-fuel").textContent = tr.fuelCapacity ? Math.round((tr.fuel / tr.fuelCapacity) * 100) : 0;
  $("h-rpm").style.width = tr.engineRpmMax ? Math.min(100, (tr.engineRpm / tr.engineRpmMax) * 100) + "%" : "0";
  $("h-dest").textContent = hasJob ? job.destinationCity : "Sem entrega";
  $("h-dest-co").textContent = hasJob ? job.destinationCompany : "Aceite uma carga para ver a rota";
  $("h-dist").textContent = nav.estimatedDistance > 0 ? fmtDist(nav.estimatedDistance, imp) : "--";
  $("h-eta").textContent = fmtDuration(nav.estimatedTime);
  const gameMin = minutesOf(game.time);
  const etaMin = minutesOf(nav.estimatedTime);
  const arrive = gameMin !== null && etaMin > 0 ? fmtGameTime(gameMin + etaMin) : "--";
  $("h-arrive").textContent = arrive;
  $("m-arrive").textContent = arrive === "--" ? "--" : "chega " + arrive;
  $("m-dist2").textContent = nav.estimatedDistance > 0 ? fmtDist(nav.estimatedDistance, imp) : "--";
  document.querySelector(".sb-speed").classList.toggle("over", isOver(nav.speedLimit, tr.speed, imp));
  $("h-rest").textContent = fmtDuration(game.nextRestStopTime);
  $("h-gametime").textContent = fmtGameTime(game.time);

  // Mapa
  const destText = hasJob
    ? [nav.estimatedDistance > 0 ? fmtDist(nav.estimatedDistance, imp) : "", job.destinationCompany].filter(Boolean).join(" · ")
    : "Aceite uma carga para ver a rota";
  const pl0 = tr.placement;
  // fora do mapa da Central (mapa de mod): sem avisos de curva dele, que estariam errados
  const outside = typeof GMap !== "undefined" && GMap.outside;
  // mapa de mod: as estradas não são as do mapa da Central, então nada de manobra/aviso de curva
  const man = hasJob && pl0 && !t.demo && !settings.mapmod && GameMap.ready && !outside ? GameMap.nextManeuver(pl0.x, pl0.z) : null;
  GameMap.maneuver = man; // a voz usa para avisar as curvas
  if (man) {
    // seta e distância até a próxima curva, como no Android Auto
    $("m-dist").textContent = fmtDist(man.dist, imp);
    $("m-dest").textContent = turnText(man) + (man.kind === "arrive" ? " · " + job.destinationCompany : "");
  } else {
    $("m-dist").textContent = hasJob ? "Siga para " + job.destinationCity : "Dirigindo livre";
    $("m-dest").textContent = destText;
  }
  const turnPath = TURN_PATH[man ? man.kind : "straight"];
  // cartão azul da tela inicial (é o que aparece no painel do caminhão): a próxima curva, como no
  // Android Auto; sem rota, a distância até o destino
  $("dash-nav").classList.toggle("turning", !!man);  // troca o ícone de navegação pela seta da curva
  if (man) {
    $("h-turn").setAttribute("d", turnPath);
    $("h-dist").textContent = fmtDist(man.dist, imp);
    $("h-dest").textContent = turnText(man);
  }
  $("h-then").hidden = !(man && man.then);
  if (man && man.then) $("h-then-turn").setAttribute("d", TURN_PATH[man.then.kind]);
  $("m-turn").setAttribute("d", turnPath);
  $("np-turn").setAttribute("d", turnPath);
  $("np-dist").textContent = man ? fmtDist(man.dist, imp) : "";
  $("np-text").textContent = man ? turnText(man) : "";
  // "Depois:" a curva seguinte, quando vem logo em seguida
  const then = man && man.then;
  $("m-then").hidden = !then;
  if (then) {
    $("m-then-turn").setAttribute("d", TURN_PATH[then.kind]);
    $("m-then-dist").textContent = fmtDist(then.dist, imp);
  }
  // no mapa e na tela inicial a curva já aparece no cartão azul do mapa (e a faixa cobria os botões + e −)
  $("nav-pill").hidden = !man || viewOn("map") || currentView === "home";
  $("m-eta").textContent = fmtDuration(nav.estimatedTime);
  // cruzamento perto: cartão da curva maior
  $("view-map").classList.toggle("junction", !!(settings.junction && man && man.kind !== "arrive" && man.dist < 350));
  if (viewOn("map") && typeof renderPlaceStrip === "function") renderPlaceStrip(t);
  $("m-speed").textContent = speed;
  $("m-speed-unit").textContent = speedUnit;
  setLimit($("m-limit"), $("m-limit-val"), nav.speedLimit, tr.speed, imp);

  const pl = tr.placement;
  if (pl && (pl.x || pl.z)) {
    trail.use(t.demo ? "demo" : "live");
    trail.add(pl.x, pl.z);
    const pos = { x: pl.x, z: pl.z, heading: pl.heading || 0, speed: tr.speed };
    bigMap.update(pos);
    miniMap.update(pos);
  }

  // Caminhão
  $("t-name").textContent = [tr.make, tr.model].filter(Boolean).join(" ") || "--";
  $("t-odo").textContent = `${Math.round(distOf(tr.odometer, imp)).toLocaleString("pt-BR")} ${imp ? "mi" : "km"}`;
  const fuelPct = tr.fuelCapacity ? (tr.fuel / tr.fuelCapacity) * 100 : 0;
  $("t-fuel").textContent = imp ? `${Math.round(tr.fuel * 0.264172)} gal` : `${Math.round(tr.fuel)} L`;
  $("t-fuel-bar").style.width = fuelPct + "%";
  $("t-fuel-bar").style.background = fuelPct < 15 ? "var(--red)" : fuelPct < 30 ? "var(--amber)" : "var(--green)";
  const cons = tr.fuelAverageConsumption || 0; // litros por km
  if (cons > 0) {
    $("t-cons").textContent = imp ? `${(1 / (cons * 0.264172 / 0.621371)).toFixed(1)} mpg` : `${(cons * 100).toFixed(1)} L/100km`;
    $("t-range").textContent = `autonomia ≈ ${fmtDist((tr.fuel / cons) * 1000, imp)}`;
  } else {
    $("t-cons").textContent = "--";
    $("t-range").textContent = "";
  }
  const temp = (c) => (imp ? `${Math.round(c * 9 / 5 + 32)} °F` : `${Math.round(c)} °C`);
  $("t-oil").textContent = tr.oilTemperature ? temp(tr.oilTemperature) : "--";
  $("t-water").textContent = tr.waterTemperature ? temp(tr.waterTemperature) : "--";
  $("t-batt").textContent = tr.batteryVoltage ? `${tr.batteryVoltage.toFixed(1)} V` : "--";
  $("t-air").textContent = tr.airPressure ? `${Math.round(tr.airPressure)} psi` : "--";
  const wear = [
    ["Motor", tr.wearEngine], ["Câmbio", tr.wearTransmission], ["Cabine", tr.wearCabin],
    ["Chassi", tr.wearChassis], ["Rodas", tr.wearWheels],
  ];
  $("t-wear").innerHTML = wear
    .map(([n, v]) => {
      const pct = Math.round((v || 0) * 100);
      const color = pct >= 20 ? "var(--red)" : pct >= 8 ? "var(--amber)" : "var(--text)";
      return `<div><div class="w-name">${n}</div><div class="w-val" style="color:${color}">${pct}%</div></div>`;
    })
    .join("");
  const trl = t.trailer || {};
  $("j-from").textContent = hasJob ? `${job.sourceCity} (${job.sourceCompany})` : "--";
  $("j-to").textContent = hasJob ? `${job.destinationCity} (${job.destinationCompany})` : "--";
  $("j-cargo").textContent = trl.attached ? trl.name || "Carga" : "Sem reboque";
  $("j-mass").textContent = trl.mass ? (imp ? `${Math.round(trl.mass * 2.20462).toLocaleString("pt-BR")} lb` : `${(trl.mass / 1000).toFixed(1)} t`) : "--";
  $("j-income").textContent = hasJob ? fmtMoney(job.income) : "--";
}

// ---------- Busca da telemetria ----------
const REASONS = {
  "sem-jogo": "Abra o ATS com o plugin central_ats_plugin.dll instalado.",
  "sem-servidor-telemetria": "Servidor de telemetria não encontrado. Abra o Ets2Telemetry.exe e o ATS.",
  "jogo-desconectado": "Servidor de telemetria aberto, mas o ATS ainda não está rodando (ou o plugin não foi instalado).",
};

let lastShownT = null; // última telemetria mostrada (para redesenhar quando muda a moeda)

function showTelemetry(t) {
  // sem jogo (ou demonstração ligada nos Ajustes): usa dados simulados
  if (settings.demo || t.connected === false) t = { ...demoTelemetry(), reason: t.reason };
  const isDemo = !!t.demo;
  lastShownT = t;
  gameKindNow = (t.game && t.game.gameName) || "";
  updateMoneyLabel();
  $("demo-banner").hidden = !isDemo;
  // trocou de jogo (ATS <-> ETS2): carrega o mapa da Central desse jogo ali mesmo, sem recarregar a
  // página (a tela da cabine não grava preferências: recarregar lá ficava num laço e ela não desenhava)
  if (!isDemo && t.game && (t.game.gameName === "ATS" || t.game.gameName === "ETS2")) {
    const g = t.game.gameName === "ETS2" ? "ets2" : "ats";
    if (store.get("mapGame", "ats") !== g) store.set("mapGame", g);
    if (mapGameKind() !== g) {
      MapGameKind = g;
      GameMap.load().then(() => (bigMap.draw(), miniMap.draw()));
      Places.load().then(() => (bigMap.draw(), miniMap.draw()));
      // o seletor do mapa segue o jogo que está sendo jogado (dá para trocar na mão para gerar o outro)
      const sel = $("map-gen-game");
      if (sel) sel.value = g;
    }
  }
  $("demo-reason").textContent = settings.demo ? "Ligado nos Ajustes." : REASONS[t.reason] || "";
  $("conn-dot").className = "sig " + (isDemo ? "" : "live");
  $("set-status").textContent = isDemo
    ? "demonstração · " + (settings.demo ? "forçado nos ajustes" : REASONS[t.reason] || "")
    : `conectado ao ${t.game.gameName || "jogo"}${t.game.paused ? " (pausado)" : ""}`;
  render(t);
  applyTheme(t);
  telemetryListeners.forEach((fn) => fn(t));
}
const telemetryListeners = [];

// No app (CentralATS.exe) a telemetria chega pelo plugin; no tablet/celular pelo Wi-Fi, pelo próprio app (/api/telemetry)
let lastNative = { connected: false, reason: "sem-jogo" };
Native.listen("telemetry", (m) => (lastNative = m.data));
function tickNative() {
  showTelemetry(lastNative);
  setTimeout(tickNative, settings.rate);
}

async function poll() {
  try {
    const r = await fetch("/api/telemetry" + (settings.demo ? "?demo=1" : ""), { cache: "no-store" });
    showTelemetry(await r.json());
  } catch {
    $("conn-dot").className = "sig off";
    $("set-status").textContent = "sem conexão com a Central de Cabine (o app está aberto no PC?)";
  }
  setTimeout(poll, settings.rate);
}

// media.js carrega depois deste arquivo
window.addEventListener("DOMContentLoaded", () => {
  const fromHash = location.hash.slice(1);
  if (fromHash) history.replaceState(null, "", location.pathname);
  const first = settings.startView === "last" ? store.get("view", "home") : settings.startView;
  show(document.getElementById("view-" + fromHash) ? fromHash : first);
  if (Native.on) tickNative(); else poll();
  // mapa do jogo (estradas e rota); sem o arquivo, fica o mapa simples com o rastro
  GameMap.load().then((ok) => {
    if (!ok) return;
    $("set-status").title = `mapa: ${GameMap.lines.length} estradas, ${GameMap.cities.length} cidades`;
    bigMap.draw();
    miniMap.draw();
  });
});
// a rota só faz sentido com dados reais do jogo (a demonstração tem posições inventadas)
telemetryListeners.push((t) => !t.demo && GameMap.updateRoute(t));
