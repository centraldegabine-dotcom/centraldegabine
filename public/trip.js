// Central ATS - viagem longa: computador de bordo, descanso, prazo, painel do motorista,
// resumo de cada entrega com histórico, e os ajustes estilo central de carro.
// A central principal acompanha a entrega e guarda; a tela da cabine recebe por espelho.
"use strict";

// ---------- Entrega em andamento e histórico ----------
const Trip = {
  cur: CABIN ? null : store.get("tripCur", null),
  history: store.get("trips", []),
  ready: false,
  lastSeq: 0,
  lastAt: 0,
  savedAt: 0,
  warned: {},      // avisos de voz já dados nesta entrega
  lastJobKey: "",
};

const truckPos = (t) => ({ x: t.truck.placement.x, z: t.truck.placement.z, heading: t.truck.placement.heading || 0 });
const jobKeyOf = (job) => (job.destinationCity ? `${job.sourceCity}>${job.destinationCity}>${job.destinationCompany}` : "");

function tripStart(t, key) {
  const tr = t.truck || {}, job = t.job || {}, trl = t.trailer || {};
  Trip.cur = {
    key,
    from: job.sourceCity, fromCo: job.sourceCompany, to: job.destinationCity, toCo: job.destinationCompany,
    cargo: trl.name || "", mass: trl.mass || 0, income: job.income || 0, truck: [tr.make, tr.model].filter(Boolean).join(" "),
    startOdo: tr.odometer || 0, startGame: minutesOf(t.game && t.game.time) || 0, startDate: Date.now(),
    driveMs: 0, fuelUsed: 0, lastFuel: tr.fuel || 0, fines: 0, tolls: 0, finesN: 0,
  };
  Trip.warned = {};
  tripSave(true);
}

function tripSave(now) {
  if (CABIN) return;
  if (!now && Date.now() - Trip.savedAt < 10000) return;
  Trip.savedAt = Date.now();
  store.set("tripCur", Trip.cur);
  mirror("trip", { cur: Trip.cur });
}

function tripFinish(t, e, delivered) {
  const c = Trip.cur;
  if (!c) return;
  const tr = t.truck || {};
  const km = Math.max(0, (tr.odometer || c.startOdo) - c.startOdo);
  const rec = {
    date: Date.now(), delivered, from: c.from, fromCo: c.fromCo, to: c.to, toCo: c.toCo, cargo: c.cargo, truck: c.truck || "",
    km, driveMin: Math.round(c.driveMs / 60000), gameMin: Math.max(0, (minutesOf(t.game && t.game.time) || 0) - c.startGame),
    fuel: c.fuelUsed, income: delivered ? e.amount : -(e.amount || 0), xp: e.xp || 0, damage: e.value || 0,
    fines: c.fines, finesN: c.finesN, tolls: c.tolls,
    eco: typeof ecoScore === "function" ? ecoScore(c.eco).score : null,
  };
  Trip.history.unshift(rec);
  Trip.history.splice(200);
  store.set("trips", Trip.history);
  Trip.cur = null;
  tripSave(true);
  mirror("trips", { history: Trip.history });
  renderHistory();
  showTripSummary(rec);
  mirror("tripSum", { rec });
}

function tripTrack(t) {
  if (CABIN || t.demo) return;
  const tr = t.truck || {}, job = t.job || {}, game = t.game || {};
  const events = t.events || [];
  if (!Trip.ready) {
    Trip.ready = true;
    Trip.lastSeq = events.reduce((m, e) => Math.max(m, e.seq), 0);
  }
  // eventos primeiro: na entrega, a carga some no mesmo instante em que chega o evento
  for (const e of [...events].sort((a, b) => a.seq - b.seq)) {
    if (e.seq <= Trip.lastSeq) continue;
    Trip.lastSeq = e.seq;
    if (!Trip.cur) continue;
    if (e.id === "player.fined") { Trip.cur.fines += e.amount || 0; Trip.cur.finesN++; }
    else if (e.id === "player.tollgate.paid" || e.id === "player.use.ferry" || e.id === "player.use.train") Trip.cur.tolls += e.amount || 0;
    else if (e.id === "job.delivered") tripFinish(t, e, true);
    else if (e.id === "job.cancelled") tripFinish(t, e, false);
  }
  const key = jobKeyOf(job);
  if (key && (!Trip.cur || Trip.cur.key !== key)) tripStart(t, key);
  if (!Trip.cur) return;

  const now = Date.now();
  const dt = Math.min(2000, now - (Trip.lastAt || now));
  Trip.lastAt = now;
  if (!game.paused && Math.abs(tr.speed || 0) > 1) Trip.cur.driveMs += dt;
  // combustível gasto: só o que desceu (abastecer não conta)
  if (tr.fuel < Trip.cur.lastFuel) Trip.cur.fuelUsed += Trip.cur.lastFuel - tr.fuel;
  Trip.cur.lastFuel = tr.fuel || 0;
  tripSave(false);
}

// ---------- Contas da viagem (servem para a tela e para os avisos) ----------
function tripCalc(t) {
  const tr = t.truck || {}, nav = t.navigation || {}, job = t.job || {}, game = t.game || {};
  const cons = tr.fuelAverageConsumption || 0; // litros por km
  const rangeKm = tr.fuelRange > 0 ? tr.fuelRange : cons > 0 ? tr.fuel / cons : 0;
  const remainKm = (nav.estimatedDistance || 0) / 1000;
  const hasJob = !!job.destinationCity;
  const eta = minutesOf(nav.estimatedTime);
  const rest = minutesOf(game.nextRestStopTime);
  const gameNow = minutesOf(game.time);
  // prazo: o plugin manda o minuto do jogo em que vence; o servidor Funbit, quanto falta
  const due = job.deliveryTime > 0 && gameNow !== null ? job.deliveryTime - gameNow
    : job.remainingTime ? minutesOf(job.remainingTime) : null;
  return {
    cons, rangeKm, remainKm, hasJob, eta, rest, due,
    fuelOk: !hasJob || remainKm <= 0 || rangeKm <= 0 || rangeKm >= remainKm * 1.05,
    fuelAtArrival: cons > 0 ? tr.fuel - remainKm * cons : null,
    restFirst: hasJob && rest !== null && rest > 0 && eta > 0 && rest < eta,
    margin: due !== null && eta > 0 ? due - eta : null,
  };
}

// avisos de voz de viagem longa (uma vez por entrega cada)
function tripWarn(t) {
  if (CABIN || t.demo || (t.game && t.game.paused) || !Trip.cur) return;
  const imp = imperial(t);
  const c = tripCalc(t);
  const w = Trip.warned;
  if (!c.hasJob || c.remainKm <= 0) return;
  if (settings.warnFuel && !c.fuelOk && c.rangeKm > 0 && !w.fuel) {
    w.fuel = true;
    notify({ icon: "⛽", color: "#e37400", title: "O combustível não dá para chegar",
      body: `Faltam ${fmtDist(c.remainKm * 1000, imp)}, autonomia ${fmtDist(c.rangeKm * 1000, imp)}`,
      speak: (() => {
        const st = typeof Places !== "undefined" && t.truck.placement && Places.lastBefore("gas", truckPos(t), c.rangeKm * 900);
        return st ? `Atenção: o combustível não dá para chegar ao destino. Abasteça no posto daqui a ${distSpoken(st.dist, imp)}.`
          : `Atenção: o combustível não dá para chegar ao destino. Abasteça nos próximos ${distSpoken(c.rangeKm * 900, imp)}.`;
      })() });
  }
  if (c.fuelOk) w.fuel = false;
  if (settings.warnRest && c.restFirst && !w.rest) {
    w.rest = true;
    notify({ icon: "😴", color: "#7e57c2", title: "Vai precisar dormir antes de chegar",
      body: `Descanso em ${fmtDuration(c.rest)}, chegada em ${fmtDuration(c.eta)}`,
      speak: (() => {
        const reach = c.eta > 0 ? c.remainKm * 1000 * (c.rest / c.eta) : 0;
        const pk = typeof Places !== "undefined" && reach > 0 && t.truck.placement && Places.lastBefore("park", truckPos(t), reach);
        return `Você vai precisar descansar antes de chegar. O descanso é em ${durationSpoken(c.rest)}.` +
          (pk ? ` Dá para parar no estacionamento daqui a ${distSpoken(pk.dist, imp)}.` : "");
      })() });
  }
  if (settings.warnLate && c.margin !== null && c.margin < 0 && !w.late) {
    w.late = true;
    notify({ icon: "⏱️", color: "#d93025", title: "A entrega vai atrasar",
      body: `Nesse ritmo, ${fmtDuration(-c.margin)} depois do prazo`,
      speak: `Atenção: nesse ritmo a entrega vai atrasar ${durationSpoken(-c.margin)}.` });
  }
  if (c.margin !== null && c.margin > 30) w.late = false;
}

// ---------- Tela Viagem ----------
function setBar(id, pct, color) {
  const el = $(id);
  el.style.width = Math.max(0, Math.min(100, pct)) + "%";
  if (color) el.style.background = color;
}

function renderTrip(t) {
  const imp = imperial(t);
  const tr = t.truck || {}, job = t.job || {};
  const c = tripCalc(t);
  const cur = Trip.cur;

  $("tp-route").textContent = c.hasJob ? `${job.sourceCity} → ${job.destinationCity} · ${job.destinationCompany}` : "Sem entrega";
  // combustível
  const tank = tr.fuelCapacity ? (tr.fuel / tr.fuelCapacity) * 100 : 0;
  setBar("tp-fuel-bar", tank, tank < 15 ? "var(--red)" : tank < 30 ? "var(--amber)" : "var(--green)");
  const card = $("tc-fuel");
  card.classList.toggle("bad", c.hasJob && !c.fuelOk);
  card.classList.toggle("good", c.hasJob && c.fuelOk && c.remainKm > 0);
  if (!c.hasJob || c.remainKm <= 0) {
    $("tp-fuel-status").textContent = c.rangeKm ? fmtDist(c.rangeKm * 1000, imp) : "--";
    $("tp-fuel-detail").textContent = `de autonomia · ${Math.round(tank)}% no tanque`;
  } else if (c.fuelOk) {
    $("tp-fuel-status").textContent = "Dá para chegar";
    const left = c.fuelAtArrival !== null && tr.fuelCapacity ? Math.max(0, Math.round((c.fuelAtArrival / tr.fuelCapacity) * 100)) : null;
    $("tp-fuel-detail").textContent = `Faltam ${fmtDist(c.remainKm * 1000, imp)}, autonomia ${fmtDist(c.rangeKm * 1000, imp)}` + (left !== null ? ` · chega com ${left}%` : "");
  } else {
    $("tp-fuel-status").textContent = "Abasteça antes";
    $("tp-fuel-detail").textContent = `Faltam ${fmtDist(c.remainKm * 1000, imp)}, autonomia ${fmtDist(c.rangeKm * 1000, imp)}. Pare em até ${fmtDist(c.rangeKm * 900, imp)}.`;
  }
  // descanso (o ciclo do jogo é de ~11 horas)
  $("tp-rest").textContent = c.rest > 0 ? fmtDuration(c.rest) : c.rest === null ? "--" : "Agora";
  setBar("tp-rest-bar", c.rest > 0 ? (c.rest / 660) * 100 : 0, c.rest < 60 ? "var(--red)" : c.rest < 180 ? "var(--amber)" : "#7e57c2");
  $("tc-rest").classList.toggle("bad", c.rest !== null && c.rest < 60);
  $("tp-rest-detail").textContent = !c.hasJob ? "até precisar dormir"
    : c.restFirst ? "Vai precisar dormir antes de chegar" : c.eta > 0 ? "Dá para chegar antes de dormir" : "até precisar dormir";
  // prazo
  const dl = $("tc-deadline");
  dl.classList.toggle("bad", c.margin !== null && c.margin < 0);
  dl.classList.toggle("good", c.margin !== null && c.margin >= 0);
  if (!c.hasJob || c.due === null) {
    $("tp-deadline").textContent = "--";
    $("tp-deadline-detail").textContent = c.hasJob ? "Entrega sem horário" : "";
  } else if (c.due <= 0) {
    $("tp-deadline").textContent = "Atrasado";
    $("tp-deadline-detail").textContent = `${fmtDuration(-c.due)} depois do prazo`;
  } else {
    $("tp-deadline").textContent = fmtDuration(c.due);
    $("tp-deadline-detail").textContent = c.margin === null ? "até o prazo"
      : c.margin >= 0 ? `No prazo: sobra ${fmtDuration(c.margin) === "--" ? "pouco" : fmtDuration(c.margin)}${c.restFirst ? " (sem contar o descanso)" : ""}`
      : `Nesse ritmo atrasa ${fmtDuration(-c.margin)}`;
  }
  // números desta entrega
  const km = cur ? Math.max(0, (tr.odometer || cur.startOdo) - cur.startOdo) : 0;
  const hours = cur ? cur.driveMs / 3600000 : 0;
  $("tp-km").textContent = cur ? fmtDist(km * 1000, imp) : "--";
  $("tp-time").textContent = cur ? fmtDuration(cur.driveMs / 60000) : "--";
  $("tp-avg").textContent = hours > 0.02 ? `${speedOf(km / hours, imp)} ${imp ? "mph" : "km/h"}` : "--";
  $("tp-cons").textContent = c.cons > 0 ? (imp ? `${(1 / (c.cons * 0.264172 / 0.621371)).toFixed(1)} mpg` : `${(c.cons * 100).toFixed(1)} L/100`) : "--";
  $("tp-fuelused").textContent = cur ? (imp ? `${Math.round(cur.fuelUsed * 0.264172)} gal` : `${Math.round(cur.fuelUsed)} L`) : "--";
  const costRemain = c.cons > 0 && c.remainKm > 0 ? c.remainKm * c.cons * 0.264172 * settings.fuelPrice : 0;
  $("tp-cost").textContent = costRemain ? fmtMoney(costRemain) : "--";
  $("tp-range").textContent = c.rangeKm ? fmtDist(c.rangeKm * 1000, imp) : "--";
  $("tp-fines").textContent = cur ? fmtMoney((cur.fines || 0) + (cur.tolls || 0)) : "--";

  // tela inicial: prazo no rodapé do mapa
  const hd = $("h-deadline");
  hd.textContent = c.margin === null ? "--" : c.margin >= 0 ? "sobra " + fmtDuration(c.margin).replace("--", "0") : "atrasa " + fmtDuration(-c.margin);
  hd.classList.toggle("late", c.margin !== null && c.margin < 0);
}

function renderHistory() {
  const h = Trip.history;
  const imp = imperial(lastTelemetry);
  const done = h.filter((r) => r.delivered);
  const sum = (f) => h.reduce((a, r) => a + (f(r) || 0), 0);
  $("hist-totals").innerHTML = [
    [String(done.length), "entregas"],
    [fmtDist(sum((r) => r.km) * 1000, imp), "rodados"],
    [fmtMoney(sum((r) => r.income)), "ganhos"],
    [fmtMoney(sum((r) => r.fines + r.tolls)), "multas e pedágios"],
  ].map(([v, k]) => `<div><b>${v}</b><span>${k}</span></div>`).join("");
  const list = $("hist-list");
  list.innerHTML = "";
  if (!h.length) {
    list.innerHTML = '<p class="msg-empty">As entregas terminadas aparecem aqui.</p>';
  }
  for (const r of h) {
    const el = document.createElement("div");
    el.className = "hist-item" + (r.delivered ? "" : " cancel");
    const d = new Date(r.date);
    el.innerHTML = `<div class="hi-main"><b></b><span></span></div><div class="hi-num"><b></b><span></span></div>`;
    el.querySelector(".hi-main b").textContent = `${r.from} → ${r.to}`;
    el.querySelector(".hi-main span").textContent =
      `${d.toLocaleDateString("pt-BR")} · ${r.cargo || "carga"} · ${fmtDist(r.km * 1000, imp)} · ${fmtDuration(r.driveMin)}${r.finesN ? ` · ${r.finesN} multa${r.finesN > 1 ? "s" : ""}` : ""}`;
    el.querySelector(".hi-num b").textContent = r.delivered ? fmtMoney(r.income) : "Cancelada";
    el.querySelector(".hi-num span").textContent = r.delivered ? `+${r.xp} XP` : r.income ? fmtMoney(r.income) : "";
    list.appendChild(el);
  }
  $("set-hist-count").textContent = h.length ? `(${h.length})` : "";
}

function showTripSummary(r) {
  const imp = imperial(lastTelemetry);
  $("ts-ico").textContent = r.delivered ? "✅" : "❌";
  $("ts-title").textContent = r.delivered ? `Entrega concluída: ${fmtMoney(r.income)}` : "Entrega cancelada";
  $("ts-route").textContent = `${r.from} (${r.fromCo}) → ${r.to} (${r.toCo})`;
  const hours = r.driveMin / 60;
  const cells = [
    [fmtDist(r.km * 1000, imp), "distância"],
    [fmtDuration(r.driveMin), "dirigindo"],
    [hours > 0.05 ? `${speedOf(r.km / hours, imp)} ${imp ? "mph" : "km/h"}` : "--", "média"],
    [imp ? `${Math.round(r.fuel * 0.264172)} gal` : `${Math.round(r.fuel)} L`, "combustível"],
    [r.km > 0 && r.fuel > 0 ? (imp ? `${((r.km * 0.621371) / (r.fuel * 0.264172)).toFixed(1)} mpg` : `${((r.fuel / r.km) * 100).toFixed(1)} L/100`) : "--", "consumo"],
    [r.delivered ? `+${r.xp}` : "--", "XP"],
    [r.finesN ? `${fmtMoney(r.fines)} (${r.finesN})` : "nenhuma", "multas"],
    [fmtMoney(r.tolls), "pedágios"],
    [`${Math.round((r.damage || 0) * 100)}%`, "dano na carga"],
    [r.eco != null ? `${r.eco}/100` : "--", "nota econômica"],
  ];
  $("ts-grid").innerHTML = cells.map(([v, k]) => `<div><b>${v}</b><span>${k}</span></div>`).join("");
  $("trip-sum").hidden = false;
  clearTimeout(showTripSummary.timer);
  showTripSummary.timer = setTimeout(() => ($("trip-sum").hidden = true), 25000);
}
$("ts-close").onclick = () => {
  $("trip-sum").hidden = true;
  mirror("tripSumClose", {});
};
document.querySelectorAll("#trip-tabs button").forEach((b) =>
  b.addEventListener("click", () => {
    document.querySelectorAll("#trip-tabs button").forEach((x) => x.classList.toggle("on", x === b));
    document.querySelectorAll(".trip-pane").forEach((p) => p.classList.toggle("on", p.id === "trip-" + b.dataset.tab));
    if (b.dataset.tab === "hist") renderHistory();
  }));
$("hist-clear").onclick = () => {
  if (!confirm("Apagar o histórico de viagens?")) return;
  Trip.history = [];
  store.set("trips", []);
  mirror("trips", { history: [] });
  renderHistory();
};

// ---------- Painel do motorista ----------
const IND = [
  ["park", "P", "Freio de mão", "red"], ["motor", "FM", "Freio motor", "amber"], ["ret", "RET", "Retarder", "amber"],
  ["left", "◀", "Seta", "green"], ["right", "▶", "Seta", "green"], ["low", "Farol", "Farol baixo", "green"],
  ["high", "Alto", "Farol alto", "blue"], ["hazard", "⚠", "Pisca-alerta", "red"], ["wipers", "Limp.", "Limpador", "green"],
  ["diff", "DIF", "Bloqueio do diferencial", "amber"], ["fuel", "⛽", "Reserva", "amber"], ["engine", "Motor", "Motor ligado", "green"],
];
$("dv-ind").innerHTML = IND.map(([id, txt, title, c]) => `<span class="dv-chip ${c}" id="dvi-${id}" title="${title}">${txt}</span>`).join("");

function arc(id, frac) {
  $(id).setAttribute("stroke-dasharray", `${Math.max(0, Math.min(1, frac)) * 100} 100`);
}

function renderDrive(t) {
  const imp = imperial(t);
  const tr = t.truck || {}, nav = t.navigation || {}, trl = t.trailer || {};
  const speed = speedOf(tr.speed, imp);
  const vmax = imp ? 80 : 130;
  $("dv-speed").textContent = speed;
  $("dv-speed-unit").textContent = imp ? "mph" : "km/h";
  arc("dv-speed-arc", speed / vmax);
  const over = isOver(nav.speedLimit, tr.speed, imp);
  $("dv-speed-arc").classList.toggle("over", over);
  $("dv-speed").classList.toggle("over", over);
  // marca do limite no arco: um tracinho
  const lim = nav.speedLimit > 0 ? speedOf(nav.speedLimit, imp) / vmax : 0;
  $("dv-limit-mark").setAttribute("stroke-dasharray", lim ? `0 ${lim * 100 - 0.6} 1.2 100` : "0 100");
  setLimit($("dv-limit"), $("dv-limit-val"), nav.speedLimit, tr.speed, imp);
  $("dv-cruise").hidden = !tr.cruiseControlOn;
  $("dv-cruise-val").textContent = speedOf(tr.cruiseControlSpeed, imp);

  const rmax = tr.engineRpmMax || 2500;
  arc("dv-rpm-arc", (tr.engineRpm || 0) / rmax);
  $("dv-rpm-red").setAttribute("stroke-dasharray", "0 85 15 100");
  $("dv-rpm").textContent = Math.round((tr.engineRpm || 0) / 10) * 10;
  $("dv-gear").textContent = gearText(tr);
  $("dv-gear-sub").textContent = tr.forwardGears ? `de ${tr.forwardGears} marchas` : "marcha";
  $("dv-throttle").style.width = Math.round((tr.throttle || 0) * 100) + "%";
  $("dv-brake").style.width = Math.round((tr.brake || 0) * 100) + "%";

  const on = {
    park: tr.parkBrakeOn, motor: tr.motorBrakeOn, ret: tr.retarder > 0, left: tr.blinkerLeftOn, right: tr.blinkerRightOn,
    low: tr.lightsBeamLowOn, high: tr.lightsBeamHighOn, hazard: tr.hazardOn, wipers: tr.wipersOn, diff: tr.diffLockOn,
    fuel: tr.fuelWarningOn, engine: tr.engineOn,
  };
  for (const [id] of IND) $("dvi-" + id).classList.toggle("on", !!on[id]);
  $("dvi-ret").textContent = tr.retarder > 0 ? `RET ${tr.retarder}${tr.retarderSteps ? "/" + tr.retarderSteps : ""}` : "RET";
  $("dvi-ret").hidden = !tr.retarderSteps && !tr.retarder;

  const fuelPct = tr.fuelCapacity ? (tr.fuel / tr.fuelCapacity) * 100 : 0;
  $("dv-fuel").textContent = imp ? `${Math.round((tr.fuel || 0) * 0.264172)} gal` : `${Math.round(tr.fuel || 0)} L`;
  setBar("dv-fuel-bar", fuelPct, fuelPct < 15 ? "var(--red)" : fuelPct < 30 ? "var(--amber)" : "var(--green)");
  $("dv-adblue-row").hidden = !tr.adblueCapacity;
  if (tr.adblueCapacity) {
    const ab = (tr.adblue / tr.adblueCapacity) * 100;
    $("dv-adblue").textContent = `${Math.round(ab)}%`;
    setBar("dv-adblue-bar", ab, ab < 15 ? "var(--red)" : "#4285f4");
  }
  const temp = (v) => (v ? (imp ? `${Math.round(v * 9 / 5 + 32)}°F` : `${Math.round(v)}°C`) : "--");
  $("dv-oil").textContent = temp(tr.oilTemperature);
  $("dv-water").textContent = temp(tr.waterTemperature);
  $("dv-air").textContent = tr.airPressure ? `${Math.round(tr.airPressure)} psi` : "--";
  $("dv-batt").textContent = tr.batteryVoltage ? `${tr.batteryVoltage.toFixed(1)} V` : "--";
  $("dv-air").classList.toggle("warn", tr.airPressure > 0 && tr.airPressure < 70);
  const pct = (v) => `${Math.round((v || 0) * 100)}%`;
  const truckWear = Math.max(tr.wearEngine || 0, tr.wearTransmission || 0, tr.wearCabin || 0, tr.wearChassis || 0, tr.wearWheels || 0);
  $("dv-dmg-truck").textContent = pct(truckWear);
  $("dv-dmg-trailer").textContent = trl.attached ? pct(trl.wear) : "--";
  $("dv-dmg-cargo").textContent = trl.attached ? pct(trl.cargoDamage) : "--";
  for (const [id, v] of [["dv-dmg-truck", truckWear], ["dv-dmg-trailer", trl.wear], ["dv-dmg-cargo", trl.cargoDamage]])
    $(id).classList.toggle("warn", (v || 0) >= 0.08);
}

// ---------- Velocidade por cima dos outros apps ----------
const CHIP_VIEWS = new Set(["youtube", "spotify", "aa", "radio", "phone", "messages", "launcher", "truck"]);
function renderChip(t) {
  const tr = t.truck || {}, nav = t.navigation || {};
  const imp = imperial(t);
  // tela dividida: só quando nenhum dos lados já mostra a velocidade
  const split = currentView === "split" && !viewOn("map") && !viewOn("drive");
  const show = settings.chip && (CHIP_VIEWS.has(currentView) || split) && Math.abs(tr.speed || 0) > 5;
  $("speed-chip").hidden = !show;
  if (!show) return;
  $("sc-speed").textContent = speedOf(tr.speed, imp);
  $("sc-unit").textContent = imp ? "mph" : "km/h";
  setLimit($("sc-limit"), $("sc-limit-val"), nav.speedLimit, tr.speed, imp);
  $("speed-chip").classList.toggle("over", isOver(nav.speedLimit, tr.speed, imp));
}

// ---------- Atualização ----------
let lastTelemetry = {};
telemetryListeners.push((t) => {
  lastTelemetry = t;
  tripTrack(t);
  tripWarn(t);
  renderChip(t);
  // só desenha as telas que estão abertas (o resto fica parado, para não pesar)
  if (viewOn("trip") || viewOn("cons") || currentView === "home") renderTrip(t);
  if (viewOn("drive")) renderDrive(t);
});

// a tela da cabine recebe a entrega e o histórico da central principal
Native.listen("mirror", (m) => {
  if (!CABIN) return;
  let d;
  try { d = JSON.parse(m.json); } catch { return; }
  if (d.kind === "trip") Trip.cur = d.cur;
  else if (d.kind === "trips") { Trip.history = d.history; renderHistory(); }
  else if (d.kind === "tripSum") showTripSummary(d.rec);
  else if (d.kind === "tripSumClose") $("trip-sum").hidden = true;
  else if (d.kind === "look") applyLook(d);
});
renderHistory();

// ---------- Ajustes estilo central de carro ----------
document.querySelectorAll("#cfg-nav button").forEach((b) =>
  b.addEventListener("click", () => {
    document.querySelectorAll("#cfg-nav button").forEach((x) => x.classList.toggle("on", x === b));
    document.querySelectorAll(".cfg-pane").forEach((p) => p.classList.toggle("on", p.dataset.pane === b.dataset.pane));
  }));

const ACCENTS = [
  ["auto", "Azul (padrão)", ""], ["#34a853", "Verde", "#fff"], ["#e53935", "Vermelho", "#fff"], ["#f57c00", "Laranja", "#fff"],
  ["#9c6ade", "Roxo", "#fff"], ["#00acc1", "Ciano", "#fff"], ["#c9a227", "Dourado", "#000"],
];
// brilho da tela da cabine: o do ajuste, ou automático pela hora do jogo (noite mais fraco)
let lookBright = settings.bright, nightDim = 1;
function applyCabinBright() {
  const b = (lookBright / 100) * nightDim;
  document.body.style.filter = b < 0.99 ? `brightness(${b.toFixed(2)})` : "";
}
function applyLook({ accent, bright, autoBright }) {
  if (autoBright !== undefined) settings.autoBright = autoBright;
  const root = document.documentElement.style;
  const a = ACCENTS.find(([c]) => c === accent);
  if (!a || accent === "auto") { root.removeProperty("--accent"); root.removeProperty("--accent-ink"); }
  else { root.setProperty("--accent", a[0]); root.setProperty("--accent-ink", a[2]); }
  if (CABIN) {
    lookBright = bright;
    applyCabinBright();
  }
  document.querySelectorAll("#set-accent button").forEach((b) => b.classList.toggle("on", b.dataset.c === (accent || "auto")));
}
function sendLook() {
  applyLook(settings);
  mirror("look", { accent: settings.accent, bright: settings.bright, autoBright: settings.autoBright });
}
$("set-accent").innerHTML = ACCENTS.map(([c, name]) =>
  `<button type="button" data-c="${c}" title="${name}" aria-label="${name}" style="--sw:${c === "auto" ? "#1a73e8" : c}"></button>`).join("");
$("set-accent").addEventListener("click", (e) => {
  const b = e.target.closest("button");
  if (!b) return;
  settings.accent = b.dataset.c;
  store.set("accent", settings.accent);
  sendLook();
});
function bindRange(id, key, label) {
  const el = $(id);
  el.value = settings[key];
  $(label).textContent = settings[key] + "%";
  el.oninput = () => {
    settings[key] = Number(el.value);
    store.set(key, settings[key]);
    $(label).textContent = settings[key] + "%";
    if (key === "bright") sendLook();
  };
}
bindRange("set-bright", "bright", "set-bright-val");
bindRange("set-vvol", "voiceVol", "set-vvol-val");
for (const [id, key, num] of [["set-tol", "speedTol", true], ["set-vrate", "voiceRate", true], ["set-start", "startView", false]]) {
  $(id).value = String(settings[key]);
  $(id).onchange = (e) => {
    settings[key] = num ? Number(e.target.value) : e.target.value;
    store.set(key, settings[key]);
  };
}
$("set-price").value = settings.fuelPrice;
$("set-price").onchange = (e) => {
  settings.fuelPrice = Math.max(0, Number(e.target.value) || 0);
  store.set("fuelPrice", settings.fuelPrice);
};
applyLook(settings);
// a cabine pode ter aberto depois: manda de novo de vez em quando
if (!CABIN) setInterval(() => mirror("look", { accent: settings.accent, bright: settings.bright, autoBright: settings.autoBright }), 15000);
