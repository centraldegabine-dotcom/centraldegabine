// Central ATS - Spotify de verdade (open.spotify.com) dentro da Central, na aba "Spotify".
// O app (main.cpp, CreateSpotify) abre o site numa janela própria por cima de #spw-host, como faz com o
// YouTube. Login, busca, playlists e biblioteca são os do próprio site; o equalizador da Central vale nele.
// O teclado da tela manda cada tecla para o campo selecionado na página (e-mail, senha, busca).
// Na cabine a aba mostra a imagem do site (a mesma tela de imagem do YouTube, que o app troca para o
// Spotify) e os toques nela vão para a página de verdade, na central principal.
"use strict";

(() => {
  const tabBtn = $("sp-tab-web");
  if (!Native.on) return;  // navegador comum: o Spotify não deixa abrir o site dentro de outra página
  tabBtn.hidden = false;

  const tabNow = () => (document.querySelector("#sp-tabs button.on") || {}).dataset?.tab;
  const kb = { open: false, shift: false, sym: false };
  let shown = false;
  // Spotify ou Apple Music (o mesmo lugar abre um ou outro site oficial); a cabine segue a principal
  let svc = store.get("spSvc", "spotify") === "apple" ? "apple" : "spotify";
  function showSvc() {
    document.querySelectorAll("#spw-svc button").forEach((b) => b.classList.toggle("on", b.dataset.svc === svc));
    document.documentElement.classList.toggle("spw-apple", svc === "apple");
    $("spw-title").textContent = svc === "apple" ? "Apple Music" : "Spotify";
    $("spw-loading").textContent = svc === "apple" ? "Abrindo o Apple Music…" : "Abrindo o Spotify…";
  }
  function setSvc(v) {
    if (CABIN || v === svc) return;  // na cabine o toque vai para a principal
    svc = v === "apple" ? "apple" : "spotify";
    store.set("spSvc", svc);
    $("spw-loading").hidden = false;
    showSvc();
    mirror("spSvc", { svc });
    if (shown) sendRect(); else later();
  }
  document.querySelectorAll("#spw-svc button").forEach((b) => b.addEventListener("click", () => setSvc(b.dataset.svc)));
  // a aba de playlists abre uma música aqui: marca o Spotify sem mandar a janela para o início
  window.spwUseSpotify = () => {
    if (CABIN || svc === "spotify") return;
    svc = "spotify";
    store.set("spSvc", svc);
    showSvc();
    mirror("spSvc", { svc });
  };
  // ícones "Spotify" e "Apple Music" em Todos os apps: abrem o player já no serviço escolhido
  document.querySelectorAll("[data-svc-open]").forEach((b) =>
    b.addEventListener("click", () => {
      if (CABIN) return;
      spTab("web");
      store.set("spTab", "web");
      mirror("spTab", { tab: "web" });  // a cabine abre a mesma aba
      setSvc(b.dataset.svcOpen);
      later();
    }),
  );
  showSvc();

  function wanted() {
    return !CABIN && viewOn("spotify") && tabNow() === "web" && !(typeof Split !== "undefined" && Split.editing);
  }
  function sendRect() {
    const want = wanted();
    if (!want) {
      if (shown) Native.send("spotifyWeb", { show: false });
      shown = false;
      return;
    }
    const r = $("spw-host").getBoundingClientRect();
    if (r.width < 10 || r.height < 10) return;
    Native.send("spotifyWeb", { show: true, svc, x: r.left, y: r.top, w: r.width, h: r.height });
    shown = true;
  }
  const later = () => setTimeout(sendRect, 30);
  new ResizeObserver(() => shown && sendRect()).observe($("spw-host"));
  window.addEventListener("resize", later);

  // troca de tela e de aba
  const _changed = mediaViewChanged;
  mediaViewChanged = function (view) {
    _changed(view);
    later();
  };
  document.querySelectorAll("#sp-tabs button").forEach((b) =>
    b.addEventListener("click", () => {
      if (!CABIN) {
        store.set("spTab", b.dataset.tab);
        mirror("spTab", { tab: b.dataset.tab });
      }
      if (b.dataset.tab !== "web") kbOpen(false);
      later();
    }),
  );

  // cabine: a imagem do site vai para dentro da aba (e volta para o YouTube quando sai dela)
  function cabinCanvas() {
    const c = window.ytMirrorCanvas;
    if (!CABIN || !c) return;
    const web = viewOn("spotify") && tabNow() === "web";
    document.documentElement.classList.toggle("spw-open", web);
    const host = web ? $("spw-host") : $("yt-host");
    if (c.parentElement !== host) {
      host.appendChild(c);
      c.width = 0;  // limpa a imagem do outro site até chegar a próxima
    }
    // o app monta a página do Spotify na proporção desta área (fica grande e sem faixas pretas)
    if (web) {
      const r = host.getBoundingClientRect();
      const size = `${Math.round(r.width)}x${Math.round(r.height)}`;
      if (r.width > 50 && r.height > 30 && size !== cabinCanvas.sent) {
        cabinCanvas.sent = size;
        Native.send("spwCabin", { w: r.width, h: r.height });
      }
    }
  }
  if (CABIN) {
    setInterval(cabinCanvas, 300);
    Native.listen("ytFrame", () => {
      if (window.ytMirrorCanvas?.parentElement === $("spw-host")) $("spw-loading").hidden = true;
    });
    Native.listen("mirror", (m) => {
      try {
        const d = JSON.parse(m.json);
        if (d.kind === "spTab" && d.tab !== tabNow()) spTab(d.tab);
        if (d.kind === "spSvc" && d.svc !== svc) { svc = d.svc === "apple" ? "apple" : "spotify"; showSvc(); }
        if (d.kind === "spwKb") { kb.open = d.open; kb.shift = d.shift; kb.sym = d.sym; render(); }
      } catch {}
    });
  }

  // campo de texto ativo na página do Spotify (o app avisa): na cabine o teclado do PC digita nele
  let pageFocus = false;
  Native.listen("spwFocus", (m) => {
    pageFocus = !!m.on;
    document.documentElement.classList.toggle("spw-focus", pageFocus);
  });

  // teclado do PC com o modo tela da cabine ligado (a DLL manda as teclas): vai para a página do Spotify
  if (!CABIN) {
    Native.listen("cabinKey", (m) => {
      if (!wanted() || !(kb.open || pageFocus)) return;
      const k = m.k >>> 0;
      // teclas especiais chegam como tecla (bit 0x10000) ou como caractere de controle (Esc = 27...)
      const vk = k & 0x10000 ? k & 0xffff : k < 32 ? k : 0;
      if (vk === 27) {
        // Esc: sai do campo da página e fecha o teclado da tela
        Native.send("spotifyNav", { action: "blur" });
        if (kb.open) kbOpen(false);
      }
      else if (vk === 8) Native.send("spotifyNav", { action: "key", text: "Backspace" });
      else if (vk === 13) Native.send("spotifyNav", { action: "key", text: "Enter" });
      else if (vk === 9) Native.send("spotifyNav", { action: "key", text: "Tab" });
      else if (!vk && k >= 32) Native.send("spotifyNav", { action: "type", text: String.fromCharCode(k) });
    });
  }

  Native.listen("spotifyWeb", (m) => {
    if (m.title) $("spw-title").textContent = m.title.replace(/\s*[|–-]\s*Spotify$/, "") || "Spotify";
    if (m.title || m.loaded) $("spw-loading").hidden = true;
  });

  // controles grandes embaixo (na cabine o toque chega aqui pela central principal)
  document.querySelectorAll("[data-spm]").forEach((b) => (b.onclick = () => Native.send("media", { action: b.dataset.spm })));
  Native.listen("media", (m) => {
    const on = m.active && (m.app === "Spotify" || m.app === "Apple Music");
    $("spw-song").textContent = on ? [m.title, m.artist].filter(Boolean).join(" · ") : "";
    $("spw-pp").setAttribute("d", on && m.playing ? "M7 5v14M17 5v14" : "M8 5l11 7-11 7z");
  });

  document.querySelectorAll("[data-spw]").forEach((b) => (b.onclick = () => Native.send("spotifyNav", { action: b.dataset.spw })));
  $("spw-search").onclick = () => {
    Native.send("spotifyNav", { action: "search" });
    kbOpen(true);
  };

  // ---------- teclado da tela ----------
  const ROWS = [
    ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
    ["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"],
    ["a", "s", "d", "f", "g", "h", "j", "k", "l", "ç"],
    ["⇧", "z", "x", "c", "v", "b", "n", "m", "⌫"],
  ];
  const SYMS = [
    ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
    ["@", ".", "_", "-", "!", "#", "$", "%", "&", "*"],
    ["á", "é", "í", "ó", "ú", "ã", "õ", "â", "ê", "ô"],
    ["+", "=", "?", "/", ":", ";", "(", ")", "'", "⌫"],
  ];
  function key(label, cls, fn) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "spw-key " + (cls || "");
    b.textContent = label;
    // pointerdown: não tira o foco do campo da página
    b.addEventListener("pointerdown", (e) => e.preventDefault());
    b.onclick = fn;
    return b;
  }
  function press(k) {
    if (k === "⌫") return Native.send("spotifyNav", { action: "key", text: "Backspace" });
    if (k === "⇧") { kb.shift = !kb.shift; return render(); }
    Native.send("spotifyNav", { action: "type", text: kb.shift ? k.toUpperCase() : k });
    if (kb.shift) { kb.shift = false; render(); }
  }
  function render() {
    const el = $("spw-kb");
    el.hidden = !kb.open;
    // aberto: com o modo tela da cabine ligado, o teclado do PC também digita na página (cabin-input.js)
    document.documentElement.classList.toggle("spw-kb-open", kb.open);
    mirror("spwKb", { open: kb.open, shift: kb.shift, sym: kb.sym });
    if (!kb.open) return;
    el.innerHTML = "";
    for (const row of kb.sym ? SYMS : ROWS) {
      const r = document.createElement("div");
      r.className = "spw-kb-row";
      for (const k of row) {
        const label = kb.shift && k.length === 1 ? k.toUpperCase() : k;
        r.appendChild(key(label, k === "⌫" || k === "⇧" ? "wide" + (k === "⇧" && kb.shift ? " on" : "") : "", () => press(k)));
      }
      el.appendChild(r);
    }
    const last = document.createElement("div");
    last.className = "spw-kb-row";
    last.append(
      key(kb.sym ? "abc" : "@ 123", "wide", () => { kb.sym = !kb.sym; render(); }),
      key("@", "", () => press("@")),
      key("espaço", "space", () => Native.send("spotifyNav", { action: "type", text: " " })),
      key(".com", "wide", () => Native.send("spotifyNav", { action: "type", text: ".com" })),
      key("Tab", "wide", () => Native.send("spotifyNav", { action: "key", text: "Tab" })),
      key("OK", "go", () => Native.send("spotifyNav", { action: "key", text: "Enter" })),
      key("Fechar", "wide", () => kbOpen(false)),
    );
    el.appendChild(last);
  }
  function kbOpen(open) {
    kb.open = open;
    kb.shift = false;
    render();
    later();  // a página encolhe para o teclado caber embaixo
  }
  $("spw-kb-btn").onclick = () => kbOpen(!kb.open);
  // cabine: sem as abas em cima, este botão volta para "Tocando" (controles grandes)
  $("spw-now").onclick = () => document.querySelector('#sp-tabs [data-tab="now"]').click();

  // começa na aba que a pessoa usou por último (na primeira vez, o Spotify de verdade); a cabine segue
  spTab(CABIN ? "web" : store.get("spTab", "web"));
  if (!CABIN) mirror("spTab", { tab: tabNow() });
  later();
})();
