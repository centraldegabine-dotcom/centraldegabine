// Central ATS - mapa do jogo (estradas, cidades, empresas) e rota até a entrega.
// O arquivo mapa/ats.bin é gerado a partir dos arquivos do próprio jogo (veja nativo/mapa).
"use strict";

// ---------- Arquivos do mapa travados ao PC ----------
// ats.bin e locais.json ficam cifrados no disco com uma chave deste PC (copiados para outro PC, não
// abrem): assim o mapa, com as DLCs de quem gerou, não serve para ser repassado. Quem abre é o
// CentralATS.exe, na memória, e entrega aqui por https://mapa.central.ats/<arquivo>. No navegador
// comum (testes) os arquivos vêm como estão.
// Cada jogo tem o seu mapa: ATS em ats.bin / locais.json, ETS2 em ets2.bin / locais-ets2.json.
// Vale o último jogo visto na telemetria (o app.js guarda em "mapGame").
// o jogo do mapa carregado nesta página (o app.js troca quando a telemetria mostra outro jogo)
let MapGameKind = null;
function mapGameKind() {
  if (!MapGameKind) MapGameKind = typeof store !== "undefined" && store.get("mapGame", "ats") === "ets2" ? "ets2" : "ats";
  return MapGameKind;
}
function mapFileFor(name) {
  if (mapGameKind() !== "ets2") return name;
  return name === "ats.bin" ? "ets2.bin" : name === "locais.json" ? "locais-ets2.json" : name;
}

async function fetchMapFile(url) {
  try {
    const name = mapFileFor(url.split("/").pop());
    url = url.replace(/[^/]*$/, name);
    const r = await fetch(Native.on ? `https://mapa.central.ats/${name}` : url, { cache: "no-store" });
    if (!r.ok) return null;
    return await r.arrayBuffer();
  } catch {
    return null;
  }
}
async function fetchMapJson(url) {
  const b = await fetchMapFile(url);
  if (!b) return null;
  try { return JSON.parse(new TextDecoder().decode(b)); } catch { return null; }
}

const GameMap = {
  ready: false,
  cities: [],
  lines: [],         // { type, minX, minZ, maxX, maxZ, pts: Float32Array [x,z,...] }
  cells: new Map(),  // "cx,cz" (4 km) -> índices de linhas
  nodeCells: new Map(),
  g: null,           // grafo: N, xs, zs, off, tgt, time, dist
  companies: [],
  route: null,       // { nodes: Int32Array, pts: Float32Array, key, at }
  CELL: 4000,

  async load(url = "mapa/ats.bin") {
    this.ready = false;  // trocando de jogo: o mapa do outro não vale mais
    try {
      const buf = await fetchMapFile(url);  // travado a este PC (ou um arquivo antigo, sem trava)
      if (!buf) return false;
      this.parse(buf);
      this.ready = true;
      return true;
    } catch {
      return false;
    }
  },

  parse(buf) {
    // mapa novo (outro jogo ou gerado de novo): começa do zero
    this.cities = [];
    this.lines = [];
    this.cells = new Map();
    this.ends = new Map();
    this.nodeCells = new Map();
    this.companies = [];
    this.route = null;
    const dv = new DataView(buf);
    const dec = new TextDecoder();
    let o = 0;
    const u8 = () => dv.getUint8(o++);
    const u16 = () => { const v = dv.getUint16(o, true); o += 2; return v; };
    const u32 = () => { const v = dv.getUint32(o, true); o += 4; return v; };
    const f32 = () => { const v = dv.getFloat32(o, true); o += 4; return v; };
    const str = () => { const n = u8(); const s = dec.decode(new Uint8Array(buf, o, n)); o += n; return s; };
    // Float32Array precisa de deslocamento múltiplo de 4: copia quando não for
    const f32s = (n) => { const a = new Float32Array(buf.slice(o, o + n * 4)); o += n * 4; return a; };
    const u32s = (n) => { const a = new Uint32Array(buf.slice(o, o + n * 4)); o += n * 4; return a; };

    if (dec.decode(new Uint8Array(buf, 0, 4)) !== "CAMP") throw new Error("arquivo de mapa inválido");
    o = 8;
    const nc = u32();
    for (let i = 0; i < nc; i++) this.cities.push({ x: f32(), z: f32(), name: str() });

    const nl = u32();
    for (let i = 0; i < nl; i++) {
      const type = u8(), n = u16();
      const pts = f32s(n * 2);
      let minX = Infinity, minZ = Infinity, maxX = -Infinity, maxZ = -Infinity;
      for (let k = 0; k < pts.length; k += 2) {
        if (pts[k] < minX) minX = pts[k];
        if (pts[k] > maxX) maxX = pts[k];
        if (pts[k + 1] < minZ) minZ = pts[k + 1];
        if (pts[k + 1] > maxZ) maxZ = pts[k + 1];
      }
      const idx = this.lines.length;
      this.lines.push({ type, minX, minZ, maxX, maxZ, pts });
      // pontas da linha (para desenhar a rota seguindo a curva da estrada)
      for (const k of [0, pts.length - 2]) {
        const key = Math.round(pts[k]) + "," + Math.round(pts[k + 1]);
        const list = this.ends.get(key);
        if (list) list.push(idx); else this.ends.set(key, [idx]);
      }
      for (let cx = Math.floor(minX / this.CELL); cx <= Math.floor(maxX / this.CELL); cx++)
        for (let cz = Math.floor(minZ / this.CELL); cz <= Math.floor(maxZ / this.CELL); cz++) {
          const key = cx + "," + cz;
          let list = this.cells.get(key);
          if (!list) this.cells.set(key, (list = []));
          list.push(idx);
        }
    }

    const N = u32();
    const xs = f32s(N), zs = f32s(N);
    const off = u32s(2 * N + 1);
    const E = off[2 * N];
    const tgt = u32s(E), time = f32s(E), dist = f32s(E);
    this.g = { N, xs, zs, off, tgt, time, dist };
    for (let i = 0; i < N; i++) {
      const key = Math.floor(xs[i] / 1000) + "," + Math.floor(zs[i] / 1000);
      let list = this.nodeCells.get(key);
      if (!list) this.nodeCells.set(key, (list = []));
      list.push(i);
    }

    const ncomp = u32();
    for (let i = 0; i < ncomp; i++) {
      const node = u32(), x = f32(), z = f32();
      this.companies.push({ node, x, z, city: str(), name: str() });
    }

    // rotatórias (só nos mapas gerados a partir da 0.7): nós de cada anel, na ordem de passagem
    this.rbNode = new Map();
    if (o + 4 <= buf.byteLength) {
      const nr = u32();
      for (let i = 0; i < nr && o + 2 <= buf.byteLength; i++) {
        const k = u8();
        const flags = u8();  // bit1: rotatória inteira (nós em ordem de passagem); senão, pedaço do anel
        const ring = u32s(k);
        const whole = (flags & 2) !== 0;
        ring.forEach((node, pos) => this.rbNode.set(node, { ring, pos, whole }));
      }
    }
  },

  // linhas que cruzam a área (x, z em metros do jogo)
  linesIn(minX, minZ, maxX, maxZ, visit) {
    const seen = new Set();
    for (let cx = Math.floor(minX / this.CELL); cx <= Math.floor(maxX / this.CELL); cx++)
      for (let cz = Math.floor(minZ / this.CELL); cz <= Math.floor(maxZ / this.CELL); cz++) {
        const list = this.cells.get(cx + "," + cz);
        if (!list) continue;
        for (const i of list) {
          if (seen.has(i)) continue;
          seen.add(i);
          const l = this.lines[i];
          if (l.maxX >= minX && l.minX <= maxX && l.maxZ >= minZ && l.minZ <= maxZ) visit(l);
        }
      }
  },

  nearestNode(x, z, radiusKm = 2) {
    const { xs, zs } = this.g;
    let best = -1, bd = Infinity;
    const gx = Math.floor(x / 1000), gz = Math.floor(z / 1000);
    for (let dx = -radiusKm; dx <= radiusKm; dx++)
      for (let dz = -radiusKm; dz <= radiusKm; dz++)
        for (const i of this.nodeCells.get(gx + dx + "," + (gz + dz)) || []) {
          const d = (xs[i] - x) ** 2 + (zs[i] - z) ** 2;
          if (d < bd) { bd = d; best = i; }
        }
    return best;
  },

  findCompany(city, name) {
    const norm = (s) => String(s || "").toLowerCase().normalize("NFD").replace(/[̀-ͯ]/g, "").replace(/[^a-z0-9]/g, "");
    const c = norm(city), n = norm(name);
    return this.companies.find((x) => norm(x.city) === c && norm(x.name) === n) ||
      this.companies.find((x) => norm(x.city) === c && (norm(x.name).includes(n) || n.includes(norm(x.name)))) ||
      null;
  },

  findCity(city) {
    const norm = (s) => String(s || "").toLowerCase().replace(/[^a-z0-9]/g, "");
    return this.cities.find((x) => norm(x.name) === norm(city)) || null;
  },

  // A* pelo tempo de viagem; começa no nó mais perto do caminhão, na direção em que ele está indo
  findRoute(fromX, fromZ, headX, headZ, toNode) {
    const g = this.g;
    const start = this.nearestNode(fromX, fromZ);
    if (start < 0 || toNode < 0) return null;
    const S = 2 * g.N;
    const cost = new Float64Array(S).fill(Infinity);
    const prev = new Int32Array(S).fill(-1);
    const done = new Uint8Array(S);
    const tx = g.xs[toNode], tz = g.zs[toNode];
    const h = (s) => Math.hypot(g.xs[s >> 1] - tx, g.zs[s >> 1] - tz) / 40; // 40 m/s: nunca superestima
    // fila de prioridade (heap binário)
    const heapS = [], heapF = [];
    const push = (s, f) => {
      let i = heapS.length;
      heapS.push(s); heapF.push(f);
      while (i > 0) {
        const p = (i - 1) >> 1;
        if (heapF[p] <= heapF[i]) break;
        [heapS[p], heapS[i]] = [heapS[i], heapS[p]];
        [heapF[p], heapF[i]] = [heapF[i], heapF[p]];
        i = p;
      }
    };
    const pop = () => {
      const s = heapS[0];
      const lastS = heapS.pop(), lastF = heapF.pop();
      if (heapS.length) {
        heapS[0] = lastS; heapF[0] = lastF;
        let i = 0;
        for (;;) {
          const l = 2 * i + 1, r = l + 1;
          let m = i;
          if (l < heapS.length && heapF[l] < heapF[m]) m = l;
          if (r < heapS.length && heapF[r] < heapF[m]) m = r;
          if (m === i) break;
          [heapS[m], heapS[i]] = [heapS[i], heapS[m]];
          [heapF[m], heapF[i]] = [heapF[i], heapF[m]];
          i = m;
        }
      }
      return s;
    };
    // as duas direções do nó inicial; a contrária ao caminhão leva uma "multa" (evita mandar dar meia-volta)
    for (const d of [0, 1]) {
      const s = start * 2 + d;
      let penalty = 0;
      const e0 = g.off[s];
      if (e0 < g.off[s + 1]) {
        const n2 = g.tgt[e0] >> 1;
        const vx = g.xs[n2] - g.xs[start], vz = g.zs[n2] - g.zs[start];
        if (vx * headX + vz * headZ < 0) penalty = 180;
      }
      cost[s] = penalty;
      push(s, penalty + h(s));
    }
    let goal = -1, iters = 0;
    while (heapS.length && iters++ < 2_000_000) {
      const s = pop();
      if (done[s]) continue;
      done[s] = 1;
      if (s >> 1 === toNode) { goal = s; break; }
      for (let e = g.off[s]; e < g.off[s + 1]; e++) {
        const t = g.tgt[e];
        const c = cost[s] + g.time[e];
        if (c < cost[t]) {
          cost[t] = c;
          prev[t] = s;
          push(t, c + h(t));
        }
      }
    }
    if (goal < 0) return null;
    const nodes = [];
    for (let s = goal; s >= 0; s = prev[s]) nodes.push(s >> 1);
    nodes.reverse();
    const pts = new Float32Array(nodes.length * 2);
    nodes.forEach((n, i) => { pts[i * 2] = g.xs[n]; pts[i * 2 + 1] = g.zs[n]; });
    return { nodes, pts, ...this.routeShape(pts), seconds: cost[goal] };
  },

  // Desenho da rota: entre dois nós seguidos ela segue a linha da estrada (ou do miolo do cruzamento)
  // que liga os dois, com as curvas; sem linha, vai reto. shape = pontos x,z; at[i] = onde o nó i está.
  routeShape(pts) {
    const n = pts.length / 2, out = [], at = new Int32Array(n);
    // a linha do miolo de um cruzamento segue a faixa: começa uns metros ao lado do nó
    const TOL = 4.5;
    const lineBetween = (ax, az, bx, bz) => {
      if (Math.hypot(bx - ax, bz - az) < 3) return null;
      let best = null, bd = Infinity;
      const rx = Math.round(ax), rz = Math.round(az), R = Math.ceil(TOL);
      for (let dx = -R; dx <= R; dx++)
        for (let dz = -R; dz <= R; dz++)
          for (const li of this.ends.get(rx + dx + "," + (rz + dz)) || []) {
            const p = this.lines[li].pts, m = p.length;
            const d = (k, x, z) => Math.hypot(p[k] - x, p[k + 1] - z);
            const f = d(0, ax, az) + d(m - 2, bx, bz), r = d(m - 2, ax, az) + d(0, bx, bz);
            const s = Math.min(f, r);
            if (s > 2 * TOL || s >= bd) continue;
            if (f <= r ? d(0, ax, az) > TOL || d(m - 2, bx, bz) > TOL : d(m - 2, ax, az) > TOL || d(0, bx, bz) > TOL) continue;
            bd = s;
            best = { p, rev: r < f };
          }
      return best;
    };
    for (let i = 0; i < n; i++) {
      at[i] = out.length / 2;
      out.push(pts[i * 2], pts[i * 2 + 1]);
      if (i + 1 >= n) break;
      const l = lineBetween(pts[i * 2], pts[i * 2 + 1], pts[i * 2 + 2], pts[i * 2 + 3]);
      if (!l) continue;
      const m = l.p.length / 2;
      // pontos do meio da linha (as pontas são os próprios nós)
      for (let k = 1; k < m - 1; k++) {
        const q = l.rev ? m - 1 - k : k;
        out.push(l.p[q * 2], l.p[q * 2 + 1]);
      }
    }
    return { shape: Float32Array.from(out), shapeAt: at };
  },

  // mantém a rota atualizada: recalcula ao trocar de entrega ou ao sair da rota
  updateRoute(t) {
    if (!this.ready || !t || !t.truck || !t.truck.placement) return;
    const job = t.job || {};
    const pl = t.truck.placement;
    // destino escolhido à mão (busca no mapa, posto mais próximo) vale mais que a entrega enquanto
    // estiver definido; o "Limpar" do plano de viagem tira
    const manual = this.manualDest;
    const key = manual ? "manual|" + manual.name : job.destinationCity ? job.destinationCity + "|" + job.destinationCompany : "";
    if (!key) { this.route = null; return; }
    const now = Date.now();
    if (this.route && this.route.key === key) {
      // ainda está perto da rota?
      if (now - this.route.checked < 2000) return;
      this.route.checked = now;
      if (this.distanceToRoute(pl.x, pl.z) < 120) return;
      if (now - this.route.at < 8000) return; // não recalcula toda hora
    }
    const company = manual ? null : this.findCompany(job.destinationCity, job.destinationCompany);
    let target = company ? company.node : -1;
    if (target < 0) {
      const city = manual || this.findCity(job.destinationCity);
      if (city) target = this.nearestNode(city.x, city.z, 4);
    }
    const a = (pl.heading || 0) * 2 * Math.PI;
    const r = target >= 0 ? this.findRoute(pl.x, pl.z, -Math.sin(a), -Math.cos(a), target) : null;
    this.route = r ? { ...r, key, at: now, checked: now, company } : { key, at: now, checked: now, pts: null, company };
  },

  // Próxima manobra da rota a partir do caminhão: { kind, dist } (metros até ela) ou null.
  // kind: "left" | "right" | "slight-left" | "slight-right" | "uturn" | "arrive" | "roundabout" (dir = lado da saída)
  // Só conta como manobra um cruzamento de verdade (o nó tem outro caminho além do da rota).
  nextManeuver(x, z) {
    const r = this.route, p = r && r.pts, g = this.g;
    if (!p || p.length < 4) return null;
    const n = p.length / 2;
    // onde o caminhão está na rota: procura primeiro perto de onde estava (a rota pode passar
    // perto dela mesma em viadutos e alças); se não achar, procura na rota toda
    const nearestIn = (from, to) => {
      let best = -1, bd = Infinity;
      for (let i = Math.max(0, from); i < Math.min(n, to); i++) {
        const d = (p[i * 2] - x) ** 2 + (p[i * 2 + 1] - z) ** 2;
        if (d < bd) { bd = d; best = i; }
      }
      return [best, Math.sqrt(bd)];
    };
    let [near, nd] = nearestIn((r.progress || 0) - 3, (r.progress || 0) + 60);
    if (near < 0 || nd > 150) near = nearestIn(0, n)[0];
    r.progress = near;
    // ponto da rota a pelo menos "m" metros antes/depois do índice i (evita ângulos de nós muito juntos)
    const along = (i, step, m) => {
      let j = i, acc = 0;
      while (j + step >= 0 && j + step < n && acc < m) {
        acc += Math.hypot(p[(j + step) * 2] - p[j * 2], p[(j + step) * 2 + 1] - p[j * 2 + 1]);
        j += step;
      }
      return j;
    };
    const others = (i) => {
      const node = r.nodes[i], from = r.nodes[i - 1], set = new Set();
      for (const s of [node * 2, node * 2 + 1])
        for (let e = g.off[s]; e < g.off[s + 1]; e++) {
          const t = g.tgt[e] >> 1;
          if (t !== from && t !== node) set.add(t);
        }
      return set;
    };
    const choices = (i) => others(i).size;
    // distância do caminhão até o ponto seguinte da rota
    let i0 = near;
    if (near + 1 < n) {
      const ax = p[near * 2 + 2] - p[near * 2], az = p[near * 2 + 3] - p[near * 2 + 1];
      if ((x - p[near * 2]) * ax + (z - p[near * 2 + 1]) * az > 0) i0 = near + 1;
    }
    const seg = (k) => Math.hypot(p[k * 2 + 2] - p[k * 2], p[k * 2 + 3] - p[k * 2 + 1]);  // de k até k+1
    // Rotatória (do mapa gerado: os cruzamentos de rotatória do jogo). A rota entra num nó dela e sai
    // pelo último nó de rotatória em sequência (inteira: o nó seguinte; anel com pedaços: vários). O aviso
    // diz para que lado fica a saída, pela direção de entrada e de saída (60 m antes e depois).
    const roundabout = (i) => {
      const a = this.rbNode && this.rbNode.get(r.nodes[i]);
      if (!a) return null;
      let j = i, len = 0;
      if (a.whole) {
        const b = this.rbNode.get(r.nodes[i + 1]);
        if (!b || b.ring !== a.ring) return null;
        j = i + 1;
      } else {
        while (j + 1 < n - 1 && this.rbNode.has(r.nodes[j + 1]) && len < 500) { len += seg(j); j++; }
        if (j < i + 2) return null;
      }
      const s0 = along(i, -1, 60), s1 = along(j, 1, 60);
      const inX = p[i * 2] - p[s0 * 2], inZ = p[i * 2 + 1] - p[s0 * 2 + 1];
      const outX = p[s1 * 2] - p[j * 2], outZ = p[s1 * 2 + 1] - p[j * 2 + 1];
      const li = Math.hypot(inX, inZ), lo = Math.hypot(outX, outZ);
      if (li < 1 || lo < 1) return null;
      // x = leste, z = sul: produto vetorial positivo = direita
      const ang = Math.atan2((inX * outZ - inZ * outX) / (li * lo), (inX * outX + inZ * outZ) / (li * lo)) * 180 / Math.PI;
      const dir = Math.abs(ang) > 145 ? "uturn" : Math.abs(ang) < 35 ? "straight" : ang > 0 ? "right" : "left";
      return { dir, out: j };
    };
    // procura a primeira manobra a partir do índice "from" ("dist" = metros até from)
    const scan = (from, dist, maxDist) => {
      for (let i = Math.max(1, from); i < n - 1; i++) {
        if (i > from) dist += Math.hypot(p[i * 2] - p[i * 2 - 2], p[i * 2 + 1] - p[i * 2 - 1]);
        if (dist > maxDist) return null;
        const rb = i + 1 < n ? roundabout(i) : null;
        if (rb) return { kind: "roundabout", dir: rb.dir, dist, at: i, out: rb.out };
        if (choices(i) < 2) continue;
        const a = along(i, -1, 30), b = along(i, 1, 30);
        const inX = p[i * 2] - p[a * 2], inZ = p[i * 2 + 1] - p[a * 2 + 1];
        const outX = p[b * 2] - p[i * 2], outZ = p[b * 2 + 1] - p[i * 2 + 1];
        const li = Math.hypot(inX, inZ), lo = Math.hypot(outX, outZ);
        if (li < 1 || lo < 1) continue;
        // x = leste, z = sul: produto vetorial positivo = curva para a direita
        const cross = (inX * outZ - inZ * outX) / (li * lo);
        const dot = (inX * outX + inZ * outZ) / (li * lo);
        const ang = Math.atan2(cross, dot) * 180 / Math.PI;
        const abs = Math.abs(ang);
        if (abs < 18) continue;
        // Curva da própria estrada com uma rua saindo do lado não é manobra: só avisa se a rota sai do
        // caminho "natural". Compara com as outras saídas do cruzamento (sem as de voltar para trás):
        // se a rota é a mais reta delas e nenhuma outra fica perto do mesmo ângulo, é só seguir a estrada.
        const nextNode = r.nodes[i + 1];
        const alt = [];
        for (const t of others(i)) {
          if (t === nextNode) continue;
          const ax = g.xs[t] - p[i * 2], az = g.zs[t] - p[i * 2 + 1], la = Math.hypot(ax, az);
          if (la < 1) continue;
          const a2 = Math.atan2((inX * az - inZ * ax) / (li * la), (inX * ax + inZ * az) / (li * la)) * 180 / Math.PI;
          if (Math.abs(a2) < 150) alt.push(a2);
        }
        if (!alt.length) continue;  // nenhuma outra saída de verdade: a estrada só faz a curva
        const closest = Math.min(...alt.map((a2) => Math.abs(a2 - ang)));
        const straightest = alt.every((a2) => Math.abs(a2) > abs + 15);
        if (straightest && abs < 75 && closest > 30) continue;
        const side = ang > 0 ? "right" : "left";
        // até ~55°: bifurcação ou saída de rodovia ("mantenha-se"); mais que isso, conversão
        const kind = abs > 140 ? "uturn" : abs < 55 ? "slight-" + side : side;
        return { kind, dist, at: i };
      }
      // sem curva até o fim: falta o último trecho até o destino
      const last = n - 1;
      if (last > from) dist += Math.hypot(p[last * 2] - p[last * 2 - 2], p[last * 2 + 1] - p[last * 2 - 1]);
      return dist > maxDist ? null : { kind: "arrive", dist, at: last };
    };
    const first = scan(i0, Math.hypot(p[i0 * 2] - x, p[i0 * 2 + 1] - z), 80000);
    // "depois": a manobra seguinte, se vier logo (como no Waze)
    if (first && first.kind !== "arrive") {
      const after = first.out != null ? first.out : first.at;  // rotatória: o "depois" começa na saída dela
      const then = scan(after + 1, seg(after), 600);
      if (then) first.then = then;
    }
    return first;
  },

  // distância (m) do ponto até a estrada mais perto do mapa da Central, procurando até "r" metros
  // (Infinity: nenhuma estrada ali, como num mapa de mod tipo RBR, que o mapa da Central não tem).
  // Leve: só as linhas da quadra em volta do caminhão.
  distanceToRoads(x, z, r = 80) {
    let best = Infinity;
    this.linesIn(x - r, z - r, x + r, z + r, (l) => {
      const p = l.pts;
      for (let i = 0; i + 3 < p.length; i += 2) {
        const ax = p[i], az = p[i + 1], dx = p[i + 2] - ax, dz = p[i + 3] - az;
        const L = dx * dx + dz * dz;
        const t = L ? Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / L)) : 0;
        const d = Math.hypot(ax + dx * t - x, az + dz * t - z);
        if (d < best) best = d;
      }
    });
    return best;
  },

  distanceToRoute(x, z) {
    const p = this.route && this.route.pts;
    if (!p) return Infinity;
    let best = Infinity;
    for (let i = 0; i < p.length; i += 2) {
      const d = (p[i] - x) ** 2 + (p[i + 1] - z) ** 2;
      if (d < best) best = d;
    }
    return Math.sqrt(best);
  },
};
