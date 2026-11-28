// Central ATS - polimento de design (feedback de toque + som de clique + direção de transição)
// Carregado depois de app.js/i18n.js: usa settings.clicks e settings.theme, e a função show().
"use strict";

(function () {
  // Na cabine só-visualiza (CABIN sem cabin-touch) não há toque: nada de ripple.
  // Em prefers-reduced-motion o CSS já esconde o ripple.
  const canRipple = !(typeof CABIN !== "undefined" && CABIN && !document.documentElement.classList.contains("cabin-touch"));

  // ---------- Ripple de toque ----------
  // Um círculo curto que nasce no ponto tocado: confirma o toque sem o motorista precisar olhar.
  function ripple(x, y) {
    if (!canRipple) return;
    const el = document.createElement("span");
    el.className = "tap-ripple";
    el.style.left = x + "px";
    el.style.top = y + "px";
    document.body.appendChild(el);
    el.addEventListener("animationend", () => el.remove(), { once: true });
    // por segurança (se a animação não disparar), remove depois de um tempo
    setTimeout(() => el.remove(), 700);
  }

  // Só nos elementos que "parecem botão". Ignora texto selecionável e o próprio ripple.
  const INTERACTIVE = "button, .app, .quick, .la, .rail-btn, .pill, .pill-btn, .seg button, .sp-btn, .yt-b, .contact, .radio-item, .sp-card, .ss-chip, .eq-style";
  document.addEventListener("pointerdown", (e) => {
    const t = e.target.closest(INTERACTIVE);
    if (!t) return;
    ripple(e.clientX, e.clientY);
  }, { passive: true });

  // ---------- Som de clique ----------
  // Um "tick" bem curto. Respeita Ajustes > Sons de clique (settings.clicks).
  // O AudioContext é criado sob demanda (precisa de um gesto do usuário).
  let actx = null;
  function beep() {
    if (typeof settings === "undefined" || !settings.clicks) return;
    try {
      actx = actx || new (window.AudioContext || window.webkitAudioContext)();
      if (actx.state === "suspended") actx.resume();
      const now = actx.currentTime;
      const o = actx.createOscillator();
      const g = actx.createGain();
      o.type = "sine";
      o.frequency.setValueAtTime(1400, now);
      o.frequency.exponentialRampToValueAtTime(900, now + 0.03);
      g.gain.setValueAtTime(0.0001, now);
      g.gain.exponentialRampToValueAtTime(0.12, now + 0.004);
      g.gain.exponentialRampToValueAtTime(0.0001, now + 0.06);
      o.connect(g).connect(actx.destination);
      o.start(now);
      o.stop(now + 0.07);
    } catch { /* sem áudio: segue sem som */ }
  }
  document.addEventListener("click", (e) => {
    if (e.target.closest(INTERACTIVE)) beep();
  }, true);

  // ---------- Direção da transição de tela ----------
  // A nova tela entra deslizando do lado de onde o app está no dock (esquerda/direita),
  // dando a sensação de "andar" pelo painel. Usa MutationObserver (não mexe no show()).
  const order = () => Array.from(document.querySelectorAll(".rail-apps .app, .rail-apps .rail-btn, .launcher .la"));
  const idxOf = (view) => order().findIndex((b) => b.dataset.view === view);
  let lastView = null;

  const obs = new MutationObserver((muts) => {
    for (const m of muts) {
      const el = m.target;
      if (!el.classList || !el.classList.contains("active")) continue;
      const view = el.id.replace(/^view-/, "");
      if (view === lastView) continue;
      if (lastView) {
        const a = idxOf(lastView), b = idxOf(view);
        el.style.setProperty("--enter-dir", a >= 0 && b >= 0 && a !== b ? (b > a ? "1" : "-1") : "0");
      }
      lastView = view;
    }
  });
  Array.from(document.querySelectorAll(".view")).forEach((v) => obs.observe(v, { attributes: true, attributeFilter: ["class"] }));
})();

