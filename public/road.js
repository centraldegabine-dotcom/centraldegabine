// Central ATS - estrada: aviso de chuva, dicas de carga pesada/perigosa e de serra,
// rádios do estado onde o caminhão está e o diário de bordo de cada entrega.
"use strict";

// ---------- Chuva: o jogo não diz o tempo, mas o limpador ligado quer dizer pista molhada ----------
const R = { wipers: false, rainAt: 0, slopeSince: 0, slopeAt: 0, climbAt: 0, lastSpeed: 0, cargoTipKey: "" };

function roadTips(t) {
  if (CABIN || t.demo || (t.game && t.game.paused)) return;
  const tr = t.truck || {}, trl = t.trailer || {}, job = t.job || {};
  const now = Date.now();
  const kmh = Math.abs(tr.speed || 0);

  if (tr.wipersOn && !R.wipers && now - R.rainAt > 30 * 60000 && kmh > 20) {
    R.rainAt = now;
    notify({ icon: "🌧️", color: "#1a73e8", title: "Pista molhada", body: "Aumente a distância e freie mais cedo",
      speak: "Pista molhada. Aumente a distância do carro da frente e freie mais cedo." });
  }
  R.wipers = !!tr.wipersOn;

  // carga nova pesada ou perigosa: uma dica no começo
  const key = jobKeyOf(job);
  if (key && key !== R.cargoTipKey && trl.attached) {
    R.cargoTipKey = key;
    const name = (trl.name || "").toLowerCase();
    const danger = /explos|inflam|flammab|combust|fuel|gasol|diesel|propan|butan|\bgas\b|ácid|acid|químic|chemic|tóxic|toxic|radioat|oxig|cloro|chlor|amôn|ammon|pesticid/.test(name);
    const heavy = (trl.mass || 0) > 30000;
    if (danger || heavy) {
      const tons = Math.round((trl.mass || 0) / 1000);
      const tips = [];
      if (heavy) tips.push(`carga pesada, ${tons} toneladas: freie bem antes e reduza a marcha antes das subidas`);
      if (danger) tips.push("carga perigosa: evite batidas, o dano custa caro");
      notify({ icon: danger ? "☢️" : "🏋️", color: "#e37400", title: danger ? "Carga perigosa" : `Carga pesada: ${tons} t`,
        body: tips.join(" · "), speak: `Atenção, ${tips.join(". ")}.` });
    }
  }

  // serra: inclinação forte (mais de ~3,5°) por um tempo
  const pitch = Math.abs((tr.placement && tr.placement.pitch) || 0) * 360; // em graus
  const accel = kmh - R.lastSpeed;
  R.lastSpeed = kmh;
  const downhill = pitch > 3.5 && (tr.throttle || 0) < 0.15 && accel > 0 && kmh > 40;
  if (downhill) {
    if (!R.slopeSince) R.slopeSince = now;
    if (now - R.slopeSince > 12000 && now - R.slopeAt > 5 * 60000) {
      R.slopeAt = now;
      notify({ icon: "⛰️", color: "#795548", title: "Descida forte", body: "Use o freio motor e o retarder, poupe o freio",
        speak: "Descida forte. Use o freio motor e o retarder, e não deixe o freio esquentar." });
    }
  } else {
    R.slopeSince = 0;
  }
  const uphill = pitch > 3.5 && (tr.throttle || 0) > 0.9 && accel < -0.3 && (trl.mass || 0) > 20000 && kmh > 25;
  if (uphill && now - R.climbAt > 10 * 60000) {
    R.climbAt = now;
    notify({ icon: "⛰️", color: "#795548", title: "Subida forte", body: "Reduza a marcha antes de perder velocidade",
      speak: "Subida forte. Reduza a marcha antes de perder velocidade." });
  }
}

// ---------- Rádio do estado ----------
let radioState = null;
RADIO_SOURCES.state = { label: "Rádios do estado", query: "countrycode=US" };
function updateRadioState(t) {
  const pl = t.truck && t.truck.placement;
  if (!pl || t.demo || typeof States === "undefined" || !States.ready) return;
  const now = Date.now();
  if (now - (updateRadioState.at || 0) < 15000) return;
  updateRadioState.at = now;
  const st = stateAt(pl.x, pl.z);
  if (!st || (radioState && radioState.code === st.code)) return;
  radioState = st;
  RADIO_SOURCES.state = { label: `Rádios de ${st.name}`, query: `countrycode=US&state=${encodeURIComponent(st.name)}` };
  Radio.lists.state = null;
  $("radio-state-tab").textContent = st.name;
  if (Radio.tab === "state" && currentView === "radio") Radio.fetchSource("state");
  diaryAdd(t, `Entrei em ${st.name}`);
}

// ---------- Diário de bordo ----------
// Vai anotando o que acontece na entrega; no fim vira um texto para guardar ou mandar para alguém.
const D = { lastSeq: null, fuel: null, rest: null, wear: null };
function nearestCity(x, z) {
  let best = null, bd = Infinity;
  for (const c of GameMap.cities || []) {
    const d = (c.x - x) ** 2 + (c.z - z) ** 2;
    if (d < bd) { bd = d; best = c; }
  }
  return best ? best.name : "";
}
function diaryAdd(t, text) {
  if (CABIN || !Trip.cur) return;
  const log = Trip.cur.log || (Trip.cur.log = []);
  if (log.length && log[log.length - 1].t === text) return;
  log.push({ m: minutesOf(t.game && t.game.time) || 0, t: text });
  if (log.length > 120) log.splice(1, log.length - 120);
}
function diaryTrack(t) {
  if (CABIN || t.demo || !Trip.cur) return;
  const tr = t.truck || {}, game = t.game || {}, pl = tr.placement;
  const imp = imperial(t);
  const where = () => (pl ? nearestCity(pl.x, pl.z) : "");
  if (!Trip.cur.log) diaryAdd(t, `Saí de ${Trip.cur.from} (${Trip.cur.fromCo}) levando ${Trip.cur.cargo || "carga"} para ${Trip.cur.to} (${Trip.cur.toCo})`);
  // abasteceu: o tanque subiu mais de 3%
  if (D.fuel !== null && tr.fuelCapacity && tr.fuel - D.fuel > tr.fuelCapacity * 0.03) {
    const added = tr.fuel - D.fuel;
    diaryAdd(t, `Abasteci ${imp ? Math.round(added * 0.264172) + " gal" : Math.round(added) + " L"} perto de ${where()}`);
  }
  D.fuel = tr.fuel;
  // dormiu: o tempo até o próximo descanso subiu de uma vez
  const rest = minutesOf(game.nextRestStopTime);
  if (D.rest !== null && rest !== null && rest - D.rest > 120) diaryAdd(t, `Dormi perto de ${where()}`);
  D.rest = rest;
  const wear = truckWearOf(tr);
  if (D.wear !== null && wear - D.wear > 0.01 && Math.abs(tr.speed || 0) > 3) diaryAdd(t, `Batida perto de ${where()} (+${Math.round((wear - D.wear) * 100)}% de dano)`);
  D.wear = wear;
  const events = t.events || [];
  if (D.lastSeq === null) D.lastSeq = events.reduce((m, e) => Math.max(m, e.seq), 0);
  for (const e of [...events].sort((a, b) => a.seq - b.seq)) {
    if (e.seq <= D.lastSeq) continue;
    D.lastSeq = e.seq;
    if (e.id === "player.fined") diaryAdd(t, `Multa de ${fmtMoney(e.amount)} (${OFFENCES[e.text] || e.text || "infração"}) perto de ${where()}`);
    else if (e.id === "player.tollgate.paid") diaryAdd(t, `Pedágio de ${fmtMoney(e.amount)}`);
    else if (e.id === "player.use.ferry") diaryAdd(t, `Balsa de ${e.text} para ${e.text2}`);
    else if (e.id === "player.use.train") diaryAdd(t, `Trem de ${e.text} para ${e.text2}`);
  }
}
// no fim da entrega: a última linha e o diário vão junto com o registro
const _tripFinish = tripFinish;
tripFinish = function (t, e, delivered) {
  const c = Trip.cur;
  if (c) {
    diaryAdd(t, delivered ? `Entreguei em ${c.to} (${c.toCo}): ganhei ${fmtMoney(e.amount)}, ${Math.round((e.value || 0) * 100)}% de dano na carga`
      : `Entrega cancelada${e.amount ? `, multa de ${fmtMoney(e.amount)}` : ""}`);
  }
  const log = c && c.log;
  _tripFinish(t, e, delivered);
  if (log && Trip.history[0]) {
    Trip.history[0].log = log;
    store.set("trips", Trip.history);
    showTripSummary(Trip.history[0]);
  }
};

function diaryText(r) {
  const lines = (r.log || []).map((l) => `${fmtGameTime(l.m)} — ${l.t}`);
  const imp = imperial(lastTelemetry);
  lines.push("", `${fmtDist((r.km || 0) * 1000, imp)} · ${fmtDuration(r.driveMin)} dirigindo` + (r.eco != null ? ` · nota ${r.eco}/100` : ""));
  return lines.join("\n");
}
const _showTripSummary = showTripSummary;
showTripSummary = function (r) {
  _showTripSummary(r);
  const has = r.log && r.log.length;
  $("ts-diary-box").hidden = !has;
  if (has) $("ts-diary").textContent = diaryText(r);
  // abrir pela lista do histórico: não some sozinho
  // (o resumo original guarda o temporizador em showTripSummary.timer, que agora é esta função)
  if (showTripSummary.fromList) clearTimeout(showTripSummary.timer);
};
$("ts-copy").onclick = async () => {
  try {
    await navigator.clipboard.writeText($("ts-diary").textContent);
    $("ts-copy").textContent = "Copiado!";
  } catch {
    $("ts-copy").textContent = "Não deu para copiar";
  }
  setTimeout(() => ($("ts-copy").textContent = "Copiar"), 2000);
};
// tocar numa entrega do histórico abre o resumo com o diário
$("hist-list").addEventListener("click", (e) => {
  const item = e.target.closest(".hist-item");
  if (!item) return;
  const i = [...$("hist-list").children].indexOf(item);
  const r = Trip.history[i];
  if (!r) return;
  showTripSummary.fromList = true;
  showTripSummary(r);
  showTripSummary.fromList = false;
});

telemetryListeners.push((t) => {
  roadTips(t);
  updateRadioState(t);
  diaryTrack(t);
});
