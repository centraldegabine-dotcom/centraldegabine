// Central de Cabine - Rádio: rádios online do próprio jogo (live_streams.sii) e do catálogo público
// Radio Browser (radio-browser.info), tocando dentro da central.
"use strict";

const RADIO_API = "https://de1.api.radio-browser.info/json/stations/search?hidebroken=true&order=clickcount&reverse=true&limit=150&";
const RADIO_SOURCES = {
  br: { label: "Rádios do Brasil", query: "countrycode=BR" },
  us: { label: "Country dos EUA", query: "countrycode=US&tag=country" },
};

const Radio = {
  lists: { game: [], br: null, us: null },
  current: store.get("radioLast", null),
  favs: new Map(store.get("radioFavs", []).filter((r) => r && r.url).map((r) => [r.url, r])),
  tab: store.get("radioTab", "br"),
  ducked: false,
  audio: $("radio-audio"),
  loading: false,

  async fetchSource(tab) {
    const src = RADIO_SOURCES[tab];
    if (!src || this.lists[tab] || this.loading) return;
    this.loading = true;
    this.render();
    try {
      // primeiro só as de boa qualidade (128 kbps ou mais); se vierem poucas, completa com as outras
      let data = await (await fetch(RADIO_API + src.query + "&bitrateMin=128")).json();
      if (data.length < 40) {
        const more = await (await fetch(RADIO_API + src.query)).json();
        const seen = new Set(data.map((s) => s.stationuuid));
        data = data.concat(more.filter((s) => !seen.has(s.stationuuid) && (s.bitrate || 0) >= 96));
      }
      data.sort((a, b) => (b.bitrate >= 128) - (a.bitrate >= 128) || b.clickcount - a.clickcount);
      this.lists[tab] = data
        .filter((s) => s.url_resolved && !s.hls)
        .map((s) => ({
          url: s.url_resolved,
          name: s.name.trim(),
          genre: (s.tags || "").split(",").slice(0, 2).join(", "),
          lang: s.state || s.country || "",
          bitrate: s.bitrate ? String(s.bitrate) : "",
          codec: s.codec || "",
          logo: s.favicon || "",
        }));
    } catch {
      this.lists[tab] = [];
    }
    this.loading = false;
    this.render();
  },

  items() {
    if (this.tab === "fav") return [...this.favs.values()];
    return this.lists[this.tab] || [];
  },

  render() {
    const box = $("radio-list");
    const q = $("radio-q").value.trim().toLowerCase();
    const all = this.items();
    const items = all.filter((r) => !q || `${r.name} ${r.genre} ${r.lang}`.toLowerCase().includes(q));
    box.innerHTML = "";
    let empty = "";
    if (this.loading && !all.length) empty = "Carregando rádios…";
    else if (this.tab === "game" && !all.length) empty = Native.on ? "O seu jogo não tem rádios na lista (live_streams.sii). Use as abas Brasil e Country EUA." : "As rádios do jogo aparecem no app Central de Cabine para Windows.";
    else if (this.tab === "fav" && !all.length) empty = "Toque na ★ de uma rádio para salvar aqui.";
    else if (!all.length) empty = "Sem internet ou catálogo fora do ar. Tente de novo mais tarde.";
    else if (!items.length) empty = "Nenhuma rádio encontrada";
    if (empty) box.innerHTML = `<div class="msg-empty">${empty}</div>`;

    for (const r of items.slice(0, 300)) {
      const b = document.createElement("button");
      b.className = "radio-item" + (this.current && this.current.url === r.url ? " on" : "");
      b.innerHTML = '<span class="ri-logo"></span><span class="ri-text"><b></b><span></span></span><span class="ri-fav">★</span>';
      this.paintLogo(b.querySelector(".ri-logo"), r);
      b.querySelector("b").textContent = r.name;
      b.querySelector(".ri-text span").textContent = [r.genre, r.lang].filter(Boolean).join(" · ");
      if (r.bitrate) {
        // selo de qualidade: HD a partir de 128 kbps
        const q = document.createElement("span");
        const kb = Number(r.bitrate);
        q.className = "ri-q" + (kb >= 128 ? " hd" : "");
        q.textContent = kb >= 128 ? "HD " + kb : kb + "k";
        b.querySelector("b").prepend(q);
      }
      const fav = b.querySelector(".ri-fav");
      fav.classList.toggle("on", this.favs.has(r.url));
      fav.onclick = (e) => {
        e.stopPropagation();
        if (this.favs.has(r.url)) this.favs.delete(r.url);
        else this.favs.set(r.url, r);
        store.set("radioFavs", [...this.favs.values()]);
        this.render();
      };
      b.onclick = () => this.play(r);
      box.appendChild(b);
    }
  },

  paintLogo(el, r) {
    el.textContent = "";
    el.style.backgroundImage = "";
    el.style.backgroundColor = r ? `hsl(${hueOf(r.name)} 55% 42%)` : "";
    if (!r) {
      el.textContent = "FM";
      return;
    }
    const initials = r.name.replace(/[^A-Za-z0-9]/g, "").slice(0, 3).toUpperCase() || "FM";
    if (r.logo && /^https:/.test(r.logo)) {
      // logo da rádio; se não carregar, ficam as iniciais
      const img = new Image();
      img.onload = () => {
        el.textContent = "";
        el.style.background = `#fff url("${r.logo}") center / cover no-repeat`;
      };
      img.src = r.logo;
    }
    el.textContent = initials;
  },

  renderNow() {
    const r = this.current;
    $("rn-name").textContent = r ? r.name : "Escolha uma rádio";
    $("rn-sub").textContent = r ? [r.genre, r.lang].filter(Boolean).join(" · ") || "Rádio online" : "Rádios do Brasil, dos EUA e do jogo";
    this.paintLogo($("rn-logo"), r);
    $("rn-play-path").setAttribute("d", this.audio.paused ? PLAY_PATH : PAUSE_PATH);
  },

  play(r) {
    this.current = r;
    store.set("radioLast", r);
    this.audio.src = r.url;
    this.audio.play().catch(() => notify({ icon: "📻", title: "Rádio fora do ar", body: r.name }));
    this.renderNow();
    this.render();
    // rádio e Spotify não tocam juntos: pausa o app de música
    if (media.active && media.playing) Native.send("media", { action: "playpause" });
  },

  toggle() {
    if (!this.current) return;
    if (this.audio.paused) {
      if (!this.audio.src) this.audio.src = this.current.url;
      this.audio.play().catch(() => {});
    } else {
      this.audio.pause();
    }
  },

  speed: 1,  // volume pela velocidade (Ajustes): 0,7 parado até 1 a 80 km/h
  volume() {
    this.audio.volume = ($("rn-vol").value / 100) * (this.ducked ? 0.25 : 1) * this.speed;
  },

  duck(on) {
    this.ducked = on;
    this.volume();
  },

  setTab(tab) {
    this.tab = tab;
    store.set("radioTab", tab);
    document.querySelectorAll("#radio-tabs button").forEach((x) => x.classList.toggle("on", x.dataset.tab === tab));
    this.render();
    this.fetchSource(tab);
  },
};

$("rn-play").onclick = () => Radio.toggle();
$("rn-vol").value = store.get("radioVol", 80);
$("rn-vol").oninput = () => {
  store.set("radioVol", Number($("rn-vol").value));
  Radio.volume();
};
Radio.volume();
Radio.audio.addEventListener("play", () => Radio.renderNow());
Radio.audio.addEventListener("pause", () => Radio.renderNow());
$("radio-q").oninput = () => Radio.render();
document.querySelectorAll("#radio-tabs button").forEach((b) => (b.onclick = () => Radio.setTab(b.dataset.tab)));

Native.listen("radios", (m) => {
  Radio.lists.game = m.list || [];
  if (Radio.tab === "game") Radio.render();
});
window.Radio = Radio;
// na tela da cabine a lista carrega quando a central principal abre o rádio
if (CABIN) Native.listen("view", (m) => m.view === "radio" && Radio.setTab(Radio.tab));
if (!CABIN) {
  if (Native.on) Native.send("radios");
  Radio.renderNow();
  // carrega a lista só quando abrir o app de rádio pela primeira vez
  const openRadio = () => Radio.setTab(Radio.tab);
  document.querySelectorAll('[data-view="radio"]').forEach((b) => b.addEventListener("click", openRadio, { once: true }));
}

// ---------- Trocar de rádio sem olhar: anterior/próxima ----------
// Anda pelas favoritas (se tiver alguma); senão, pela lista que está aberta.
Radio.step = function (dir) {
  if (CABIN) return;
  const list = this.favs.size ? [...this.favs.values()] : this.items();
  if (!list.length) return;
  const i = this.current ? list.findIndex((r) => r.url === this.current.url) : -1;
  const r = list[(i + dir + list.length) % list.length];
  this.play(r);
  notify({ icon: "📻", color: "#e37400", title: "Rádio", body: r.name });
};
$("rn-prev").onclick = () => Radio.step(-1);
$("rn-next").onclick = () => Radio.step(1);
