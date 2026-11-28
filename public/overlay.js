// Central ATS - na tela do jogo: HUD no para-brisa, minimapa no canto e avisos.
// Na central principal: os ajustes (ligam a sobreposição no app). Na página transparente que o
// app desenha por cima do jogo (?overlay): só esses três elementos, o resto da Central some.
"use strict";

// discreto: pequeno e transparente, como reflexo no vidro (o primeiro jeito, grande, ficou pesado na tela)
const OV_DEFAULTS = { hud: false, map: false, note: true, y: 58, size: 45, alpha: 55, side: "left" };
const ovCfg = { ...OV_DEFAULTS, ...store.get("ov4", {}) };

function ovAnyOn() {
  return ovCfg.hud || ovCfg.map || ovCfg.note;
}
function ovApply() {
  const root = document.documentElement.style;
  root.setProperty("--ov-y", ovCfg.y + "%");
  root.setProperty("--ov-size", ovCfg.size / 100);
  root.setProperty("--ov-alpha", ovCfg.alpha / 100);
  $("ov-hud").hidden = !ovCfg.hud;
  $("ov-map-wrap").hidden = !ovCfg.map;
  $("ov-map-wrap").dataset.side = ovCfg.side;
  if (OVERLAY && ovCfg.map) requestAnimationFrame(() => ovMap.resize());
}

// ---------- Central principal: ajustes ----------
if (!OVERLAY) {
  const save = () => {
    store.set("ov4", ovCfg);
    mirror("ov", { cfg: ovCfg });
    Native.send("gameOverlay", { on: ovAnyOn() });
  };
  for (const [id, key] of [["set-ov-hud", "hud"], ["set-ov-map", "map"], ["set-ov-note", "note"]]) {
    $(id).checked = ovCfg[key];
    $(id).onchange = (e) => { ovCfg[key] = e.target.checked; save(); };
  }
  for (const [id, key] of [["set-ov-y", "y"], ["set-ov-size", "size"], ["set-ov-alpha", "alpha"]]) {
    const el = $(id), label = $(id + "-val");
    el.value = ovCfg[key];
    label.textContent = ovCfg[key] + "%";
    el.oninput = () => { ovCfg[key] = Number(el.value); label.textContent = ovCfg[key] + "%"; save(); };
  }
  $("set-ov-side").value = ovCfg.side;
  $("set-ov-side").onchange = (e) => { ovCfg.side = e.target.value; save(); };
  // só a central principal liga a sobreposição (a tela da cabine também roda este arquivo)
  if (Native.on && !CABIN) {
    Native.send("gameOverlay", { on: ovAnyOn() });
    // a página da sobreposição pode abrir depois: manda os ajustes de vez em quando
    setInterval(() => mirror("ov", { cfg: ovCfg }), 10000);
  }
  // botão do volante: liga/desliga o HUD
  if (typeof JOY_ACTIONS !== "undefined") {
    JOY_ACTIONS.push(["hud", "Ligar/desligar o HUD na tela do jogo"]);
    renderJoyList();
    const _run = runJoyAction;
    runJoyAction = function (a) {
      if (a !== "hud") return _run(a);
      ovCfg.hud = !ovCfg.hud;
      $("set-ov-hud").checked = ovCfg.hud;
      save();
    };
  }
}

// ---------- Página transparente por cima do jogo ----------
let ovMap = null;
if (OVERLAY) {
  $("ov-root").hidden = false;
  ovMap = new MapView($("ov-map"), { zoom: 0.35 });
  ovMap.rotate = true;
  ovMap.auto = true;
  ovMap.zoomBoost = 1.5;
  ovMap.always = true;
  ovMap.round = true;
  ovApply();
  Native.listen("mirror", (m) => {
    try {
      const d = JSON.parse(m.json);
      if (d.kind === "ov") { Object.assign(ovCfg, d.cfg); ovApply(); }
    } catch {}
  });

  // avisos: os mesmos balões da Central, num cantinho da tela do jogo
  let noteTimer = null;
  const _hu = showHeadsUp;
  showHeadsUp = function (n, actions) {
    _hu(n, actions);
    if (!ovCfg.note) return;
    $("ov-note-ico").textContent = n.icon || "🔔";
    $("ov-note-ico").style.background = n.color || "";
    $("ov-note-title").textContent = n.title || "";
    $("ov-note-body").textContent = n.body || "";
    const el = $("ov-note");
    el.hidden = false;
    el.style.animation = "none";
    void el.offsetWidth;
    el.style.animation = "";
    clearTimeout(noteTimer);
    noteTimer = setTimeout(() => (el.hidden = true), 7000);
  };

  telemetryListeners.push((t) => {
    const tr = t.truck || {}, nav = t.navigation || {}, game = t.game || {};
    // jogo pausado, no menu ou fechado: a sobreposição fica vazia (transparente)
    const live = !t.demo && !game.paused && t.connected !== false;
    $("ov-root").style.visibility = live ? "visible" : "hidden";
    if (!live) return;
    const imp = imperial(t);
    if (ovCfg.hud) {
      $("ov-speed").textContent = speedOf(tr.speed, imp);
      $("ov-unit").textContent = imp ? "mph" : "km/h";
      $("ov-speed").classList.toggle("over", isOver(nav.speedLimit, tr.speed, imp));
      setLimit($("ov-limit"), $("ov-limit-val"), nav.speedLimit, tr.speed, imp);
      $("ov-gear").textContent = gearText(tr);
      $("ov-cruise").textContent = tr.cruiseControlOn ? `⦿ ${speedOf(tr.cruiseControlSpeed, imp)}` : "";
      const man = GameMap.maneuver;
      $("ov-turn-box").hidden = !man || man.dist > 8000;
      if (man) {
        $("ov-turn").setAttribute("d", TURN_PATH[man.kind]);
        $("ov-turn-dist").textContent = fmtDist(man.dist, imp);
        $("ov-turn-text").textContent = turnText(man);
      }
    }
    if (ovCfg.map && tr.placement) {
      const pl = tr.placement;
      ovMap.update({ x: pl.x, z: pl.z, heading: pl.heading || 0, speed: tr.speed });
      const s = typeof stopsAhead === "function" ? stopsAhead(t) : null;
      const parts = [];
      if (nav.estimatedDistance > 0) parts.push(`🏁 ${fmtDist(nav.estimatedDistance, imp)}`);
      if (s && s.gas) parts.push(`⛽ ${fmtDist(s.gas.dist, imp)}`);
      $("ov-map-info").textContent = parts.join("  ·  ");
    }
  });
}
