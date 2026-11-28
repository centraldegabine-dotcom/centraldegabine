// Central ATS - YouTube: controles grandes do vídeo (tocar/pausar, 10 s, próximo, legendas, barra de
// tempo) e um teclado na tela para pesquisar, porque na cabine não tem teclado.
// O app manda o estado do vídeo ("ytState") para as duas páginas. O teclado mora na central principal;
// a cabine recebe o que foi digitado pelo espelho e os toques nela viram cliques na principal.
"use strict";

const PLAY_D = "M8 5v14l11-7z";
const PAUSE_D = "M7 5h4v14H7zM13 5h4v14h-4z";
let ytState = null;
let ytStateAt = 0;

function ytClock(s) {
  s = Math.max(0, Math.floor(s || 0));
  const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), ss = String(s % 60).padStart(2, "0");
  return h ? `${h}:${String(m).padStart(2, "0")}:${ss}` : `${m}:${ss}`;
}

function ytRenderBar() {
  const s = ytState;
  const on = !!(Native.on && s && s.watch);
  $("yt-bar").hidden = !on;
  if (!on) return;
  // entre um estado e outro o tempo anda sozinho (o app manda a cada ~0,7 s)
  const t = s.paused ? s.t : Math.min(s.d || Infinity, s.t + (Date.now() - ytStateAt) / 1000);
  const pct = s.d ? (t / s.d) * 100 : 0;
  $("yt-seek-fill").style.width = pct + "%";
  $("yt-seek-knob").style.left = pct + "%";
  $("yt-time").textContent = s.d ? `${ytClock(t)} / ${ytClock(s.d)}` : "AO VIVO";
  $("yt-play-path").setAttribute("d", s.paused ? PLAY_D : PAUSE_D);
  $("yt-next").hidden = !s.next;
  $("yt-cc").hidden = !s.cc;
  $("yt-cc").classList.toggle("on", !!s.ccOn);
}
Native.listen("ytState", (m) => {
  ytState = m.s;
  ytStateAt = Date.now();
  ytRenderBar();
});
setInterval(() => ytState && !ytState.paused && ytRenderBar(), 250);

// tocar na barra pula para aquele ponto
$("yt-seek").addEventListener("click", (e) => {
  if (CABIN || !ytState || !ytState.d) return;
  const r = e.currentTarget.getBoundingClientRect();
  const f = Math.min(1, Math.max(0, (e.clientX - r.left) / r.width));
  Native.send("youtubeNav", { action: "seekTo", value: f });
  ytState.t = f * ytState.d;
  ytStateAt = Date.now();
  ytRenderBar();
});

// ---------- Teclado na tela ----------
const KB_ROWS = [
  ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
  ["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"],
  ["a", "s", "d", "f", "g", "h", "j", "k", "l", "ç"],
  ["z", "x", "c", "v", "b", "n", "m", "-", "'", "⌫"],
];
const KB_ACCENTS = [
  ["á", "à", "â", "ã", "é", "ê", "í", "ó", "ô", "õ"],
  ["ú", "ü", "ç", "ñ", "!", "?", ",", ".", "&", "⌫"],
];
const ytKb = { open: false, text: "", acc: false };

function ytKbRender() {
  $("yt-kb").hidden = !ytKb.open;
  document.documentElement.classList.toggle("yt-kb-open", ytKb.open);
  if (!ytKb.open) return;
  $("yt-kb-text").textContent = ytKb.text;
  $("yt-kb-text").classList.toggle("empty", !ytKb.text);
  // últimas pesquisas: tocar já pesquisa
  const recent = store.get("ytRecent", []);
  $("yt-kb-recent").innerHTML = "";
  for (const q of recent) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "yt-chip";
    b.textContent = q;
    b.onclick = () => ytSearch(q);
    $("yt-kb-recent").appendChild(b);
  }
  const keys = $("yt-kb-keys");
  keys.innerHTML = "";
  const rows = ytKb.acc ? [KB_ROWS[0], ...KB_ACCENTS] : KB_ROWS;
  for (const row of rows) {
    const r = document.createElement("div");
    r.className = "yt-kb-row";
    for (const k of row) r.appendChild(ytKey(k, k === "⌫" ? "wide" : ""));
    keys.appendChild(r);
  }
  const last = document.createElement("div");
  last.className = "yt-kb-row";
  last.append(ytKey(ytKb.acc ? "abc" : "áé", "wide"), ytKey("espaço", "space"), ytKey("Pesquisar", "go"));
  keys.appendChild(last);
}

function ytKey(k, cls) {
  const b = document.createElement("button");
  b.type = "button";
  b.className = "yt-key " + cls;
  b.textContent = k;
  b.onclick = () => ytKbPress(k);
  return b;
}

function ytKbPress(k) {
  if (CABIN) return;
  if (k === "⌫") ytKb.text = ytKb.text.slice(0, -1);
  else if (k === "espaço") ytKb.text += ytKb.text && !ytKb.text.endsWith(" ") ? " " : "";
  else if (k === "áé" || k === "abc") ytKb.acc = !ytKb.acc;
  else if (k === "Pesquisar") return ytSearch(ytKb.text);
  else if (ytKb.text.length < 80) ytKb.text += k;
  ytKbSync();
}

function ytKbSync() {
  ytKbRender();
  mirror("ytKb", { kb: ytKb });
}

function ytKbOpen(open) {
  if (CABIN) return;
  ytKb.open = open;
  if (open) { ytKb.text = ""; ytKb.acc = false; }
  // o YouTube de verdade é uma janela por cima desta área: some enquanto o teclado está aberto
  if (typeof ytVisible !== "undefined") {
    if (open) Native.send("youtube", { show: false });
    else if (ytVisible) sendYouTubeRect();
  }
  ytKbSync();
}

function ytSearch(q) {
  if (CABIN) return;
  q = String(q || "").trim();
  if (!q) return;
  store.set("ytRecent", [q, ...store.get("ytRecent", []).filter((x) => x.toLowerCase() !== q.toLowerCase())].slice(0, 6));
  ytKbOpen(false);
  if (Native.on) Native.send("youtubeOpen", { url: "https://www.youtube.com/results?search_query=" + encodeURIComponent(q) });
  else window.open("https://www.youtube.com/results?search_query=" + encodeURIComponent(q), "_blank", "noopener");
}

// o mesmo botão abre e fecha o teclado da tela
document.querySelectorAll(".yt-search-btn").forEach((b) => (b.onclick = () => ytKbOpen(!ytKb.open)));
$("yt-kb-close").onclick = () => ytKbOpen(false);

// teclado do PC também funciona com o teclado da tela aberto (na central principal)
document.addEventListener("keydown", (e) => {
  if (CABIN || !ytKb.open || e.ctrlKey || e.altKey || e.metaKey) return;
  if (e.key === "Escape") ytKbOpen(false);
  else if (e.key === "Enter") ytSearch(ytKb.text);
  else if (e.key === "Backspace") ytKbPress("⌫");
  else if (e.key === " ") ytKbPress("espaço");
  else if (e.key.length === 1) { ytKb.text += e.key; ytKbSync(); }
  else return;
  e.preventDefault();
});

// saiu do YouTube: fecha o teclado
const _showYt = show;
show = function (view) {
  if (ytKb.open && view !== "youtube") ytKbOpen(false);
  return _showYt(view);
};

if (CABIN) {
  Native.listen("mirror", (m) => {
    try {
      const d = JSON.parse(m.json);
      if (d.kind === "ytKb") { Object.assign(ytKb, d.kb); ytKbRender(); }
    } catch {}
  });
}

// ---------- Teclado do PC direto na página do YouTube (cabine, modo tela) ----------
// Tocou na caixa de busca do YouTube na cabine: o app avisa ("ytFocus") e o teclado do PC digita nela,
// sem abrir o teclado da tela. Esc (ou tocar fora) devolve o teclado para o caminhão.
(() => {
  if (!Native.on) return;
  let focus = false;
  Native.listen("ytFocus", (m) => {
    focus = !!m.on;
    document.documentElement.classList.toggle("yt-focus", focus);
  });
  if (CABIN) return;
  Native.listen("cabinKey", (m) => {
    const k = m.k >>> 0;
    const vk = k & 0x10000 ? k & 0xffff : k < 32 ? k : 0;
    // teclado da tela aberto (modo tela na cabine): o teclado do PC digita nele; Esc fecha
    if (ytKb.open && viewOn("youtube")) {
      if (vk === 27) ytKbOpen(false);
      else if (vk === 13) ytSearch(ytKb.text);
      else if (vk === 8) ytKbPress("⌫");
      else if (!vk && k >= 32) { ytKb.text += String.fromCharCode(k); ytKbSync(); }
      return;
    }
    if (!focus || !viewOn("youtube")) return;
    if (vk === 27) Native.send("youtubeKey", { action: "blur" });
    else if (vk === 8) Native.send("youtubeKey", { action: "key", text: "Backspace" });
    else if (vk === 13) Native.send("youtubeKey", { action: "key", text: "Enter" });
    else if (vk === 9) Native.send("youtubeKey", { action: "key", text: "Tab" });
    else if (!vk && k >= 32) Native.send("youtubeKey", { action: "type", text: String.fromCharCode(k) });
  });
})();
