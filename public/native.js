// Central ATS - ponte com o app do Windows (CentralATS.exe).
// No navegador comum `Native.on` é false e nada é enviado.
"use strict";

const Native = {
  on: !!(window.chrome && window.chrome.webview),
  handlers: {},
  send(cmd, data = {}) {
    if (this.on) window.chrome.webview.postMessage({ cmd, ...data });
  },
  listen(type, fn) {
    (this.handlers[type] ||= []).push(fn);
  },
};

// Cópia da central que o app desenha na tela do GPS da cabine (só mostra, não recebe cliques)
const CABIN = Native.on && new URLSearchParams(location.search).has("cabin");
if (CABIN) document.documentElement.classList.add("cabin");
// a mesma página, transparente, desenhada por cima da imagem do jogo (HUD, minimapa, avisos)
const OVERLAY = CABIN && new URLSearchParams(location.search).has("overlay");
if (OVERLAY) document.documentElement.classList.add("overlay");
// segunda tela da cabine (GPS de celular / navegador portátil): uma tela só, a escolhida nos Ajustes
const SCREEN2 = CABIN && new URLSearchParams(location.search).has("screen2");
if (SCREEN2) document.documentElement.classList.add("screen2");

if (Native.on) {
  document.documentElement.classList.add("native");
  window.chrome.webview.addEventListener("message", (e) => {
    const m = e.data;
    if (m && m.type) (Native.handlers[m.type] || []).forEach((fn) => fn(m));
  });
}
