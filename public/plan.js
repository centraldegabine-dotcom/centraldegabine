// Central ATS - plano de viagem (onde abastecer e dormir), diesel mais barato por estado,
// volume pela velocidade, brilho automático da cabine, recordes, conquistas e ficha por caminhão.
"use strict";

Object.assign(settings, {
  speedVol: store.get("speedVol", false),
  autoBright: store.get("autoBright", true),
});
$("set-speed-vol").checked = settings.speedVol;
$("set-speed-vol").onchange = (e) => {
  settings.speedVol = e.target.checked;
  store.set("speedVol", settings.speedVol);
  if (!settings.speedVol) {
    lastVol = 1;
    if (typeof Radio !== "undefined") { Radio.speed = 1; Radio.volume(); }
    Native.send("speedVolume", { level: 1 });
  }
};
$("set-auto-bright").checked = settings.autoBright;
$("set-auto-bright").onchange = (e) => {
  settings.autoBright = e.target.checked;
  store.set("autoBright", settings.autoBright);
  sendLook();
};

// ---------- Estados e preço do diesel ----------
const States = { list: [], cities: [], ready: false };
fetchMapJson("mapa/locais.json").then((d) => {
  if (!d) return;
  States.list = (d.states || []).map(([name, code, price]) => ({ name, code, price }));
  const c = d.cities || [];
  for (let i = 0; i < c.length; i += 3) States.cities.push({ x: c[i], z: c[i + 1], s: c[i + 2] });
  States.ready = States.list.length > 0;
}).catch(() => {});
// estado de um ponto do mapa: o da cidade mais perto
function stateAt(x, z) {
  let best = null, bd = Infinity;
  for (const c of States.cities) {
    const d = (c.x - x) ** 2 + (c.z - z) ** 2;
    if (d < bd) { bd = d; best = c; }
  }
  return best ? States.list[best.s] : null;
}
const stateCache = new Map();
function stateOfPlace(p) {
  const k = p.x + "," + p.z;
  if (!stateCache.has(k)) stateCache.set(k, stateAt(p.x, p.z));
  return stateCache.get(k);
}

// ---------- Plano de viagem ----------
// Simula a viagem pela rota: abastece antes de chegar na reserva (12% do tanque), escolhendo o
// posto mais barato entre os que dá para alcançar; dorme no último estacionamento (ou posto)
// antes de acabar o tempo de descanso. Depois de dormir, o jogo dá outras ~11 h de direção.
const REST_CYCLE_MIN = 660;
let plan = null, planAt = 0, planKey = "", planAnnounced = "";

// destino escolhido à mão (sem carga): só a cidade
let planDest = store.get("planDest", "");
const isManualRoute = () => !!(GameMap.route && String(GameMap.route.key).startsWith("manual|"));

// quanto falta pela rota do mapa, em km do jogo (o mapa é ~1:19; Places.k converte)
function routeRemainKm() {
  const r = GameMap.route, p = r && r.pts;
  if (!p || p.length < 4) return 0;
  let d = 0;
  for (let i = Math.max(1, (r.progress || 0) + 1); i < p.length / 2; i++) d += Math.hypot(p[i * 2] - p[i * 2 - 2], p[i * 2 + 1] - p[i * 2 - 1]);
  return (d * (Places.k || 19)) / 1000;
}

function buildPlan(t) {
  const tr = t.truck || {}, c = tripCalc(t);
  if (typeof Places === "undefined" || !Places.ready || !tr.placement || !GameMap.route || !GameMap.route.pts) return null;
  const manual = !c.hasJob && isManualRoute();
  if (!c.hasJob && !manual) return null;
  // com carga: a distância e o tempo do GPS do jogo; sem carga (ou sem rota no GPS do jogo): pela rota do mapa,
  // a uns 75 km/h de média
  if (manual || !(c.remainKm > 0)) {
    c.remainKm = routeRemainKm();
    c.eta = (c.remainKm / 75) * 60;
  }
  if (!(c.remainKm > 0)) return null;
  const truck = truckPos(t);
  const cons = c.cons > 0 ? c.cons : 0.35; // litros por km
  const cap = tr.fuelCapacity || 500;
  const kmPerMin = c.eta > 0 ? c.remainKm / c.eta : 1.3;
  const gas = Places.ahead("gas", truck, 400).map((p) => ({ ...p, km: p.dist / 1000 }));
  const beds = [...Places.ahead("park", truck, 400), ...gas.map((g) => ({ ...g, dist: g.km * 1000 }))]
    .map((p) => ({ ...p, km: p.dist / 1000 })).sort((a, b) => a.km - b.km);
  const stops = [];
  let pos = 0, fuel = tr.fuel || 0, rest = c.rest > 0 ? c.rest : REST_CYCLE_MIN, drove = 0;
  for (let guard = 0; guard < 25; guard++) {
    const fuelReach = pos + Math.max(0, fuel - cap * 0.12) / cons;
    const sleepAt = pos + rest * kmPerMin;
    if (Math.min(fuelReach, sleepAt) >= c.remainKm) break;
    if (sleepAt <= fuelReach) {
      let bed = beds.filter((b) => b.km > pos + 1 && b.km <= sleepAt).pop();
      // tanque abaixo de 70% lá: prefere dormir num posto do fim do trecho e já abastecer
      const truckStop = gas.filter((g) => g.km > pos + (sleepAt - pos) * 0.7 && g.km <= sleepAt).pop();
      if (truckStop && fuel - (truckStop.km - pos) * cons < cap * 0.7) bed = truckStop;
      const at = bed ? bed.km : sleepAt;
      fuel -= (at - pos) * cons;
      drove += (at - pos) / kmPerMin;
      const refuel = bed && bed.kind === "gas" && fuel < cap * 0.7;
      stops.push({ kind: "sleep", km: at, place: bed, driveMin: drove, refuel, state: bed ? stateOfPlace(bed) : null, liters: refuel ? cap - fuel : 0 });
      if (refuel) fuel = cap;
      pos = at;
      rest = REST_CYCLE_MIN;
    } else {
      // posto mais barato entre os que ficam na segunda metade do que o tanque alcança
      const reach = gas.filter((g) => g.km > pos + (fuelReach - pos) * 0.4 && g.km <= fuelReach);
      if (!reach.length) {
        const any = gas.filter((g) => g.km > pos + 1 && g.km <= fuelReach).pop();
        if (!any) { stops.push({ kind: "nofuel", km: fuelReach, driveMin: drove + (fuelReach - pos) / kmPerMin }); break; }
        reach.push(any);
      }
      const priced = reach.map((g) => ({ g, price: (stateOfPlace(g) || {}).price || 99 }));
      const minP = Math.min(...priced.map((x) => x.price));
      const pick = priced.filter((x) => x.price <= minP * 1.005).pop().g;
      const st = stateOfPlace(pick);
      drove += (pick.km - pos) / kmPerMin;
      rest -= (pick.km - pos) / kmPerMin;
      fuel -= (pick.km - pos) * cons;
      const liters = cap - fuel;
      stops.push({ kind: "fuel", km: pick.km, place: pick, state: st, liters, driveMin: drove,
        cheap: priced.length > 1 && Math.max(...priced.map((x) => x.price)) > minP * 1.03 });
      fuel = cap;
      pos = pick.km;
    }
  }
  return { stops, remainKm: c.remainKm, eta: c.eta, manual,
    from: manual ? "Aqui" : (t.job || {}).sourceCity, to: manual ? GameMap.manualDest.name : (t.job || {}).destinationCity, sleeps: stops.filter((s) => s.kind === "sleep").length,
    fuels: stops.filter((s) => s.kind === "fuel").length, at: Date.now() };
}

function renderPlan(t) {
  const imp = imperial(t);
  const job = t.job || {};
  // com carga, o destino é o da entrega: a escolha de destino some
  $("plan-dest-box").hidden = !!job.destinationCity;
  $("plan-clear").hidden = !planDest;
  if (!plan) {
    const why = !GameMap.ready || (typeof Places !== "undefined" && !Places.ready) ? "Carregando o mapa…"
      : GameMap.route && !GameMap.route.pts ? "Não achei um caminho até o destino no mapa"
      : job.destinationCity || planDest ? "Montando o plano…" : "Aceite uma carga ou escolha um destino para montar o plano da viagem";
    $("plan-head").textContent = why;
    $("plan-list").innerHTML = "";
    $("plan-map").hidden = true;
    return;
  }
  const parts = [];
  if (plan.fuels) parts.push(`${plan.fuels} abastecimento${plan.fuels > 1 ? "s" : ""}`);
  if (plan.sleeps) parts.push(`${plan.sleeps} parada${plan.sleeps > 1 ? "s" : ""} para dormir`);
  $("plan-head").innerHTML = `<b>${escapeText(plan.from || "")} → ${escapeText(plan.to || "")}</b> · ${fmtDist(plan.remainKm * 1000, imp)} · ` +
    (parts.length ? parts.join(" e ") : "sem paradas: dá para ir direto");
  drawPlanMap(t);
  const here = stateAt(t.truck.placement.x, t.truck.placement.z);
  const rows = plan.stops.map((s) => {
    const when = `depois de ${fmtDuration(s.driveMin)} dirigindo`;
    if (s.kind === "fuel") {
      const vs = here && s.state && here.code !== s.state.code ? ` · ${Math.round((s.state.price / here.price - 1) * 100)}% vs ${here.code}` : "";
      return `<div class="plan-item fuel"><i>⛽</i><div><b>Abastecer daqui a ${fmtDist(s.km * 1000, imp)}</b>
        <span>${s.state ? s.state.name : ""}${vs}${s.cheap ? " · o mais barato do trecho" : ""} · ${when} · ~${imp ? Math.round(s.liters * 0.264172) + " gal" : Math.round(s.liters) + " L"}</span></div></div>`;
    }
    if (s.kind === "sleep") {
      return `<div class="plan-item sleep"><i>🛏</i><div><b>${s.refuel ? "Dormir e abastecer" : "Dormir"} daqui a ${fmtDist(s.km * 1000, imp)}</b>
        <span>${s.place ? (s.place.kind === "gas" ? "posto com estacionamento" : "estacionamento") : "não achei estacionamento antes: pare onde der"} · ${when}</span></div></div>`;
    }
    return `<div class="plan-item bad"><i>⚠️</i><div><b>Sem posto na rota antes de ${fmtDist(s.km * 1000, imp)}</b><span>Abasteça assim que puder</span></div></div>`;
  });
  rows.push(`<div class="plan-item end"><i>🏁</i><div><b>Chegada em ${escapeText(plan.to || "")}</b><span>${fmtDist(plan.remainKm * 1000, imp)} · ${fmtDuration(plan.eta)} dirigindo${plan.sleeps ? " (mais o tempo dormindo)" : ""}</span></div></div>`);
  $("plan-list").innerHTML = rows.join("");
}

// marcas das paradas planejadas no mapa (um anel em volta do ícone)
const _placesDraw = Places.draw.bind(Places);
Places.draw = function (view, a, cy) {
  _placesDraw(view, a, cy);
  if (!plan || view.zoom < 0.004) return;
  const { ctx, w } = view;
  const cos = Math.cos(a), sin = Math.sin(a);
  for (const s of plan.stops) {
    if (!s.place) continue;
    const dx = (s.place.x - view.center[0]) * view.zoom, dz = (s.place.z - view.center[1]) * view.zoom;
    const sx = w / 2 + dx * cos - dz * sin, sy = cy + dx * sin + dz * cos;
    ctx.lineWidth = 4;
    ctx.strokeStyle = s.kind === "fuel" ? "#e8710a" : "#7e57c2";
    ctx.beginPath();
    ctx.arc(sx, sy, 17, 0, Math.PI * 2);
    ctx.stroke();
  }
};

function updatePlan(t) {
  if (t.demo || (t.game && t.game.paused)) return;
  const key = jobKeyOf(t.job || {}) || (planDest && GameMap.manualDest ? "manual|" + planDest : "");
  const now = Date.now();
  if (key !== planKey) { plan = null; planKey = key; planAt = 0; }
  // sem plano ainda (a rota pode estar sendo calculada): tenta de novo logo
  if (!key || now - planAt < (plan ? 20000 : 3000)) return;
  planAt = now;
  plan = buildPlan(t);
  if (!plan || CABIN) return;
  // primeira vez nesta entrega: conta o plano
  if (planAnnounced !== key) {
    planAnnounced = key;
    const imp = imperial(t);
    const first = plan.stops[0];
    const parts = [];
    if (plan.fuels) parts.push(`${plan.fuels} abastecimento${plan.fuels > 1 ? "s" : ""}`);
    if (plan.sleeps) parts.push(`${plan.sleeps} parada${plan.sleeps > 1 ? "s" : ""} para dormir`);
    notify({ icon: "🗺️", color: "#1a73e8", title: "Plano da viagem pronto",
      body: parts.length ? parts.join(" e ") : "Dá para ir direto, sem paradas",
      speak: parts.length ? `Plano da viagem: ${parts.join(" e ")}.${first ? ` Primeira parada daqui a ${distSpoken(first.km * 1000, imp)}, para ${first.kind === "fuel" ? "abastecer" : "dormir"}.` : ""}` : "",
      actions: [{ label: "Ver plano", primary: true, run: () => { show("trip"); document.querySelector('#trip-tabs [data-tab="plan"]').click(); } }] });
  }
}

// ---------- Destino sem carga ----------
// A central principal escolhe; a tela da cabine recebe pelo espelho (ela também desenha a rota)
function setPlanDest(name) {
  const city = name && GameMap.ready ? GameMap.findCity(name) : null;
  planDest = city ? city.name : "";
  GameMap.manualDest = city;
  GameMap.route = null;
  plan = null;
  planAt = 0;
  store.set("planDest", planDest);
  mirror("planDest", { name: planDest });
  $("plan-dest").value = planDest;
  if (lastT) { GameMap.updateRoute(lastT); updatePlan(lastT); renderPlan(lastT); }
  return !!city;
}
let lastT = null;
$("plan-go").onclick = () => {
  const v = $("plan-dest").value.trim();
  if (!v) return;
  if (!setPlanDest(v)) $("plan-head").textContent = `Não achei a cidade "${v}" no mapa`;
};
$("plan-dest").onkeydown = (e) => { if (e.key === "Enter") $("plan-go").click(); };
$("plan-clear").onclick = () => setPlanDest("");
// a lista de cidades e o destino guardado só depois que o mapa carrega
(function waitMap() {
  if (!GameMap.ready) return setTimeout(waitMap, 1000);
  $("plan-cities").innerHTML = GameMap.cities.map((c) => `<option value="${escapeText(c.name)}">`).join("");
  if (planDest) GameMap.manualDest = GameMap.findCity(planDest);
  $("plan-dest").value = planDest;
  if (!CABIN && planDest) setInterval(() => mirror("planDest", { name: planDest }), 10000);
})();
Native.listen("mirror", (m) => {
  if (!CABIN) return;
  try {
    const d = JSON.parse(m.json);
    if (d.kind === "planDest" && d.name !== planDest) {
      planDest = d.name;
      GameMap.manualDest = planDest && GameMap.ready ? GameMap.findCity(planDest) : null;
      GameMap.route = null;
    }
  } catch {}
});

// ---------- Mapinha do plano: a rota inteira, com as paradas ----------
function routePointAtKm(km) {
  const r = GameMap.route, p = r.pts, k = (Places.k || 19) / 1000;
  let left = km / k;
  for (let i = Math.max(1, (r.progress || 0) + 1); i < p.length / 2; i++) {
    const seg = Math.hypot(p[i * 2] - p[i * 2 - 2], p[i * 2 + 1] - p[i * 2 - 1]);
    if (seg >= left) {
      const f = seg ? left / seg : 0;
      return { x: p[i * 2 - 2] + (p[i * 2] - p[i * 2 - 2]) * f, z: p[i * 2 - 1] + (p[i * 2 + 1] - p[i * 2 - 1]) * f };
    }
    left -= seg;
  }
  return { x: p[p.length - 2], z: p[p.length - 1] };
}

function drawPlanMap(t) {
  const cv = $("plan-map"), r = GameMap.route;
  if (!r || !r.pts || r.pts.length < 4) { cv.hidden = true; return; }
  cv.hidden = false;
  const dpr = window.devicePixelRatio || 1;
  const W = cv.clientWidth, H = cv.clientHeight;
  if (!W || !H) return;
  if (cv.width !== Math.round(W * dpr) || cv.height !== Math.round(H * dpr)) { cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr); }
  const ctx = cv.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, W, H);
  const p = r.pts, n = p.length / 2, from = Math.min(n - 1, r.progress || 0);
  // enquadra o que falta da rota (norte para cima: x leste, z sul)
  let x0 = Infinity, z0 = Infinity, x1 = -Infinity, z1 = -Infinity;
  for (let i = from; i < n; i++) {
    x0 = Math.min(x0, p[i * 2]); x1 = Math.max(x1, p[i * 2]);
    z0 = Math.min(z0, p[i * 2 + 1]); z1 = Math.max(z1, p[i * 2 + 1]);
  }
  const pad = 26, s = Math.min((W - pad * 2) / Math.max(1, x1 - x0), (H - pad * 2) / Math.max(1, z1 - z0));
  const ox = (W - (x1 - x0) * s) / 2, oz = (H - (z1 - z0) * s) / 2;
  const X = (x) => ox + (x - x0) * s, Z = (z) => oz + (z - z0) * s;
  const css = getComputedStyle(document.documentElement);
  ctx.lineJoin = ctx.lineCap = "round";
  ctx.strokeStyle = "#1a73e8";
  ctx.lineWidth = 5;
  ctx.beginPath();
  for (let i = from; i < n; i++) (i === from ? ctx.moveTo : ctx.lineTo).call(ctx, X(p[i * 2]), Z(p[i * 2 + 1]));
  ctx.stroke();
  const dot = (x, z, color, rad, label) => {
    ctx.fillStyle = color;
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 2.5;
    ctx.beginPath();
    ctx.arc(X(x), Z(z), rad, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
    if (!label) return;
    ctx.font = "600 12px system-ui, sans-serif";
    ctx.textAlign = "center";
    ctx.fillStyle = css.getPropertyValue("--text") || "#222";
    ctx.fillText(label, X(x), Z(z) - rad - 5);
  };
  // paradas: laranja = abastecer, roxo = dormir
  plan.stops.forEach((st) => {
    if (st.kind === "nofuel") return;
    const at = st.place || routePointAtKm(st.km);
    dot(at.x, at.z, st.kind === "fuel" ? "#e8710a" : "#7e57c2", 7, st.state ? st.state.code : "");
  });
  const pl = t.truck && t.truck.placement;
  if (pl) dot(pl.x, pl.z, "#1e8e3e", 7, "Você");
  dot(p[p.length - 2], p[p.length - 1], "#d93025", 8, plan.to || "");
}

// aviso de diesel: vai entrar num estado bem mais caro com o tanque pela metade
const fuelWarned = new Set();
function stateFuelWarn(t) {
  if (CABIN || t.demo || !States.ready || !plan || !t.truck || !t.truck.placement) return;
  const tr = t.truck;
  const tank = tr.fuelCapacity ? tr.fuel / tr.fuelCapacity : 1;
  const here = stateAt(tr.placement.x, tr.placement.z);
  const next = plan.stops.find((s) => s.kind === "fuel");
  if (!here || !next || !next.state || tank > 0.6) return;
  if (next.state.code !== here.code && next.state.price > here.price * 1.1) {
    const id = planKey + here.code + next.state.code;
    if (fuelWarned.has(id)) return;
    fuelWarned.add(id);
    const pct = Math.round((next.state.price / here.price - 1) * 100);
    notify({ icon: "⛽", color: "#e8710a", title: `Abasteça aqui em ${here.name}`, body: `Em ${next.state.name} o diesel é ${pct}% mais caro`,
      speak: `Dica: abasteça ainda em ${here.name}. Em ${next.state.name} o diesel é ${pct} por cento mais caro.` });
  }
}

// ---------- Volume pela velocidade e brilho automático ----------
let lastVol = 1;
function speedVolume(t) {
  if (CABIN || !settings.speedVol || !Native.on) return;
  const kmh = Math.abs((t.truck && t.truck.speed) || 0);
  // parado 70%, sobe até 100% a 80 km/h (50 mph); em passos de 5% para não mexer toda hora
  const level = Math.round(Math.min(1, 0.7 + (kmh / 80) * 0.3) * 20) / 20;
  if (Math.abs(level - lastVol) < 0.049) return;
  lastVol = level;
  // vale para a música da própria Central: as rádios aqui e o Spotify/Apple Music/YouTube (o app repassa)
  if (typeof Radio !== "undefined") { Radio.speed = level; Radio.volume(); }
  Native.send("speedVolume", { level });
}
function autoBright(t) {
  if (!CABIN) return;
  let dim = 1;
  if (settings.autoBright) {
    const m = minutesOf(t.game && t.game.time);
    if (m !== null) {
      const h = (m % 1440) / 60;
      // dia 100%; noite 55%; meia hora de transição no amanhecer (6h) e no anoitecer (19h)
      dim = h >= 6.5 && h < 19 ? 1 : h >= 19 && h < 19.5 ? 1 - (h - 19) * 0.9 : h >= 6 && h < 6.5 ? 0.55 + (h - 6) * 0.9 : 0.55;
    }
  }
  if (Math.abs(dim - nightDim) > 0.02) {
    nightDim = dim;
    applyCabinBright();
  }
}

// ---------- Recordes, conquistas e ficha por caminhão ----------
const BADGES = [
  ["first", "🚚", "Primeira entrega", (s) => s.count >= 1],
  ["ten", "🔟", "10 entregas", (s) => s.count >= 10],
  ["fifty", "🏅", "50 entregas", (s) => s.count >= 50],
  ["hundred", "🏆", "100 entregas", (s) => s.count >= 100],
  ["k1", "🛣️", "1.000 milhas rodadas", (s) => s.km >= 1609],
  ["k10", "🌎", "10.000 milhas rodadas", (s) => s.km >= 16093],
  ["long", "📏", "Entrega de mais de 1.000 milhas", (s) => s.longest >= 1609],
  ["rich", "💰", "Entrega de mais de $50.000", (s) => s.best >= 50000],
  ["eco", "🍃", "Nota econômica 90 ou mais", (s) => s.bestEco >= 90],
  ["clean5", "✨", "5 entregas seguidas sem dano", (s) => s.bestStreak >= 5],
  ["clean20", "💎", "20 entregas seguidas sem dano", (s) => s.bestStreak >= 20],
  ["nofine", "😇", "10 entregas seguidas sem multa", (s) => s.bestNoFine >= 10],
];
function stats() {
  const done = Trip.history.filter((r) => r.delivered).slice().reverse(); // mais antiga primeiro
  const s = { count: done.length, km: 0, income: 0, longest: 0, longestR: null, best: 0, bestR: null, bestEco: 0, bestEcoR: null,
    perMile: 0, perMileR: null, streak: 0, bestStreak: 0, noFine: 0, bestNoFine: 0, trucks: new Map() };
  for (const r of done) {
    s.km += r.km || 0;
    s.income += r.income || 0;
    if (r.km > s.longest) { s.longest = r.km; s.longestR = r; }
    if (r.income > s.best) { s.best = r.income; s.bestR = r; }
    if (r.eco != null && r.eco > s.bestEco) { s.bestEco = r.eco; s.bestEcoR = r; }
    if (r.km > 50 && r.income / r.km > s.perMile) { s.perMile = r.income / r.km; s.perMileR = r; }
    s.streak = (r.damage || 0) < 0.01 ? s.streak + 1 : 0;
    s.bestStreak = Math.max(s.bestStreak, s.streak);
    s.noFine = r.finesN ? 0 : s.noFine + 1;
    s.bestNoFine = Math.max(s.bestNoFine, s.noFine);
    const name = r.truck || "Caminhão sem nome (entregas antigas)";
    const tk = s.trucks.get(name) || { trips: 0, km: 0, fuel: 0, income: 0, eco: 0, ecoN: 0 };
    tk.trips++; tk.km += r.km || 0; tk.fuel += r.fuel || 0; tk.income += r.income || 0;
    if (r.eco != null) { tk.eco += r.eco; tk.ecoN++; }
    s.trucks.set(name, tk);
  }
  return s;
}
function renderRecords() {
  const s = stats();
  const imp = imperial(lastTelemetry);
  const route = (r) => (r ? `${escapeText(r.from)} → ${escapeText(r.to)}` : "");
  const cells = [
    [fmtDist(s.longest * 1000, imp), "entrega mais longa", route(s.longestR)],
    [fmtMoney(s.best), "entrega que mais pagou", route(s.bestR)],
    [s.bestEcoR ? `${s.bestEco}/100` : "--", "melhor nota econômica", route(s.bestEcoR)],
    [s.perMileR ? `${fmtMoney(imp ? s.perMile / 0.621371 : s.perMile)}/${imp ? "mi" : "km"}` : "--", "melhor ganho por distância", route(s.perMileR)],
    [String(s.streak), "entregas seguidas sem dano (agora)", `recorde: ${s.bestStreak}`],
    [String(s.noFine), "entregas seguidas sem multa (agora)", `recorde: ${s.bestNoFine}`],
  ];
  $("rec-grid").innerHTML = cells.map(([v, k, sub]) => `<div><b>${v}</b><span>${k}</span><small>${sub}</small></div>`).join("");
  const got = new Set(store.get("badges", []));
  $("badges").innerHTML = BADGES.map(([id, ico, name, test]) =>
    `<div class="badge-item ${test(s) || got.has(id) ? "on" : ""}"><i>${ico}</i><span>${name}</span></div>`).join("");
  const rows = [...s.trucks].sort((a, b) => b[1].km - a[1].km).map(([name, tk]) => {
    const cons = tk.km > 0 && tk.fuel > 0 ? (imp ? `${((tk.km * 0.621371) / (tk.fuel * 0.264172)).toFixed(1)} mpg` : `${((tk.fuel / tk.km) * 100).toFixed(1)} L/100`) : "--";
    return `<div><b>${escapeText(name)}</b><span>${tk.trips} entregas</span><span>${fmtDist(tk.km * 1000, imp)}</span><span>${cons}</span>` +
      `<span>${fmtMoney(tk.income)}</span><span>${tk.ecoN ? Math.round(tk.eco / tk.ecoN) + "/100" : "--"}</span></div>`;
  });
  $("truck-table").innerHTML = rows.length
    ? `<div class="tt-head"><b>Caminhão</b><span>Entregas</span><span>Rodado</span><span>Consumo</span><span>Ganhos</span><span>Nota</span></div>` + rows.join("")
    : '<p class="msg-empty">As entregas terminadas aparecem aqui.</p>';
}
// conquista nova ao terminar uma entrega: aviso
function checkBadges() {
  if (CABIN) return;
  const s = stats();
  const got = new Set(store.get("badges", []));
  for (const [id, ico, name, test] of BADGES) {
    if (got.has(id) || !test(s)) continue;
    got.add(id);
    notify({ icon: ico, color: "#f9ab00", title: "Conquista!", body: name, speak: `Conquista desbloqueada: ${name}!` });
  }
  store.set("badges", [...got]);
}
const _renderHistory2 = renderHistory;
renderHistory = function () {
  _renderHistory2();
  if (Trip.history.length !== checkBadges.seen) {
    // só depois da primeira vez (abrir a Central não anuncia as conquistas antigas de uma vez)
    if (checkBadges.seen !== undefined) checkBadges();
    else store.set("badges", [...new Set([...store.get("badges", []), ...BADGES.filter((b) => b[3](stats())).map((b) => b[0])])]);
    checkBadges.seen = Trip.history.length;
  }
  if (viewOn("trip")) renderRecords();
};
renderHistory();

// ---------- Atualização ----------
telemetryListeners.push((t) => {
  lastT = t;
  updatePlan(t);
  stateFuelWarn(t);
  speedVolume(t);
  autoBright(t);
  if (viewOn("trip")) {
    if ($("trip-plan").classList.contains("on")) renderPlan(t);
    if ($("trip-rec").classList.contains("on") && !renderRecords.shown) { renderRecords(); renderRecords.shown = true; }
  } else {
    renderRecords.shown = false;
  }
});
