// Central de Cabine - conta do Spotify pela API oficial: suas playlists, músicas curtidas e tocadas
// recentemente; tocar uma delas no Spotify da Central (o site oficial na aba "Spotify") e curtir a música
// que está tocando.
// Login: cada pessoa cria o próprio "Client ID" (grátis) e entra na página oficial do Spotify
// (fluxo PKCE: sem senha de app guardada aqui). Só a central principal fala com o Spotify; a tela
// da cabine recebe a biblioteca pelo espelho e os toques nela viram cliques na principal.
"use strict";

const SP_REDIRECT = "http://127.0.0.1:8090/spotify-callback";
const SP_SCOPES = [
  "playlist-read-private", "playlist-read-collaborative", "user-library-read", "user-library-modify",
  "user-read-recently-played", "user-read-playback-state", "user-modify-playback-state", "user-read-currently-playing",
].join(" ");
const spAcc = { clientId: store.get("spClientId", ""), tok: store.get("spTok", null), lib: store.get("spLib", null), heart: null };

const b64url = (bytes) => btoa(String.fromCharCode(...new Uint8Array(bytes))).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
function randText(n) {
  const a = new Uint8Array(n);
  crypto.getRandomValues(a);
  return b64url(a).slice(0, n);
}

function spStatus(text) {
  $("sp-login-status").textContent = text;
}

// ---------- Login ----------
async function spLogin() {
  const id = $("set-sp-client").value.trim();
  if (!/^[0-9a-f]{32}$/i.test(id)) {
    spStatus("O Client ID tem 32 letras e números. Veja o passo a passo logo abaixo.");
    return;
  }
  spAcc.clientId = id;
  store.set("spClientId", id);
  if (!Native.on) {
    spStatus("O login funciona no app Central de Cabine.");
    return;
  }
  const verifier = randText(64), state = randText(16);
  store.set("spPkce", { verifier, state });
  const challenge = b64url(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(verifier)));
  const q = new URLSearchParams({ client_id: id, response_type: "code", redirect_uri: SP_REDIRECT,
    code_challenge_method: "S256", code_challenge: challenge, scope: SP_SCOPES, state });
  spStatus("Entre na janela do Spotify que abriu…");
  Native.send("spotifyLogin", { url: "https://accounts.spotify.com/authorize?" + q });
}

Native.listen("spotifyAuth", async (m) => {
  if (CABIN) return;
  const u = new URL(m.url);
  const pkce = store.get("spPkce", null);
  if (u.searchParams.get("error")) return spStatus("Login cancelado.");
  if (!pkce || u.searchParams.get("state") !== pkce.state) return spStatus("Login inválido. Tente de novo.");
  const ok = await spToken({ grant_type: "authorization_code", code: u.searchParams.get("code"),
    redirect_uri: SP_REDIRECT, code_verifier: pkce.verifier });
  store.set("spPkce", null);
  if (ok) spLoad();
});

async function spToken(params) {
  let r, j = {};
  try {
    r = await fetch("https://accounts.spotify.com/api/token", {
      method: "POST",
      headers: { "Content-Type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({ client_id: spAcc.clientId, ...params }),
    });
    j = await r.json().catch(() => ({}));
  } catch {
    spStatus("Sem internet para falar com o Spotify.");
    return false;
  }
  if (!r.ok || !j.access_token) {
    spStatus("Não consegui entrar: " + (j.error_description || j.error || r.status));
    // acesso cancelado no Spotify (ou Client ID trocado): precisa entrar de novo
    if (params.grant_type === "refresh_token" && r.status === 400) spLogout(true);
    return false;
  }
  spAcc.tok = { access: j.access_token, refresh: j.refresh_token || (spAcc.tok && spAcc.tok.refresh), exp: Date.now() + (j.expires_in - 60) * 1000 };
  store.set("spTok", spAcc.tok);
  return true;
}

let spRefreshing = null;
async function spApi(path, opts = {}) {
  if (!spAcc.tok) throw new Error("sem login");
  if (Date.now() > spAcc.tok.exp) {
    spRefreshing ||= spToken({ grant_type: "refresh_token", refresh_token: spAcc.tok.refresh }).finally(() => (spRefreshing = null));
    if (!(await spRefreshing)) throw new Error("o login expirou");
  }
  const r = await fetch("https://api.spotify.com/v1" + path, {
    ...opts,
    headers: { Authorization: "Bearer " + spAcc.tok.access, "Content-Type": "application/json", ...(opts.headers || {}) },
  });
  if (r.status === 204 || r.status === 202) return null;
  const j = await r.json().catch(() => null);
  if (!r.ok) {
    const e = new Error((j && j.error && j.error.message) || String(r.status));
    e.status = r.status;
    throw e;
  }
  return j;
}

function spLogout(expired) {
  spAcc.tok = null;
  spAcc.lib = null;
  store.set("spTok", null);
  store.set("spLib", null);
  spRender();
  spStatus(expired ? "O login do Spotify expirou. Entre de novo." : "Não conectado");
}

// ---------- Biblioteca ----------
const bestImg = (imgs) => (imgs && imgs.length ? (imgs.find((i) => i.width && i.width <= 320) || imgs[0]).url : "");

async function spLoad() {
  if (CABIN || !spAcc.tok) return;
  try {
    const [me, lists, liked, recent, shows] = await Promise.all([
      spApi("/me"),
      spApi("/me/playlists?limit=50"),
      spApi("/me/tracks?limit=1"),
      spApi("/me/player/recently-played?limit=30").catch(() => ({ items: [] })),
      spApi("/me/shows?limit=20").catch(() => ({ items: [] })),
    ]);
    const seen = new Set();
    spAcc.lib = {
      me: { id: me.id, name: me.display_name || me.id, img: bestImg(me.images), premium: me.product === "premium" },
      liked: liked.total || 0,
      lists: (lists.items || []).filter(Boolean).map((p) => ({ name: p.name, img: bestImg(p.images), uri: p.uri,
        sub: p.owner && p.owner.id === me.id ? `${p.tracks ? p.tracks.total : 0} músicas` : `de ${p.owner ? p.owner.display_name : ""}` })),
      // tocadas recentemente: uma vez cada música
      recent: (recent.items || []).map((it) => it.track).filter((t) => t && !seen.has(t.id) && seen.add(t.id)).slice(0, 12)
        .map((t) => ({ name: t.name, sub: t.artists.map((a) => a.name).join(", "), img: bestImg(t.album.images), uri: t.uri })),
      // podcasts que o jogador segue
      shows: (shows.items || []).map((it) => it.show).filter(Boolean)
        .map((s) => ({ name: s.name, sub: s.publisher || "Podcast", img: bestImg(s.images), uri: s.uri })),
      at: Date.now(),
    };
    store.set("spLib", spAcc.lib);
    spRender();
  } catch (e) {
    spStatus("Não consegui ler sua biblioteca: " + e.message);
  }
}

function spCard(item, kind) {
  const card = document.createElement("button");
  card.type = "button";
  card.className = "sp-card" + (kind === "track" ? " track" : "");
  card.dataset.uri = item.uri;
  const cover = document.createElement("div");
  cover.className = "sp-cover";
  if (kind === "liked") {
    cover.classList.add("liked");
    cover.innerHTML = '<svg viewBox="0 0 24 24"><path d="M12 20.5s-7.5-4.6-9.3-9.4C1.5 7.8 3.6 4.5 7 4.5c2 0 3.6 1.1 5 3 1.4-1.9 3-3 5-3 3.4 0 5.5 3.3 4.3 6.6-1.8 4.8-9.3 9.4-9.3 9.4z"/></svg>';
  } else if (item.img) {
    cover.style.backgroundImage = `url("${item.img}")`;
  } else {
    cover.style.background = `linear-gradient(135deg, hsl(${hueOf(item.name)} 60% 40%), #181818)`;
    cover.textContent = item.name;
  }
  const name = document.createElement("div");
  name.className = "sp-card-name";
  name.textContent = item.name;
  const sub = document.createElement("div");
  sub.className = "sp-card-sub";
  sub.textContent = item.sub || "";
  card.append(cover, name, sub);
  card.onclick = () => spPlay(item.uri);
  // música: "+ fila" toca depois da atual (Premium)
  if (kind === "track") {
    const q = document.createElement("span");
    q.className = "sp-queue";
    q.setAttribute("role", "button");
    q.title = "Tocar depois da atual";
    q.textContent = "+ fila";
    q.onclick = (e) => {
      e.stopPropagation();
      spQueue(item);
    };
    card.appendChild(q);
  }
  return card;
}

function spSection(title, cards, cls) {
  const h = document.createElement("h3");
  h.className = "sp-lib-h";
  h.textContent = title;
  const row = document.createElement("div");
  row.className = cls;
  cards.forEach((c) => row.appendChild(c));
  return [h, row];
}

function spRender() {
  const box = $("sp-lib");
  box.innerHTML = "";
  const lib = spAcc.lib;
  const logged = !!lib;
  $("sp-login").textContent = logged ? "Entrar de novo" : "Entrar com o Spotify";
  $("sp-logout").hidden = !logged;
  if (!logged) {
    const tip = document.createElement("div");
    tip.className = "sp-lib-tip";
    tip.innerHTML = "<b>Suas playlists aqui</b><span>Entre com a sua conta em Ajustes → Contas → Spotify para ver suas playlists, músicas curtidas e tocadas recentemente.</span>";
    box.appendChild(tip);
    return;
  }
  spStatus(`Conectado como ${lib.me.name} · ${lib.me.premium ? "Premium: toca direto pela Central" : "conta grátis: as playlists abrem no Spotify da Central"}`);
  const head = document.createElement("div");
  head.className = "sp-me";
  head.innerHTML = `<span class="sp-me-img"${lib.me.img ? ` style="background-image:url('${lib.me.img}')"` : ""}></span><b></b><span class="sp-me-badge">${lib.me.premium ? "Premium" : "Grátis"}</span>`;
  head.querySelector("b").textContent = lib.me.name;
  box.appendChild(head);
  const cards = [spCard({ name: "Músicas Curtidas", sub: `${lib.liked} músicas`, uri: `spotify:user:${lib.me.id}:collection` }, "liked"),
    ...lib.lists.map((p) => spCard(p, "list"))];
  box.append(...spSection("Sua biblioteca", cards, "sp-grid"));
  if (lib.recent.length) box.append(...spSection("Tocadas recentemente", lib.recent.map((t) => spCard(t, "track")), "sp-row"));
  if (lib.shows && lib.shows.length) box.append(...spSection("Seus podcasts", lib.shows.map((s) => spCard(s, "list")), "sp-row"));
  // a tela da cabine mostra a mesma coisa (sem falar com o Spotify)
  mirror("spLib", { lib });
}

// ---------- Fila ----------
async function spQueue(item) {
  if (CABIN || !item.uri) return;
  if (!(spAcc.lib && spAcc.lib.me.premium)) return toast("A fila precisa do Spotify Premium");
  try {
    await spApi("/me/player/queue?uri=" + encodeURIComponent(item.uri), { method: "POST" });
    toast(`Na fila: ${item.name}`);
  } catch {
    toast("Abra o Spotify e toque alguma música antes de usar a fila");
  }
}

// ---------- Tocar ----------
async function spPlay(uri) {
  if (CABIN) return;
  if (!uri) return;
  // Toca no Spotify de dentro da Central (o player do site, que aparece para o Spotify como "Web Player"),
  // não no app do PC. Sem ele aberto (ou conta grátis): abre a música nele, na aba Spotify.
  if (spAcc.lib && spAcc.lib.me.premium) {
    try {
      const d = await spApi("/me/player/devices");
      const dev = (d.devices || []).find((x) => /web player/i.test(x.name || ""));
      if (dev) {
        const body = uri.includes(":track:") ? { uris: [uri] } : { context_uri: uri };
        await spApi("/me/player/play?device_id=" + encodeURIComponent(dev.id), { method: "PUT", body: JSON.stringify(body) });
        spTab("now");
        return;
      }
    } catch {}
  }
  // spotify:playlist:ID -> open.spotify.com/playlist/ID, no player da Central (nunca no app do PC)
  const m = /^spotify:(track|album|playlist|artist|show|episode):([A-Za-z0-9]+)$/.exec(uri);
  if (spOpenCentral(m && m[1], m && m[2])) toast("Abri no Spotify da Central: aperte play nele");
}

function toast(text) {
  if (typeof notify === "function") notify({ icon: "🎵", color: "#1db954", title: "Spotify", body: text });
}

// ---------- Curtir a música que está tocando ----------
let spHeartKey = "", spHeartTimer = null;
function spHeartCheck() {
  if (CABIN || !spAcc.tok) return;
  const key = media.active ? `${media.title}|${media.artist}` : "";
  if (key === spHeartKey) return;
  spHeartKey = key;
  spAcc.heart = null;
  spHeartShow();
  if (!key) return;
  // o Spotify demora um pouco para saber a música nova
  clearTimeout(spHeartTimer);
  spHeartTimer = setTimeout(async () => {
    try {
      const cur = await spApi("/me/player/currently-playing");
      const t = cur && cur.item;
      if (!t || t.type !== "track") return;
      const [liked] = await spApi("/me/tracks/contains?ids=" + t.id);
      spAcc.heart = { id: t.id, liked: !!liked };
      spHeartShow();
    } catch {}
  }, 1500);
}
function spHeartShow() {
  const h = spAcc.heart;
  $("sp-heart").hidden = !h;
  $("sp-heart").classList.toggle("on", !!(h && h.liked));
  if (!CABIN) mirror("spHeart", { heart: h });
}
$("sp-heart").onclick = async (e) => {
  e.stopPropagation();
  const h = spAcc.heart;
  if (CABIN || !h) return;
  h.liked = !h.liked;
  spHeartShow();
  try {
    await spApi("/me/tracks?ids=" + h.id, { method: h.liked ? "PUT" : "DELETE" });
  } catch {
    h.liked = !h.liked;
    spHeartShow();
  }
};
const _renderMediaSp = renderMedia;
renderMedia = function () {
  _renderMediaSp();
  spHeartCheck();
};

// ---------- Ligações ----------
$("set-sp-client").value = spAcc.clientId;
$("sp-login").onclick = spLogin;
$("sp-logout").onclick = () => spLogout(false);
// abrir as playlists recarrega a biblioteca (no máximo a cada 2 minutos)
document.querySelector('#sp-tabs [data-tab="lists"]').addEventListener("click", () => {
  if (spAcc.tok && (!spAcc.lib || Date.now() - spAcc.lib.at > 120000)) spLoad();
});
if (CABIN) {
  Native.listen("mirror", (m) => {
    try {
      const d = JSON.parse(m.json);
      if (d.kind === "spLib") { spAcc.lib = d.lib; spRender(); }
      else if (d.kind === "spHeart") { spAcc.heart = d.heart; spHeartShow(); }
    } catch {}
  });
} else {
  spRender();
  if (spAcc.tok) {
    spLoad();
    setInterval(spLoad, 10 * 60 * 1000);
    // a cabine pode abrir depois: manda a biblioteca de vez em quando
    setInterval(() => spAcc.lib && mirror("spLib", { lib: spAcc.lib }), 30000);
  }
}

// ---------- "Quero ouvir ..." (comando de voz) ----------
// Com a conta conectada: procura e toca o artista, a música ou a playlist que mais combina.
// Sem conta: abre a pesquisa no Spotify da Central.
async function spVoicePlay(q) {
  if (CABIN || !q) return;
  show("spotify");
  if (!spAcc.tok) {
    spOpenCentral(null, null, q);
    toast(`Pesquisei "${q}" no Spotify da Central`);
    return;
  }
  const norm = (s) => String(s || "").toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^a-z0-9 ]/g, "").trim();
  try {
    const r = await spApi("/search?limit=1&type=artist,track,playlist&q=" + encodeURIComponent(q));
    const artist = r.artists && r.artists.items[0], track = r.tracks && r.tracks.items[0], list = r.playlists && r.playlists.items.find(Boolean);
    const nq = norm(q);
    let pick = null, label = "";
    if (artist && norm(artist.name) === nq) { pick = artist.uri; label = artist.name; }
    else if (track && (nq.includes(norm(track.name)) || norm(track.name).includes(nq))) { pick = track.uri; label = `${track.name}, de ${track.artists[0].name}`; }
    else if (list) { pick = list.uri; label = `a playlist ${list.name}`; }
    else if (track) { pick = track.uri; label = track.name; }
    if (!pick) return answer(`Não achei ${q} no Spotify.`);
    answer(`Tocando ${label}.`);
    spPlay(pick);
  } catch (e) {
    answer("Não consegui procurar no Spotify agora.");
  }
}
