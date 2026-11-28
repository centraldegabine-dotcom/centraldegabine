// Central de Cabine - gera o mod central_ats_tela.scs (EXPERIMENTAL).
// O mod troca a textura da tela do GPS dos caminhões (/vehicle/truck/share/gps.tobj) por uma
// textura marcada de 1016x572. A DLL central_ats_screen.dll reconhece esse tamanho no DirectX
// e desenha a central por cima.
// Uso: node gerar_mod.js <pasta de saída>

const fs = require("fs");
const path = require("path");

const W = 1016; // precisa bater com CENTRAL_SCREEN_W/H em central_ats_screen_shm.h
const H = 572;
const out = path.resolve(process.argv[2] || path.join(__dirname, "..", "build-mod"));
const stage = path.join(out, "central_ats_tela");
const texDir = path.join(stage, "vehicle", "truck", "share");
const TEX_PATH = "/vehicle/truck/share/central_ats_screen.dds";

fs.rmSync(stage, { recursive: true, force: true });
fs.mkdirSync(texDir, { recursive: true });

// ---------- DDS sem compressão, BGRA 8 bits, 1 nível ----------
function dds(width, height, pixel) {
  const header = Buffer.alloc(128);
  header.write("DDS ", 0, "ascii");
  header.writeUInt32LE(124, 4); // tamanho do cabeçalho
  header.writeUInt32LE(0x1 | 0x2 | 0x4 | 0x8 | 0x1000, 8); // CAPS|HEIGHT|WIDTH|PITCH|PIXELFORMAT
  header.writeUInt32LE(height, 12);
  header.writeUInt32LE(width, 16);
  header.writeUInt32LE(width * 4, 20); // pitch
  header.writeUInt32LE(0, 24); // profundidade
  header.writeUInt32LE(1, 28); // níveis de mip
  // formato de pixel (offset 76)
  header.writeUInt32LE(32, 76);
  header.writeUInt32LE(0x40 | 0x1, 80); // RGB | ALPHAPIXELS
  header.writeUInt32LE(0, 84);
  header.writeUInt32LE(32, 88);
  header.writeUInt32LE(0x00ff0000, 92); // R
  header.writeUInt32LE(0x0000ff00, 96); // G
  header.writeUInt32LE(0x000000ff, 100); // B
  header.writeUInt32LE(0xff000000, 104); // A
  header.writeUInt32LE(0x1000, 108); // TEXTURE
  const data = Buffer.alloc(width * height * 4);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const [r, g, b] = pixel(x, y);
      const i = (y * width + x) * 4;
      data[i] = b;
      data[i + 1] = g;
      data[i + 2] = r;
      data[i + 3] = 255;
    }
  }
  return Buffer.concat([header, data]);
}

// Imagem de espera (aparece quando o CentralATS.exe não está aberto): fundo escuro com
// o "dock" azul da central à esquerda.
const waiting = dds(W, H, (x, y) => {
  if (x < 90) {
    const icon = (y - 40) % 90;
    if (x > 20 && x < 70 && icon >= 0 && icon < 50 && y < 600) return [61, 139, 253];
    return [0, 0, 0];
  }
  const v = 14 + Math.round((y / H) * 10);
  return [v, v + 2, v + 6];
});
fs.writeFileSync(path.join(texDir, "central_ats_screen.dds"), waiting);

// ---------- TOBJ binário (versão 0x70B10A01) ----------
// Cabeçalho de 40 bytes + caminho da textura. Campos: tipo 2D, filtros padrão, sem mipmaps,
// sem compressão, borda "clamp to edge", espaço de cor sRGB.
function tobj(texPath) {
  const h = Buffer.alloc(40);
  h.writeUInt32LE(0x70b10a01, 0);
  h.writeUInt8(0, 22); // bias
  h.writeUInt8(2, 24); // tipo: 2D
  h.writeUInt8(3, 26); // mag filter: padrão
  h.writeUInt8(3, 27); // min filter: padrão
  h.writeUInt8(2, 28); // mip filter: sem mips
  h.writeUInt8(2, 30); // addr u: clamp to edge
  h.writeUInt8(2, 31); // addr v
  h.writeUInt8(2, 32); // addr w
  h.writeUInt8(1, 33); // não comprimir
  h.writeUInt8(1, 35); // sem anisotropia
  h.writeUInt8(0, 38); // sRGB
  const name = Buffer.from(texPath, "ascii");
  const len = Buffer.alloc(8);
  len.writeUInt32LE(name.length, 0);
  return Buffer.concat([h, len, name]);
}
fs.writeFileSync(path.join(texDir, "gps.tobj"), tobj(TEX_PATH));

// ---------- Manifesto do mod ----------
fs.writeFileSync(
  path.join(stage, "manifest.sii"),
  [
    "SiiNunit",
    "{",
    "mod_package : .package_name {",
    '    package_version: "0.2"',
    '    display_name: "Central de Cabine - tela da cabine"',
    '    author: "Central de Cabine"',
    '    category[]: "ui"',
    '    category[]: "truck"',
    '    icon: "icone.jpg"',
    '    description_file: "description.txt"',
    "}",
    "}",
    "",
  ].join("\r\n"),
);
fs.copyFileSync(path.join(__dirname, "icone.jpg"), path.join(stage, "icone.jpg"));
fs.writeFileSync(
  path.join(stage, "description.txt"),
  "Mostra a Central de Cabine (painel, mapa, Spotify, YouTube) na tela do GPS da cabine.\n" +
    "Precisa do CentralATS.exe aberto e do plugin central_ats_screen.dll na pasta bin\\win_x64\\plugins.\n" +
    "EXPERIMENTAL.\n",
);

// ---------- Empacota (.scs é um zip; aqui sem compressão, caminhos com "/") ----------
const CRC_TABLE = Array.from({ length: 256 }, (_, n) => {
  let c = n;
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  return c >>> 0;
});
function crc32(buf) {
  let c = 0xffffffff;
  for (const b of buf) c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

function zip(files) {
  const locals = [];
  const centrals = [];
  let offset = 0;
  for (const { name, data } of files) {
    const n = Buffer.from(name, "utf8");
    const crc = crc32(data);
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50, 0);
    local.writeUInt16LE(10, 4); // versão
    local.writeUInt16LE(0, 8); // sem compressão
    local.writeUInt16LE(0x21, 12); // data: 1/1/1980
    local.writeUInt32LE(crc, 14);
    local.writeUInt32LE(data.length, 18);
    local.writeUInt32LE(data.length, 22);
    local.writeUInt16LE(n.length, 26);
    locals.push(local, n, data);
    const central = Buffer.alloc(46);
    central.writeUInt32LE(0x02014b50, 0);
    central.writeUInt16LE(20, 4);
    central.writeUInt16LE(10, 6);
    central.writeUInt16LE(0x21, 14);
    central.writeUInt32LE(crc, 16);
    central.writeUInt32LE(data.length, 20);
    central.writeUInt32LE(data.length, 24);
    central.writeUInt16LE(n.length, 28);
    central.writeUInt32LE(offset, 42);
    centrals.push(central, n);
    offset += 30 + n.length + data.length;
  }
  const dir = Buffer.concat(centrals);
  const end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0);
  end.writeUInt16LE(files.length, 8);
  end.writeUInt16LE(files.length, 10);
  end.writeUInt32LE(dir.length, 12);
  end.writeUInt32LE(offset, 16);
  return Buffer.concat([...locals, dir, end]);
}

const files = ["manifest.sii", "description.txt", "icone.jpg", "vehicle/truck/share/gps.tobj", "vehicle/truck/share/central_ats_screen.dds"]
  .map((name) => ({ name, data: fs.readFileSync(path.join(stage, name)) }));
const scs = path.join(out, "central_ats_tela.scs");
fs.writeFileSync(scs, zip(files));
console.log("mod gerado:", scs, `(${fs.statSync(scs).size} bytes)`);
