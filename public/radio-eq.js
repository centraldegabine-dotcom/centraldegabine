// Central ATS - rádios da Central passando pelo equalizador (eq.js).
// O som passa pelo Web Audio, que só deixa mexer em rádio que permite (CORS). Por isso o equalizador usa
// um segundo <audio>; rádio que não permite toca no normal, sem equalizador. Com o equalizador desligado
// ou tudo em zero, toca no normal (aceita todas as rádios).
"use strict";

const RadioEq = {
  el: null,
  ctx: null,

  // o <audio> do equalizador, ligado na cadeia de filtros do Eq
  element() {
    if (this.el) return this.el;
    this.el = document.createElement("audio");
    this.el.crossOrigin = "anonymous";
    this.el.preload = "none";
    this.el.addEventListener("play", () => Radio.renderNow());
    this.el.addEventListener("pause", () => Radio.renderNow());
    this.ctx = new AudioContext();
    Eq.attach(this.ctx, this.ctx.createMediaElementSource(this.el));
    return this.el;
  },

  label() {
    $("radio-eq").textContent = "Som: " + (Eq.active() ? Eq.styleName() : "Normal");
  },
};

(() => {
  const plain = Radio.audio;
  const playPlain = Radio.play.bind(Radio);
  Radio.play = function (r) {
    if (CABIN || !Eq.active()) {
      if (RadioEq.el) RadioEq.el.pause();
      this.audio = plain;
      this.volume();
      return playPlain(r);
    }
    const el = RadioEq.element();
    plain.pause();
    this.audio = el;
    this.volume();
    RadioEq.ctx.resume();
    this.current = r;
    store.set("radioLast", r);
    el.src = r.url;
    el.play().catch(() => {
      // a rádio não deixa equalizar (ou está fora do ar): tenta no normal
      el.pause();
      this.audio = plain;
      this.volume();
      plain.addEventListener("playing", () => notify({ icon: "🎚️", title: "Equalizador desligado nesta rádio", body: "Ela não permite mexer no som" }), { once: true });
      playPlain(r);
    });
    this.renderNow();
    this.render();
    if (media.active && media.playing) Native.send("media", { action: "playpause" });
  };
  // ligou/desligou o equalizador com a rádio tocando: troca de <audio>
  let wasActive = Eq.active();
  Eq.listeners.push(() => {
    RadioEq.label();
    const now = Eq.active();
    if (now !== wasActive && Radio.current && !Radio.audio.paused) Radio.play(Radio.current);
    wasActive = now;
  });
  // botão "Som" nas rádios: passa pelos estilos prontos
  $("radio-eq").onclick = () => Eq.nextStyle();
  RadioEq.label();
})();
