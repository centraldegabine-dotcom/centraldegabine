// Central ATS - nota de direção econômica, paradas à frente, cartões da tela inicial,
// gráficos de ganhos e comando de voz.
"use strict";

// ---------- Nota de direção econômica ----------
// Durante a entrega conta: tempo em giro alto acelerando, tempo acima do limite, freadas fortes
// e tempo parado com o motor ligado. A nota começa em 100 e cai com cada coisa (cada uma tem teto).
function ecoTrack(t) {
  const c = Trip.cur;
  if (CABIN || !c || t.demo || (t.game && t.game.paused)) return;
  const tr = t.truck || {}, nav = t.navigation || {};
  const imp = imperial(t);
  const e = c.eco || (c.eco = { drive: 0, high: 0, over: 0, idle: 0, harsh: 0, braking: false });
  const now = Date.now();
  const dt = Math.min(2, (now - (ecoTrack.last || now)) / 1000);
  ecoTrack.last = now;
  const kmh = Math.abs(tr.speed || 0);
  if (kmh > 3) {
    e.drive += dt;
    if (tr.engineRpmMax && tr.engineRpm > tr.engineRpmMax * 0.78 && (tr.throttle || 0) > 0.3) e.high += dt;
    if (isOver(nav.speedLimit, tr.speed, imp)) e.over += dt;
    const hard = (tr.brake || 0) > 0.75 && kmh > 40;
    if (hard && !e.braking) e.harsh++;
    e.braking = hard;
  } else if (tr.engineOn) {
    e.idle += dt;
  }
}

function ecoScore(e) {
  if (!e || e.drive < 60) return { score: null, tip: "Dirija um pouco para ver a nota" };
  const parts = [
    [Math.min(30, (e.high / e.drive) * 150), "Troque de marcha antes: o motor fica muito tempo em giro alto"],
    [Math.min(30, (e.over / e.drive) * 120), "Segure a velocidade: acima do limite gasta mais e dá multa"],
    [Math.min(25, e.harsh * 2.5), "Freie com antecedência: use o freio motor e o retarder"],
    [Math.min(10, (e.idle / (e.drive + e.idle)) * 40), "Desligue o motor quando ficar muito tempo parado"],
  ];
  const score = Math.round(Math.max(0, 100 - parts.reduce((a, [p]) => a + p, 0)));
  const worst = parts.reduce((a, b) => (b[0] > a[0] ? b : a));
  return { score, tip: worst[0] < 3 ? "Ótima direção, continue assim" : worst[1] };
}

// ---------- Paradas à frente ----------
function stopsAhead(t) {
  const pl = t.truck && t.truck.placement;
  if (typeof Places === "undefined" || !Places.ready || !pl || t.demo) return null;
  const truck = truckPos(t);
  return {
    gas: Places.ahead("gas", truck, 1)[0], park: Places.ahead("park", truck, 1)[0],
    service: Places.ahead("service", truck, 1)[0], weigh: Places.ahead("weigh", truck, 1)[0], truck,
  };
}

function stopRows(s, imp, kinds) {
  if (!s) return '<div class="tc-detail">Abra o jogo para ver as paradas</div>';
  const rows = kinds.map((k) => {
    const p = s[k], info = PLACE_KINDS[k];
    return `<div><i style="background:${info.color}">${info.icon}</i><span>${info.name}</span><b>${p ? fmtDist(p.dist, imp) : "--"}</b></div>`;
  });
  return rows.join("");
}

// ---------- Tela inicial personalizável ----------
const HOME_CARDS = { media: "mini-player", info: null, trip: "trip-card", stops: "stops-card", eco: "eco-card" };
function applyHomeCards() {
  const side = document.querySelector(".dash-side");
  const info = document.querySelector(".dash-side .info-card");
  const el = (k) => (k === "info" ? info : $(HOME_CARDS[k]));
  for (const k of Object.keys(HOME_CARDS)) el(k).hidden = true;
  const a = el(settings.home1), b = el(settings.home2 === settings.home1 ? (settings.home1 === "info" ? "media" : "info") : settings.home2);
  a.hidden = b.hidden = false;
  side.prepend(b);
  side.prepend(a);
  // os atalhos redondos ficam sempre em cima
  const quick = side.querySelector(".quick-row");
  if (quick) side.prepend(quick);
  document.documentElement.classList.toggle("aa-home-off", !settings.aaHome);
}
for (const [id, key] of [["set-home1", "home1"], ["set-home2", "home2"]]) {
  $(id).value = settings[key];
  $(id).onchange = (e) => {
    settings[key] = e.target.value;
    store.set(key, settings[key]);
    applyHomeCards();
    mirror("home", { home1: settings.home1, home2: settings.home2, aaHome: settings.aaHome });
  };
}
$("set-aa-home").checked = settings.aaHome;
$("set-aa-home").onchange = (e) => {
  settings.aaHome = e.target.checked;
  store.set("aaHome", settings.aaHome);
  applyHomeCards();
  mirror("home", { home1: settings.home1, home2: settings.home2, aaHome: settings.aaHome });
};
Native.listen("mirror", (m) => {
  if (!CABIN) return;
  try {
    const d = JSON.parse(m.json);
    if (d.kind === "home") { Object.assign(settings, d); applyHomeCards(); }
  } catch {}
});
applyHomeCards();

function renderHomeCards(t) {
  const imp = imperial(t);
  const shown = (id) => !$(id).hidden;
  if (shown("trip-card")) {
    const c = tripCalc(t);
    $("hc-fuel").textContent = !c.hasJob || c.remainKm <= 0 ? (c.rangeKm ? fmtDist(c.rangeKm * 1000, imp) : "--") : c.fuelOk ? "Dá para chegar" : "Abasteça antes";
    $("hc-fuel").classList.toggle("bad", c.hasJob && !c.fuelOk);
    $("hc-rest").textContent = c.rest > 0 ? fmtDuration(c.rest) + (c.restFirst ? " · antes de chegar" : "") : "--";
    $("hc-due").textContent = c.margin === null ? "--" : c.margin >= 0 ? "No prazo" : "Atrasa " + fmtDuration(-c.margin);
    $("hc-due").classList.toggle("bad", c.margin !== null && c.margin < 0);
  }
  if (shown("stops-card")) $("hc-stops").innerHTML = stopRows(stopsAhead(t), imp, ["gas", "park", "service"]);
  if (shown("eco-card")) {
    const r = ecoScore(Trip.cur && Trip.cur.eco);
    $("hc-eco").textContent = r.score == null ? "--" : r.score;
    $("hc-eco-tip").textContent = r.tip;
  }
}

// ---------- Tela Viagem: paradas, nota e sugestão de posto ----------
function renderTripExtras(t) {
  const imp = imperial(t);
  const s = stopsAhead(t);
  $("tp-stops").innerHTML = stopRows(s, imp, ["gas", "park", "service", "weigh"]);
  const r = ecoScore(Trip.cur && Trip.cur.eco);
  $("tp-eco").textContent = r.score == null ? "--" : `${r.score}/100`;
  $("tp-eco-tip").textContent = r.tip;
  // combustível não dá: qual posto (o último antes de secar) e onde dormir, se precisar
  const c = tripCalc(t);
  if (s && c.hasJob && !c.fuelOk && c.rangeKm > 0) {
    const st = Places.lastBefore("gas", s.truck, c.rangeKm * 900);
    if (st) $("tp-fuel-detail").textContent = `Abasteça no posto daqui a ${fmtDist(st.dist, imp)} (autonomia ${fmtDist(c.rangeKm * 1000, imp)})`;
  }
  if (s && c.restFirst && c.eta > 0) {
    const pk = Places.lastBefore("park", s.truck, c.remainKm * 1000 * (c.rest / c.eta));
    if (pk) $("tp-rest-detail").textContent = `Dá para dormir no estacionamento daqui a ${fmtDist(pk.dist, imp)}`;
  }
}

// ---------- Gráficos de ganhos ----------
let chartRange = "day";
document.querySelectorAll("#chart-tabs button").forEach((b) =>
  b.addEventListener("click", () => {
    chartRange = b.dataset.r;
    document.querySelectorAll("#chart-tabs button").forEach((x) => x.classList.toggle("on", x === b));
    renderChart();
  }));

function renderChart() {
  const cv = $("hist-canvas");
  const w = cv.clientWidth;
  if (!w) return;
  const dpr = window.devicePixelRatio || 1, h = 150;
  cv.width = Math.round(w * dpr);
  cv.height = Math.round(h * dpr);
  const ctx = cv.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  // baldes: últimos 14 dias ou últimas 10 semanas (pela data real em que terminou a entrega)
  const n = chartRange === "day" ? 14 : 10;
  const DAY = 86400000;
  const today = new Date(); today.setHours(0, 0, 0, 0);
  const startOf = (i) => chartRange === "day" ? today.getTime() - (n - 1 - i) * DAY
    : today.getTime() - ((today.getDay() + 6) % 7) * DAY - (n - 1 - i) * 7 * DAY;
  const span = chartRange === "day" ? DAY : 7 * DAY;
  const sums = new Array(n).fill(0);
  for (const r of Trip.history) {
    if (!r.delivered) continue;
    for (let i = 0; i < n; i++) if (r.date >= startOf(i) && r.date < startOf(i) + span) sums[i] += r.income || 0;
  }
  const max = Math.max(1, ...sums);
  const css = getComputedStyle(document.documentElement);
  const accent = css.getPropertyValue("--accent").trim() || "#1a73e8";
  const muted = css.getPropertyValue("--muted").trim() || "#999";
  const bw = (w - 16) / n;
  ctx.font = "11px system-ui";
  ctx.textAlign = "center";
  for (let i = 0; i < n; i++) {
    const bh = (sums[i] / max) * (h - 40);
    const x = 8 + i * bw;
    ctx.fillStyle = sums[i] ? accent : css.getPropertyValue("--surface-3").trim();
    ctx.beginPath();
    ctx.roundRect(x + bw * 0.15, h - 20 - Math.max(2, bh), bw * 0.7, Math.max(2, bh), 4);
    ctx.fill();
    const d = new Date(startOf(i));
    ctx.fillStyle = muted;
    ctx.fillText(chartRange === "day" ? String(d.getDate()) : `${d.getDate()}/${d.getMonth() + 1}`, x + bw / 2, h - 6);
    if (sums[i] && sums[i] === max) ctx.fillText(fmtMoney(sums[i]), x + bw / 2, h - 26 - bh);
  }
  // as entregas que mais pagaram
  const best = Trip.history.filter((r) => r.delivered).sort((a, b) => b.income - a.income).slice(0, 3);
  const imp = imperial(lastTelemetry);
  $("hist-best").innerHTML = best.length ? "<b>Entregas que mais pagaram</b>" + best.map((r) =>
    `<div><span>${escapeText(r.from)} → ${escapeText(r.to)} · ${fmtDist(r.km * 1000, imp)}</span><b>${fmtMoney(r.income)}</b></div>`).join("") : "";
}
function escapeText(s) {
  const d = document.createElement("div");
  d.textContent = s || "";
  return d.innerHTML;
}
// o histórico redesenha junto com o gráfico
const _renderHistory = renderHistory;
renderHistory = function () {
  _renderHistory();
  requestAnimationFrame(renderChart);
};

// ---------- Comando de voz ----------
// Toque no microfone: o Windows escuta uma frase e a Central responde (ou faz)
$("btn-voice").onclick = () => {
  if (!Native.on || !settings.voiceCmd) return speakSummary();
  Native.send("voiceListen");
};
function answer(text) {
  showHeadsUp({ icon: "🎙️", color: "#1a73e8", title: "Assistente", body: text });
  Voice.say(text, { force: true });
}
const VOICE_VIEWS = { map: "map", spotify: "spotify", youtube: "youtube", radio: "radio", drive: "drive", trip: "trip", home: "home", aa: "aa" };
Native.listen("voiceCmd", (m) => {
  if (CABIN) return;
  const btn = $("btn-voice");
  if (m.state === "ouvindo") {
    btn.classList.add("listening");
    beep(880, 60, 0.05);
    showHeadsUp({ icon: "🎙️", color: "#1a73e8", title: "Pode falar…", body: "\"quanto falta\", \"próximo posto\", \"próxima música\", \"abrir o mapa\"…" });
    return;
  }
  btn.classList.remove("listening");
  if (m.state === "nada") return answer("Não entendi. Tente de novo, por exemplo: quanto falta?");
  if (m.state === "erro") return showHeadsUp({ icon: "🎙️", color: "#d93025", title: "Comando de voz", body: m.detail || "Não deu para ouvir" });
  runVoiceCommand(m.cmd);
});

function runVoiceCommand(cmd) {
  const t = lastTelemetry || {};
  const imp = imperial(t);
  const job = t.job || {}, nav = t.navigation || {}, tr = t.truck || {};
  const c = tripCalc(t);
  if (VOICE_VIEWS[cmd]) return show(VOICE_VIEWS[cmd]);
  switch (cmd) {
    case "next": return Native.send("media", { action: "next" });
    case "prev": return Native.send("media", { action: "previous" });
    case "pause": case "play": return Native.send("media", { action: "playpause" });
    case "whatsapp": openAaApp("com.whatsapp"); return show("aa");
    case "summary": return speakSummary();
    case "falta":
      if (!c.hasJob || !(nav.estimatedDistance > 0)) return answer("Você está sem entrega no momento.");
      return answer(`Faltam ${distSpoken(nav.estimatedDistance, imp)} para ${job.destinationCity}${c.eta > 0 ? `, chegada em ${durationSpoken(c.eta)}` : ""}.`);
    case "gas": case "park": {
      const s = stopsAhead(t);
      const p = s && s[cmd];
      const what = cmd === "gas" ? "posto" : "estacionamento para descansar";
      if (!p) return answer(`Não achei ${cmd === "gas" ? "um posto" : "um estacionamento"} à frente.`);
      return answer(`Próximo ${what} daqui a ${distSpoken(p.dist, imp)}${p.onRoute ? ", na sua rota" : ""}.`);
    }
    case "fuel": {
      const pct = tr.fuelCapacity ? Math.round((tr.fuel / tr.fuelCapacity) * 100) : 0;
      let text = `Tanque com ${pct} por cento, autonomia de ${distSpoken(c.rangeKm * 1000, imp)}.`;
      if (c.hasJob && c.remainKm > 0) {
        if (c.fuelOk) text += " Dá para chegar ao destino.";
        else {
          const st = typeof Places !== "undefined" && tr.placement && Places.lastBefore("gas", truckPos(t), c.rangeKm * 900);
          text += st ? ` Não dá para chegar: abasteça no posto daqui a ${distSpoken(st.dist, imp)}.` : " Não dá para chegar ao destino, abasteça antes.";
        }
      }
      return answer(text);
    }
    case "rest":
      if (!(c.rest > 0)) return answer("Você precisa descansar agora.");
      return answer(`Descanso em ${durationSpoken(c.rest)}.${c.restFirst ? " Vai precisar dormir antes de chegar." : ""}`);
    case "due":
      if (c.margin === null) return answer(c.hasJob ? "Essa entrega não tem horário." : "Você está sem entrega no momento.");
      return answer(c.margin >= 0 ? `Você chega no prazo, com ${durationSpoken(c.margin)} de folga.` : `Nesse ritmo você atrasa ${durationSpoken(-c.margin)}.`);
    case "eco": {
      const r = ecoScore(Trip.cur && Trip.cur.eco);
      return answer(r.score == null ? r.tip : `Sua nota nesta entrega é ${r.score}. ${r.tip}.`);
    }
    case "limit":
      return answer(nav.speedLimit > 0 ? `O limite aqui é ${speedOf(nav.speedLimit, imp)} ${imp ? "milhas por hora" : "quilômetros por hora"}.` : "Não sei o limite desta via.");
  }
}

// ---------- Atualização ----------
telemetryListeners.push((t) => {
  ecoTrack(t);
  if (currentView === "home") renderHomeCards(t);
  if (viewOn("trip") || viewOn("cons")) renderTripExtras(t);
});
window.addEventListener("resize", () => viewOn("trip") && renderChart());
