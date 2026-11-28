// Central ATS - gera o mapa completo no PC do jogador, a partir do próprio jogo dele.
// Vai no pacote (pasta mapa\ ao lado do CentralATS.exe) e é chamado pelo botão
// Ajustes > Navegação > "Gerar mapa da Central". Precisa só do Node.js.
//   1. parser.mjs   lê os arquivos do jogo (TruckSim Maps, GPL-3.0, github.com/truckermudgeon/maps)
//   2. exportar.mjs monta estradas, cidades e rotas no formato da Central (ats.bin)
//   3. central-ats-locais.js  postos, estacionamentos e balanças (locais.json)
// No fim avisa "gerado" com a pasta de trabalho: o CentralATS.exe trava os dois arquivos a este PC,
// grava em ui\mapa e apaga a pasta de trabalho (os arquivos abertos nunca ficam onde a Central lê).
// O andamento vai para <saida>\..\..\logs\mapa_progresso.json (o app lê e mostra na Central).
// Uso: node gerar.js --saida <pasta ui\mapa> [--tipo ats|ets2] [--jogo <pasta do jogo>]
// ATS grava ats.bin e locais.json; ETS2 grava ets2.bin e locais-ets2.json (cada jogo tem o seu mapa).
"use strict";
const fs = require("fs");
const os = require("os");
const path = require("path");
const { spawn, execFileSync } = require("child_process");

const here = __dirname;
const arg = (name) => {
  const i = process.argv.indexOf(name);
  return i > 0 ? process.argv[i + 1] : "";
};
const out = path.resolve(arg("--saida") || path.join(here, "..", "ui", "mapa"));
const logs = path.join(out, "..", "..", "logs");
const work = path.join(process.env.LOCALAPPDATA || os.tmpdir(), "CentralATS", "mapa-trabalho");
const progressFile = path.join(logs, "mapa_progresso.json");
const STEPS = 5;
// qual jogo: o mapa da América (ATS) ou da Europa (ETS2)
const KIND = arg("--tipo") === "ets2" ? "ets2" : "ats";
const MAP = KIND === "ets2" ? "europe" : "usa";
const GAME_FOLDER = KIND === "ets2" ? "Euro Truck Simulator 2" : "American Truck Simulator";
const GAME_NAME = KIND === "ets2" ? "Euro Truck Simulator 2" : "American Truck Simulator";
const FILES = KIND === "ets2" ? ["ets2.bin", "locais-ets2.json"] : ["ats.bin", "locais.json"];
const started = Date.now();

function progress(step, text, state = "gerando", extra = {}) {
  const p = { state, step, steps: STEPS, text, seconds: Math.round((Date.now() - started) / 1000), ...extra };
  try {
    fs.mkdirSync(logs, { recursive: true });
    fs.writeFileSync(progressFile, JSON.stringify(p));
  } catch {}
  console.log(`[${step}/${STEPS}] ${text}`);
}

// pasta do ATS: a que veio no --jogo, senão procura nas bibliotecas da Steam
function findGame() {
  const given = arg("--jogo");
  if (given) return given;
  const libs = [];
  try {
    const reg = execFileSync("reg", ["query", "HKCU\\Software\\Valve\\Steam", "/v", "SteamPath"], { encoding: "utf8" });
    const m = /SteamPath\s+REG_SZ\s+(.+)/.exec(reg);
    if (m) {
      const steam = m[1].trim().replace(/\//g, "\\");
      libs.push(steam);
      const vdf = fs.readFileSync(path.join(steam, "steamapps", "libraryfolders.vdf"), "utf8");
      for (const x of vdf.matchAll(/"path"\s+"([^"]+)"/g)) libs.push(x[1].replace(/\\\\/g, "\\"));
    }
  } catch {}
  for (const d of "CDEFGH") libs.push(`${d}:\\SteamLibrary`, `${d}:\\Steam`, `${d}:\\Program Files (x86)\\Steam`);
  for (const lib of libs) {
    const dir = path.join(lib, "steamapps", "common", GAME_FOLDER);
    if (fs.existsSync(path.join(dir, "base.scs"))) return dir;
  }
  return "";
}

// roda um passo num Node separado, com memória suficiente (o mapa inteiro do ATS é grande)
function run(script, args) {
  const mb = Math.max(4096, Math.min(14336, Math.floor((os.totalmem() / 1048576) * 0.8)));
  return new Promise((resolve, reject) => {
    const child = spawn(process.execPath, [`--max-old-space-size=${mb}`, path.join(here, script), ...args], { stdio: "inherit", windowsHide: true });
    // prioridade mínima também aqui (se o gerador for aberto direto, fora da Central): não disputa com o jogo
    try { os.setPriority(child.pid, os.constants.priority.PRIORITY_LOW); } catch {}
    child.on("exit", (code) => (code === 0 ? resolve() : reject(new Error(`${script} terminou com erro ${code}`))));
    child.on("error", reject);
  });
}

(async () => {
  try {
    const game = findGame();
    if (!game) throw new Error(`Não achei o ${GAME_NAME} na Steam`);
    if (os.totalmem() < 12 * 1073741824) console.log("Aviso: com menos de 16 GB de RAM pode faltar memória.");
    fs.rmSync(work, { recursive: true, force: true });
    fs.mkdirSync(work, { recursive: true });

    progress(1, "Lendo o mapa do jogo (a parte mais demorada)");
    await run("parser.mjs", ["-i", game, "-o", work, "-m", "all"]);
    progress(2, "Montando estradas e rotas");
    await run("exportar.mjs", [work, path.join(work, FILES[0]), MAP]);
    progress(3, "Postos, estacionamentos e balanças");
    await run("central-ats-locais.js", [work, path.join(work, FILES[1]), MAP]);
    // o app trava os dois arquivos a este PC, grava na Central e apaga a pasta de trabalho
    progress(4, "Travando o mapa a este PC", "gerado", { work, kind: KIND, files: FILES });
  } catch (e) {
    // não deixa os arquivos lidos do jogo para trás
    fs.rmSync(work, { recursive: true, force: true });
    progress(0, String(e.message || e), "erro");
    process.exitCode = 1;
  }
})();
