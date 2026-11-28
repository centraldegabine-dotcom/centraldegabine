// Central ATS - descobre, nos arquivos do jogo, que pedaço da imagem do GPS cada caminhão mostra
// na tela do painel, e escreve as linhas do central_ats_screen.ini.
// Roda dentro de packages/clis/parser do TruckSim Maps:
//   npx tsx central-ats-telas.ts <pasta do jogo> <saida.ini>
//
// Cada caminhão diz no interior (computers*.sui, ou direto nos *.sii) qual layout de GPS usa (gps_path). O layout tem a
// imagem do mapa ("bare_map.mat") com o recorte: left/right/bottom/top, de 0 a 1, na superfície
// do GPS (1024x1024). top > bottom: o painel mostra a imagem virada (flipy).
// Os que usam o GPS antigo (/ui/gps.sii, janela quadrada) mostram a faixa do meio em 2:1, como o
// International LT (medido com a grade de calibração).
import fs from 'fs';
import path from 'path';
import { CombinedEntries } from './game-files/combined-entries';
import { ScsArchive } from './game-files/scs-archive';

const [gameDir, outFile] = process.argv.slice(2);
if (!gameDir || !outFile) {
  console.error('uso: central-ats-telas.ts <pasta do jogo> <saida.ini>');
  process.exit(2);
}
const SIZE = 1024;
const OLD_GPS = '/ui/gps.sii';
const OLD_AREA = '256 384 768 640';

const archives = fs
  .readdirSync(gameDir)
  .filter(f => f.endsWith('.scs'))
  .map(f => new ScsArchive(path.join(gameDir, f), f))
  .filter(a => {
    if (!a.isValid()) return false;
    try {
      a.parseEntries();
      return true;
    } catch {
      return false;  // effect.scs: formato que o leitor não conhece (não tem nada de caminhão)
    }
  });
const entries = new CombinedEntries(archives);

function text(file: string): string | undefined {
  const f = entries.files.get(file.replace(/^\//, ''));
  if (!f) return undefined;
  const buf = f.read();
  return buf.subarray(0, 4).toString() === 'ScsC' ? undefined : buf.toString('utf8');
}

function crop(gpsPath: string): { x0: number; y0: number; x1: number; y1: number } | undefined {
  const t = text(gpsPath);
  const m = t && /bare_map\.mat[^>]*?left=([\d.]+) right=([\d.]+) bottom=([\d.]+) top=([\d.]+)/.exec(t);
  if (!m) return undefined;
  const [l, r, b, tp] = m.slice(1).map(Number);
  return {
    x0: Math.round(l * SIZE),
    x1: Math.round(r * SIZE),
    y0: Math.round(Math.min(b, tp) * SIZE),
    y1: Math.round(Math.max(b, tp) * SIZE),
  };
}

// caminhões e, no ETS2, os ônibus da DLC de ônibus (def/vehicle/bus, ex.: scania.touring_23)
if (!entries.directories.get('def/vehicle/truck')) throw new Error('não achei def/vehicle/truck');
const vehicles: { kind: string; id: string }[] = [];
for (const kind of ['truck', 'bus'])
  for (const id of entries.directories.get(`def/vehicle/${kind}`)?.subdirectories ?? []) vehicles.push({ kind, id });
const lines: { id: string; line: string; note: string }[] = [];
for (const { kind, id } of vehicles) {
  const interior = entries.directories.get(`def/vehicle/${kind}/${id}/interior`);
  if (!interior) continue;
  // todos os layouts de GPS do caminhão (painel analógico e digital podem ser diferentes)
  const gps = new Set<string>();
  const drawable = new Map<string, string>();  // layout -> superfície onde o jogo monta a tela ("1024x512")
  for (const f of interior.files) {
    // quase sempre em computers*.sui; alguns (DAF 2021...) dizem direto em cada interior (*.sii)
    if (!/\.(sui|sii)$/.test(f)) continue;
    const t = text(`def/vehicle/${kind}/${id}/interior/${f}`) ?? '';
    const m = /gps_path\s*:\s*"([^"]+)"/.exec(t);
    if (!m) continue;
    gps.add(m[1]);
    const d = /gps_drawable_size\s*:\s*\(\s*(\d+)\s*,\s*(\d+)\s*\)/.exec(t);
    if (d) drawable.set(m[1], `${d[1]}x${d[2]}`);
  }
  // o layout próprio do caminhão (tela grande) vale mais que o GPS antigo
  const own = [...gps].find(g => g !== OLD_GPS);
  const c = own ? crop(own) : undefined;
  if (c) {
    const w = c.x1 - c.x0, h = c.y1 - c.y0;
    lines.push({
      id,
      line: `${id}: ${SIZE}x${SIZE} ${c.x0} ${c.y0} ${c.x1} ${c.y1} flipy`,
      note: `# ${id} - ${path.basename(own!)} - ${(w / h).toFixed(2)} por 1`,
    });
    // Layout próprio: o jogo monta a tela (mapa + interface do caminhão) numa superfície à parte, e o
    // painel de instrumentos de alguns caminhões também lê o mapa (Volvo FH 2024, Scania 2025...). A linha
    // "tela_inteira" faz a Central cobrir só a tela montada; o mapa fica com o jogo e o painel não muda.
    // A janela do layout (coords da ui::window) é o formato em que a tela aparece na cabine.
    const win = /ui::window[^{]*\{[\s\S]*?coords_r:\s*(\d+)[\s\S]*?coords_t:\s*(\d+)/.exec(text(own!) ?? '');
    const surf = drawable.get(own!) ?? '1024x512';
    if (win) {
      const [sw, sh] = surf.split('x');
      lines.push({
        id,
        line: `${id}: ${surf} 0 0 ${sw} ${sh} flipy tela_inteira proporcao=${win[1]}x${win[2]}`,
        note: `# ${id} - tela inteira (${win[1]}x${win[2]} na superficie ${surf}); o mapa e o painel ficam com o jogo`,
      });
    }
  } else {
    lines.push({ id, line: `${id}: ${SIZE}x${SIZE} ${OLD_AREA} flipy`, note: `# ${id} - GPS padrao - 2 por 1` });
  }
}
// nomes que contêm outros ("volvo.vnl2018" contém "volvo.vnl"): os mais compridos primeiro,
// porque a DLL usa a primeira linha que bate
lines.sort((a, b) => b.id.length - a.id.length || a.id.localeCompare(b.id));
const out = [
  '# Central ATS - area da tela do GPS de cada caminhao (gerado dos arquivos do jogo)',
  '# formato  codigo do caminhao, dois pontos, superficie, X0 Y0 X1 Y1, flipy',
  ...lines.flatMap(l => [l.note, l.line]),
  '# segunda tela - GPS de celular (256x512) e navegador portatil (512x256), acessorios do interior',
  `256x512 tela2 flipy`,
  `512x256 tela2 flipy`,
  '# outros caminhoes (de mods)',
  `${SIZE}x${SIZE} ${OLD_AREA} flipy`,
  '',
].join('\r\n');
fs.writeFileSync(outFile, out);
console.log(out);
