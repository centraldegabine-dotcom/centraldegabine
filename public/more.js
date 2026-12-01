// Central de Cabine - botões do volante, segunda tela no tablet, avisos de balança/pedágio, batida e
// oficina, lembrete de pausa, estilos do painel do motorista e exportar o histórico.
"use strict";

const more = {
  dashStyle: store.get("dashStyle", "modern"),
  warnWeigh: store.get("warnWeigh", true),
  warnDamage: store.get("warnDamage", true),
  warnService: store.get("warnService", true),
  breakMin: store.get("breakMin", 120),
  lan: store.get("lan", false),
  joyMap: store.get("joyMap", {}), // "volante:botão" -> função
};
Object.assign(settings, more);

for (const [id, key] of [["set-warn-weigh", "warnWeigh"], ["set-warn-damage", "warnDamage"], ["set-warn-service", "warnService"]]) {
  $(id).checked = settings[key];
  $(id).onchange = (e) => { settings[key] = e.target.checked; store.set(key, settings[key]); };
}

// ---------- Botões do volante ----------
const JOY_ACTIONS = [
  ["voice", "Comando de voz"], ["next", "Próxima música"], ["prev", "Música anterior"], ["pause", "Pausar / tocar"],
  ["view", "Trocar de tela"], ["home", "Tela inicial"], ["map", "Mapa"], ["answer", "Atender ligação"], ["decline", "Recusar / desligar ligação"],
];
const VIEW_CYCLE = ["home", "map", "trip", "drive", "spotify", "youtube", "aa", "radio"];
let joyLearning = null;

function joyLabel(action) {
  const key = Object.keys(settings.joyMap).find((k) => settings.joyMap[k] === action);
  if (!key) return "nenhum";
  const [dev, button] = key.split(":");
  return `controle ${Number(dev) + 1} · botão ${button}`;
}
function renderJoyList() {
  $("joy-list").innerHTML = JOY_ACTIONS.map(([a, name]) => `
    <div class="row"><span>${name} <span class="small">${joyLearning === a ? "aperte o botão agora…" : joyLabel(a)}</span></span>
      <span class="joy-btns"><button type="button" data-learn="${a}">${joyLearning === a ? "Cancelar" : "Definir"}</button>
      <button type="button" data-clear="${a}">Limpar</button></span></div>`).join("");
}
$("joy-list").addEventListener("click", (e) => {
  const learn = e.target.closest("[data-learn]"), clear = e.target.closest("[data-clear]");
  if (learn) joyLearning = joyLearning === learn.dataset.learn ? null : learn.dataset.learn;
  if (clear) {
    for (const k of Object.keys(settings.joyMap)) if (settings.joyMap[k] === clear.dataset.clear) delete settings.joyMap[k];
    store.set("joyMap", settings.joyMap);
  }
  renderJoyList();
});
renderJoyList();

function runJoyAction(action) {
  switch (action) {
    case "voice": return $("btn-voice").click();
    case "next": return Native.send("media", { action: "next" });
    case "prev": return Native.send("media", { action: "previous" });
    case "pause": return Native.send("media", { action: "playpause" });
    case "view": return show(VIEW_CYCLE[(VIEW_CYCLE.indexOf(currentView) + 1) % VIEW_CYCLE.length]);
    case "home": return show("home");
    case "map": return show("map");
    // só mexe na ligação se uma chegou há pouco (o botão não atende nada sem querer)
    case "answer": if (Date.now() - lastCallAt < 60000) Native.send("call", { answer: true }); return;
    case "decline": if (Date.now() - lastCallAt < 3600000) Native.send("call", { answer: false }); return;
  }
}
Native.listen("joy", (m) => {
  if (CABIN) return;
  const key = `${m.dev}:${m.button}`;
  if (joyLearning) {
    for (const k of Object.keys(settings.joyMap)) if (settings.joyMap[k] === joyLearning) delete settings.joyMap[k];
    settings.joyMap[key] = joyLearning;
    store.set("joyMap", settings.joyMap);
    joyLearning = null;
    beep(1000, 80, 0.05);
    renderJoyList();
    return;
  }
  if (settings.joyMap[key]) runJoyAction(settings.joyMap[key]);
});

// ---------- Segunda tela (tablet) ----------
if (!Native.on || CABIN) {
  $("set-lan").disabled = true;
  $("lan-status").textContent = Native.on ? "" : "Esta já é a segunda tela (ou o navegador do PC).";
}
$("set-lan").checked = settings.lan;
$("set-lan").onchange = (e) => {
  settings.lan = e.target.checked;
  store.set("lan", settings.lan);
  Native.send("lanServer", { on: settings.lan });
};
Native.listen("lan", (m) => {
  if (CABIN) return;
  $("lan-box").hidden = !m.on || !m.url;
  $("lan-status").textContent = m.on ? (m.url ? "Segunda tela ligada." : "Ligada, mas não achei o endereço do PC na rede.")
    : settings.lan ? "Não deu para ligar: a porta 8090 está ocupada por outro programa." : "";
  if (m.url) {
    $("lan-url").textContent = m.url;
    QR.draw($("lan-qr"), m.url, 5);
  }
});
if (Native.on && !CABIN && settings.lan) Native.send("lanServer", { on: true });

// ---------- Avisos: balança, pedágio, batida, oficina, pausa ----------
const W = { announced: new Set(), wear: null, cargo: null, trailer: null, hitAt: 0, serviceWarned: false, drivenMs: 0, lastAt: 0, idleSince: 0, breaks: 0 };

function truckWearOf(tr) {
  return Math.max(tr.wearEngine || 0, tr.wearTransmission || 0, tr.wearCabin || 0, tr.wearChassis || 0, tr.wearWheels || 0);
}

function warnings(t) {
  if (CABIN || t.demo) return;
  const tr = t.truck || {}, trl = t.trailer || {}, game = t.game || {};
  const imp = imperial(t);
  const now = Date.now();

  // lembrete de pausa: conta o tempo real dirigindo; parado mais de 10 min (ou jogo pausado), zera
  const dt = Math.min(2000, now - (W.lastAt || now));
  W.lastAt = now;
  if (!game.paused && Math.abs(tr.speed || 0) > 1) {
    W.drivenMs += dt;
    W.idleSince = 0;
  } else {
    if (!W.idleSince) W.idleSince = now;
    if (now - W.idleSince > 600000) { W.drivenMs = 0; W.breaks = 0; }
  }
  if (settings.breakMin > 0 && W.drivenMs > settings.breakMin * 60000 * (W.breaks + 1)) {
    W.breaks++;
    const h = Math.round((W.drivenMs / 3600000) * 10) / 10;
    notify({ icon: "☕", color: "#795548", title: "Hora de uma pausa", body: `Você está jogando há ${String(h).replace(".", ",")} h sem parar`,
      speak: `Você está dirigindo há ${durationSpoken(Math.round(W.drivenMs / 60000))}. Que tal uma pausa para esticar as pernas e beber uma água?` });
  }
  if (game.paused) return;

  // batida: o dano sobe de uma vez (mais de 1% entre duas leituras)
  const wear = truckWearOf(tr), cargo = trl.attached ? trl.cargoDamage || 0 : null, trailer = trl.attached ? trl.wear || 0 : null;
  // (só andando: trocar de caminhão ou engatar reboque também muda o dano, parado)
  if (settings.warnDamage && W.wear !== null && now - W.hitAt > 8000 && Math.abs(tr.speed || 0) > 3) {
    const dT = wear - W.wear, dC = cargo !== null && W.cargo !== null ? cargo - W.cargo : 0, dR = trailer !== null && W.trailer !== null ? trailer - W.trailer : 0;
    if (dT > 0.01 || dC > 0.01 || dR > 0.01) {
      W.hitAt = now;
      const parts = [];
      if (dT > 0.01) parts.push(`caminhão +${Math.round(dT * 100)}%`);
      if (dR > 0.01) parts.push(`reboque +${Math.round(dR * 100)}%`);
      if (dC > 0.01) parts.push(`carga +${Math.round(dC * 100)}%`);
      notify({ icon: "💥", color: "#d93025", title: "Batida!", body: parts.join(" · "),
        speak: `Cuidado, batida. ${parts.join(", ").replace(/\+/g, "mais ").replace(/%/g, " por cento")}.` });
    }
  }
  W.wear = wear; W.cargo = cargo; W.trailer = trailer;

  // desgaste alto: lembra da oficina (uma vez, até consertar)
  if (settings.warnService && wear >= 0.15 && !W.serviceWarned) {
    W.serviceWarned = true;
    const s = typeof Places !== "undefined" && tr.placement && Places.ready ? Places.ahead("service", truckPos(t), 1)[0] : null;
    notify({ icon: "🔧", color: "#5f6368", title: `Desgaste alto: ${Math.round(wear * 100)}%`,
      body: s ? `Oficina a ${fmtDist(s.dist, imp)}` : "Passe numa oficina",
      speak: `O caminhão está com ${Math.round(wear * 100)} por cento de desgaste.${s ? ` Tem uma oficina daqui a ${distSpoken(s.dist, imp)}.` : " Passe numa oficina."}` });
  }
  if (wear < 0.08) W.serviceWarned = false;

  // balança e pedágio a ~2 mi (3 km) à frente
  if (settings.warnWeigh && typeof Places !== "undefined" && Places.ready && tr.placement) {
    for (const kind of ["weigh", "toll"]) {
      const p = Places.ahead(kind, truckPos(t), 1)[0];
      if (!p || p.dist > 3200 || p.dist < 150) continue;
      const id = `${kind}:${p.x},${p.z}`;
      if (W.announced.has(id)) continue;
      W.announced.add(id);
      const what = kind === "weigh" ? "Balança" : "Pedágio";
      notify({ icon: kind === "weigh" ? "⚖️" : "🛣️", color: PLACE_KINDS[kind].color, title: `${what} em ${fmtDist(p.dist, imp)}`,
        body: kind === "weigh" ? "Fique na faixa da direita se ela estiver aberta" : "Prepare-se para reduzir",
        speak: `${what} em ${distSpoken(p.dist, imp)}${kind === "weigh" ? ". Fique atento à placa: se estiver aberta, entre pela direita." : "."}` });
    }
  }
}
telemetryListeners.push(warnings);

const breakSel = $("set-break");
breakSel.value = String(settings.breakMin);
breakSel.onchange = () => { settings.breakMin = Number(breakSel.value); store.set("breakMin", settings.breakMin); };

// ---------- Estilos do painel do motorista ----------
// marcas do ponteiro (estilo clássico): 11 tracinhos ao longo do arco
for (const g of document.querySelectorAll("#view-drive .dv-gauge svg")) {
  let ticks = "";
  for (let i = 0; i <= 10; i++) {
    const a = (150 + i * 24) * Math.PI / 180;
    const r0 = i % 5 ? 64 : 58, r1 = 71;
    ticks += `<line class="dv-tick" x1="${100 + r0 * Math.cos(a)}" y1="${100 + r0 * Math.sin(a)}" x2="${100 + r1 * Math.cos(a)}" y2="${100 + r1 * Math.sin(a)}"/>`;
  }
  g.insertAdjacentHTML("beforeend", ticks);
}
function applyDashStyle() {
  const v = $("view-drive");
  for (const s of ["modern", "minimal", "classic"]) v.classList.toggle("dv-" + s, settings.dashStyle === s);
}
$("set-dash-style").value = settings.dashStyle;
$("set-dash-style").onchange = (e) => {
  settings.dashStyle = e.target.value;
  store.set("dashStyle", settings.dashStyle);
  applyDashStyle();
  mirror("dashStyle", { style: settings.dashStyle });
};
Native.listen("mirror", (m) => {
  if (!CABIN) return;
  try {
    const d = JSON.parse(m.json);
    if (d.kind === "dashStyle") { settings.dashStyle = d.style; applyDashStyle(); }
  } catch {}
});
applyDashStyle();

// ---------- Exportar o histórico (CSV para o Excel, separado por ";") ----------
$("hist-export").onclick = () => {
  const imp = imperial(lastTelemetry);
  const unit = imp ? "mi" : "km";
  const cell = (v) => `"${String(v ?? "").replace(/"/g, '""')}"`;
  const num = (v, d = 0) => (Number(v) || 0).toFixed(d).replace(".", ",");
  const rows = [["Data", "Situação", "Origem", "Empresa de origem", "Destino", "Empresa de destino", "Carga", `Distância (${unit})`,
    "Dirigindo (min)", `Combustível (${imp ? "gal" : "L"})`, "Ganho ($)", "XP", "Multas ($)", "Pedágios ($)", "Dano na carga (%)", "Nota econômica"]];
  for (const r of Trip.history) {
    rows.push([new Date(r.date).toLocaleString("pt-BR"), r.delivered ? "Entregue" : "Cancelada", r.from, r.fromCo, r.to, r.toCo, r.cargo,
      num(distOf(r.km, imp), 1), r.driveMin, num(imp ? r.fuel * 0.264172 : r.fuel), r.income, r.xp, r.fines, r.tolls,
      num((r.damage || 0) * 100, 1), r.eco ?? ""]);
  }
  const csv = "﻿" + rows.map((row) => row.map(cell).join(";")).join("\r\n");
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([csv], { type: "text/csv;charset=utf-8" }));
  a.download = `viagens-central-ats-${new Date().toISOString().slice(0, 10)}.csv`;
  document.body.appendChild(a);
  a.click();
  setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
};

// ---------- Segunda tela na cabine: GPS de celular ou navegador portátil ----------
// A central principal liga a página extra no app e diz qual tela ela mostra (pelo espelho).
// ligada por padrão: o app só abre a página quando a DLL acha o acessório na cabine
const screen2 = { on: store.get("s2on", true), view: store.get("s2view", "map") };
if (!CABIN) {
  $("set-s2").checked = screen2.on;
  $("set-s2-view").value = screen2.view;
  const send = () => {
    Native.send("screen2", { on: screen2.on });
    mirror("screen2", { view: screen2.view });
  };
  $("set-s2").onchange = (e) => { screen2.on = e.target.checked; store.set("s2on", screen2.on); send(); };
  $("set-s2-view").onchange = (e) => { screen2.view = e.target.value; store.set("s2view", screen2.view); send(); };
  if (Native.on) {
    send();
    // a página extra pode abrir depois: repete qual tela mostrar
    setInterval(() => screen2.on && mirror("screen2", { view: screen2.view }), 5000);
    // o app abriu a segunda tela sozinho: manda já qual tela mostrar
    Native.listen("screen2Auto", () => setTimeout(() => mirror("screen2", { view: screen2.view }), 1500));
  }
}
if (SCREEN2) {
  Native.listen("mirror", (m) => {
    try {
      const d = JSON.parse(m.json);
      if (d.kind === "screen2" && d.view !== currentView) show(d.view);
    } catch {}
  });
}

// ---------- Relatório para suporte ----------
// Ajustes da Central (sem nada de login), a tela atual e o último estado do jogo, para ir junto com os
// relatórios que o app junta numa pasta da Área de Trabalho.
let diagLastT = null;
telemetryListeners.push((t) => (diagLastT = t));
$("diag-btn").onclick = () => {
  if (!Native.on) { $("diag-status").textContent = "O relatório funciona no app Central de Cabine."; return; }
  // login, pesquisas, endereço e apps do celular, playlists: nada disso vai para o relatório
  const secret = /tok|pkce|client|pass|senha|code|recent|addr|apps|lists|^spotify$|cookie|login/i;
  const saved = {};
  for (let i = 0; i < localStorage.length; i++) {
    const k = localStorage.key(i);
    if (!k.startsWith("central-ats:")) continue;
    const name = k.slice(12);
    if (secret.test(name) || /^(trail|history|spLib|diary)/i.test(name)) continue; // login e listas grandes ficam de fora
    saved[name] = localStorage.getItem(k).slice(0, 300);
  }
  const t = diagLastT || {};
  const info = {
    tela: currentView,
    jogo: t.demo ? "modo demonstração" : t.connected === false ? "sem telemetria" : "conectado",
    caminhao: t.truck ? `${t.truck.make || ""} ${t.truck.model || ""}`.trim() : "",
    pausado: !!(t.game && t.game.paused),
    janela: `${innerWidth}x${innerHeight}`,
    ajustes: saved,
  };
  $("diag-status").textContent = "Juntando os relatórios…";
  Native.send("diag", { info: JSON.stringify(info, null, 2) });
};
Native.listen("diag", (m) => {
  $("diag-status").textContent = m.dir ? `Pronto: pasta "${m.dir.split("\\").pop()}" na Área de Trabalho. Mande os arquivos dela.` : "Não consegui criar a pasta na Área de Trabalho.";
});

// ---------- Rádio no volante e na voz; pesquisar no YouTube e tocar no Spotify falando ----------
JOY_ACTIONS.push(["radioNext", "Próxima rádio"], ["radioPrev", "Rádio anterior"]);
renderJoyList();
const _runJoyRadio = runJoyAction;
runJoyAction = function (a) {
  if (a === "radioNext") return Radio.step(1);
  if (a === "radioPrev") return Radio.step(-1);
  return _runJoyRadio(a);
};

const _runVoiceMore = runVoiceCommand;
runVoiceCommand = function (cmd) {
  if (cmd === "radionext") return Radio.step(1);
  if (cmd === "radioprev") return Radio.step(-1);
  if (cmd === "ytsearch" || cmd === "spsearch") {
    const yt = cmd === "ytsearch";
    const ask = yt ? "O que você quer ver no YouTube?" : "O que você quer ouvir?";
    answer(ask);
    // espera a Central terminar de perguntar, para não ouvir a própria voz
    setTimeout(() => Native.send("voiceFree", { purpose: yt ? "yt" : "sp" }), 900 + ask.length * 55);
    return;
  }
  return _runVoiceMore(cmd);
};

Native.listen("voiceFree", (m) => {
  if (CABIN) return;
  if (m.state === "ouvindo") {
    beep(880, 60, 0.05);
    showHeadsUp({ icon: "🎙️", color: "#1a73e8", title: "Pode falar…", body: m.purpose === "yt" ? "O que pesquisar no YouTube" : "Uma música, artista, gênero ou playlist" });
    return;
  }
  if (m.state === "nada") return answer("Não entendi. Tente de novo.");
  if (m.state === "erro") return showHeadsUp({ icon: "🎙️", color: "#d93025", title: "Pesquisa por voz", body: m.detail || "Não deu para ouvir" });
  if (m.purpose === "yt") {
    show("youtube");
    setTimeout(() => ytSearch(m.text), 500);
  } else {
    spVoicePlay(m.text);
  }
});

// ---------- Manutenção: quanto cada peça gasta e quando vai precisar de oficina ----------
// Guarda, por caminhão, o desgaste e o hodômetro do começo da medição. Com 30 km rodados dá para
// estimar o ritmo (% por 1000 km) e quantos km faltam até 10% (a partir daí o caminhão começa a
// perder desempenho e o conserto fica caro). Se o desgaste baixar, foi consertado: a medição recomeça.
const MAINT_PARTS = [["Motor", "wearEngine"], ["Câmbio", "wearTransmission"], ["Cabine", "wearCabin"], ["Chassi", "wearChassis"], ["Rodas", "wearWheels"]];
const MAINT_LIMIT = 0.1;
const maint = store.get("maint", {});
let maintSaved = 0;
function maintTrack(t) {
  const tr = t.truck || {};
  if (t.demo || !tr.odometer || !tr.model) return null;
  const key = `${tr.make || ""} ${tr.model}`.trim();
  const m = (maint[key] ||= {});
  const out = [];
  for (const [name, field] of MAINT_PARTS) {
    const w = tr[field] || 0;
    let s = m[field];
    if (!s || w < s.w - 0.002) s = m[field] = { w, odo: tr.odometer };  // primeira vez ou consertou
    const km = tr.odometer - s.odo;
    const rate = km > 30 ? (w - s.w) / km : null;  // desgaste por km
    const left = rate > 0 && w < MAINT_LIMIT ? (MAINT_LIMIT - w) / rate : null;
    out.push({ name, w, rate, left });
  }
  if (Date.now() - maintSaved > 30000) { maintSaved = Date.now(); store.set("maint", maint); }
  return out;
}
function maintRender(t) {
  const parts = maintTrack(t);
  if (!parts) { $("t-maint").innerHTML = '<span class="small">Aparece quando você estiver dirigindo.</span>'; $("t-shop").textContent = ""; return; }
  const imp = imperial(t);
  $("t-maint").innerHTML = parts.map((p) => {
    const pct = Math.round(p.w * 100);
    const cls = p.w >= MAINT_LIMIT ? "bad" : p.w >= 0.05 ? "warn" : "ok";
    const info = p.w >= MAINT_LIMIT ? "precisa de oficina"
      : p.left !== null ? `10% em ~${fmtDist(p.left * 1000, imp)}`
      : p.rate === 0 ? "não está gastando" : "medindo…";
    return `<div class="maint-row ${cls}"><span>${p.name}</span><div class="maint-bar"><i style="width:${Math.min(100, (p.w / 0.2) * 100)}%"></i></div><b>${pct}%</b><small>${info}</small></div>`;
  }).join("");
  const tr = t.truck || {};
  const s = typeof Places !== "undefined" && tr.placement && Places.ready ? Places.ahead("service", truckPos(t), 1)[0] : null;
  $("t-shop").textContent = s ? `🔧 Oficina mais perto${s.onRoute ? " na rota" : ""}: ${fmtDist(s.dist, imp)}` : "";
}
telemetryListeners.push((t) => {
  if (viewOn("truck")) maintRender(t);
  else maintTrack(t);  // continua medindo com a tela fechada
});

// ---------- Calibrar a tela do GPS (caminhões de mod) ----------
// A DLL desenha uma grade 8x8 (casas "linha coluna", 128 px cada numa tela de 1024) só nesse caminhão;
// os cantos que o jogador vê dizem a área da tela do painel
(() => {
  const steps = $("calib-steps"), status = $("calib-status");
  const cell = (v) => (/^[0-7]{2}$/.test(v.trim()) ? [Number(v.trim()[0]), Number(v.trim()[1])] : null);
  $("calib-start").onclick = () => {
    if (!Native.on) return (status.textContent = "Só no app da Central para Windows, com o jogo aberto");
    Native.send("calib", { step: "start" });
  };
  $("calib-cancel").onclick = () => Native.send("calib", { step: "cancel" });
  $("calib-save").onclick = () => {
    const a = cell($("calib-a").value), b = cell($("calib-b").value);
    if (!a || !b) return (status.textContent = "Digite os dois números como aparecem (de 00 a 77)");
    // a grade tem 8x8 casas em qualquer tamanho: no painel 128 px cada, no celular 32x64.
    // o resto da opção ("tela_inteira proporcao=1280x720") vai junto com a área
    const opt = $("calib-screen").value.trim();
    const sp = opt.indexOf(" ");
    const size = sp < 0 ? opt : opt.slice(0, sp);
    const extra = sp < 0 ? "" : opt.slice(sp + 1);
    const [W, H] = size.split("x").map(Number);
    const cw = W / 8, ch = H / 8;
    const x0 = Math.min(a[1], b[1]) * cw, x1 = (Math.max(a[1], b[1]) + 1) * cw;
    const y0 = Math.min(a[0], b[0]) * ch, y1 = (Math.max(a[0], b[0]) + 1) * ch;
    Native.send("calib", { step: "save", area: `${size} ${x0} ${y0} ${x1} ${y1} ${$("calib-flip").value} ${extra}`.replace(/\s+/g, " ").trim() });
  };
    Native.listen("calib", (m) => {
    // as telas que o caminhão tem no .ini (painel, tela inteira, acessório) viram a lista "Qual tela"
    if (m.state === "grade" && m.screens && m.screens.length) {
      $("calib-screen").innerHTML = m.screens
        .map((s) => `<option value="${s.size} ${s.extra}">${s.label} (${s.size})</option>`)
        .join("");
    }
    steps.hidden = m.state !== "grade";
    status.classList.toggle("warn", m.state === "erro");
    status.textContent = m.state === "grade" ? `Calibrando ${m.truck}: a grade aparece no GPS em uns segundos.`
      : m.state === "salvo" ? `Pronto! A Central agora encaixa na tela do ${m.truck}.`
      : m.state === "cancelado" ? "Calibração cancelada." : m.text || "Não deu certo";
  });

  // Auto-orientação: conserta sozinho a Central de cabeça para baixo / espelhada na tela deste caminhão
  const autoBtn = $("calib-auto"), autoStatus = $("calib-auto-status");
  autoBtn.onclick = () => {
    if (!Native.on) return (autoStatus.textContent = "Só no app da Central para Windows, com o jogo aberto");
    autoStatus.hidden = false;
    autoStatus.textContent = "Fique na câmera de dentro, olhando o GPS: a tela pisca listras pretas e brancas por uns 6 segundos…";
    Native.send("autoOrient", {});
  };
  Native.listen("autoOrient", (m) => {
    if (CABIN) return;
    autoStatus.hidden = false;
    if (m.state === "medindo") {
      autoStatus.classList.remove("warn");
      autoStatus.textContent = `Medindo a tela do ${m.truck || "caminhão"}. Não mexa no jogo por um instante…`;
    } else if (m.state === "pronto") {
      autoStatus.classList.remove("warn");
      const what = !m.flipx && !m.flipy ? "já estava certa" : `foi corrigida${m.flipx ? " (espelhada)" : ""}${m.flipy ? " (de cabeça para baixo)" : ""}`;
      autoStatus.textContent = `Pronto! Medi o tamanho da tela e a orientação ${what}. Vale para este caminhão a partir de agora.`;
    } else if (m.state === "erro") {
      autoStatus.classList.add("warn");
      autoStatus.textContent = m.text || "Não deu certo";
    }
  });
})();

// ---------- Tamanho das letras na tela do painel ----------
// A tela do painel tem poucos pixels (512x256 em vários caminhões). A página da cabine fica no tamanho
// de sempre (layout de cabine, com a barra lateral) e só ela é ampliada com zoom do CSS; encolher a
// página (RasterizationScale) jogava a central no layout de tela estreita, com a barra embaixo.
(() => {
  const seg = $("set-cab-size");
  const apply = () => {
    const v = store.get("cabZoom", "1.15");
    seg.querySelectorAll("button").forEach((b) => b.classList.toggle("on", b.dataset.v === v));
    if (CABIN && !SCREEN2) {
      const html = document.documentElement;
      html.style.zoom = v;
      html.style.setProperty("--cabz", v);
      html.classList.toggle("cab-z", Number(v) > 1);
    }
    if (Native.on && !CABIN) Native.send("cabinScale", { v: 1.3 });  // volta a escala de sempre
  };
  seg.querySelectorAll("button").forEach((b) => (b.onclick = () => { store.set("cabZoom", b.dataset.v); apply(); mirror("cabZoom", { v: b.dataset.v }); }));
  if (CABIN) Native.listen("mirror", (m) => { try { const d = JSON.parse(m.json); if (d.kind === "cabZoom") { store.set("cabZoom", d.v); apply(); } } catch {} });
  // a cabine pode abrir antes de a principal mandar: a principal repete de vez em quando
  if (Native.on && !CABIN) setInterval(() => mirror("cabZoom", { v: store.get("cabZoom", "1.15") }), 10000);
  apply();
})();
