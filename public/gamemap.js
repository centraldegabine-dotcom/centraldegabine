// Central ATS - "mapa do jogo": o mapa e a rota que o próprio GPS do jogo desenha, copiados pela DLL
// da tela da cabine (não lê os arquivos do jogo). O padrão é o mapa da Central ("completo", gerado e
// travado no PC pelo gerar_mapa.bat); o do jogo fica como opção e entra sozinho se o completo não existir.
"use strict";

const GMap = {
  src: store.get("mapSrc", "full"),
  image: null,   // ImageData 512x512 (memória compartilhada com o app)
  last: 0,       // quando chegou o último quadro
  zoom: 1,       // 1 = o pedaço do GPS inteiro; mais = recorte do meio
  off: document.createElement("canvas"),
};

// usa o mapa do jogo: escolhido nos Ajustes, o completo não existe neste PC, ou o caminhão está
// rodando onde o mapa da Central não tem estrada (mapa de mod, como o RBR)
function gmapOn() {
  return GMap.src === "game" || !GameMap.ready || GMap.outside;
}

// Fora do mapa da Central: andando (mais de 25 km/h) a mais de 45 m de qualquer estrada dele por 12 s
// seguidos. Volta sozinho depois de 5 s a menos de 20 m de uma estrada dele. Confere uma vez por
// segundo e só em volta do caminhão (não pesa no jogo).
GMap.outside = false;
(() => {
  let farSince = 0, nearSince = 0, lastCheck = 0;
  telemetryListeners.push((t) => {
    const now = Date.now();
    if (now - lastCheck < 1000) return;
    lastCheck = now;
    const pl = t && t.truck && t.truck.placement;
    if (t.demo || !GameMap.ready || GMap.src === "game" || !pl || !(pl.x || pl.z)) return;
    const d = GameMap.distanceToRoads(pl.x, pl.z, 80);
    const moving = Math.abs(t.truck.speed || 0) > 25;
    if (d > 45 && moving) { farSince = farSince || now; nearSince = 0; }
    else if (d < 20) { nearSince = nearSince || now; farSince = 0; }
    else farSince = 0;
    const out = GMap.outside ? !(nearSince && now - nearSince > 5000) : !!(farSince && now - farSince > 12000);
    if (out === GMap.outside) return;
    GMap.outside = out;
    gmapApply();
    gmapDraw();
    if (!out) { bigMap.draw(); miniMap.draw(); }
  });
})();

function gmapApply() {
  document.documentElement.classList.toggle("gmap-on", gmapOn());
  $("set-map-src").value = GMap.src;
  const full = GMap.src === "full";
  $("map-src-hint").classList.toggle("warn", full && !GameMap.ready);
  // texto original da dica (para voltar a ele quando o aviso passa)
  const hint = $("map-src-hint");
  if (hint.dataset.orig == null) hint.dataset.orig = hint.textContent;
  if (!(full && (!GameMap.ready || GMap.outside))) hint.textContent = hint.dataset.orig;
  else if (full && !GameMap.ready) $("map-src-hint").textContent = "O mapa da Central ainda não foi gerado neste PC: toque em Gerar mapa. Até lá, fica o mapa do jogo.";
  else if (full && GMap.outside) $("map-src-hint").textContent = "O caminhão está fora do mapa da Central (mapa de mod, como o RBR): usando o mapa do jogo. Volta sozinho numa estrada que a Central conhece.";
}

function gmapDraw() {
  const fresh = Date.now() - GMap.last < 5000;
  for (const id of ["big", "mini"]) {
    const cv = $("gmap-" + id);
    $("gmap-wait-" + id).hidden = fresh || !gmapOn();
    if (!fresh || !GMap.image || !cv.offsetParent) continue;
    const dpr = window.devicePixelRatio || 1;
    const w = Math.round(cv.clientWidth * dpr), h = Math.round(cv.clientHeight * dpr);
    if (!w || !h) continue;
    if (cv.width !== w || cv.height !== h) [cv.width, cv.height] = [w, h];
    // cobre a área toda, com o caminhão no meio (como o GPS do jogo); o zoom recorta o meio
    const S = GMap.off.width;
    const scale = Math.max(w / S, h / S) * (id === "big" ? GMap.zoom : 1.15);
    const ctx = cv.getContext("2d");
    ctx.imageSmoothingQuality = "high";
    // o GPS do jogo chega de ponta-cabeça (render target do D3D): desvira na hora de desenhar
    ctx.setTransform(1, 0, 0, -1, 0, h);
    ctx.drawImage(GMap.off, (w - S * scale) / 2, (h - S * scale) / 2, S * scale, S * scale);
    ctx.setTransform(1, 0, 0, 1, 0, 0);
  }
}

if (Native.on) {
  window.chrome.webview.addEventListener("sharedbufferreceived", (e) => {
    const meta = e.additionalData || {};
    if (meta.kind !== "gmap") return;
    GMap.image = new ImageData(new Uint8ClampedArray(e.getBuffer()), meta.w, meta.h);
    [GMap.off.width, GMap.off.height] = [meta.w, meta.h];
  });
}
Native.listen("gmapFrame", () => {
  if (!GMap.image) return;
  GMap.off.getContext("2d").putImageData(GMap.image, 0, 0);
  GMap.last = Date.now();
  if (gmapOn() && (viewOn("map") || currentView === "home")) gmapDraw();
});
// sem quadros novos (fora da cabine, jogo pausado): mostra o aviso
setInterval(() => gmapOn() && gmapDraw(), 2000);

// zoom do mapa do jogo pelos mesmos botões + e −
$("zoom-in").addEventListener("click", () => { if (gmapOn()) { GMap.zoom = Math.min(3, GMap.zoom * 1.3); gmapDraw(); } });
$("zoom-out").addEventListener("click", () => { if (gmapOn()) { GMap.zoom = Math.max(1, GMap.zoom / 1.3); gmapDraw(); } });

$("set-map-src").onchange = (e) => {
  GMap.src = e.target.value;
  store.set("mapSrc", GMap.src);
  mirror("mapSrc", { src: GMap.src });
  gmapApply();
};

// ---------- Mapa de mod (ProMods, RBR...): mapa do jogo e sem manobras da Central ----------
// As estradas do mod não estão no mapa da Central; ligar usa o mapa desenhado pelo jogo e desliga o
// que depende do mapa dela (manobras, busca de destino e a dica de cruzamento).
const mapmodBox = $("set-mapmod");
function applyMapmod() {
  document.documentElement.classList.toggle("mapmod", settings.mapmod);
  if (mapmodBox) mapmodBox.checked = settings.mapmod;
  if (settings.mapmod) {
    GMap.src = "game";
    GameMap.manualDest = null;
    GameMap.route = null;
  } else {
    GMap.src = store.get("mapSrc", "full");
  }
  const sel = $("set-map-src");
  if (sel) sel.disabled = settings.mapmod;
  gmapApply();
  gmapDraw();
  if (typeof bigMap !== "undefined") bigMap.draw();
  if (typeof miniMap !== "undefined") miniMap.draw();
}
if (mapmodBox) {
  mapmodBox.checked = settings.mapmod;
  mapmodBox.onchange = () => {
    settings.mapmod = mapmodBox.checked;
    store.set("mapmod", settings.mapmod);
    if (!CABIN) mirror("mapmod", { on: settings.mapmod });
    applyMapmod();
    if (typeof notify === "function")
      notify({
        icon: "🗺",
        title: settings.mapmod ? "Mapa de mod ligado" : "Mapa de mod desligado",
        body: settings.mapmod ? "Usando o mapa do jogo; as manobras da Central ficam desligadas." : "Voltando ao mapa da Central.",
      });
  };
}
applyMapmod();
if (CABIN) {
  Native.listen("mirror", (m) => {
    try {
      const d = JSON.parse(m.json);
      if (d.kind === "mapSrc") { GMap.src = d.src; gmapApply(); }
      else if (d.kind === "mapmod") { settings.mapmod = !!d.on; applyMapmod(); }
    } catch {}
  });
} else if (Native.on) {
  setInterval(() => mirror("mapSrc", { src: GMap.src }), 10000);
}

// ---------- Gerar o mapa da Central (o app roda o gerador do pacote) ----------
// Só a central principal pede; o andamento chega como "mapGen" (passo, texto, segundos)
// de qual jogo é o mapa: o último jogado, mas dá para escolher (gera o mapa do outro com o jogo fechado)
const gameSel = $("map-gen-game");
if (gameSel) gameSel.value = store.get("mapGame", "ats");
$("map-gen-btn").onclick = () => {
  if (!Native.on) return ($("map-gen-status").textContent = "Só no app da Central para Windows");
  $("map-gen-btn").disabled = true;
  const game = gameSel ? gameSel.value : store.get("mapGame", "ats");
  Native.send("mapGenerate", { game });
};
Native.listen("mapGen", (m) => {
  const st = $("map-gen-status"), bar = $("map-gen-bar");
  // sem Node.js no PC: pergunta antes de baixar o portátil oficial (~30 MB, não instala nada)
  if (m.state === "precisaNode") {
    $("map-gen-btn").disabled = false;
    bar.hidden = true;
    st.classList.remove("warn");
    st.textContent = "Falta um componente para gerar o mapa (Node.js, ~30 MB).";
    notify({
      icon: "⬇",
      title: "Baixar o componente do mapa?",
      body: "Para gerar o mapa da Central preciso baixar o Node.js oficial (~30 MB). Não instala nada no Windows: é um arquivo solto, usado só pelo gerador.",
      actions: [
        {
          label: "Baixar agora",
          primary: true,
          run: () => {
            $("map-gen-btn").disabled = true;
            Native.send("mapNode");
          },
        },
        { label: "Agora não", run: () => {} },
      ],
    });
    return;
  }
  const busy = m.state === "gerando" || m.state === "baixando";
  $("map-gen-btn").disabled = busy;
  bar.hidden = !busy && m.state !== "pronto";
  st.classList.toggle("warn", m.state === "erro");
  const min = m.seconds ? ` · ${Math.floor(m.seconds / 60)} min ${m.seconds % 60} s` : "";
  // sem Node.js no PC: a Central baixa o oficial (uns 30 MB) antes de gerar
  if (m.state === "baixando") st.textContent = `Baixando o componente do mapa (Node.js oficial): ${m.pct || 0}%`;
  else if (busy) st.textContent = `Passo ${Math.max(1, m.step)} de ${m.steps}: ${m.text}${min}`;
  else if (m.state === "pronto") st.textContent = "Mapa pronto! Recarregando…";
  else st.textContent = m.text || "Não deu certo";
  // o passo 1 (ler o jogo) é o mais longo: anda devagar dentro dele pelo tempo
  const pct =
    m.state === "pronto" ? 100
    : m.state === "baixando" ? m.pct || 0
    : ((Math.max(1, m.step) - 1) / m.steps) * 100 + (m.step <= 1 ? Math.min(50, (m.seconds || 0) / 8) : 0);
  $("map-gen-fill").style.width = `${Math.max(3, pct)}%`;
  if (m.state === "pronto") {
    // mapa novo nos arquivos: recarrega a central e a tela da cabine
    mirror("mapReload", {});
    store.set("mapSrc", "full");
    setTimeout(() => location.reload(), 1500);
  }
});
if (CABIN) {
  Native.listen("mirror", (m) => {
    try { if (JSON.parse(m.json).kind === "mapReload") setTimeout(() => location.reload(), 1500); } catch {}
  });
}

gmapApply();
// o mapa completo carrega depois: confere de novo
setTimeout(gmapApply, 3000);
setTimeout(gmapApply, 10000);
