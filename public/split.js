// Central ATS - tela dividida: até três apps ao mesmo tempo (ex.: GPS grande, YouTube do lado e o
// consumo embaixo), cada um do tamanho que o motorista quiser.
// As telas são as mesmas de sempre: aqui só mudamos onde cada uma fica (classes slot-a/b/c e as
// variáveis --sx/--sy no .screen). O YouTube e o Spotify do app acompanham sozinhos, porque a janela
// deles segue o retângulo de #yt-host / #spw-host.
// Quem guarda a escolha é a central principal; a cabine recebe por "mirror". Na cabine não dá para
// arrastar a divisória (o modo tela só manda toques), então o painel de escolha tem tamanhos prontos.
"use strict";

const Split = (() => {
  const APPS = [
    ["map", "GPS"], ["youtube", "YouTube"], ["spotify", "Música"], ["cons", "Consumo"], ["drive", "Painel"],
    ["trip", "Viagem"], ["radio", "Rádio"], ["aa", "Celular"], ["truck", "Caminhão"], ["messages", "Avisos"],
  ];
  const NAMES = Object.fromEntries(APPS);
  // o YouTube e o Spotify do PC usam a mesma imagem na cabine: um de cada vez
  const WEB = new Set(["youtube", "spotify"]);
  // formatos: "lado" = um grande e até dois do lado (um em cima do outro); "grade" = 2 x 2 (até quatro);
  // "colunas" = até três lado a lado, do mesmo tamanho
  const LAYOUTS = [["lado", "Grande + lado"], ["grade", "Grade (4)"], ["colunas", "Colunas (3)"]];
  const SLOT_NAMES = {
    lado: { a: "Lado grande", b: "Do lado, em cima", c: "Do lado, embaixo" },
    grade: { a: "Em cima, esquerda", b: "Em cima, direita", c: "Embaixo, esquerda", d: "Embaixo, direita" },
    colunas: { a: "Esquerda", b: "Meio", c: "Direita" },
  };
  const DEF = { layout: "lado", a: "map", b: "youtube", c: "cons", d: "none", x: 0.6, y: 0.62 };
  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

  function clean(c) {
    const o = { ...DEF, ...(c || {}) };
    if (!SLOT_NAMES[o.layout]) o.layout = DEF.layout;
    if (!NAMES[o.a]) o.a = DEF.a;
    if (!NAMES[o.b] || o.b === o.a) o.b = APPS.find(([k]) => k !== o.a)[0];
    if (o.c !== "none" && (!NAMES[o.c] || o.c === o.a || o.c === o.b)) o.c = "none";
    if (o.d !== "none" && (!NAMES[o.d] || o.d === o.a || o.d === o.b || o.d === o.c)) o.d = "none";
    // só a grade tem o quarto lugar; nela, o de baixo à esquerda vem antes do da direita
    if (o.layout === "grade" && o.c === "none" && o.d !== "none") { o.c = o.d; o.d = "none"; }
    o.x = clamp(Number(o.x) || DEF.x, 0.25, 0.8);
    o.y = clamp(Number(o.y) || DEF.y, 0.2, 0.8);
    return o;
  }

  const S = { cfg: clean(store.get("split", DEF)), editing: false };
  const screen = document.querySelector(".screen");
  const SLOTS = () => (S.cfg.layout === "grade" ? ["a", "b", "c", "d"] : ["a", "b", "c"]);

  S.slots = () => SLOTS().map((s) => S.cfg[s]).filter((v) => v && v !== "none");
  S.has = (v) => S.slots().includes(v);

  function vars() {
    screen.style.setProperty("--sx", S.cfg.x);
    screen.style.setProperty("--sy", S.cfg.y);
  }
  function resizeMaps() {
    requestAnimationFrame(() => {
      if (typeof bigMap !== "undefined") { bigMap.resize(); miniMap.resize(); }
      if (typeof gmapDraw === "function" && typeof gmapOn === "function" && gmapOn()) gmapDraw();
    });
  }

  // posiciona as telas (chamado pelo show() a cada troca de tela)
  S.apply = function () {
    const on = currentView === "split";
    const lay = S.cfg.layout;
    screen.classList.toggle("split", on);
    screen.classList.toggle("three", on && lay === "lado" && S.cfg.c !== "none");
    screen.classList.toggle("grade", on && lay === "grade");
    screen.classList.toggle("four", on && lay === "grade" && S.cfg.d !== "none");
    screen.classList.toggle("cols", on && lay === "colunas");
    screen.classList.toggle("cols3", on && lay === "colunas" && S.cfg.c !== "none");
    vars();
    const pos = {};
    for (const s of SLOTS()) if (S.cfg[s] && S.cfg[s] !== "none") pos[S.cfg[s]] = s;
    document.querySelectorAll(".view").forEach((v) => {
      const k = v.id.slice(5);
      const slot = on && k !== "split" && pos[k];
      v.classList.toggle("slot", !!slot);
      for (const s of ["a", "b", "c", "d"]) v.classList.toggle("slot-" + s, slot === s);
    });
    document.querySelectorAll("[data-split]").forEach((b) => b.classList.toggle("active", on));
    if (on) {
      document.querySelectorAll(".app, .rail-btn[data-view]").forEach((b) => b.classList.toggle("active", S.has(b.dataset.view)));
    } else if (S.editing) edit(false);
    resizeMaps();
  };

  function changed(save = true) {
    S.cfg = clean(S.cfg);
    if (save) store.set("split", S.cfg);
    mirror("split", { cfg: S.cfg, editing: S.editing });
    S.apply();
    renderSheet();
    // o YouTube / Spotify do app entram ou saem da tela
    if (typeof mediaViewChanged === "function") mediaViewChanged(currentView);
  }

  // ---------- Escolher os apps ----------
  const sheet = $("split-sheet");
  function edit(on) {
    S.editing = on;
    sheet.hidden = !on;
    document.documentElement.classList.toggle("split-editing", on);
    renderSheet();
    if (!CABIN) mirror("split", { cfg: S.cfg, editing: on });
    // a janela do YouTube / Spotify fica por cima de tudo: sai da frente enquanto escolhe
    if (typeof mediaViewChanged === "function") mediaViewChanged(currentView);
  }
  S.edit = edit;

  function pick(slot, v) {
    const c = S.cfg, old = c[slot];
    if (old === v) return;
    // já está em outro lugar: troca os dois de lugar
    for (const s of ["a", "b", "c", "d"]) if (s !== slot && c[s] === v) c[s] = old;
    c[slot] = v;
    // YouTube e Spotify juntos não dá: o outro sai
    if (WEB.has(v)) for (const s of ["a", "b", "c", "d"]) if (s !== slot && WEB.has(c[s])) {
      const free = APPS.map(([k]) => k).find((k) => !WEB.has(k) && ![c.a, c.b, c.c, c.d].includes(k));
      c[s] = s === "c" || s === "d" ? "none" : free;
    }
    if (c.b === "none") c.b = APPS.map(([k]) => k).find((k) => k !== c.a && k !== c.c && k !== c.d);
    changed();
  }

  function setLayout(lay) {
    if (!SLOT_NAMES[lay] || lay === S.cfg.layout) return;
    const c = S.cfg;
    c.layout = lay;
    // a grade fica melhor com quatro: completa com o primeiro app livre (sem juntar YouTube e Spotify)
    if (lay === "grade") {
      const used = () => [c.a, c.b, c.c, c.d];
      const webIn = () => used().some((k) => WEB.has(k));
      const free = () => APPS.map(([k]) => k).find((k) => !used().includes(k) && !(WEB.has(k) && webIn()));
      if (c.c === "none") c.c = free() || "none";
      if (c.d === "none") c.d = free() || "none";
      if (Math.abs(c.x - 0.5) > 0.2) c.x = 0.5;
    }
    changed();
  }

  function chips(slot, withNone) {
    const list = withNone ? [["none", "Nenhum"], ...APPS] : APPS;
    return list.map(([k, n]) => `<button type="button" class="ss-chip${S.cfg[slot] === k ? " on" : ""}" data-k="${k}">${n}</button>`).join("");
  }
  // tamanhos prontos (na cabine não dá para arrastar a divisória)
  const SIZES_X = [[0.3, "30 / 70"], [0.4, "40 / 60"], [0.5, "Metade"], [0.6, "60 / 40"], [0.7, "70 / 30"], [0.8, "80 / 20"]];
  const SIZES_Y = [[0.3, "30 / 70"], [0.4, "40 / 60"], [0.5, "Metade"], [0.62, "60 / 40"], [0.7, "70 / 30"], [0.8, "80 / 20"]];
  function sizes(axis, list) {
    const cur = S.cfg[axis];
    return list.map(([v, n]) => `<button type="button" class="ss-chip${Math.abs(cur - v) < 0.03 ? " on" : ""}" data-v="${v}">${n}</button>`).join("");
  }
  // retângulos (0..1) de cada lugar, para o desenho pequeno
  function rects() {
    const c = S.cfg, g = 0.04, x = c.x, y = c.y;
    if (c.layout === "colunas") {
      const n = c.c !== "none" ? 3 : 2, w = (1 - g * (n - 1)) / n;
      return { a: [0, 0, w, 1], b: [w + g, 0, w, 1], c: n === 3 ? [2 * (w + g), 0, w, 1] : null };
    }
    if (c.layout === "grade") {
      const w1 = (1 - g) * x, w2 = 1 - g - w1, h1 = (1 - g) * y, h2 = 1 - g - h1;
      return {
        a: [0, 0, w1, h1], b: [w1 + g, 0, w2, h1],
        c: c.c !== "none" ? [0, h1 + g, c.d !== "none" ? w1 : 1, h2] : null,
        d: c.d !== "none" ? [w1 + g, h1 + g, w2, h2] : null,
      };
    }
    const w1 = (1 - g) * x, w2 = 1 - g - w1, h1 = (1 - g) * y;
    return c.c !== "none"
      ? { a: [0, 0, w1, 1], b: [w1 + g, 0, w2, h1], c: [w1 + g, h1 + g, w2, 1 - g - h1] }
      : { a: [0, 0, w1, 1], b: [w1 + g, 0, w2, 1] };
  }
  function renderSheet() {
    if (sheet.hidden) return;
    const c = S.cfg, lay = c.layout, names = SLOT_NAMES[lay];
    $("ss-layout").innerHTML = LAYOUTS.map(([k, n]) => `<button type="button" class="ss-chip${lay === k ? " on" : ""}" data-l="${k}">${n}</button>`).join("");
    for (const s of ["a", "b", "c", "d"]) {
      $("ss-row-" + s).hidden = !names[s];
      $("ss-k" + s).textContent = names[s] || "";
      if (names[s]) $("ss-" + s).innerHTML = chips(s, s === "c" || s === "d");
    }
    $("ss-x").innerHTML = sizes("x", SIZES_X);
    $("ss-y").innerHTML = sizes("y", SIZES_Y);
    $("ss-x-row").hidden = lay === "colunas";
    $("ss-y-row").hidden = lay === "colunas" || (lay === "lado" && c.c === "none") || (lay === "grade" && c.c === "none");
    $("ss-kx").textContent = lay === "grade" ? "Largura (esquerda / direita)" : "Largura";
    $("ss-ky").textContent = lay === "grade" ? "Altura (cima / baixo)" : "Altura do lado";
    // desenho pequeno do jeito que vai ficar
    const r = rects();
    for (const s of ["a", "b", "c", "d"]) {
      const el = $("ss-p" + s), q = r[s];
      el.hidden = !q;
      if (!q) continue;
      el.style.cssText = `left:calc(3px + (100% - 6px) * ${q[0]});top:calc(3px + (100% - 6px) * ${q[1]});` +
        `width:calc((100% - 6px) * ${q[2]});height:calc((100% - 6px) * ${q[3]})`;
      el.textContent = NAMES[c[s]] || "";
    }
  }
  $("ss-layout").addEventListener("click", (e) => {
    const b = e.target.closest("[data-l]");
    if (b) setLayout(b.dataset.l);
  });
  for (const s of ["a", "b", "c", "d"])
    $("ss-" + s).addEventListener("click", (e) => {
      const b = e.target.closest("[data-k]");
      if (b) pick(s, b.dataset.k);
    });
  for (const ax of ["x", "y"])
    $("ss-" + ax).addEventListener("click", (e) => {
      const b = e.target.closest("[data-v]");
      if (!b) return;
      S.cfg[ax] = Number(b.dataset.v);
      changed();
    });
  $("ss-swap").onclick = () => {
    const c = S.cfg;
    [c.a, c.b] = [c.b, c.a];
    changed();
  };
  $("ss-done").onclick = () => edit(false);

  // botão "Tela dividida": abre a tela; tocar de novo nele abre a escolha dos apps
  document.querySelectorAll("[data-split]").forEach((b) =>
    b.addEventListener("click", () => {
      if (currentView === "split") edit(!S.editing);
      else {
        show("split");
        // primeira vez: já abre a escolha
        if (!store.get("splitSeen", false)) { store.set("splitSeen", true); edit(true); }
      }
    }),
  );

  // ---------- Arrastar as divisórias ----------
  function drag(el, axis) {
    let raf = 0;
    el.addEventListener("pointerdown", (e) => {
      if (CABIN) return;
      e.preventDefault();
      el.setPointerCapture(e.pointerId);
      el.classList.add("drag");
      const r = screen.getBoundingClientRect();
      const move = (ev) => {
        S.cfg[axis] = axis === "x"
          ? clamp((ev.clientX - r.left - 5) / (r.width - 22), 0.25, 0.8)
          : clamp((ev.clientY - r.top - 17) / (r.height - 34), 0.2, 0.8);
        if (!raf) raf = requestAnimationFrame(() => { raf = 0; vars(); resizeMaps(); });
      };
      const up = () => {
        el.classList.remove("drag");
        el.removeEventListener("pointermove", move);
        el.removeEventListener("pointerup", up);
        el.removeEventListener("pointercancel", up);
        changed();
      };
      el.addEventListener("pointermove", move);
      el.addEventListener("pointerup", up);
      el.addEventListener("pointercancel", up);
    });
    // dois cliques: volta para o meio
    el.addEventListener("dblclick", () => { S.cfg[axis] = 0.5; changed(); });
  }
  drag($("split-dv"), "x");
  drag($("split-dh"), "y");

  // ---------- Cabine acompanha a principal ----------
  if (CABIN) {
    Native.listen("mirror", (m) => {
      try {
        const d = JSON.parse(m.json);
        if (d.kind !== "split") return;
        S.cfg = clean(d.cfg);
        S.apply();
        if (!!d.editing !== S.editing) edit(!!d.editing);
        else renderSheet();
      } catch {}
    });
  } else if (Native.on) {
    setInterval(() => mirror("split", { cfg: S.cfg, editing: S.editing }), 10000);
  }

  // ---------- Painel "Consumo" (pequeno, feito para ficar num canto da tela dividida) ----------
  const txt = (id) => { const e = $(id); return e ? e.textContent : "--"; };
  telemetryListeners.push((t) => {
    if (!viewOn("cons")) return;
    const tr = t.truck || {};
    const imp = imperial(t);
    const pct = tr.fuelCapacity ? (tr.fuel / tr.fuelCapacity) * 100 : 0;
    $("cs-fuel").textContent = tr.fuelCapacity ? `${Math.round(pct)}%` : "--";
    $("cs-fuel-l").textContent = tr.fuelCapacity ? (imp ? `${Math.round((tr.fuel || 0) * 0.264172)} gal` : `${Math.round(tr.fuel || 0)} L`) : "";
    $("cs-fuel-bar").style.width = `${Math.max(0, Math.min(100, pct))}%`;
    $("cs-fuel-bar").style.background = pct < 15 ? "#ea4335" : pct < 30 ? "#fbbc04" : "";
    $("cs-range").textContent = txt("tp-range");
    $("cs-cons").textContent = txt("tp-cons");
    $("cs-used").textContent = txt("tp-fuelused");
    $("cs-cost").textContent = txt("tp-cost");
    $("cs-eco").textContent = txt("tp-eco");
    $("cs-dest").textContent = txt("tp-fuel-status");
    $("cs-tip").textContent = txt("tp-eco-tip").replace(/^--$/, "");
  });

  S.apply();
  return S;
})();
