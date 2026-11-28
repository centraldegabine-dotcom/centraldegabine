// Central ATS - postos, estacionamentos, oficinas e balanças do mapa do jogo (mapa/locais.json).
// Com rota: os que ficam na beira da rota, pela distância de estrada. Sem rota: os que estão à frente.
"use strict";

const PLACE_KINDS = {
  gas: { icon: "⛽", color: "#e8710a", name: "Posto" },
  park: { icon: "P", color: "#1a73e8", name: "Estacionamento" },
  service: { icon: "🔧", color: "#5f6368", name: "Oficina" },
  weigh: { icon: "⚖", color: "#7e57c2", name: "Balança" },
  toll: { icon: "$", color: "#c5221f", name: "Pedágio" },
};

const Places = {
  ready: false,
  list: [],          // { kind, x, z }
  cells: new Map(),  // grade de 2 km -> índices
  CELL: 2000,
  onRoute: null,     // { key, at, items: [{ i, along }], cum: Float64Array }

  async load(url = "mapa/locais.json") {
    try {
      const data = await fetchMapJson(url);  // travado a este PC
      if (!data) return false;
      for (const kind of Object.keys(PLACE_KINDS)) {
        const a = data[kind] || [];
        for (let k = 0; k < a.length; k += 2) {
          const i = this.list.length;
          this.list.push({ kind, x: a[k], z: a[k + 1] });
          const key = Math.floor(a[k] / this.CELL) + "," + Math.floor(a[k + 1] / this.CELL);
          (this.cells.get(key) || this.cells.set(key, []).get(key)).push(i);
        }
      }
      this.ready = true;
      return true;
    } catch {
      return false;
    }
  },

  each(minX, minZ, maxX, maxZ, fn) {
    for (let cx = Math.floor(minX / this.CELL); cx <= Math.floor(maxX / this.CELL); cx++)
      for (let cz = Math.floor(minZ / this.CELL); cz <= Math.floor(maxZ / this.CELL); cz++)
        for (const i of this.cells.get(cx + "," + cz) || []) {
          const p = this.list[i];
          if (p.x >= minX && p.x <= maxX && p.z >= minZ && p.z <= maxZ) fn(p, i);
        }
  },

  // locais a até 350 m da rota, com a distância (de estrada) desde o começo da rota
  indexRoute(route) {
    const p = route.pts, n = p.length / 2;
    const cum = new Float64Array(n);
    for (let i = 1; i < n; i++) cum[i] = cum[i - 1] + Math.hypot(p[i * 2] - p[i * 2 - 2], p[i * 2 + 1] - p[i * 2 - 1]);
    const best = new Map(); // índice do local -> { along, d }
    const R = 350;
    for (let s = 0; s + 1 < n; s++) {
      const ax = p[s * 2], az = p[s * 2 + 1], bx = p[s * 2 + 2], bz = p[s * 2 + 3];
      const dx = bx - ax, dz = bz - az, len2 = dx * dx + dz * dz;
      this.each(Math.min(ax, bx) - R, Math.min(az, bz) - R, Math.max(ax, bx) + R, Math.max(az, bz) + R, (pl, i) => {
        const t = len2 ? Math.max(0, Math.min(1, ((pl.x - ax) * dx + (pl.z - az) * dz) / len2)) : 0;
        const d = Math.hypot(ax + dx * t - pl.x, az + dz * t - pl.z);
        if (d > R) return;
        const along = cum[s] + Math.sqrt(len2) * t;
        const b = best.get(i);
        if (!b || d < b.d) best.set(i, { along, d });
      });
    }
    const items = [...best].map(([i, v]) => ({ i, along: v.along })).sort((a, b) => a.along - b.along);
    return { key: route.key, at: route.at, items, cum };
  },

  // O mapa do jogo é encolhido (~1:19 fora das cidades): o GPS, as placas, o hodômetro e o consumo
  // contam a distância "de verdade". k converte metros do mapa nessa distância; com rota ele é medido
  // (distância que o GPS do jogo diz que falta / quanto falta da rota no mapa), sem rota fica o último.
  k: 19,
  measureScale(t) {
    const r = typeof GameMap !== "undefined" && GameMap.route;
    const nav = (t && t.navigation) || {};
    if (!r || !r.pts || !this.onRoute || this.onRoute.key !== r.key || !(nav.estimatedDistance > 0)) return;
    const cum = this.onRoute.cum;
    const left = cum[cum.length - 1] - cum[Math.min(cum.length - 1, r.progress || 0)];
    if (left < 800) return;
    const k = nav.estimatedDistance / left;
    if (k > 2 && k < 30) this.k += (k - this.k) * 0.2;
  },

  // próximos locais de um tipo: [{ kind, x, z, dist (m, na distância do GPS do jogo) }], os mais perto primeiro
  ahead(kind, truck, max = 3) {
    return this.aheadMap(kind, truck, max).map((p) => ({ ...p, dist: p.dist * this.k }));
  },
  aheadMap(kind, truck, max) {
    if (!this.ready || !truck) return [];
    const r = typeof GameMap !== "undefined" && GameMap.route;
    if (r && r.pts && r.pts.length >= 4) {
      if (!this.onRoute || this.onRoute.key !== r.key || this.onRoute.at !== r.at) this.onRoute = this.indexRoute(r);
      const cum = this.onRoute.cum, pr = Math.min(cum.length - 1, r.progress || 0);
      const here = cum[pr]; // ponto da rota onde o caminhão está (o mesmo que a navegação usa)
      const out = [];
      for (const it of this.onRoute.items) {
        const pl = this.list[it.i];
        if (pl.kind !== kind || it.along < here - 50) continue;
        out.push({ ...pl, dist: Math.max(0, it.along - here), onRoute: true });
        if (out.length >= max) break;
      }
      return out;
    }
    // sem rota: os que estão à frente (até 40°), em linha reta, a até 15 km do mapa (~180 mi no jogo)
    const a = (truck.heading || 0) * 2 * Math.PI;
    const fx = -Math.sin(a), fz = -Math.cos(a);
    const out = [];
    const R = 15000;
    this.each(truck.x - R, truck.z - R, truck.x + R, truck.z + R, (pl) => {
      if (pl.kind !== kind) return;
      const dx = pl.x - truck.x, dz = pl.z - truck.z, d = Math.hypot(dx, dz);
      if (d < 30 || d > R || (dx * fx + dz * fz) / d < Math.cos(40 * Math.PI / 180)) return;
      out.push({ ...pl, dist: d, onRoute: false });
    });
    return out.sort((x, y) => x.dist - y.dist).slice(0, max);
  },

  // último posto antes de acabar o combustível (com folga de 10%), na rota
  lastBefore(kind, truck, maxDist) {
    const list = this.ahead(kind, truck, 200).filter((p) => p.dist <= maxDist);
    return list.length ? list[list.length - 1] : null;
  },

  // ícones no mapa (de pé, não giram), só de perto
  draw(view, a, cy) {
    if (!this.ready || view.zoom < 0.02) return;
    const { ctx, w } = view;
    const [x0, z0, x1, z1] = view.viewBox(cy);
    const cos = Math.cos(a), sin = Math.sin(a);
    const r = view.zoom > 0.08 ? 11 : 8;
    ctx.save();
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.font = `700 ${r + 1}px system-ui`;
    this.each(x0, z0, x1, z1, (pl) => {
      if ((pl.kind === "weigh" || pl.kind === "toll") && view.zoom < 0.05) return;
      const k = PLACE_KINDS[pl.kind];
      const dx = (pl.x - view.center[0]) * view.zoom, dz = (pl.z - view.center[1]) * view.zoom;
      const sx = w / 2 + dx * cos - dz * sin, sy = cy + dx * sin + dz * cos;
      ctx.fillStyle = k.color;
      ctx.beginPath();
      ctx.arc(sx, sy, r, 0, Math.PI * 2);
      ctx.fill();
      ctx.lineWidth = 2;
      ctx.strokeStyle = "#fff";
      ctx.stroke();
      ctx.fillStyle = "#fff";
      ctx.fillText(k.icon, sx, sy + 1);
    });
    ctx.restore();
  },
};
Places.load().then((ok) => ok && typeof bigMap !== "undefined" && (bigMap.draw(), miniMap.draw()));
telemetryListeners.push((t) => !t.demo && Places.ready && Places.measureScale(t));

// faixa no mapa: próximo posto e próximo estacionamento
function renderPlaceStrip(t) {
  const el = $("map-places");
  const pl = t.truck && t.truck.placement;
  if (!Places.ready || !pl || t.demo) { el.hidden = true; return; }
  const imp = imperial(t);
  const truck = { x: pl.x, z: pl.z, heading: pl.heading };
  const parts = [];
  for (const kind of ["gas", "park"]) {
    const p = Places.ahead(kind, truck, 1)[0];
    if (p) parts.push(`<span><i style="background:${PLACE_KINDS[kind].color}">${PLACE_KINDS[kind].icon}</i>${fmtDist(p.dist, imp)}</span>`);
  }
  el.hidden = !parts.length;
  el.innerHTML = parts.join("");
}
