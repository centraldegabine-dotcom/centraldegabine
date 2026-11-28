// Central ATS - exporta o mapa do jogo (lido pelo TruckSim Maps) num arquivo compacto para a Central.
// Roda dentro de packages/clis/generator do TruckSim Maps:
//   npx tsx central-ats-export.ts <pasta do parser> <arquivo de saída .bin> [usa|europe]
//   (usa = ATS, europe = ETS2; o padrão é usa)
//
// Formato (little endian):
//   "CAMP" u32 versão(1)
//   cidades:   u32 n, por cidade: f32 x, f32 z, u8 len, nome utf8
//   estradas:  u32 n, por linha: u8 tipo (0 local, 1 dividida, 2 rodovia, 3 cruzamento), u16 pontos, pontos f32 x,z
//   grafo:     u32 N nós; f32 x[N]; f32 z[N]
//              estados S=2N (nó*2 + 0 frente / 1 ré): u32 offsets[S+1]; u32 alvo[E]; f32 tempo[E] (s); f32 dist[E] (m)
//   empresas:  u32 n, por empresa: u32 nó do grafo, f32 x, f32 z, u8+cidade, u8+empresa
//   rotatórias (opcional, mapas novos): u32 n, por rotatória: u8 k, u8 flags (bit0 = mão inglesa),
//              (bit1 = rotatória inteira num prefab), u32 nós do grafo[k] (inteira: em ordem de passagem)
import { readMapData } from '@truckermudgeon/io';
import { getLineString } from '@truckermudgeon/map/linestring';
import { getRoadType } from '@truckermudgeon/map/roads';
import fs from 'fs';
import { generateGraph, graphMapDataKeys } from './graph/graph';

const [inputDir, outFile, mapArg] = process.argv.slice(2);
if (!inputDir || !outFile) {
  console.error('uso: central-ats-export.ts <pasta do parser> <saida.bin> [usa|europe]');
  process.exit(2);
}
const mapName = mapArg === 'europe' ? 'europe' : 'usa';

const data = readMapData(inputDir, mapName, {
  mapDataKeys: [...graphMapDataKeys, 'companyDefs', 'cities'],
});
console.log(`lido: ${data.nodes.size} nós, ${data.roads.size} estradas, ${data.prefabs.size} cruzamentos, ${data.companies.size} empresas`);

// ---------- escrita binária ----------
const chunks: Buffer[] = [];
const u8 = (v: number) => { const b = Buffer.alloc(1); b.writeUInt8(v); chunks.push(b); };
const u16 = (v: number) => { const b = Buffer.alloc(2); b.writeUInt16LE(v); chunks.push(b); };
const u32 = (v: number) => { const b = Buffer.alloc(4); b.writeUInt32LE(v); chunks.push(b); };
const f32arr = (arr: Float32Array) => chunks.push(Buffer.from(arr.buffer, arr.byteOffset, arr.byteLength));
const u32arr = (arr: Uint32Array) => chunks.push(Buffer.from(arr.buffer, arr.byteOffset, arr.byteLength));
const str = (s: string) => { const b = Buffer.from(s.slice(0, 120), 'utf8').subarray(0, 255); u8(b.length); chunks.push(b); };

chunks.push(Buffer.from('CAMP', 'ascii'));
u32(1);

// ---------- cidades ----------
const cities = [...data.cities.values()];
u32(cities.length);
for (const c of cities) {
  const b = Buffer.alloc(8);
  b.writeFloatLE(c.x, 0);
  b.writeFloatLE(c.y, 4);
  chunks.push(b);
  str(c.name);
}

// ---------- estradas e cruzamentos ----------
const lookups = { ferriesByUid: new Map(), companiesByPrefab: new Map() };
const lines: { type: number; pts: number[] }[] = [];
const typeOf = (t: string) => (t === 'freeway' ? 2 : t === 'divided' ? 1 : 0);
let failed = 0;
for (const road of data.roads.values()) {
  if (road.hidden || road.secret) continue;
  const look = data.roadLooks.get(road.roadLookToken);
  if (!look) continue;
  const t = getRoadType(look);
  if (t === 'train' || t === 'tram') continue;
  try {
    const pts = getLineString([road.startNodeUid, road.endNodeUid], data, lookups);
    lines.push({ type: typeOf(t), pts: pts.flatMap(p => [p[0], p[1]]) });
  } catch {
    failed++;
  }
}
for (const prefab of data.prefabs.values()) {
  if (prefab.hidden || prefab.secret || prefab.nodeUids.length < 2) continue;
  // liga cada entrada às outras: desenha o miolo do cruzamento, e a Central desenha a rota por
  // dentro dele seguindo a curva (a rota passa de uma entrada para outra). Cruzamento muito grande:
  // só a primeira entrada com as outras.
  const k = prefab.nodeUids.length;
  for (let i = 0; i < k; i++) {
    for (let j = i + 1; j < k; j++) {
      if (k > 12 && i > 0) break;
      try {
        const pts = getLineString([prefab.nodeUids[i], prefab.nodeUids[j]], data, lookups);
        if (pts.length >= 2) lines.push({ type: 3, pts: pts.flatMap(p => [p[0], p[1]]) });
      } catch {
        failed++;
      }
    }
  }
}
u32(lines.length);
let totalPts = 0;
for (const l of lines) {
  const n = Math.min(65535, l.pts.length / 2);
  u8(l.type);
  u16(n);
  f32arr(Float32Array.from(l.pts.slice(0, n * 2)));
  totalPts += n;
}
console.log(`estradas: ${lines.length} linhas, ${totalPts} pontos (${failed} ignoradas)`);

// ---------- grafo de rotas ----------
const { graph } = generateGraph(data as Parameters<typeof generateGraph>[0]);
const uids = [...graph.keys()];
const index = new Map<bigint, number>();
uids.forEach((u, i) => index.set(u, i));
const N = uids.length;
const xs = new Float32Array(N), zs = new Float32Array(N);
uids.forEach((u, i) => {
  const n = data.nodes.get(u);
  xs[i] = n ? n.x : 0;
  zs[i] = n ? n.y : 0;
});
const offsets = new Uint32Array(2 * N + 1);
const target: number[] = [], time: number[] = [], dist: number[] = [];
for (let i = 0; i < N; i++) {
  const nb = graph.get(uids[i])!;
  for (const [d, list] of [[0, nb.forward], [1, nb.backward]] as const) {
    offsets[i * 2 + d] = target.length;
    for (const e of list) {
      const j = index.get(e.nodeUid);
      if (j === undefined) continue;
      target.push(j * 2 + (e.direction === 'forward' ? 0 : 1));
      time.push(e.duration);
      dist.push(e.distance);
    }
  }
}
offsets[2 * N] = target.length;
u32(N);
f32arr(xs);
f32arr(zs);
u32arr(offsets);
u32arr(Uint32Array.from(target));
f32arr(Float32Array.from(time));
f32arr(Float32Array.from(dist));
console.log(`grafo: ${N} nós, ${target.length} ligações`);

// ---------- empresas (para achar o destino da entrega) ----------
const companyName = new Map([...data.companyDefs.values()].map(c => [c.token, c.name]));
const cityName = new Map(cities.map(c => [c.token, c.name]));
// nó do grafo mais perto de cada empresa (grade de 1 km para buscar rápido)
const grid = new Map<string, number[]>();
for (let i = 0; i < N; i++) {
  const k = `${Math.floor(xs[i] / 1000)},${Math.floor(zs[i] / 1000)}`;
  (grid.get(k) ?? grid.set(k, []).get(k)!).push(i);
}
const nearest = (x: number, z: number) => {
  let best = -1, bd = Infinity;
  const gx = Math.floor(x / 1000), gz = Math.floor(z / 1000);
  for (let dx = -1; dx <= 1; dx++)
    for (let dz = -1; dz <= 1; dz++)
      for (const i of grid.get(`${gx + dx},${gz + dz}`) ?? []) {
        const d = (xs[i] - x) ** 2 + (zs[i] - z) ** 2;
        if (d < bd) { bd = d; best = i; }
      }
  return best;
};
const companies: { node: number; x: number; z: number; city: string; name: string }[] = [];
for (const c of data.companies.values()) {
  const node = data.nodes.get(c.nodeUid);
  if (!node) continue;
  const g = nearest(node.x, node.y);
  if (g < 0) continue;
  companies.push({ node: g, x: node.x, z: node.y, city: cityName.get(c.cityToken) ?? c.cityToken, name: companyName.get(c.token) ?? c.token });
}
u32(companies.length);
for (const c of companies) {
  const b = Buffer.alloc(12);
  b.writeUInt32LE(c.node, 0);
  b.writeFloatLE(c.x, 4);
  b.writeFloatLE(c.z, 8);
  chunks.push(b);
  str(c.city);
  str(c.name);
}
console.log(`empresas: ${companies.length}`);

// ---------- rotatórias ----------
// Rotatória no jogo é um cruzamento pronto ("prefab") inteiro, com todas as entradas em volta do anel,
// ou um anel de estrada com pedaços de entrada/saída (cada pedaço: a rua do lado + dois pontos do anel).
// Grava os nós de cada um. Inteiro: em ordem de passagem no anel (a Central conta as saídas por ela).
// Pedaço: a Central conta, pela rota, quantas saídas passam até a que ela pega.
// Mão de direção: anel anti-horário (visto de cima); no Reino Unido, horário.
const LEFT_HAND = new Set(['uk', 'ireland', 'united_kingdom']);
const cityList = [...data.cities.values()];
const countryAt = (x: number, z: number) => {
  let best = '', bd = Infinity;
  for (const c of cityList) {
    const d = (c.x - x) ** 2 + (c.y - z) ** 2;
    if (d < bd) { bd = d; best = c.countryToken; }
  }
  return best;
};
const isRoundabout = (token: string) => {
  const desc = data.prefabDescriptions.get(token) as { path?: string } | undefined;
  const p = (desc?.path ?? '').toLowerCase();
  // ATS: "roundabout"; ETS2: quase sempre "round" (round_temp, *_round_narrow, *_round_center...)
  return /(^|[\/_])(round|roundabout)([_.\/]|$)|rotary/.test(p) && !/divide_roundabout|corner_kerb|joint_round_|_round_joint|join_short_round/.test(p);
};
const rings: { nodes: number[]; flags: number }[] = [];
let whole = 0;
for (const prefab of data.prefabs.values()) {
  if (prefab.hidden || prefab.nodeUids.length < 2 || !isRoundabout(prefab.token)) continue;
  const pts = prefab.nodeUids.map(u => ({ g: index.get(u), n: data.nodes.get(u) })).filter(v => v.g !== undefined && v.n);
  if (pts.length < 2) continue;
  const cx = pts.reduce((a, v) => a + v.n!.x, 0) / pts.length;
  const cz = pts.reduce((a, v) => a + v.n!.y, 0) / pts.length;
  // inteiro: as entradas ficam espalhadas em volta (pedaço: tudo junto num lado do anel)
  const spread = Math.max(...pts.map(v => Math.hypot(v.n!.x - cx, v.n!.y - cz)));
  const isWhole = pts.length >= 3 && spread > 18;
  const left = LEFT_HAND.has(countryAt(cx, cz));
  if (isWhole) {
    whole++;
    // x = leste, z = sul: anti-horário na tela (norte em cima) = ângulo atan2(z, x) diminuindo
    pts.sort((a, b) => Math.atan2(b.n!.y - cz, b.n!.x - cx) - Math.atan2(a.n!.y - cz, a.n!.x - cx));
    if (left) pts.reverse();
  }
  rings.push({ nodes: pts.slice(0, 255).map(v => v.g!), flags: (left ? 1 : 0) | (isWhole ? 2 : 0) });
}
u32(rings.length);
for (const r of rings) {
  u8(r.nodes.length);
  u8(r.flags);
  u32arr(Uint32Array.from(r.nodes));
}
console.log(`rotatorias: ${rings.length} (${whole} inteiras, ${rings.length - whole} pedacos de anel)`);

fs.writeFileSync(outFile, Buffer.concat(chunks));
console.log(`gravado: ${outFile} (${(fs.statSync(outFile).size / 1e6).toFixed(1)} MB)`);
