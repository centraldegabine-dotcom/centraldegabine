// Central de Cabine - Spotify (estilo CarPlay) e YouTube.
// No app do Windows: a música vem do Spotify/Apple Music de dentro da Central (ou de outro app pelos
// controles de mídia do Windows; o app do Spotify do PC fica de fora)
// e o YouTube é o site de verdade, desenhado pelo app por cima da área #yt-host.
// No navegador comum: players embutidos simples.
"use strict";

const PLAY_PATH = "M8 5v14l11-7z";
const PAUSE_PATH = "M7 5h4v14H7zM13 5h4v14h-4z";
const SP_PRESETS = [
  { name: "Top 50 Brasil", url: "https://open.spotify.com/playlist/37i9dQZEVXbMXbN3EUUhlg" },
  { name: "Sertanejo", url: "https://open.spotify.com/playlist/37i9dQZF1DX1Hz2l6Kp8nl" },
  { name: "Rock Clássico", url: "https://open.spotify.com/playlist/37i9dQZF1DWXRqgorJj26U" },
  { name: "Country", url: "https://open.spotify.com/playlist/37i9dQZF1DX1lVhptIYRda" },
  { name: "Top Global", url: "https://open.spotify.com/playlist/37i9dQZEVXbMDoHDwVN2tF" },
];
const GOOGLE_LOGIN = "https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fwww.youtube.com%2F";

// ---------- Música do Windows ----------
let media = { active: false };
let mediaAt = 0;

function fmtClock(s) {
  s = Math.max(0, Math.floor(s || 0));
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;
}
function mediaPosition() {
  if (!media.active) return 0;
  const p = media.position + (media.playing ? (Date.now() - mediaAt) / 1000 : 0);
  return media.duration ? Math.min(p, media.duration) : p;
}

function renderMedia() {
  const on = media.active && (media.title || media.artist);
  $("sp-title").textContent = on ? media.title || "Sem título" : "Nada tocando";
  $("sp-artist").textContent = on ? media.artist : Native.on ? "Abra o Spotify no PC e toque uma música" : "Use a aba Playlists";
  $("sp-album").textContent = on ? media.album || "" : "";
  $("sp-source").textContent = on ? `Tocando no ${media.app}` : "";
  $("mp-title").textContent = on ? media.title : "Nada tocando";
  $("mp-artist").textContent = on ? media.artist : "Toque para abrir o Spotify";

  const art = on && media.thumb ? media.thumb : "";
  for (const img of [$("sp-art"), $("mp-art")]) {
    if (img.getAttribute("src") !== art) {
      if (art) img.src = art; else img.removeAttribute("src");
    }
  }
  $("sp-art").hidden = !art;
  $("sp-art-empty").hidden = !!art;
  $("sp-bg").style.backgroundImage = art ? `url("${art}")` : "";
  spTint(art);
  // como no app: "tocando de" em cima, aleatório/repetir em verde quando ligados, aparelho embaixo
  $("sp-context").textContent = on && media.album ? `Tocando de ${media.album}` : on ? `Tocando no ${media.app}` : "";
  $("sp-album").hidden = true;
  $("sp-shuffle").hidden = !(on && media.canShuffle);
  $("sp-repeat").hidden = !(on && media.canRepeat);
  $("sp-shuffle").classList.toggle("active", !!media.shuffle);
  $("sp-repeat").classList.toggle("active", media.repeat > 0);
  $("sp-repeat").classList.toggle("one", media.repeat === 1);
  // o Spotify/Apple Music que a "Tocando" mostra é o de dentro da Central (o app do PC fica de fora)
  $("sp-device-text").textContent = on ? (media.app === "Spotify" || media.app === "Apple Music" ? "Tocando na Central" : `Tocando no ${media.app}`) : "";
  spDeviceVisible();
  document.querySelectorAll(".play-path").forEach((p) => p.setAttribute("d", on && media.playing ? PAUSE_PATH : PLAY_PATH));
  $("acc-sp-status").textContent = Native.on
    ? on ? `Tocando agora no ${media.app}` : "Nenhum app de música tocando agora"
    : "Disponível no app Central de Cabine para Windows";
  tickProgress();
}

// cor do fundo: a cor principal da capa, escurecida (o Spotify faz assim)
let spTintFor = null;
function spTint(art) {
  if (art === spTintFor) return;
  spTintFor = art;
  const view = $("view-spotify");
  if (!art) { view.style.removeProperty("--sp-tint"); return; }
  const img = new Image();
  img.onload = () => {
    if (spTintFor !== art) return;
    const c = document.createElement("canvas");
    c.width = c.height = 24;
    const ctx = c.getContext("2d", { willReadFrequently: true });
    ctx.drawImage(img, 0, 0, 24, 24);
    let r = 0, g = 0, b = 0, n = 0;
    const d = ctx.getImageData(0, 0, 24, 24).data;
    for (let i = 0; i < d.length; i += 4) {
      // ignora o quase preto e o quase branco: a cor fica viva
      const mx = Math.max(d[i], d[i + 1], d[i + 2]), mn = Math.min(d[i], d[i + 1], d[i + 2]);
      if (mx < 40 || mn > 225) continue;
      const w = 1 + (mx - mn) / 32; // mais saturado pesa mais
      r += d[i] * w; g += d[i + 1] * w; b += d[i + 2] * w; n += w;
    }
    if (!n) { view.style.removeProperty("--sp-tint"); return; }
    // escurece até ficar legível com letra branca
    const k = Math.min(1, 150 / Math.max(r / n, g / n, b / n));
    view.style.setProperty("--sp-tint", `rgb(${Math.round((r / n) * k)}, ${Math.round((g / n) * k)}, ${Math.round((b / n) * k)})`);
  };
  img.src = art;
}

function spDeviceVisible() {
  const nowTab = document.querySelector('#sp-tabs button.on');
  $("sp-device").hidden = !(media.active && (media.title || media.artist) && Native.on && nowTab && nowTab.dataset.tab === "now");
}

function tickProgress() {
  const pos = mediaPosition();
  const dur = media.active ? media.duration || 0 : 0;
  const pct = dur ? (pos / dur) * 100 : 0;
  $("sp-fill").style.width = pct + "%";
  $("sp-knob").style.left = pct + "%";
  $("mp-fill").style.width = pct + "%";
  $("sp-pos").textContent = fmtClock(pos);
  $("sp-dur").textContent = dur ? "-" + fmtClock(dur - pos) : "0:00";
}
setInterval(tickProgress, 250);

Native.listen("media", (m) => {
  media = m;
  mediaAt = Date.now();
  renderMedia();
});

document.querySelectorAll("[data-media]").forEach((b) =>
  b.addEventListener("click", (e) => {
    e.stopPropagation(); // o mini player também abre a tela do Spotify
    const action = b.dataset.media;
    if (!Native.on) { show("spotify"); return; }
    Native.send("media", { action });
    if ((action === "shuffle" || action === "repeat") && media.active) {
      if (action === "shuffle") media.shuffle = !media.shuffle;
      else media.repeat = media.repeat === 0 ? 2 : media.repeat === 2 ? 1 : 0;
      renderMedia();
    }
    if (action === "playpause" && media.active) {
      // resposta imediata; o Windows confirma em seguida
      media.position = mediaPosition();
      mediaAt = Date.now();
      media.playing = !media.playing;
      renderMedia();
    }
  }),
);

$("sp-seek").addEventListener("click", (e) => {
  if (!Native.on || !media.active || !media.duration) return;
  const r = e.currentTarget.getBoundingClientRect();
  const value = ((e.clientX - r.left) / r.width) * media.duration;
  Native.send("media", { action: "seek", value });
  media.position = value;
  mediaAt = Date.now();
  tickProgress();
});

// Abre no Spotify de dentro da Central (o site oficial, na aba "Spotify"), nunca no app do PC.
// type: playlist, album, track, artist, show, episode; sem id: só abre o player. search: pesquisa.
function spOpenCentral(type, id, search) {
  if (!Native.on) return false;
  if (window.spwUseSpotify) window.spwUseSpotify();
  // (pelo endereço: funciona até antes de o player existir; o app abre nele quando ele nascer)
  if (search) Native.send("spotifyNav", { action: "open", text: "https://open.spotify.com/search/" + encodeURIComponent(search) });
  else if (type && id) Native.send("spotifyNav", { action: "open", text: `https://open.spotify.com/${type}/${id}` });
  if (currentView !== "spotify") show("spotify");
  spTab("web");
  if (!CABIN && typeof mirror === "function") mirror("spTab", { tab: "web" });
  return true;
}

$("sp-open-app").onclick = $("acc-sp-open").onclick = () => {
  if (!spOpenCentral()) window.open("https://open.spotify.com", "_blank", "noopener");
};

// ---------- Abas do Spotify ----------
function spTab(tab) {
  document.querySelectorAll("#sp-tabs button").forEach((b) => b.classList.toggle("on", b.dataset.tab === tab));
  // no navegador "Tocando" é o player embutido
  const pane = tab === "now" && !Native.on ? "embed" : tab;
  document.querySelectorAll("#view-spotify .sp-pane").forEach((p) => p.classList.toggle("on", p.id === "sp-" + pane));
  if (pane === "embed" && !$("spotify-frame").src) playEmbed(store.get("spotify", SP_PRESETS[0].url));
  spDeviceVisible();
}
document.querySelectorAll("#sp-tabs button").forEach((b) => (b.onclick = () => spTab(b.dataset.tab)));

// ---------- Playlists salvas ----------
function spParse(link) {
  // https://open.spotify.com/(intl-xx/)tipo/id ou spotify:tipo:id
  const m = String(link).match(/(?:open\.spotify\.com\/(?:intl-[a-z-]+\/)?|spotify:)(playlist|album|track|artist|episode|show)[/:]([A-Za-z0-9]+)/);
  return m ? { type: m[1], id: m[2] } : null;
}
let spSaved = store.get("spLists", []);

function hueOf(s) {
  let h = 0;
  for (const c of s) h = (h * 31 + c.charCodeAt(0)) % 360;
  return h;
}

function renderLists() {
  const grid = $("sp-grid");
  grid.innerHTML = "";
  const all = [...spSaved.map((x) => ({ ...x, saved: true })), ...SP_PRESETS];
  for (const item of all) {
    const card = document.createElement("button");
    card.type = "button";
    card.className = "sp-card";
    const cover = document.createElement("div");
    cover.className = "sp-cover";
    if (item.img) cover.style.backgroundImage = `url("${item.img}")`;
    else cover.style.background = `linear-gradient(135deg, hsl(${hueOf(item.name)} 70% 45%), hsl(${(hueOf(item.name) + 60) % 360} 70% 25%))`;
    if (!item.img) cover.textContent = item.name;
    const name = document.createElement("div");
    name.className = "sp-card-name";
    name.textContent = item.name;
    card.append(cover, name);
    card.onclick = () => openList(item.url);
    if (item.saved) {
      const del = document.createElement("span");
      del.className = "sp-del";
      del.textContent = "×";
      del.title = "Remover";
      del.onclick = (e) => {
        e.stopPropagation();
        spSaved = spSaved.filter((x) => x.url !== item.url);
        store.set("spLists", spSaved);
        renderLists();
      };
      card.appendChild(del);
    }
    grid.appendChild(card);
  }
  $("sp-lists-hint").textContent = Native.on
    ? "Toque numa playlist para abrir no Spotify da Central e aperte play nela. Depois controle por aqui."
    : "Toque numa playlist para tocar no player embutido.";
}

function openList(url) {
  const p = spParse(url);
  if (!p) return;
  if (Native.on) {
    spOpenCentral(p.type, p.id);
  } else {
    playEmbed(url);
    spTab("now");
  }
}

function playEmbed(url) {
  const p = spParse(url);
  if (!p) return;
  $("spotify-frame").src = `https://open.spotify.com/embed/${p.type}/${p.id}?utm_source=generator&theme=0`;
  store.set("spotify", url);
}

$("sp-add-form").addEventListener("submit", async (e) => {
  e.preventDefault();
  const input = $("sp-add-input");
  const url = input.value.trim();
  const p = spParse(url);
  if (!p) {
    input.value = "";
    input.placeholder = "Link do Spotify inválido";
    return;
  }
  const clean = `https://open.spotify.com/${p.type}/${p.id}`;
  const item = { name: p.type === "album" ? "Álbum" : "Playlist", url: clean };
  try {
    // nome e capa pelo oEmbed público do Spotify
    const r = await fetch("https://open.spotify.com/oembed?url=" + encodeURIComponent(clean));
    if (r.ok) {
      const o = await r.json();
      item.name = o.title || item.name;
      item.img = o.thumbnail_url;
    }
  } catch {}
  spSaved = [item, ...spSaved.filter((x) => x.url !== clean)];
  store.set("spLists", spSaved);
  input.value = "";
  renderLists();
});

// ---------- YouTube ----------
let ytVisible = false;

function sendYouTubeRect() {
  if (!Native.on) return;
  if (!ytVisible) {
    Native.send("youtube", { show: false });
    return;
  }
  const r = $("yt-host").getBoundingClientRect();
  Native.send("youtube", { show: true, x: r.left, y: r.top, w: r.width, h: r.height });
}
new ResizeObserver(() => ytVisible && sendYouTubeRect()).observe($("yt-host"));
window.addEventListener("resize", () => ytVisible && sendYouTubeRect());

Native.listen("youtube", (m) => {
  if (m.title) {
    $("yt-title").textContent = m.title.replace(/ - YouTube$/, "");
    $("yt-loading").hidden = true;
  }
});

// (a cabine também roda isto, mas o que ela manda o app ignora: quem age é a principal)
document.querySelectorAll("[data-yt]").forEach((b) => (b.onclick = () => Native.send("youtubeNav", { action: b.dataset.yt, value: Number(b.dataset.v || 0) })));

$("acc-yt-login").onclick = () => {
  if (!Native.on) {
    window.open(GOOGLE_LOGIN, "_blank", "noopener");
    return;
  }
  show("youtube");
  // espera a WebView do YouTube existir
  setTimeout(() => Native.send("youtubeOpen", { url: GOOGLE_LOGIN }), 600);
};

// navegador comum: player embutido com link colado
function youtubeEmbed(link) {
  const s = String(link).trim();
  const params = "autoplay=1&rel=0&playsinline=1";
  let m;
  if ((m = s.match(/[?&]list=([A-Za-z0-9_-]+)/))) return `https://www.youtube.com/embed/videoseries?list=${m[1]}&${params}`;
  if ((m = s.match(/(?:youtu\.be\/|[?&]v=|\/embed\/|\/shorts\/|\/live\/)([A-Za-z0-9_-]{11})/))) return `https://www.youtube.com/embed/${m[1]}?${params}`;
  if (/^[A-Za-z0-9_-]{11}$/.test(s)) return `https://www.youtube.com/embed/${s}?${params}`;
  return null;
}
$("youtube-form").addEventListener("submit", (e) => {
  e.preventDefault();
  const src = youtubeEmbed($("youtube-input").value);
  if (!src) {
    $("youtube-input").value = "";
    $("youtube-input").placeholder = "Link do YouTube inválido";
    return;
  }
  $("youtube-frame").src = src;
  $("youtube-input").value = "";
});

// ---------- Troca de tela ----------
function mediaViewChanged(view) {
  if (CABIN) return; // o vídeo do YouTube só aparece na central principal
  const wasVisible = ytVisible;
  // (tela dividida: também quando o YouTube é um dos lados; escolhendo os apps, a janela sai da frente)
  ytVisible = viewOn("youtube") && !(typeof Split !== "undefined" && Split.editing);
  // setTimeout, não requestAnimationFrame: com a central escondida (aberta junto com o jogo) as animações ficam paradas
  if (Native.on && (ytVisible || wasVisible)) setTimeout(sendYouTubeRect, 30);
}

// ---------- Início ----------
if (CABIN) {
  $("yt-loading").textContent = "YouTube aberto na central · use Ctrl+1 para mexer";
  document.querySelectorAll(".yt-nav").forEach((b) => (b.hidden = true));
  // o vídeo chega como fotos do app (memória compartilhada) e é desenhado aqui
  const ytCanvas = document.createElement("canvas");
  ytCanvas.className = "yt-mirror";
  $("yt-host").appendChild(ytCanvas);
  window.ytMirrorCanvas = ytCanvas;  // a aba "Spotify" usa a mesma imagem (spotify-web.js)
  const frameCanvas = document.createElement("canvas"); // página inteira do YouTube (fora da tela)
  let ytImage = null;
  let videoRect = null; // onde o vídeo está na página: [x, y, largura, altura] em frações
  let ytMap = null;     // como a foto da página foi desenhada no canvas (para achar o ponto clicado)
  // ponto da tela da cabine -> posição na página do YouTube (frações 0..1), ou null fora da imagem
  window.ytPointFromClient = (x, y) => {
    if (!ytMap) return null;
    const r = ytCanvas.getBoundingClientRect();
    const px = ((x - r.left) / r.width) * ytCanvas.width, py = ((y - r.top) / r.height) * ytCanvas.height;
    const m = ytMap;
    if (px < m.dx || py < m.dy || px > m.dx + m.dw || py > m.dy + m.dh) return null;
    return [(m.sx + ((px - m.dx) / m.dw) * m.sw) / m.fw, (m.sy + ((py - m.dy) / m.dh) * m.sh) / m.fh];
  };
  window.chrome.webview.addEventListener("sharedbufferreceived", (e) => {
    const meta = e.additionalData || {};
    if (meta.kind !== "yt") return;
    ytImage = new ImageData(new Uint8ClampedArray(e.getBuffer()), meta.w, meta.h);
    frameCanvas.width = meta.w;
    frameCanvas.height = meta.h;
  });
  Native.listen("ytRect", (m) => (videoRect = Array.isArray(m.r) && m.r[2] > 0.1 && m.r[3] > 0.1 ? m.r : null));
  Native.listen("ytFrame", () => {
    if (!ytImage) return;
    frameCanvas.getContext("2d").putImageData(ytImage, 0, 0);
    const w = (ytCanvas.width = ytCanvas.clientWidth * devicePixelRatio);
    const h = (ytCanvas.height = ytCanvas.clientHeight * devicePixelRatio);
    const g = ytCanvas.getContext("2d");
    g.fillStyle = "#000";
    g.fillRect(0, 0, w, h);
    // com vídeo aberto: só o vídeo, preenchendo a tela (corta um pouco em cima/embaixo); sem vídeo: a página
    let [sx, sy, sw, sh] = videoRect
      ? [videoRect[0] * frameCanvas.width, videoRect[1] * frameCanvas.height, videoRect[2] * frameCanvas.width, videoRect[3] * frameCanvas.height]
      : [0, 0, frameCanvas.width, frameCanvas.height];
    g.imageSmoothingQuality = "high";
    // aba "Spotify": o app já monta a página na proporção desta área; a foto (esticada para 1280x720 no
    // caminho) volta a ocupar a área inteira
    if (ytCanvas.parentElement && ytCanvas.parentElement.id === "spw-host") {
      g.drawImage(frameCanvas, 0, 0, frameCanvas.width, frameCanvas.height, 0, 0, w, h);
      ytMap = { sx: 0, sy: 0, sw: frameCanvas.width, sh: frameCanvas.height, dx: 0, dy: 0, dw: w, dh: h, fw: frameCanvas.width, fh: frameCanvas.height };
      return;
    }
    const scale = videoRect ? Math.max(w / sw, h / sh) : Math.min(w / sw, h / sh);
    const cw = w / scale, ch = h / scale;
    if (videoRect) { sx += (sw - cw) / 2; sy += (sh - ch) / 2; sw = cw; sh = ch; }
    const dw = sw * scale, dh = sh * scale;
    g.drawImage(frameCanvas, sx, sy, sw, sh, (w - dw) / 2, (h - dh) / 2, dw, dh);
    ytMap = { sx, sy, sw, sh, dx: (w - dw) / 2, dy: (h - dh) / 2, dw, dh, fw: frameCanvas.width, fh: frameCanvas.height };
    $("yt-loading").hidden = true;
    document.documentElement.classList.toggle("yt-video", !!videoRect);
  });
} else if (Native.on) {
  $("acc-yt-status").textContent = "Site do YouTube dentro da central";
} else {
  $("yt-browser").hidden = false;
  $("yt-loading").hidden = true;
  document.querySelectorAll(".yt-nav").forEach((b) => (b.hidden = true));
  $("acc-yt-status").textContent = "No navegador: cole links de vídeos";
  $("acc-yt-login").textContent = "Entrar no Google";
}
renderLists();
renderMedia();
spTab("now");
