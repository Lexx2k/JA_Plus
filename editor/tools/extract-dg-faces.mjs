// Copies the field face animation of the Jagged Alliance: Deadly Games mercs this game took over
// (added mercs, 67 and up) into the data folder, one PNG per merc. On the tactical screen the face
// of a merc who is down and dying turns into a skull through these frames, and they are shown
// again when the merc dies.
//
//     <data>\portraits\<merc>-talk.png    280 x 25: ten frames of 28 x 25 side by side
//
// (next to <merc>.png, the portrait, and <merc>-face.png, the small face). The game host
// (host-mods-faces.c) turns these back into the pictures the game expects at start. A merc
// without a -talk.png keeps the frames of the merc named in "speaks as".
// The Deadly Games folder is only ever opened for reading.
//
//   node tools/extract-dg-faces.mjs [--dg <dir>] [--data <dir>] [--map 67=60,68=62,...] [--list]
//
// dg:    an installed Deadly Games.  Default: %JA_DG_INSTALL% or D:\Games\Jagged Alliance - DG
// data:  the data folder.            Default: %JA_DATA_DIR% or ..\game\data
// map:   merc of this game = merc of Deadly Games, where matching by name gets it wrong
// list:  only print what would be written
//
// Formats. DAT\MF1.DAT (mercs 0-29) and DAT\MF2.DAT (30 and up) are Sir-tech archives like
// DAT\MAIN.DAT: 44 places of 32 bytes; place 0 is the header (name, places at +16, places in use
// including the header at +20), the others are entries (name[16], offset, size). Entry
// MORF<merc>.PCC is an 8-bit PCX picture (version 5, RLE) of 280 x 25 pixels, the same in both
// games: ten frames of 28 x 25. The game reads only the pixels; the 256 colours stored in the
// file are ignored and the frames are drawn with the colours of the tactical screen. Both games
// use the same colour numbers there (the Deadly Games files' stored colours match the colours this
// game shows on its tactical screen; the stored colours of this game's own files do not, they are
// left over from drawing). So the colour numbers are kept exactly: the PNG is indexed (colour
// type 3), its pixels are the Deadly Games colour numbers, and its palette is the one stored in
// the Deadly Games file, so that the picture looks as in the game.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';
import { sourceMercs } from './merc-source.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const dgDir = path.resolve(arg('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG'));
const dataDir = path.resolve(arg('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const listOnly = args.includes('--list');
const FIRST_ADDED = 67, LAST_ADDED = 98, FRAME_W = 28, FRAME_H = 25, FRAMES = 10, DG_PROFILE = 144;
const fail = (text) => { console.error(text); process.exit(1); };

// ---- Deadly Games archives ---------------------------------------------------------------------
function archive(file) {
  if (!fs.existsSync(file)) fail(`Not found: ${file}`);
  const data = fs.readFileSync(file);
  const places = data.readUInt32LE(16), used = data.readUInt32LE(20);
  if (places * 32 > data.length || used > places) fail(`${file} is not an archive`);
  const out = new Map();
  for (let i = 1; i < used; i++) {
    const e = i * 32;
    const name = data.toString('latin1', e, e + 16).split('\0')[0];
    const offset = data.readUInt32LE(e + 16), size = data.readUInt32LE(e + 20);
    if (name && offset + size <= data.length) out.set(name.toUpperCase(), data.subarray(offset, offset + size));
  }
  return out;
}
function pcx(d) {
  const w = d.readUInt16LE(8) - d.readUInt16LE(4) + 1, h = d.readUInt16LE(10) - d.readUInt16LE(6) + 1;
  if (d[0] !== 10 || d[3] !== 8 || d[65] !== 1 || d[d.length - 769] !== 12) throw new Error('not an 8-bit PCX picture with 256 colours');
  const pitch = d.readUInt16LE(66), pal = Buffer.from(d.subarray(d.length - 768)), px = Buffer.alloc(w * h);
  let r = 128;
  for (let i = 0; i < pitch * h && r < d.length - 769;) {
    let v = d[r++], n = 1;
    if ((v & 192) === 192) { n = v & 63; v = d[r++]; }
    while (n--) { const x = i % pitch, y = (i / pitch) | 0; i++; if (x < w && y < h) px[y * w + x] = v; }
  }
  return { w, h, px, pal };
}

// ---- indexed PNG -------------------------------------------------------------------------------
const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
function crc(buf) { let c = ~0; for (const x of buf) c = crcTable[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; }
function chunk(type, data) {
  const b = Buffer.alloc(12 + data.length);
  b.writeUInt32BE(data.length, 0); b.write(type, 4, 'latin1'); data.copy(b, 8);
  b.writeUInt32BE(crc(b.subarray(4, 8 + data.length)), 8 + data.length);
  return b;
}
function pngIndexed(img) {
  const raw = Buffer.alloc((img.w + 1) * img.h);
  for (let y = 0; y < img.h; y++) img.px.copy(raw, y * (img.w + 1) + 1, y * img.w, (y + 1) * img.w);
  const head = Buffer.alloc(13);
  head.writeUInt32BE(img.w, 0); head.writeUInt32BE(img.h, 4); head[8] = 8; head[9] = 3;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('PLTE', img.pal),
    chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}
// Reads back what pngIndexed wrote (8-bit indexed, filter 0 rows), to check the round trip.
function readIndexed(file) {
  const b = fs.readFileSync(file); let at = 8, w = 0, h = 0; const idat = [];
  while (at < b.length) { const n = b.readUInt32BE(at), t = b.toString('latin1', at + 4, at + 8), d = b.subarray(at + 8, at + 8 + n);
    if (t === 'IHDR') { w = d.readUInt32BE(0); h = d.readUInt32BE(4); if (d[8] !== 8 || d[9] !== 3) return null; } else if (t === 'IDAT') idat.push(d); at += 12 + n; }
  const raw = zlib.inflateSync(Buffer.concat(idat)), px = Buffer.alloc(w * h);
  for (let y = 0; y < h; y++) { if (raw[y * (w + 1)] !== 0) return null; raw.copy(px, y * w, y * (w + 1) + 1, (y + 1) * (w + 1)); }
  return { w, h, px };
}

// ---- which Deadly Games merc is which added merc (as extract-dg-voices.mjs) --------------------
const mercsFile = path.join(dataDir, 'mercs.json');
if (!fs.existsSync(mercsFile)) fail(`Not found: ${mercsFile}`);
const mercs = sourceMercs(dataDir);
const dgProfiles = fs.readFileSync(path.join(dgDir, 'EDT', 'PROF.EDT'));
const dgCount = Math.floor(dgProfiles.length / DG_PROFILE);
const dgProfileText = (i) => dgProfiles.toString('latin1', i * DG_PROFILE, (i + 1) * DG_PROFILE);
const forced = new Map(String(arg('--map', '')).split(',').filter(Boolean).map(p => p.split('=').map(Number)));
const dgOf = new Map();
for (const merc of mercs) {
  if (merc.id < FIRST_ADDED || merc.id > LAST_ADDED || !merc.name) continue;
  if (forced.has(merc.id)) { dgOf.set(merc.id, forced.get(merc.id)); continue; }
  const start = merc.name.slice(0, 16);   // the full name may be cut to this game's profile field
  for (let i = 60; i < dgCount; i++) if (dgProfileText(i).includes(start)) { dgOf.set(merc.id, i); break; }
}
if (!dgOf.size) fail('No added merc of mercs.json was found in Deadly Games (see --map).');

// ---- write -------------------------------------------------------------------------------------
const strips = new Map([...archive(path.join(dgDir, 'DAT', 'MF1.DAT')), ...archive(path.join(dgDir, 'DAT', 'MF2.DAT'))]);
const outDir = path.join(dataDir, 'portraits');
if (!listOnly) fs.mkdirSync(outDir, { recursive: true });
let written = 0;
for (const [id, dg] of [...dgOf].sort((a, b) => a[0] - b[0])) {
  const { name, folder } = mercs.find(m => m.id === id);
  const entry = strips.get(`MORF${dg}.PCC`);
  if (!entry) { console.log(`${id}  ${name}: Deadly Games has no MORF${dg}.PCC; keeps the "speaks as" frames`); continue; }
  const img = pcx(entry);
  if (img.w !== FRAME_W * FRAMES || img.h !== FRAME_H) { console.log(`${id}  ${name}: MORF${dg}.PCC is ${img.w} x ${img.h}, not ${FRAME_W * FRAMES} x ${FRAME_H}; left out`); continue; }
  const target = folder ? path.join(folder, 'portrait-talk.png') : path.join(outDir, `${id}-talk.png`);
  const content = pngIndexed(img);
  if (!listOnly) {
    if (!(fs.existsSync(target) && fs.readFileSync(target).equals(content))) fs.writeFileSync(target, content);
    const back = readIndexed(target);
    if (!back || !back.px.equals(img.px)) fail(`${target}: the colour numbers did not survive the round trip`);
  }
  const colours = new Set(img.px).size;
  console.log(`${id}  ${name}  <-  Deadly Games MORF${dg}.PCC: ${FRAMES} frames of ${FRAME_W} x ${FRAME_H}, ${colours} colour numbers`);
  ++written;
}
console.log(`${listOnly ? 'Would write' : 'Wrote'} ${written} face animations ${listOnly ? 'to' : 'in'} ${outDir}`);
