// Central de Cabine - apps do celular, estilo Android Auto (scrcpy, cabo USB).
// O app cria no celular uma tela extra deitada só para apps e copia a imagem dela para uma
// memória compartilhada com a página; aqui ela é desenhada nos canvases. A grade escolhe o app;
// toques na imagem viram toques nessa tela (só na central principal).
"use strict";

const AA = {
  state: "desligado",
  image: null,
  pending: false,
  canvases: [$("aa-mini"), $("aa-big")],
  enabled: store.get("aa", true),
  app: null,        // pacote do app aberto na tela extra (null = mostra a grade)
  installed: [],    // pacotes instalados no celular

  status(m) {
    this.state = m.state;
    const on = m.state === "conectado";
    document.documentElement.classList.toggle("aa-on", on);
    const titles = {
      conectado: "Celular conectado",
      conectando: "Conectando ao celular…",
      "sem-celular": "Conecte seu Android",
      "sem-permissao": "Aceite no celular",
      "sem-sdk": "scrcpy não instalado",
      desconectado: "Celular desconectado",
      erro: "Não deu para abrir a tela do celular",
      desligado: "Tela do celular desligada",
    };
    $("aa-help-title").textContent = titles[m.state] || m.state;
    $("aa-help-detail").textContent = m.state === "desligado" ? "Ligue em Ajustes → Tela do celular." : m.detail || "";
    $("acc-aa-status").textContent = on ? "Conectado" : titles[m.state] || m.state;
    this.paused = !!m.paused;
    if (m.phones) this.renderPhones(m.phones);
    $("aa-disconnect").textContent = this.paused ? "Conectar" : "Desconectar";
    $("aa-reconnect").hidden = !this.paused;
    if (on) this.syncNight();
  },

  // celulares ligados no PC: tocar em um troca para ele (só aparece a lista com mais de um)
  renderPhones(list) {
    const box = $("aa-phones");
    box.innerHTML = "";
    if (list.length < 2) return;
    for (const p of list) {
      const b = document.createElement("button");
      b.type = "button";
      b.className = "aa-phone" + (p.on ? " on" : "");
      b.textContent = p.name;
      const s = document.createElement("small");
      s.textContent = (p.wifi ? "Wi-Fi" : "cabo USB") + (p.on ? " · em uso" : " · tocar para usar");
      b.appendChild(s);
      b.onclick = () => Native.send("aaSelect", { id: p.id });
      box.appendChild(b);
    }
  },

  draw() {
    this.pending = false;
    if (!this.image || this.state !== "conectado") return;
    // desenha só os canvases visíveis
    for (const c of this.canvases) {
      if (c.offsetParent !== null) c.getContext("2d").putImageData(this.image, 0, 0);
    }
  },

  frame() {
    if (!this.pending) {
      this.pending = true;
      requestAnimationFrame(() => this.draw());
    }
  },

  // toque: posição dentro da imagem (o canvas usa object-fit: contain)
  tap(e) {
    if (CABIN || this.state !== "conectado" || !this.app) return;
    const c = e.currentTarget;
    const r = c.getBoundingClientRect();
    const scale = Math.min(r.width / c.width, r.height / c.height);
    const iw = c.width * scale, ih = c.height * scale;
    const ox = r.left + (r.width - iw) / 2;
    const oy = r.top + (r.height - ih) / 2;
    const x = (e.clientX - ox) / iw;
    const y = (e.clientY - oy) / ih;
    if (x < 0 || x > 1 || y < 0 || y > 1) return;
    e.stopPropagation();
    Native.send("aaTap", { x, y });
    const dot = document.createElement("span");
    dot.className = "aa-ripple";
    dot.style.left = e.clientX - c.parentElement.getBoundingClientRect().left + "px";
    dot.style.top = e.clientY - c.parentElement.getBoundingClientRect().top + "px";
    c.parentElement.appendChild(dot);
    setTimeout(() => dot.remove(), 500);
  },

  // rodinha / arrastar em cima da tela do celular: junta uns instantes e manda um arrastar de dedo só
  // (cada um é um comando no celular; vários seguidos travavam)
  scroll(c, clientX, clientY, delta) {
    if (this.state !== "conectado" || !this.app) return;
    const r = c.getBoundingClientRect();
    const scale = Math.min(r.width / c.width, r.height / c.height);
    const iw = c.width * scale, ih = c.height * scale;
    const x = (clientX - (r.left + (r.width - iw) / 2)) / iw, y = (clientY - (r.top + (r.height - ih) / 2)) / ih;
    if (x < 0 || x > 1 || y < 0 || y > 1) return;
    this.sc = this.sc || { d: 0, t: 0 };
    this.sc.x = x;
    this.sc.y = y;
    this.sc.d += delta;
    clearTimeout(this.sc.t);
    this.sc.t = setTimeout(() => {
      const s = this.sc;
      // rodinha para cima (delta > 0) = sobe a lista; 60 = um passo da rodinha
      const n = Math.max(-15, Math.min(15, s.d / 60));
      s.d = 0;
      if (n) Native.send("aaScroll", { x: s.x, y: s.y, n: Math.round(n * 100) / 100 });
    }, 50);
  },

  night: null,
  syncNight() {
    const night = document.documentElement.dataset.theme !== "light";
    if (night === this.night) return;
    this.night = night;
    if (!CABIN) Native.send("aaNight", { on: night });
  },
};

if (Native.on) {
  window.chrome.webview.addEventListener("sharedbufferreceived", (e) => {
    const meta = e.additionalData || {};
    if (meta.kind !== "aa") return;
    const buf = e.getBuffer();
    AA.image = new ImageData(new Uint8ClampedArray(buf), meta.w, meta.h);
    for (const c of AA.canvases) if (c.width !== meta.w || c.height !== meta.h) [c.width, c.height] = [meta.w, meta.h];
    AA.frame();
  });
}
Native.listen("aa", (m) => AA.status(m));

// ---------- Grade de apps (como a tela inicial do Android Auto) ----------
// só apps que fazem sentido dirigindo; aparecem os que estiverem instalados no celular
const CAR_APPS = [
  ["com.spotify.music", "Spotify", "#1DB954"],
  ["com.google.android.apps.youtube.music", "YT Music", "#FF0033"],
  ["com.maxrave.simpmusic", "SimpMusic", "#7C4DFF"],
  ["deezer.android.app", "Deezer", "#A238FF"],
  ["com.amazon.mp3", "Amazon Music", "#00A8E1"],
  ["com.waze", "Waze", "#33CCFF"],
  ["com.google.android.apps.maps", "Maps", "#34A853"],
  ["com.whatsapp", "WhatsApp", "#25D366"],
  ["org.telegram.messenger", "Telegram", "#2AABEE"],
  ["com.google.android.apps.messaging", "Mensagens", "#1A73E8"],
  ["com.facebook.orca", "Messenger", "#0084FF"],
  ["com.discord", "Discord", "#5865F2"],
  ["com.google.android.dialer", "Telefone", "#0B8043"],
  ["com.google.android.contacts", "Contatos", "#1967D2"],
  ["com.google.android.youtube", "YouTube", "#FF0000"],
  ["com.audible.application", "Audible", "#F7991C"],
  ["com.google.android.apps.podcasts", "Podcasts", "#4285F4"],
];

function renderAaApps() {
  const list = CAR_APPS.filter(([pkg]) => AA.installed.includes(pkg));
  for (const id of ["aa-apps", "aa-apps-mini"]) {
    const box = $(id);
    box.innerHTML = "";
    if (!list.length) {
      box.innerHTML = '<p class="aa-apps-empty">Procurando apps no celular…</p>';
      continue;
    }
    for (const [pkg, name, color] of list) {
      const b = document.createElement("button");
      b.className = "aa-app";
      b.innerHTML = `<span class="aa-app-ico" style="background:${color}">${name[0]}</span><span class="aa-app-name"></span>`;
      b.querySelector(".aa-app-name").textContent = name;
      b.onclick = (e) => {
        e.stopPropagation();
        openAaApp(pkg);
        if (id === "aa-apps-mini") show("aa");
      };
      box.appendChild(b);
    }
  }
}

function setAaApp(pkg) {
  AA.app = pkg;
  document.documentElement.classList.toggle("aa-app-open", !!pkg);
  const entry = CAR_APPS.find(([p]) => p === pkg);
  $("aa-app-title").textContent = entry ? entry[1] : "";
}

function openAaApp(pkg) {
  if (CABIN) return;
  Native.send("aaApp", { package: pkg });
  setAaApp(pkg);
  mirror("aaApp", { pkg }); // a tela da cabine mostra o mesmo app
}

Native.listen("aaApps", (m) => {
  const apps = Array.isArray(m.apps) ? m.apps : [];
  if (!apps.length) return; // resposta vazia (celular ainda respondendo): fica a lista guardada
  AA.installed = apps;
  store.set("aaApps", apps); // guarda para a próxima vez aparecer na hora
  renderAaApps();
});
Native.listen("mirror", (m) => {
  if (!CABIN) return;
  try {
    const d = JSON.parse(m.json);
    if (d.kind === "aaApp") setAaApp(d.pkg);
  } catch {}
});
$("aa-home").onclick = () => {
  setAaApp(null);
  mirror("aaApp", { pkg: null });
};
// lista da última vez: a grade aparece na hora, sem esperar o celular responder pelo Wi-Fi
AA.installed = store.get("aaApps", []);
renderAaApps();
Native.listen("aaFrame", () => AA.frame());

// na tela inicial, tocar no Android Auto é tocar no celular (não abre a tela cheia)
$("aa-mini").addEventListener("click", (e) => AA.tap(e));
$("aa-big").addEventListener("click", (e) => AA.tap(e));
// rodinha do mouse do PC em cima da tela do celular: rola o app do celular
for (const id of ["aa-mini", "aa-big"])
  $(id).addEventListener("wheel", (e) => {
    if (CABIN || AA.state !== "conectado" || !AA.app) return;
    e.preventDefault();
    AA.scroll(e.currentTarget, e.clientX, e.clientY, -e.deltaY * 0.6);
  }, { passive: false });
$("aa-back").onclick = () => Native.send("aaKey", { name: "back" });

// tema dia/noite do jogo vale também para o Android Auto
telemetryListeners.push(() => AA.syncNight());

$("set-aa").checked = AA.enabled;
$("set-aa").onchange = (e) => {
  AA.enabled = e.target.checked;
  store.set("aa", AA.enabled);
  Native.send("aaEnable", { on: AA.enabled });
};
// a cabine também pergunta (senão, se abriu depois do celular conectar, fica em "Conecte seu Android")
if (CABIN) Native.send("aaStatus");
if (Native.on && !CABIN) {
  if (!AA.enabled) Native.send("aaEnable", { on: false });
  Native.send("aaStatus");
} else if (!Native.on) {
  AA.status({ state: "desligado", detail: "" });
  $("aa-help-detail").textContent = "O Android Auto do celular só funciona no app Central de Cabine para Windows.";
}

// ---------- Notificações do celular (mensagens e ligações) ----------
// O app manda só as novas; aqui aparecem no topo, com botão para abrir o app, e a voz lê
const NOTE_APPS = {
  "com.whatsapp": ["WhatsApp", "#25D366"], "com.whatsapp.w4b": ["WhatsApp Business", "#25D366"],
  "org.telegram.messenger": ["Telegram", "#2AABEE"], "com.google.android.apps.messaging": ["Mensagens", "#1A73E8"],
  "com.android.mms": ["Mensagens", "#1A73E8"], "com.facebook.orca": ["Messenger", "#0084FF"], "com.discord": ["Discord", "#5865F2"],
  "com.instagram.android": ["Instagram", "#E1306C"],
};
let lastCallAt = 0; // última ligação que chegou (os botões do volante atendem/recusam por ela)
Native.listen("aaNote", (m) => {
  if (CABIN || !settings.phoneNotes) return;
  const [app, color] = NOTE_APPS[m.pkg] || ["Telefone", "#0B8043"];
  const who = m.title || app;
  if (m.call) {
    notify({ icon: "📞", color: "#0B8043", title: `Ligação: ${who}`, body: m.text || "Chamando no celular",
      speak: settings.readNotes ? `Ligação de ${who}` : "",
      actions: [
        { label: "Atender", primary: true, run: () => Native.send("call", { answer: true }) },
        { label: "Recusar", run: () => Native.send("call", { answer: false }) },
      ] });
    lastCallAt = Date.now();
    return;
  }
  notify({ icon: "💬", color, title: `${who} · ${app}`, body: m.text,
    speak: settings.readNotes ? `Mensagem de ${who} no ${app}${m.text ? ": " + m.text : ""}` : "",
    actions: [{ label: "Abrir", primary: true, run: () => { openAaApp(m.pkg); show("aa"); } }] });
});

// ---------- Sem fio (QR code), quadros por segundo e tela apagada ----------
const AA_PAIR_TEXT = {
  qr: "Esperando o celular ler o QR…",
  pareando: "Celular encontrado, pareando…",
  conectado: "Conectado sem fio! Pode tirar o cabo.",
  erro: "",
};
// na cabine: QR do tamanho da tela do GPS, borda curta e cinza claro (a tela brilha muito no jogo)
function drawPairQr(text) {
  // borda clara de 4 quadradinhos em volta (a margem que os leitores de QR precisam)
  if (CABIN) {
    QR.draw($("pair-qr"), text, 10, "#b4b4b4", "#000", 4);
    // do tamanho da altura da tela, descontando o zoom da página da cabine (senão passa da tela e corta)
    const z = parseFloat(getComputedStyle(document.documentElement).zoom) || 1;
    const size = Math.floor(Math.min(innerHeight, innerWidth * 0.58) / z);
    $("pair-qr").style.width = $("pair-qr").style.height = size + "px";
    document.querySelector(".pair-box").style.paddingLeft = size + 14 + "px";
  }
  else QR.draw($("pair-qr"), text, 6);
}
function openPair() {
  // o YouTube fica numa janela própria por cima de tudo: sai dele para o QR aparecer
  if (currentView === "youtube") show("settings");
  $("pair-modal").hidden = false;
  // clique que veio da tela da cabine: o QR é o que a cabine gerou (chega do app)
  if (window.__fromCabin) return;
  // gera aqui mesmo e desenha na hora; o app só fica esperando o celular com esse nome e senha
  const r = crypto.getRandomValues(new Uint32Array(2));
  // nome curto: QR menor (versão 2), quadradinhos maiores, mais fácil para o leitor do Android
  const name = "CA" + String(r[0] % 10000).padStart(4, "0");
  const pass = String(r[1] % 1000000).padStart(6, "0");
  drawPairQr(`WIFI:T:ADB;S:${name};P:${pass};;`);
  $("pair-status").textContent = AA_PAIR_TEXT.qr;
  Native.send("aaPair", { name, pass });
}
$("aa-pair-open").onclick = openPair;
// soltar o celular (não reconecta sozinho) / voltar a usar
$("aa-disconnect").onclick = () => Native.send(AA.paused ? "aaConnect" : "aaDisconnect");
$("aa-reconnect").onclick = () => Native.send("aaConnect");
// trocar por outro celular: solta o atual e já abre o QR para o novo (pelo cabo, é só ligar)
$("aa-other").onclick = () => {
  Native.send("aaOther");
  openPair();
};
$("aa-pair-open2").onclick = openPair;
$("pair-close").onclick = () => ($("pair-modal").hidden = true);
// pareamento com código: o PC chama o celular direto (funciona mesmo com rede "Pública" no Windows)
$("pair-code-go").onclick = () => {
  const clean = (v) => v.trim().replace(/\s+/g, "");
  Native.send("aaPairCode", { pair: clean($("pair-addr").value), code: clean($("pair-pin").value), connect: clean($("pair-conn").value) });
  store.set("aaConnAddr", clean($("pair-conn").value));
};
$("pair-conn").value = store.get("aaConnAddr", "");
Native.listen("aaPair", (m) => {
  // a tela da cabine também mostra (o QR vem do app para as duas)
  if (CABIN && m.state === "qr") $("pair-modal").hidden = false;
  // na cabine a tela do GPS brilha muito no jogo: fundo cinza para a câmera do celular não estourar
  if (m.state === "qr" && m.qr) drawPairQr(m.qr);
  // QR venceu (ou deu erro) com a janela aberta: gera outro sozinho
  if (!CABIN && m.state === "erro" && !$("pair-modal").hidden) setTimeout(() => !$("pair-modal").hidden && Native.send("aaPair"), 4000);
  $("pair-status").textContent = m.state === "erro" ? m.detail || "Não deu certo, tente de novo." : AA_PAIR_TEXT[m.state] || m.state;
  if (m.state === "conectado") setTimeout(() => ($("pair-modal").hidden = true), 2500);
});

// Cabine: o QR na tela do painel fica pequeno e torto, e o celular não lê. Com ele aberto, a Central
// aparece grande no meio do jogo (o mesmo "Ampliar"); fechou, volta como a pessoa deixou.
if (CABIN) {
  let big = false;
  setInterval(() => {
    const open = !$("pair-modal").hidden;
    if (open === big) return;
    big = open;
    // force: aparece mesmo com o modo tela desligado (o QR tem que ficar na frente até o celular ler)
    Native.send("lupa", { on: open || store.get("cabPin", false), force: open });
    if (open) $("pair-status").textContent = "QR ampliado no meio do jogo: aponte o celular para o monitor";
  }, 400);
}

// 60 quadros só em PC com processador bom (8 núcleos ou mais); senão 30
function aaFps() {
  const v = store.get("aaFps", "auto");
  // automático = 30: 60 quadros decodificados pelo processador esquentam junto com o jogo
  if (v === "auto") return 30;
  return Number(v) || 30;
}
function sendAaOptions() {
  if (!CABIN) Native.send("aaOptions", { fps: aaFps(), screenOff: !!store.get("aaScreenOff", false) });
}
$("set-aa-fps").value = store.get("aaFps", "auto");
$("set-aa-screenoff").checked = !!store.get("aaScreenOff", false);
$("set-aa-fps").onchange = (e) => { store.set("aaFps", e.target.value); sendAaOptions(); };
$("set-aa-screenoff").onchange = (e) => { store.set("aaScreenOff", e.target.checked); sendAaOptions(); };
if (Native.on) sendAaOptions();
