// Central ATS - assistente: voz da navegação, alertas, notificações, telefone e ignição.
// Tudo sai dos dados do jogo (telemetria e eventos do plugin). Só a central principal fala;
// a tela da cabine só mostra.
"use strict";

const CAN_SPEAK = !CABIN && "speechSynthesis" in window;

// ---------- Voz ----------
const Voice = {
  voice: null,
  pending: 0,
  pick() {
    const all = speechSynthesis.getVoices();
    // vozes "Natural" do Windows/Edge soam bem melhor
    this.voice =
      all.find((v) => /pt-BR/i.test(v.lang) && /natural|online/i.test(v.name)) ||
      all.find((v) => /pt-BR/i.test(v.lang)) ||
      all.find((v) => /^pt/i.test(v.lang)) ||
      null;
  },
  say(text, { force = false } = {}) {
    if (!CAN_SPEAK || (!settings.voice && !force) || !text) return Promise.resolve();
    if (!this.voice) this.pick();
    return new Promise((resolve) => {
      const u = new SpeechSynthesisUtterance(text);
      u.lang = "pt-BR";
      if (this.voice) u.voice = this.voice;
      u.rate = settings.voiceRate || 1.02;
      u.volume = Math.min(1, Math.max(0.1, (settings.voiceVol || 100) / 100));
      u.onstart = () => {
        if (this.pending++ === 0) duck(true);
      };
      const done = () => {
        if (--this.pending <= 0) {
          this.pending = 0;
          duck(false);
        }
        resolve();
      };
      u.onend = done;
      u.onerror = done;
      speechSynthesis.speak(u);
    });
  },
};
if (CAN_SPEAK) speechSynthesis.onvoiceschanged = () => Voice.pick();

// abaixa a música dos outros apps e a rádio da central enquanto fala
function duck(on) {
  if (!settings.duck) return;
  Native.send("duck", { on, level: 0.25 });
  if (window.Radio) Radio.duck(on);
}

// ---------- Sons ----------
let audioCtx = null;
function beep(freq = 880, ms = 35, vol = 0.05, type = "sine") {
  try {
    audioCtx = audioCtx || new AudioContext();
    const o = audioCtx.createOscillator();
    const g = audioCtx.createGain();
    o.type = type;
    o.frequency.value = freq;
    g.gain.value = vol;
    g.gain.exponentialRampToValueAtTime(0.0001, audioCtx.currentTime + ms / 1000);
    o.connect(g).connect(audioCtx.destination);
    o.start();
    o.stop(audioCtx.currentTime + ms / 1000);
  } catch {}
}
if (!CABIN) {
  document.addEventListener("pointerdown", (e) => {
    if (settings.clicks && e.target.closest("button, .la, .contact, .radio-item")) beep(1200, 25, 0.035);
  });
}

// ---------- Espelho na tela da cabine ----------
// A cabine não processa eventos sozinha: a central principal manda o que mostrar.
function mirror(kind, data) {
  if (!CABIN) Native.send("mirror", { json: JSON.stringify({ kind, ...data }) });
}
Native.listen("mirror", (m) => {
  if (!CABIN) return;
  let d;
  try { d = JSON.parse(m.json); } catch { return; }
  if (d.kind === "hu") showHeadsUp(d.n);
  else if (d.kind === "notes") {
    notes.length = 0;
    notes.push(...d.notes);
    unread = d.unread;
    renderNotes();
  } else if (d.kind === "call") paintCall(d.c);
});

// ---------- Notificações ----------
const notes = CABIN ? [] : store.get("notes", []);
let unread = 0;
let huTimer = null;

function nowLabel() {
  return new Date().toLocaleTimeString("pt-BR", { hour: "2-digit", minute: "2-digit" });
}

function notify({ icon = "🔔", color = "", title, body = "", speak = "", actions = [] }) {
  const n = { icon, color, title, body, time: nowLabel() };
  if (!CABIN) {
    notes.unshift(n);
    notes.splice(50);
    store.set("notes", notes);
    if (currentView !== "messages") unread++;
    renderNotes();
    mirror("notes", { notes, unread });
  }
  showHeadsUp(n, actions);
  if (speak) Voice.say(speak);
}

function showHeadsUp(n, actions = []) {
  mirror("hu", { n });
  const hu = $("heads-up");
  $("hu-ico").textContent = n.icon;
  $("hu-ico").style.background = n.color || "";
  $("hu-title").textContent = n.title;
  $("hu-body").textContent = n.body;
  const box = $("hu-actions");
  box.innerHTML = "";
  for (const a of actions) {
    const b = document.createElement("button");
    b.className = "pill" + (a.primary ? " green" : "");
    b.textContent = a.label;
    b.onclick = (e) => {
      e.stopPropagation();
      hu.hidden = true;
      a.run();
    };
    box.appendChild(b);
  }
  hu.hidden = false;
  // reinicia a animação
  hu.style.animation = "none";
  void hu.offsetWidth;
  hu.style.animation = "";
  clearTimeout(huTimer);
  huTimer = setTimeout(() => (hu.hidden = true), actions.length ? 15000 : 6000);
}
$("heads-up").onclick = () => {
  $("heads-up").hidden = true;
  show("messages");
};

function renderNotes() {
  const badge = $("msg-badge");
  badge.hidden = unread === 0;
  badge.textContent = unread > 9 ? "9+" : unread;
  const list = $("msg-list");
  list.innerHTML = "";
  if (!notes.length) {
    list.innerHTML = '<div class="msg-empty">Nenhuma notificação por enquanto</div>';
    return;
  }
  for (const n of notes) {
    const row = document.createElement("div");
    row.className = "msg";
    row.innerHTML = '<span class="hu-ico"></span><div class="msg-text"><b></b><span></span></div><time></time>';
    row.querySelector(".hu-ico").textContent = n.icon;
    if (n.color) row.querySelector(".hu-ico").style.background = n.color;
    row.querySelector("b").textContent = n.title;
    row.querySelector(".msg-text span").textContent = n.body;
    row.querySelector("time").textContent = n.time;
    list.appendChild(row);
  }
}
$("msg-clear").onclick = () => {
  notes.length = 0;
  store.set("notes", notes);
  renderNotes();
};

// ---------- Textos ----------
const OFFENCES = {
  speeding: "excesso de velocidade",
  speeding_camera: "radar de velocidade",
  red_signal: "avançar o sinal vermelho",
  crash: "acidente",
  wrong_way: "dirigir na contramão",
  no_lights: "farol desligado",
  avoid_sleeping: "dirigir sem descansar",
  avoid_weighing: "fugir da balança",
  illegal_trailer: "reboque irregular",
  avoid_inspection: "fugir da fiscalização",
  illegal_border_crossing: "passar pela fronteira irregularmente",
  hard_shoulder_violation: "andar no acostamento",
  damaged_vehicle_usage: "veículo danificado",
  generic: "infração de trânsito",
};
const money = (v) => fmtMoney(Math.abs(v || 0));
const moneySpoken = (v) => fmtMoneySpoken(v);
function distSpoken(meters, imp) {
  const v = distOf(meters / 1000, imp);
  const unit = imp ? (v >= 1.5 ? "milhas" : "milha") : v >= 1.5 ? "quilômetros" : "quilômetro";
  if (v < 1) return imp ? "menos de uma milha" : `${Math.round(v * 1000 / 50) * 50} metros`;
  return `${v < 10 ? Math.round(v) : Math.round(v / 5) * 5} ${unit}`;
}
function durationSpoken(min) {
  if (!min || min <= 0) return "";
  const h = Math.floor(min / 60);
  const m = Math.round(min % 60);
  if (!h) return `${m} minutos`;
  return m ? `${h} hora${h > 1 ? "s" : ""} e ${m} minutos` : `${h} hora${h > 1 ? "s" : ""}`;
}

// ---------- Alertas a partir da telemetria ----------
const A = {
  ready: false,
  lastEventSeq: 0,
  jobKey: "",
  milestones: new Set(),
  arrived: false,
  limit: 0,
  limitAt: 0,
  overSince: 0,
  overAt: 0,
  restWarned: new Set(),
  fuelLow: false,
  electric: null,
};
const MILESTONES = [100, 50, 20, 10, 5, 2, 1];

function onTelemetry(t) {
  if (CABIN) return powerScreen(t);
  const imp = imperial(t);
  const tr = t.truck || {};
  const nav = t.navigation || {};
  const job = t.job || {};
  const game = t.game || {};
  const events = t.events || [];

  // primeira leitura (ou troca entre demonstração e jogo): só guarda o estado, não anuncia nada antigo
  const source = t.demo ? "demo" : "live";
  if (A.source !== source) {
    A.source = source;
    A.ready = false;
  }
  if (!A.ready) {
    A.ready = true;
    A.lastEventSeq = events.reduce((m, e) => Math.max(m, e.seq), 0);
    A.jobKey = job.destinationCity ? job.sourceCity + ">" + job.destinationCity : "";
    A.limit = nav.speedLimit || 0;
    return;
  }
  if (t.demo || game.paused) return; // sem avisos na demonstração ou com o jogo pausado

  // nova entrega
  const key = job.destinationCity ? job.sourceCity + ">" + job.destinationCity : "";
  if (key && key !== A.jobKey) {
    A.milestones.clear();
    A.arrived = false;
    newJob(t);
  }
  A.jobKey = key;

  // limite de velocidade
  const now = Date.now();
  const limit = nav.speedLimit || 0;
  if (settings.speedAlert && limit > 0 && Math.abs(limit - A.limit) > 2 && now - A.limitAt > 6000) {
    A.limitAt = now;
    Voice.say(`Limite de velocidade, ${speedOf(limit, imp)}`);
  }
  A.limit = limit;
  const over = isOver(limit, tr.speed, imp);
  if (!over) A.overSince = 0;
  else if (!A.overSince) A.overSince = now;
  // bip curto a cada 2,5 s enquanto estiver acima (opcional, nos Ajustes)
  if (over && settings.overBeep && now - (A.overBeepAt || 0) > 2500) {
    A.overBeepAt = now;
    beep(990, 90, 0.06, "square");
  }
  if (over && A.overSince && settings.speedAlert && now - A.overSince > 3000 && now - A.overAt > 30000) {
    A.overAt = now;
    beep(660, 160, 0.08, "square");
    Voice.say("Atenção, você está acima do limite de velocidade");
  }

  // curvas da rota, como um GPS de verdade: aviso de longe, aviso perto e "agora";
  // depois de cada curva, "siga em frente por..." se a próxima estiver longe
  const man = GameMap.maneuver;
  if (!CABIN && man && settings.voice) {
    const id = man.at + man.kind + "|" + (GameMap.route && GameMap.route.at);
    if (id !== A.turnId) {
      const first = !A.turnId;
      A.turnId = id;
      A.turnSaid = new Set();
      // acabou de fazer uma curva (ou rota nova) e a próxima está longe
      if (!first && man.dist > 6000 && man.kind !== "arrive") {
        A.turnSaid.add("longe");
        Voice.say(`Siga em frente por ${distSpoken(man.dist, imp)}`);
      }
    }
    const text = man.kind === "arrive" ? "você chegou ao destino" : turnText(man).replace(/^\S+/, (w) => w.toLowerCase());
    const spokenNear = (d) =>
      imp ? (d < 300 ? `${Math.round(d * 3.28084 / 100) * 100} pés` : `${(d / 1609.34).toFixed(1).replace(".", ",")} milha`)
          : d < 1000 ? `${Math.round(d / 50) * 50} metros` : distSpoken(d, imp);
    // a ~27 m/s (100 km/h), cada janela dura vários segundos: não perde o aviso
    // "mantenha-se" (bifurcação) só avisa perto: de longe enchia a viagem de avisos
    if (man.kind.startsWith("slight")) A.turnSaid.add("longe");
    if (man.dist <= 1300 && man.dist > 700 && !A.turnSaid.has("longe")) {
      A.turnSaid.add("longe");
      Voice.say(`Em ${spokenNear(man.dist)}, ${text}`);
    } else if (man.dist <= 350 && man.dist > 90 && !A.turnSaid.has("perto")) {
      A.turnSaid.add("perto");
      A.turnSaid.add("longe");
      Voice.say(`Em ${spokenNear(man.dist)}, ${text}`);
    } else if (man.dist <= 60 && !A.turnSaid.has("agora")) {
      A.turnSaid.add("agora");
      A.turnSaid.add("perto");
      A.turnSaid.add("longe");
      Voice.say(man.kind === "arrive" ? "Você chegou ao destino" : man.kind === "roundabout" ? turnText(man) : turnText(man) + " agora");
    }
  }

  // marcos de distância até o destino
  const dist = nav.estimatedDistance || 0;
  if (key && dist > 0) {
    const value = distOf(dist / 1000, imp);
    for (const m of MILESTONES) {
      if (value <= m && value > m * 0.7 && !A.milestones.has(m)) {
        MILESTONES.filter((x) => x >= m).forEach((x) => A.milestones.add(x));
        const eta = durationSpoken(minutesOf(nav.estimatedTime));
        Voice.say(`Faltam ${distSpoken(dist, imp)} para ${job.destinationCity}${eta ? `, chegada em ${eta}` : ""}`);
        break;
      }
    }
    if (!A.arrived && dist < (imp ? 400 : 300)) {
      A.arrived = true;
      notify({ icon: "🏁", color: "#1e8e3e", title: `Chegando em ${job.destinationCompany}`, body: job.destinationCity, speak: `Você está chegando ao destino, ${job.destinationCompany}, em ${job.destinationCity}` });
    }
  }

  // descanso
  const rest = minutesOf(game.nextRestStopTime);
  for (const m of [60, 30, 10]) {
    if (rest !== null && rest > 0 && rest <= m && rest > m - 8 && !A.restWarned.has(m)) {
      A.restWarned.add(m);
      notify({ icon: "😴", color: "#7e57c2", title: `Descanso em ${m} min`, body: "Procure um estacionamento ou posto para dormir", speak: `Você precisa descansar em ${m} minutos. Procure um lugar para parar.` });
    }
  }
  if (rest > 70) A.restWarned.clear();

  // combustível
  const fuelPct = tr.fuelCapacity ? (tr.fuel / tr.fuelCapacity) * 100 : 100;
  if (!A.fuelLow && fuelPct < 15) {
    A.fuelLow = true;
    const range = tr.fuelAverageConsumption > 0 ? (tr.fuel / tr.fuelAverageConsumption) * 1000 : 0;
    notify({ icon: "⛽", color: "#e37400", title: "Combustível baixo", body: range ? `Autonomia de ${fmtDist(range, imp)}` : `${Math.round(fuelPct)}% no tanque`, speak: `Combustível baixo${range ? `, autonomia de ${distSpoken(range, imp)}` : ""}. Procure um posto.`,
      actions: [{ label: "Ir ao posto mais próximo", run: () => window.goNearestFuel && window.goNearestFuel() }],
    });
  } else if (fuelPct > 25) {
    A.fuelLow = false;
  }

  // eventos do jogo
  for (const e of [...events].sort((a, b) => a.seq - b.seq)) {
    if (e.seq <= A.lastEventSeq) continue;
    A.lastEventSeq = e.seq;
    gameEvent(e, t);
  }
}
telemetryListeners.push(onTelemetry);

function gameEvent(e, t) {
  switch (e.id) {
    case "player.fined": {
      const why = OFFENCES[e.text] || e.text || "infração";
      notify({ icon: "🚓", color: "#d93025", title: `Multa de ${money(e.amount)}`, body: why[0].toUpperCase() + why.slice(1), speak: `Você foi multado em ${moneySpoken(e.amount)} por ${why}` });
      break;
    }
    case "player.tollgate.paid":
      notify({ icon: "🛣️", title: `Pedágio pago: ${money(e.amount)}`, body: "Cobrado automaticamente", speak: `Pedágio de ${moneySpoken(e.amount)}` });
      break;
    case "player.use.ferry":
    case "player.use.train": {
      const what = e.id.endsWith("ferry") ? "Balsa" : "Trem";
      notify({ icon: e.id.endsWith("ferry") ? "⛴️" : "🚆", title: `${what}: ${e.text} → ${e.text2}`, body: `Pago ${money(e.amount)}` });
      break;
    }
    case "job.delivered": {
      const dmg = e.value > 0.005 ? ` · carga ${Math.round(e.value * 100)}% danificada` : "";
      notify({ icon: "✅", color: "#1e8e3e", title: `Entrega concluída: ${money(e.amount)}`, body: `${e.text || "Destino"} · +${e.xp} XP${dmg}`, speak: `Entrega concluída! Você ganhou ${moneySpoken(e.amount)} e ${e.xp} pontos de experiência.` });
      addRecent({ name: dispatcherName(t), kind: "msg", note: "Entrega confirmada" });
      break;
    }
    case "job.cancelled":
      notify({ icon: "❌", color: "#d93025", title: "Entrega cancelada", body: e.amount ? `Multa de ${money(e.amount)}` : "", speak: `Entrega cancelada${e.amount ? `, multa de ${moneySpoken(e.amount)}` : ""}` });
      break;
  }
}

// ---------- Telefone ----------
const recents = CABIN ? [] : store.get("recents", []);
function addRecent(r) {
  recents.unshift({ ...r, time: nowLabel() });
  recents.splice(30);
  store.set("recents", recents);
  if (phoneTab === "recent") renderPhone();
}

function dispatcherName(t) {
  const co = (t && t.job && t.job.sourceCompany) || "";
  return co ? `Despacho ${co}` : "Despacho da transportadora";
}

const CONTACTS = [
  { id: "dispatch", name: () => dispatcherName(lastSeen), sub: "Transportadora", color: "#1a73e8" },
  { id: "shop", name: () => "Oficina 24 horas", sub: "Mecânico e guincho", color: "#e37400" },
  { id: "insurance", name: () => "Seguro do caminhão", sub: "Assistência", color: "#7e57c2" },
  { id: "home", name: () => "Casa", sub: "Família", color: "#1e8e3e" },
];
let lastSeen = null;
telemetryListeners.push((t) => (lastSeen = t));

let phoneTab = "recent";
function renderPhone() {
  const list = $("phone-list");
  list.innerHTML = "";
  const rows = phoneTab === "contacts"
    ? CONTACTS.map((c) => ({ contact: c, title: c.name(), sub: c.sub }))
    : recents.map((r) => ({ contact: CONTACTS.find((c) => c.id === r.id) || CONTACTS[0], title: r.name, sub: `${r.note || ""} · ${r.time}` }));
  if (!rows.length) list.innerHTML = '<div class="msg-empty">Nenhuma ligação ainda</div>';
  for (const r of rows) {
    const b = document.createElement("button");
    b.className = "contact";
    b.innerHTML = '<span class="avatar"></span><div class="c-text"><b></b><span></span></div><span class="glyph g-phone c-call"></span>';
    b.querySelector(".avatar").textContent = r.title[0];
    b.querySelector(".avatar").style.background = r.contact.color;
    b.querySelector("b").textContent = r.title;
    b.querySelector(".c-text span").textContent = r.sub;
    b.onclick = () => startCall(r.contact, "out");
    list.appendChild(b);
  }
}
document.querySelectorAll("#phone-tabs button").forEach((b) => (b.onclick = () => {
  phoneTab = b.dataset.tab;
  document.querySelectorAll("#phone-tabs button").forEach((x) => x.classList.toggle("on", x === b));
  renderPhone();
}));

// O que cada contato "fala" na ligação, com os dados reais da viagem
function callScript(contact) {
  const t = lastSeen || {};
  const imp = imperial(t);
  const job = t.job || {};
  const nav = t.navigation || {};
  const tr = t.truck || {};
  if (contact.id === "dispatch") {
    if (!job.destinationCity) return "Oi, motorista! No momento não temos carga com você. Dá uma olhada no mercado de fretes, tem coisa boa esperando.";
    const eta = durationSpoken(minutesOf(nav.estimatedTime));
    return `Oi, motorista! Aqui é do despacho. Sua carga de ${t.trailer && t.trailer.name ? t.trailer.name : "mercadoria"} vai de ${job.sourceCity} para ${job.destinationCompany}, em ${job.destinationCity}. ` +
      (nav.estimatedDistance > 0 ? `Faltam ${distSpoken(nav.estimatedDistance, imp)}${eta ? `, chegada em ${eta}` : ""}. ` : "") +
      `O frete paga ${moneySpoken(job.income)}. Boa viagem e cuidado na estrada!`;
  }
  if (contact.id === "shop") {
    const worst = Math.max(tr.wearEngine || 0, tr.wearTransmission || 0, tr.wearCabin || 0, tr.wearChassis || 0, tr.wearWheels || 0);
    return worst > 0.1
      ? `Oficina 24 horas, boa tarde. Pelo sistema, seu caminhão está com ${Math.round(worst * 100)}% de desgaste. Passa aqui na próxima oficina pra gente dar uma olhada.`
      : "Oficina 24 horas, boa tarde. Pelo sistema seu caminhão está em ótimo estado. Qualquer coisa é só chamar!";
  }
  if (contact.id === "insurance") return "Seguro do caminhão, em que posso ajudar? Sua apólice está ativa e cobre carga e veículo. Dirija com segurança!";
  return "Oi! Tudo bem aí na estrada? Estamos com saudade. Descansa quando precisar e dirige com cuidado, tá?";
}

let call = null;
function paintCall(c) {
  $("call").hidden = !c.visible;
  if (!c.visible) return;
  if (CABIN) show("phone");
  $("call").classList.toggle("ringing", !!c.ringing);
  $("call-avatar").textContent = (c.name || "?")[0];
  $("call-name").textContent = c.name;
  $("call-state").textContent = c.state;
  $("call-accept").hidden = !c.accept;
}
function callUi(c) {
  paintCall(c);
  mirror("call", { c });
}
function startCall(contact, dir) {
  if (call) endCall(false);
  show("phone");
  const name = contact.name();
  call = { contact, name, dir, start: 0, timer: null, ringTimer: null };
  callUi({ visible: true, ringing: true, name, state: dir === "in" ? "Chamada recebida" : "Chamando…", accept: dir === "in" });
  ring(dir);
  if (dir === "out") call.ringTimer = setTimeout(answer, 2600);
  else call.ringTimer = setTimeout(() => endCall(true), 20000);
}

function ring(dir) {
  if (!call || call.start) return;
  if (dir === "in") { beep(880, 180, 0.07); setTimeout(() => beep(660, 180, 0.07), 220); }
  else beep(440, 400, 0.04);
  call.ringBeep = setTimeout(() => ring(dir), dir === "in" ? 1600 : 2000);
}

function answer() {
  if (!call) return;
  clearTimeout(call.ringTimer);
  clearTimeout(call.ringBeep);
  call.start = Date.now();
  call.timer = setInterval(() => {
    const s = Math.floor((Date.now() - call.start) / 1000);
    callUi({ visible: true, ringing: false, name: call.name, state: `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`, accept: false });
  }, 1000);
  callUi({ visible: true, ringing: false, name: call.name, state: "0:00", accept: false });
  const c = call;
  Voice.say(callScript(c.contact), { force: true }).then(() => setTimeout(() => call === c && endCall(false), 1200));
}

function endCall(missed) {
  if (!call) return;
  clearTimeout(call.ringTimer);
  clearTimeout(call.ringBeep);
  clearInterval(call.timer);
  if (CAN_SPEAK && call.start) speechSynthesis.cancel();
  addRecent({ id: call.contact.id, name: call.name, note: missed ? "Perdida" : call.dir === "in" ? "Recebida" : "Feita" });
  if (missed) notify({ icon: "📞", color: "#d93025", title: "Ligação perdida", body: call.name });
  call = null;
  callUi({ visible: false });
}
$("call-accept").onclick = answer;
$("call-hang").onclick = () => endCall(call && !call.start && call.dir === "in");

function newJob(t) {
  const job = t.job;
  const body = `${job.sourceCity} → ${job.destinationCity} · ${money(job.income)}`;
  if (settings.calls) {
    notify({ icon: "📞", color: "#1a73e8", title: dispatcherName(t), body: "Ligando sobre a nova carga",
      actions: [{ label: "Atender", primary: true, run: () => { if (call) answer(); } }] });
    startCall(CONTACTS[0], "in");
  } else {
    notify({ icon: "📦", color: "#1a73e8", title: "Nova entrega", body, speak: `Nova entrega para ${job.destinationCompany}, em ${job.destinationCity}` });
  }
}

// ---------- Botão do assistente: resumo da viagem ----------
function speakSummary() {
  const t = lastSeen;
  if (!t) return;
  const imp = imperial(t);
  const job = t.job || {};
  const nav = t.navigation || {};
  const tr = t.truck || {};
  const parts = [];
  if (job.destinationCity) {
    parts.push(`Você está indo para ${job.destinationCompany}, em ${job.destinationCity}.`);
    if (nav.estimatedDistance > 0) parts.push(`Faltam ${distSpoken(nav.estimatedDistance, imp)}, chegada em ${durationSpoken(minutesOf(nav.estimatedTime)) || "breve"}.`);
  } else {
    parts.push("Você está sem entrega no momento.");
  }
  const rest = minutesOf(t.game && t.game.nextRestStopTime);
  if (rest > 0) parts.push(`Descanso em ${durationSpoken(rest)}.`);
  if (tr.fuelCapacity) parts.push(`Tanque com ${Math.round((tr.fuel / tr.fuelCapacity) * 100)} por cento.`);
  const text = parts.join(" ");
  $("btn-voice").classList.add("listening");
  showHeadsUp({ icon: "🎙️", color: "#1a73e8", title: "Assistente", body: text });
  Voice.say(text, { force: true }).then(() => $("btn-voice").classList.remove("listening"));
};
$("voice-test").onclick = () => Voice.say("Olá! Eu sou a voz da sua Central. Em duas milhas, pegue a saída à direita.", { force: true });

// ---------- Ignição (tela da cabine) ----------
// Desligar = a tela escurece devagar (some para preto). Ligar = o logo gira por ~2 s e a
// imagem abre suavemente. Usa opacidade para não cortar de repente (que parecia travamento).
let powerOffT = null;
function powerScreen(t) {
  const on = t.demo || !t.truck || t.truck.electricOn !== false;
  const p = $("power");
  if (A.electric === null) {
    A.electric = on;
    p.hidden = on;
    return;
  }
  if (on === A.electric) return;
  A.electric = on;
  clearTimeout(powerOffT);
  if (!on) {
    // tira a ignição: escurece para o preto (sem o logo)
    p.classList.remove("booting");
    p.style.opacity = "0";
    p.hidden = false;
    requestAnimationFrame(() => { p.style.opacity = "1"; });
  } else {
    // deu a partida: logo por ~2 s e a tela abre aparecendo devagar
    p.style.opacity = "1";
    p.hidden = false;
    p.classList.add("booting");
    powerOffT = setTimeout(() => {
      if (!A.electric) return;
      p.style.opacity = "0";
      show("home");
      powerOffT = setTimeout(() => {
        p.hidden = true;
        p.classList.remove("booting");
        p.style.opacity = "";
      }, 360);
    }, 2300);
  }
}

// ---------- Início ----------
const _show = show;
// zera o contador ao abrir as notificações
show = function (view) {
  _show(view);
  if (view === "messages" && !CABIN) {
    unread = 0;
    renderNotes();
    mirror("notes", { notes, unread });
  }
};
renderNotes();
renderPhone();
