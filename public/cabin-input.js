// Central ATS - "modo tela": mexer na central pela tela do GPS, dentro da cabine.
// A DLL do jogo transforma o mouse num cursor na tela do GPS (tecla Insert liga/desliga) e o app
// repassa os cliques para esta página (a da cabine). Aqui descobrimos qual elemento está embaixo
// do cursor e pedimos para a central principal clicar no mesmo elemento (as duas páginas são a
// mesma interface, só em tamanhos diferentes). A cabine também clica nela mesma, para abas e
// listas mudarem na tela na hora; o que tem efeito de verdade (tocar, abrir app...) é a principal.
"use strict";

(() => {
  // caminho do elemento: a partir do pai mais próximo com id, "tag:nth-child(n)" até ele
  function pathOf(el) {
    const parts = [];
    while (el && el.nodeType === 1 && el !== document.documentElement) {
      if (el.id) {
        parts.unshift("#" + CSS.escape(el.id));
        break;
      }
      const parent = el.parentElement;
      if (!parent) break;
      parts.unshift(`${el.tagName.toLowerCase()}:nth-child(${[...parent.children].indexOf(el) + 1})`);
      el = parent;
    }
    return parts.join(" > ");
  }

  // campo onde dá para digitar (não caixinha, deslizante...)
  function isText(el) {
    if (!el) return false;
    if (el.tagName === "TEXTAREA") return true;
    return el.tagName === "INPUT" && /^(text|search|number|url|email|)$/.test(el.type);
  }

  function clickAt(el, x, y) {
    // tocou num campo de texto: ele fica ativo (o teclado do PC digita nele); tocou fora: sai do campo
    if (isText(el)) el.focus();
    else if (isText(document.activeElement)) document.activeElement.blur();
    const opts = { bubbles: true, cancelable: true, clientX: x, clientY: y, view: window };
    el.dispatchEvent(new PointerEvent("pointerdown", opts));
    el.dispatchEvent(new PointerEvent("pointerup", opts));
    el.dispatchEvent(new MouseEvent("click", opts));
  }

  function scrollAt(el, delta) {
    for (let e = el; e && e !== document.body; e = e.parentElement) {
      const st = getComputedStyle(e);
      if (/(auto|scroll)/.test(st.overflowY + st.overflowX) && (e.scrollHeight > e.clientHeight || e.scrollWidth > e.clientWidth)) {
        if (e.scrollHeight > e.clientHeight) e.scrollTop -= delta;
        else e.scrollLeft -= delta;
        return;
      }
    }
  }

  // teclas do teclado do PC, digitadas com o modo tela ligado (a DLL tira elas do jogo)
  const VK = 0x10000;
  Native.listen("cabinKey", (m) => {
    const k = m.k >>> 0;
    const vk = k & VK ? k & 0xffff : 0;
    const ch = vk ? "" : String.fromCharCode(k);
    // teclado da tela do YouTube aberto: as teclas vão para ele (quem guarda o texto é a principal)
    if (document.documentElement.classList.contains("yt-kb-open")) {
      if (CABIN || typeof ytKb === "undefined") return;
      if (vk === 8) ytKbPress("⌫");
      else if (vk === 13) ytSearch(ytKb.text);
      else if (ch === " ") ytKbPress("espaço");
      else if (ch && ytKb.text.length < 80) { ytKb.text += ch; ytKbSync(); }
      return;
    }
    const el = document.activeElement;
    if (!isText(el)) return;
    let a = el.selectionStart ?? el.value.length, b = el.selectionEnd ?? a;
    const v = el.value;
    if (vk === 13) {
      if (CABIN) return;
      const opts = { key: "Enter", code: "Enter", keyCode: 13, which: 13, bubbles: true, cancelable: true };
      el.dispatchEvent(new KeyboardEvent("keydown", opts));
      el.dispatchEvent(new KeyboardEvent("keyup", opts));
      el.dispatchEvent(new Event("change", { bubbles: true }));
      if (el.form) el.form.requestSubmit?.();
      return;
    }
    if (vk === 9) return el.blur();
    if (vk === 37) a = b = Math.max(0, a - 1);
    else if (vk === 39) a = b = Math.min(v.length, b + 1);
    else if (vk === 36) a = b = 0;
    else if (vk === 35) a = b = v.length;
    else {
      let next, at;
      if (vk === 8) { if (a === b && a > 0) a--; next = v.slice(0, a) + v.slice(b); at = a; }
      else if (vk === 46) { if (a === b) b++; next = v.slice(0, a) + v.slice(b); at = a; }
      else if (ch) { next = v.slice(0, a) + ch + v.slice(b); at = a + 1; }
      else return;
      el.value = next;
      a = b = at;
      el.dispatchEvent(new Event("input", { bubbles: true }));
    }
    try { el.setSelectionRange(a, b); } catch {}
  });

  if (CABIN) {
    // avisa o app quando tem um campo de texto ativo aqui (aí o teclado do jogo vem para a central)
    let wantKeys = null;
    setInterval(() => {
      const html = document.documentElement;
      const on = html.classList.contains("cabin-touch") &&
        (isText(document.activeElement) || html.classList.contains("yt-kb-open") || (html.classList.contains("spw-open") && (html.classList.contains("spw-kb-open") || html.classList.contains("spw-focus"))) ||
        (html.classList.contains("yt-focus") && typeof currentView !== "undefined" && currentView === "youtube"));
      if (on !== wantKeys || on) Native.send("wantKeys", { on });
      wantKeys = on;
    }, 400);
    // "Ampliar": a DLL mostra a central grande no meio do jogo enquanto o modo tela estiver ligado.
    // Fica salvo; é mandado de novo a cada vez que o modo tela liga (o jogo pode ter sido reaberto).
    const pin = document.getElementById("cab-pin");
    const pinShow = () => {
      if (!pin) return;
      const on = store.get("cabPin", false);
      pin.classList.toggle("on", on);
      pin.querySelector("span").textContent = on ? "Fixado" : "Ampliar";
      Native.send("lupa", { on });
    };
    pin?.addEventListener("click", () => { store.set("cabPin", !store.get("cabPin", false)); pinShow(); });
    Native.listen("cabinMode", (m) => {
      document.documentElement.classList.toggle("cabin-touch", !!m.on);
      if (m.on) pinShow();
    });
    pinShow();
    Native.listen("cabinTap", (m) => {
      const x = m.x * innerWidth, y = m.y * innerHeight;
      const el = document.elementFromPoint(x, y);
      if (!el) return;
      // em cima da imagem do YouTube: o clique vai para a página de verdade do YouTube, no mesmo ponto
      const yt = el.classList.contains("yt-mirror") && window.ytPointFromClient && window.ytPointFromClient(x, y);
      if (yt) {
        Native.send("cabinYt", { kind: "click", u: yt[0], v: yt[1] });
      } else {
        const r = el.getBoundingClientRect();
        Native.send("cabinClick", { sel: pathOf(el), fx: (x - r.left) / (r.width || 1), fy: (y - r.top) / (r.height || 1) });
        clickAt(el, x, y);
      }
      const dot = document.createElement("span");
      dot.className = "cabin-ripple";
      dot.style.left = x + "px";
      dot.style.top = y + "px";
      document.body.appendChild(dot);
      setTimeout(() => dot.remove(), 450);
    });
    Native.listen("cabinWheel", (m) => {
      const el = document.elementFromPoint(m.x * innerWidth, m.y * innerHeight);
      if (!el) return;
      // a rodinha do DirectInput vem em passos de 120
      const delta = (m.d / 120) * 60;
      const yt = el.classList.contains("yt-mirror") && window.ytPointFromClient && window.ytPointFromClient(m.x * innerWidth, m.y * innerHeight);
      if (yt) {
        Native.send("cabinYt", { kind: "wheel", u: yt[0], v: yt[1], d: delta * 3 }); // a foto é menor que a página
        return;
      }
      // posição dentro do elemento (a tela do celular precisa saber onde arrastar)
      const er = el.getBoundingClientRect();
      Native.send("cabinWheel", { sel: pathOf(el), d: delta, fx: (m.x * innerWidth - er.left) / er.width, fy: (m.y * innerHeight - er.top) / er.height });
      if (el.classList.contains("aa-canvas")) return;  // o celular rola na central principal
      scrollAt(el, delta);
      // registro (logs\youtube.log): onde a rodinha caiu quando não foi para o YouTube/Spotify
      const now = Date.now();
      if (now - (window.__diagAt || 0) > 1000) {
        window.__diagAt = now;
        Native.send("cabinDiag", { what: `rodinha em ${el.tagName}.${el.className}#${el.id} tela=${typeof currentView !== "undefined" ? currentView : "?"} ` +
          `mapa=${!!(window.ytPointFromClient && window.ytMirrorCanvas && window.ytMirrorCanvas.width)} pai=${window.ytMirrorCanvas?.parentElement?.id} x=${m.x.toFixed(2)} y=${m.y.toFixed(2)}` });
      }
    });
  } else if (Native.on) {
    Native.listen("cabinClick", (m) => {
      let el = null;
      try { el = document.querySelector(m.sel); } catch {}
      if (!el) return;
      const r = el.getBoundingClientRect();
      window.__fromCabin = true; // quem clicou foi a cabine (ex.: o QR quem gera é ela)
      try { clickAt(el, r.left + m.fx * r.width, r.top + m.fy * r.height); } finally { window.__fromCabin = false; }
    });
    Native.listen("cabinWheel", (m) => {
      let el = null;
      try { el = document.querySelector(m.sel); } catch {}
      if (!el) return;
      // tela do celular: vira um arrastar de dedo no app do celular
      if (el.classList.contains("aa-canvas") && typeof AA !== "undefined" && AA.scroll) {
        const r = el.getBoundingClientRect();
        AA.scroll(el, r.left + (m.fx ?? 0.5) * r.width, r.top + (m.fy ?? 0.5) * r.height, m.d);
        return;
      }
      scrollAt(el, m.d);
    });
  }
})();
