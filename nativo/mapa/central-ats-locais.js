// Central ATS - exporta os postos, estacionamentos, oficinas e balanças do mapa do jogo
// (lidos pelo parser do TruckSim Maps) para mapa/locais.json da Central.
//   node central-ats-locais.js <pasta do parser> <saida.json> [usa|europe]   (europe = ETS2)
// Formato: { "gas": [x, z, x, z, ...], "park": [...], "service": [...], "weigh": [...], "toll": [...] } (metros do jogo)
"use strict";
const fs = require("fs");
const path = require("path");

const [inputDir, outFile, mapArg] = process.argv.slice(2);
if (!inputDir || !outFile) {
  console.error("uso: central-ats-locais.js <pasta do parser> <saida.json> [usa|europe]");
  process.exit(2);
}
const map = mapArg === "europe" ? "europe" : "usa";
const pois = JSON.parse(fs.readFileSync(path.join(inputDir, `${map}-pois.json`), "utf8"));
const KIND = { gas_ico: "gas", parking_ico: "park", service_ico: "service", weigh_station_ico: "weigh", toll_ico: "toll" };
const out = { gas: [], park: [], service: [], weigh: [], toll: [] };
// um posto tem várias peças no mapa: junta o que estiver a menos de 150 m
const seen = { gas: new Map(), park: new Map(), service: new Map(), weigh: new Map(), toll: new Map() };
for (const p of pois) {
  // pedágio vem como ícone de estrada; os outros, como "facility"
  const kind = (p.type === "facility" || (p.type === "road" && p.icon === "toll_ico")) && KIND[p.icon];
  if (!kind || p.secret) continue;
  const cell = `${Math.round(p.x / 150)},${Math.round(p.y / 150)}`;
  if (seen[kind].has(cell)) continue;
  seen[kind].set(cell, true);
  out[kind].push(Math.round(p.x), Math.round(p.y));
}
// estados com o preço do diesel do jogo (o mesmo valor que o jogo usa para cobrar; só comparamos
// entre estados) e as cidades de cada estado, para saber em que estado fica cada ponto do mapa
const countries = JSON.parse(fs.readFileSync(path.join(inputDir, `${map}-countries.json`), "utf8"));
const cities = JSON.parse(fs.readFileSync(path.join(inputDir, `${map}-cities.json`), "utf8"));
const stateIdx = new Map();
out.states = [];
for (const c of countries) {
  stateIdx.set(c.token, out.states.length);
  out.states.push([c.name, c.code, c.fuelPrice]);
}
out.cities = [];
for (const c of cities) {
  if (!stateIdx.has(c.countryToken)) continue;
  out.cities.push(Math.round(c.x), Math.round(c.y), stateIdx.get(c.countryToken));
}
fs.writeFileSync(outFile, JSON.stringify(out));
console.log(`locais: ${out.gas.length / 2} postos, ${out.park.length / 2} estacionamentos, ${out.service.length / 2} oficinas, ${out.weigh.length / 2} balancas, ${out.toll.length / 2} pedagios, ${out.states.length} estados, ${out.cities.length / 3} cidades`);
