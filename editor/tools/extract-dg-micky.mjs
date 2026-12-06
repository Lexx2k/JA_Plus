// Copies everything that belongs to Micky, the arms dealer of Jagged Alliance: Deadly Games, into
// the data folder in ordinary, editable formats (see docs\deadly-games-micky.md, 2.5 and 2.6):
//
//     <data>\micky\portrait.png            his portrait sheet (148x69: face 56x50, eye and mouth frames)
//     <data>\micky\panel.png, box.png      the dealer panel and its empty text box
//     <data>\micky\haggle.png              OFFER / CANCEL buttons of the selling dialog
//     <data>\micky\button-*.png, arrow-*.png, disabled-dither.png   button pictures his screens take
//                                          from Deadly Games' button sheet (PANELS.PCX)
//     <data>\micky\graphics.json           per PNG: source, size, palette, see-through colour
//     <data>\voices\micky\stringtable.xml   211 subtitle cues, with notes on when each plays
//     <data>\voices\micky\speech\<line>.wav the spoken lines (67A = the part before the amount,
//                                          100B = the part after it)
//     <data>\voices\micky\amounts\<name>.wav the spoken amounts: 5 ... 50000, and, dollars
//     <data>\voices\micky\sounds.json       per WAV: source archive and entry, rate, samples
//
// This is the asset port only; nothing here makes the game show Micky.
// The Deadly Games folder and the installed game are only ever opened for reading.
//
//   node tools/extract-dg-micky.mjs [--dg <dir>] [--data <dir>] [--install <dir>] [--list]
//
// dg:      an installed Deadly Games with its disc image jadg.gog.
//          Default: %JA_DG_INSTALL% or D:\Games\Jagged Alliance - DG
// data:    the data folder.            Default: %JA_DATA_DIR% or ..\game\data
// install: this game, installed; only used to compare palettes and pictures (graphics.json says
//          what was found). Default: %JA_INSTALL% or D:\Games\Jagged Alliance. May be missing.
// list:    only print what would be written
//
// Formats.
// Archive (DAT\MAIN.DAT, MIC\96M1, 96M2 and, on the disc, MIC\96A, 96B, 96C): places of 32 bytes;
//   place 0 is the header (places at +16, places in use including the header at +20), the others
//   are entries (name[16], offset, size).
// Pictures are PCX, 8 bit, one plane, with their 256 colours at the end. They are written as
//   indexed PNG (colour type 3, 8 bit): every pixel keeps its colour number, and the PNG palette
//   is the picture's own 256 colours, so nothing is lost and a loader needs no colour matching.
//   Colour 0 is marked see-through only where the game draws the picture that way.
// MICKY.EDT: records of 200 bytes, every character stored one higher, spaces as they are,
//   zero-terminated.
// Sound: ".8" entries are bare 8-bit unsigned mono at 22050 Hz; ".VOC" entries are Creative Voice
//   files (decoded here: sound, continuation, silence and extended blocks, 8-bit PCM only).
//   Both are written as ordinary WAV files, 8-bit unsigned mono, at the rate of the source.
// Disc image: plain ISO 9660 with 2048-byte sectors; read directly, nothing is unpacked.
import fs from 'node:fs';
import { voiceKey, voiceTable, replaceVoicePackage } from './voice-stringtable.mjs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const dgDir = path.resolve(arg('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG'));
const dataDir = path.resolve(arg('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const installDir = path.resolve(arg('--install', process.env.JA_INSTALL || 'D:/Games/Jagged Alliance'));
const listOnly = args.includes('--list');
const outDir = path.join(dataDir, 'micky');
const voiceDir = path.join(dataDir, 'voices', 'micky');
const TEXT_RECORD = 200, LINES = 211, RATE = 22050, SECTOR = 2048;
const fail = (text) => { console.error(text); process.exit(1); };
const need = (file) => { if (!fs.existsSync(file)) fail(`Not found: ${file}`); return file; };

// ---- formats -----------------------------------------------------------------------------------
function archive(data, what) {
  const places = data.readUInt32LE(16), used = data.readUInt32LE(20);
  if (places * 32 > data.length || used > places) fail(`${what} is not an archive`);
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
function crop(img, x0, y0, w, h) {
  const px = Buffer.alloc(w * h);
  for (let y = 0; y < h; y++) img.px.copy(px, y * w, (y0 + y) * img.w + x0, (y0 + y) * img.w + x0 + w);
  return { w, h, px, pal: img.pal };
}
const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
function crc(buf) { let c = ~0; for (const x of buf) c = crcTable[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; }
function chunk(type, data) {
  const b = Buffer.alloc(12 + data.length);
  b.writeUInt32BE(data.length, 0); b.write(type, 4, 'latin1'); data.copy(b, 8);
  b.writeUInt32BE(crc(b.subarray(4, 8 + data.length)), 8 + data.length);
  return b;
}
// Colour numbers -> indexed PNG with the picture's own 256 colours. transparent: colour number
// marked see-through (tRNS), or -1.
function pngIndexed(img, transparent = -1) {
  const raw = Buffer.alloc((img.w + 1) * img.h);
  for (let y = 0; y < img.h; y++) img.px.copy(raw, y * (img.w + 1) + 1, y * img.w, (y + 1) * img.w);
  const head = Buffer.alloc(13);
  head.writeUInt32BE(img.w, 0); head.writeUInt32BE(img.h, 4); head[8] = 8; head[9] = 3;
  const parts = [Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('PLTE', img.pal)];
  if (transparent >= 0) { const t = Buffer.alloc(transparent + 1, 255); t[transparent] = 0; parts.push(chunk('tRNS', t)); }
  parts.push(chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0)));
  return Buffer.concat(parts);
}
const edt = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s; };
function wav(pcm, rate) {
  const h = Buffer.alloc(44);
  h.write('RIFF', 0); h.writeUInt32LE(36 + pcm.length, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16);
  h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(rate, 24); h.writeUInt32LE(rate, 28);
  h.writeUInt16LE(1, 32); h.writeUInt16LE(8, 34); h.write('data', 36); h.writeUInt32LE(pcm.length, 40);
  return Buffer.concat([h, pcm]);
}
// Creative Voice file -> { pcm, rate }. 8-bit unsigned mono PCM only.
function voc(d, what) {
  if (d.toString('latin1', 0, 19) !== 'Creative Voice File') throw new Error(`${what}: not a Creative Voice file`);
  const parts = []; let rate = 0, p = d.readUInt16LE(20), extended = 0;
  const setRate = (r) => { if (rate && r !== rate) throw new Error(`${what}: changes its rate`); rate = r; };
  while (p < d.length) {
    const type = d[p]; if (type === 0) break;
    const len = d[p + 1] | (d[p + 2] << 8) | (d[p + 3] << 16), body = d.subarray(p + 4, p + 4 + len);
    if (type === 1) {            // sound: rate byte, packing, samples
      if (body[1] !== 0) throw new Error(`${what}: packed sound (method ${body[1]}) is not read`);
      setRate(extended || Math.round(1000000 / (256 - body[0]))); extended = 0;
      parts.push(body.subarray(2));
    } else if (type === 2) parts.push(body);                                   // more of the same sound
    else if (type === 3) {       // silence: length - 1, rate byte
      setRate(Math.round(1000000 / (256 - body[2])));
      parts.push(Buffer.alloc(body.readUInt16LE(0) + 1, 128));
    } else if (type === 8) {     // extended rate for the sound block that follows
      if (body[2] !== 0 || body[3] !== 0) throw new Error(`${what}: packed or stereo sound is not read`);
      extended = Math.round(256000000 / (65536 - body.readUInt16LE(0)));
    } else if (type === 9) {     // new-style sound: rate, bits, channels, format
      if (body[4] !== 8 || body[5] !== 1 || body.readUInt16LE(6) !== 0) throw new Error(`${what}: only 8-bit mono PCM is read`);
      setRate(body.readUInt32LE(0)); parts.push(body.subarray(12));
    } else if (type !== 4 && type !== 5 && type !== 6 && type !== 7) throw new Error(`${what}: block type ${type} is not known`);
    p += 4 + len;
  }
  if (!rate || !parts.length) throw new Error(`${what}: holds no sound`);
  return { pcm: Buffer.concat(parts), rate };
}
// Files of one folder of an ISO 9660 image: name -> content. Only the wanted names are read.
function isoFiles(image, folder, wanted) {
  const fd = fs.openSync(image, 'r');
  const read = (lba, size) => { const b = Buffer.alloc(size); fs.readSync(fd, b, 0, size, lba * SECTOR); return b; };
  const list = (lba, size) => {
    const dir = read(lba, size), out = [];
    for (let p = 0; p < dir.length;) {
      const len = dir[p];
      if (!len) { p = (Math.floor(p / SECTOR) + 1) * SECTOR; continue; }   // records do not cross sectors
      const name = dir.toString('latin1', p + 33, p + 33 + dir[p + 32]).replace(/;\d+$/, '').replace(/\.$/, '');
      out.push({ name: name.toUpperCase(), lba: dir.readUInt32LE(p + 2), size: dir.readUInt32LE(p + 10), dir: !!(dir[p + 25] & 2) });
      p += len;
    }
    return out;
  };
  try {
    const pvd = read(16, SECTOR);
    if (pvd[0] !== 1 || pvd.toString('latin1', 1, 6) !== 'CD001') fail(`${image} is not an ISO 9660 disc image`);
    const sub = list(pvd.readUInt32LE(156 + 2), pvd.readUInt32LE(156 + 10)).find(e => e.dir && e.name === folder);
    if (!sub) fail(`${image} has no folder \\${folder}`);
    const out = new Map();
    for (const e of list(sub.lba, sub.size)) if (!e.dir && wanted.includes(e.name)) out.set(e.name, read(e.lba, e.size));
    return out;
  } finally { fs.closeSync(fd); }
}

// ---- writing -----------------------------------------------------------------------------------
let files = 0, bytes = 0;
function put(name, content, directory = outDir) {
  const target = path.join(directory, name);
  if (!listOnly) {
    fs.mkdirSync(path.dirname(target), { recursive: true });
    if (!(fs.existsSync(target) && fs.readFileSync(target).equals(content))) fs.writeFileSync(target, content);
  }
  ++files; bytes += content.length;
}
const warnings = [];
const warn = (text) => { warnings.push(text); console.log(`WARNING: ${text}`); };

// ---- graphics ----------------------------------------------------------------------------------
const dgMain = archive(fs.readFileSync(need(path.join(dgDir, 'DAT', 'MAIN.DAT'))), 'DAT\\MAIN.DAT');
const ownMainFile = path.join(installDir, 'DAT', 'MAIN.DAT');
const ownMain = fs.existsSync(ownMainFile) ? archive(fs.readFileSync(ownMainFile), ownMainFile) : null;
if (!ownMain) warn(`${ownMainFile} not found: palettes and pictures were not compared with this game`);
const dgPicture = (entry) => { if (!dgMain.has(entry)) fail(`Deadly Games DAT\\MAIN.DAT has no entry ${entry}`); return pcx(dgMain.get(entry)); };
const ownPicture = (entry) => (ownMain && ownMain.has(entry) ? pcx(ownMain.get(entry)) : null);
const differing = (a, b) => { let n = 0; for (let c = 0; c < 256; c++) if (a[c * 3] !== b[c * 3] || a[c * 3 + 1] !== b[c * 3 + 1] || a[c * 3 + 2] !== b[c * 3 + 2]) n++; return n; };

// Pieces of Deadly Games' button sheet PANELS.PCX (320x300) that Micky's two screens draw. The
// rectangles are those of the game's piece table (DG.EXE loc_1072B2: x, y, width-1, height-1)
// for the pieces its button table (loc_1065E4) names for buttons 0x30-0x33 (bid panel) and
// 0x12, 0x13, 0xB2-0xB4 (selling dialog). The sheet is drawn by loc_59D00, which skips colour 0.
const SHEET = 'PANELS.PCX';
const GRAPHICS = [
  { file: 'portrait.png', entry: '96', palette: 'portrait', use: 'portrait sheet of speaker 96: face 56x50 at (0,0), eye and mouth frames to the right of it, laid out as on a merc portrait sheet; used by the talking-head routines, copied without a see-through colour', seeThrough: false },
  { file: 'panel.png', entry: 'MICK.PCC', palette: 'map', use: 'the dealer panel, drawn at screen (52,37) in Deadly Games: face top left (the game copies the 56x50 face to (8,7)), text box 140x81, CANCEL (6,97), left arrow (63,97), amount field, right arrow (134,97), OFFER (165,97)', seeThrough: false },
  { file: 'box.png', entry: 'MICKBOX.PCC', palette: 'map', use: 'the empty text box of the panel, copied over the box before each line', seeThrough: false },
  { file: 'haggle.png', entry: 'HAGBRUSH.PCC', palette: 'panels', use: 'selling dialog: loaded into the button sheet at (0,160). OFFER (0,0) and pressed (0,15), CANCEL (50,0) and pressed (50,15), each 50x15; shown at dialog (156,55) and (90,55)', seeThrough: true },
  { file: 'button-offer.png', entry: SHEET, rect: [88, 256, 44, 15], palette: 'panels', use: 'bid panel: OFFER button (button 0x31) at panel (165,97)', seeThrough: true },
  { file: 'button-offer-pressed.png', entry: SHEET, rect: [88, 271, 44, 15], palette: 'panels', use: 'bid panel: OFFER held down', seeThrough: true },
  { file: 'button-cancel.png', entry: SHEET, rect: [132, 256, 44, 15], palette: 'panels', use: 'bid panel: CANCEL button (button 0x30) at panel (6,97)', seeThrough: true },
  { file: 'button-cancel-pressed.png', entry: SHEET, rect: [132, 271, 44, 15], palette: 'panels', use: 'bid panel: CANCEL held down', seeThrough: true },
  { file: 'button-accept.png', entry: SHEET, rect: [88, 209, 50, 15], palette: 'panels', use: 'selling dialog: ACCEPT (button 0xB3), shown in place of OFFER at dialog (156,55) while the amount equals his offer', seeThrough: true },
  { file: 'button-accept-pressed.png', entry: SHEET, rect: [217, 206, 50, 15], palette: 'panels', use: 'selling dialog: ACCEPT held down', seeThrough: true },
  { file: 'arrow-button.png', entry: SHEET, rect: [240, 49, 20, 16], palette: 'panels', use: 'empty arrow button of the amount field (buttons 0x32, 0x33 at panel (63,97) and (134,97)); the arrow goes on top', seeThrough: true },
  { file: 'arrow-button-pressed.png', entry: SHEET, rect: [220, 49, 20, 16], palette: 'panels', use: 'empty arrow button held down', seeThrough: true },
  { file: 'arrow-left.png', entry: SHEET, rect: [192, 67, 14, 10], palette: 'panels', use: 'left arrow, drawn on the arrow button at (+4,+3) (table offset 4,2; the routine adds one row)', seeThrough: true },
  { file: 'arrow-right.png', entry: SHEET, rect: [206, 67, 12, 10], palette: 'panels', use: 'right arrow, drawn on the arrow button at (+3,+3) in the bid panel and (+4,+3) in the selling dialog', seeThrough: true },
  { file: 'amount-field.png', entry: SHEET, rect: [230, 77, 38, 16], palette: 'panels', use: 'selling dialog: amount field (piece 19), drawn at dialog (122,34) between the arrow buttons at (100,34) and (167,34)', seeThrough: true },
  { file: 'amount-field-end.png', entry: SHEET, rect: [240, 77, 28, 16], palette: 'panels', use: 'selling dialog: right part of the amount field (piece 123), drawn at dialog (137,34); together with piece 19 a field 43 wide', seeThrough: true },
  { file: 'disabled-dither.png', entry: SHEET, rect: [242, 2, 18, 16], palette: 'panels', use: 'pattern laid over a button that cannot be used yet (loc_31D80, the four panel buttons while he talks): repeated every 18 columns, colour 27 of the pattern is drawn as colour 112 of the screen, colour 0 is skipped', seeThrough: true },
  { file: 'button-micky.png', entry: SHEET, rect: [217, 176, 50, 15], palette: 'panels', use: 'preparation screen: the button that offers the item on the pointer to Micky (button 0x11 at screen (24,133), pieces 192 / 193)', seeThrough: true },
  { file: 'button-micky-pressed.png', entry: SHEET, rect: [217, 191, 50, 15], palette: 'panels', use: 'the same button held down', seeThrough: true },
  { file: 'haggle-arrows.png', entry: 'MYBRUSH.PCC', palette: 'brush', use: 'selling dialog: loaded into the button sheet at (220,49), where the two empty arrow buttons are: held down (0,0) and up (20,0), each 20x16; the arrows of the amount field at dialog (100,34) and (167,34)', seeThrough: true },
];
const palettes = {
  map: { from: 'MICK.PCC', own: 'MAP.PCC', what: 'map screen' },
  portrait: { from: '96', own: '0', what: 'merc portraits' },
  panels: { from: SHEET, own: 'PANELS.PCC', what: 'button sheet' },
  brush: { from: 'MYBRUSH.PCC', own: 'MYBRUSH.PCC', what: 'small arrow buttons (the picture is copied onto the button sheet and shown by colour number)' },
};
for (const p of Object.values(palettes)) {
  p.rgb = dgPicture(p.from).pal;
  const own = ownPicture(p.own);
  p.differing = own ? differing(p.rgb, own.pal) : null;
}
// The screen Micky's panel opens on in Deadly Games, and this game's map screen, show the colours of
// the 'map' palette; the button sheet carries its own, slightly different copy of the same colours.
const sheetVsScreen = (() => {
  const a = palettes.panels.rgb, b = palettes.map.rgb; let most = 0;
  const usedOnButtons = new Set();
  for (const g of GRAPHICS) if (g.palette === 'panels' && g.file !== 'disabled-dither.png') { const img = g.rect ? crop(dgPicture(g.entry), ...g.rect) : dgPicture(g.entry); for (const c of img.px) if (c) usedOnButtons.add(c); }
  for (const c of usedOnButtons) for (let k = 0; k < 3; k++) most = Math.max(most, Math.abs(a[c * 3 + k] - b[c * 3 + k]));
  return { colours: usedOnButtons.size, largestStep: most };
})();

const graphicsOut = [];
const pictures = new Map();
for (const g of GRAPHICS) {
  const whole = dgPicture(g.entry);
  const img = g.rect ? crop(whole, ...g.rect) : whole;
  if (differing(img.pal, palettes[g.palette].rgb)) fail(`${g.entry} does not carry the ${g.palette} palette`);
  const used = [...new Set(img.px)].sort((a, b) => a - b);
  const zero = used.includes(0);
  const colourKey = (c) => (img.pal[c * 3] << 16) | (img.pal[c * 3 + 1] << 8) | img.pal[c * 3 + 2];
  const distinct = new Set(used.map(colourKey)).size === used.length;
  // see-through: the game draws the picture with colour 0 skipped. Marked in the PNG only when
  // the picture has such pixels (elsewhere there is nothing to mark).
  const transparent = g.seeThrough && zero ? 0 : -1;
  const own = g.rect ? (ownPicture('PANELS.PCC') && g.rect[1] + g.rect[3] <= ownPicture('PANELS.PCC').h ? crop(ownPicture('PANELS.PCC'), ...g.rect) : null) : ownPicture(g.entry);
  const inOwnGame = !ownMain ? 'not compared' : !own ? 'no' : own.px.equals(img.px) && own.w === img.w ? (differing(own.pal, img.pal) ? 'same pixels at the same place, other palette' : 'yes, identical') : 'no';
  const content = pngIndexed(img, transparent);
  put(g.file, content);
  pictures.set(g.file, img);
  graphicsOut.push({
    file: g.file,
    source: { archive: 'DAT\\MAIN.DAT', entry: g.entry, ...(g.rect ? { rect: { x: g.rect[0], y: g.rect[1], width: g.rect[2], height: g.rect[3] } } : {}) },
    width: img.w, height: img.h, bytes: content.length,
    palette: g.palette,
    pixels: 'indexed PNG: pixel value = colour number of the game; PNG palette = the 256 colours stored in the source picture',
    drawnWithColour0Skipped: g.seeThrough,
    transparentIndex: transparent >= 0 ? transparent : null,
    hasColour0: zero,
    coloursUsed: used.length,
    usedColoursAllDifferent: distinct,
    inThisGame: inOwnGame,
    use: g.use,
  });
  console.log(`${g.file}  ${img.w}x${img.h}  <-  ${g.entry}${g.rect ? ` (${g.rect.join(',')})` : ''}: ${used.length} colours, ${transparent >= 0 ? 'colour 0 see-through' : zero ? 'colour 0 kept solid' : 'no colour 0'}; in this game: ${inOwnGame}`);
}
// Pictures his screens use that this game has unchanged, so they are not copied.
const shared = [];
for (const [entry, use] of [['MYBRUSH.PCC', 'selling dialog: loaded into the button sheet at (220,49), i.e. the two arrow buttons (pressed, normal) in the dialog\'s colours'], ['PANEL_B.PCC', 'selling dialog background (message panel, 216x80)'], ['PANEL_P.PCC', 'selling dialog background (message panel, 216x80), other variant']]) {
  const a = dgMain.has(entry) ? pcx(dgMain.get(entry)) : null, b = ownPicture(entry);
  const same = a && b && a.w === b.w && a.h === b.h && a.px.equals(b.px) && !differing(a.pal, b.pal);
  shared.push({ entry, use, identicalInThisGame: ownMain ? !!same : 'not compared' });
  if (ownMain && !same) warn(`${entry} differs from this game's or is missing there; it is not copied by this tool`);
}
const portraitMatches = ownMain ? Array.from({ length: 67 }, (_, i) => ownPicture(String(i))).filter(p => p && !differing(p.pal, palettes.portrait.rgb)).length : null;
const graphicsJson = {
  about: 'Pictures of Micky the arms dealer, copied from Jagged Alliance: Deadly Games by editor/tools/extract-dg-micky.mjs. Every PNG is indexed: a pixel value is the colour number the game uses, and the PNG palette repeats the 256 colours stored in the source picture. If a PNG is saved as true colour, map each pixel back to the colour number of the same RGB value in its palette below (usedColoursAllDifferent says whether that is unambiguous).',
  transparency: 'transparentIndex 0 = colour 0 is see-through (the game draws pieces of the button sheet with colour 0 skipped, DG.EXE loc_59D00). It is set only where the picture has such pixels. Portrait, panel and text box are copied whole (loc_5A584) and have no colour 0 except the unused black corners of the portrait sheet, which stay solid.',
  palettes: Object.fromEntries(Object.entries(palettes).map(([name, p]) => [name, {
    what: p.what,
    from: `Deadly Games DAT\\MAIN.DAT entry ${p.from}`,
    comparedWith: `this game's DAT\\MAIN.DAT entry ${p.own}`,
    differingEntries: p.differing,
    ...(name === 'portrait' ? { thisGamesPortraitsWithTheSamePalette: portraitMatches === null ? 'not compared' : `${portraitMatches} of entries 0-66` } : {}),
    ...(name === 'panels' ? { note: `The button sheet is shown with the palette of the screen it is drawn on, colour number for colour number; its own stored palette is a slightly different copy of the same colours. For the ${sheetVsScreen.colours} colours the button pictures use, the stored value differs from the map palette by at most ${sheetVsScreen.largestStep} of 255 per channel. Draw these pictures by colour number, not by RGB.` } : {}),
    rgb: p.rgb.toString('hex'),
  }])),
  pictures: graphicsOut,
  alreadyInThisGame: shared,
  notFound: ['a small face (28x29) of Micky: Deadly Games has none; FACES.PCX has 77 cells, for speakers 0-76, and Micky is speaker 96'],
};
put('graphics.json', Buffer.from(JSON.stringify(graphicsJson, null, 2) + '\n'));

// ---- text --------------------------------------------------------------------------------------
// What each line is for: the table in docs\deadly-games-micky.md (2.5). "by wording" marks detail
// that was read from the sentence, not from the code.
function lineUse(n) {
  const within = (a, b) => n >= a && n <= b;
  if (within(0, 4)) return 'first meeting (one at random)';
  if (within(5, 28)) {
    const met = ['met fewer than 3 times', 'met fewer than 8 times', 'met 8 times or more'][Math.floor((n - 5) / 8)];
    const deals = ['never bought', 'got bargains', 'fair deals', 'overpaid'][Math.floor(((n - 5) % 8) / 2)];
    return `greeting on a later visit: ${met}; ${deals}`;
  }
  if (within(29, 33)) return 'greeting after a lost mission';
  if (within(34, 51)) return `size of the lot: size ${Math.floor((n - 34) / 6) + 1} of 3 (small to large), premium level ${Math.floor(((n - 34) % 6) / 2) + 1} of 3`;
  if (within(52, 66)) return `claimed condition: class ${5 - Math.floor((n - 52) / 3)} of 5 (5 = mint)`;
  if (within(67, 71)) return 'asking price for the lot ($AMOUNT$)';
  if (within(72, 76)) return 'reaction to the bid: no bid';
  if (within(77, 79)) return 'reaction to the bid: insulting, refused at once';
  if (within(80, 82)) return 'reaction to the bid: below the asking price';
  if (within(83, 85)) return 'reaction to the bid: exactly the asking price';
  if (within(86, 88)) return 'reaction to the bid: up to 125 % of the asking price';
  if (within(89, 91)) return 'reaction to the bid: above 125 % of the asking price';
  if (within(92, 97)) return 'sold (chosen by how the bid compared)';
  if (within(98, 99) || within(168, 172)) return 'bid refused';
  if (within(100, 102) || within(121, 125)) return 'another round: the rival\'s leading bid ($AMOUNTBID$)';
  if (within(126, 130)) return 'another round: new minimum ($AMOUNT$)';
  if (within(131, 140)) return 'another round: the player drops out';
  if (within(141, 150)) return 'another round: the player stays in';
  if (within(103, 108)) return 'closing remark after a sale: he also buys';
  if (within(152, 156)) return 'closing remark after a sale';
  const selling = (detail) => `selling to Micky: ${detail}`;
  if (n === 151) return selling('said first when the same item is offered again (costs patience)');
  if (n === 205) return selling('final offer, 10 % off because the gun is jammed ($BUYAMOUNT$)');
  if (within(109, 114)) return selling('his offer ($BUYAMOUNT$) (by wording)');
  if (within(115, 116)) return selling('refuses the item (by wording)');
  if (within(117, 118)) return selling('refuses an item with something attached: one piece at a time (by wording)');
  if (within(119, 120)) return selling('refuses a vest with filled pockets (by wording)');
  if (within(157, 162)) return selling('remark after buying the item (by wording)');
  if (within(163, 164)) return selling('goodbye (by wording)');
  if (within(165, 167)) return selling('the player turns his offer down (by wording)');
  if (within(173, 177)) return selling('no demand for the item this mission (by wording)');
  if (within(178, 182)) return selling('the player asks far too much (by wording)');
  if (within(183, 187)) return selling('raised offer ($BUYAMOUNT$) (by wording)');
  if (within(188, 192)) return selling('accepts the player\'s price (by wording)');
  if (n === 193) return selling('refuses a broken item (by wording)');
  if (n === 194) return selling('refuses the item (by wording)');
  if (within(195, 199)) return selling('out of patience, walks away (by wording)');
  if (within(200, 204)) return selling('final offer ($BUYAMOUNT$) (by wording)');
  if (within(206, 210)) return selling('the player asks too much, asks him to be reasonable (by wording)');
  return 'not known';
}
const text = fs.readFileSync(need(path.join(dgDir, 'EDT', 'MICKY.EDT')));
if (text.length !== LINES * TEXT_RECORD) warn(`EDT\\MICKY.EDT has ${text.length} bytes, expected ${LINES * TEXT_RECORD}`);
const lines = [];
for (let i = 0; i < Math.floor(text.length / TEXT_RECORD); i++) lines.push({ id: i, text: edt(text.subarray(i * TEXT_RECORD, (i + 1) * TEXT_RECORD)), use: lineUse(i) });
const empty = lines.filter(l => !l.text.trim()).map(l => l.id);
if (empty.length) warn(`lines without text: ${empty.join(', ')}`);
const xml = replaceVoicePackage(voiceTable(voiceDir), 'MickySubtitles',
  lines.map(row => ({ id: voiceKey('micky', row.id), text: row.text, note: row.use })));
put('stringtable.xml', Buffer.from(xml, 'utf8'), voiceDir);
console.log(`stringtable.xml: ${lines.length} lines of text`);

// ---- sound -------------------------------------------------------------------------------------
const sounds = [];
let samples = 0, sourceBytes = 0;
function putSound(folder, name, entryName, data, from) {
  let pcm = data, rate = RATE, kind = '.8, bare 8-bit unsigned mono';
  if (/\.VOC$/.test(entryName)) { const v = voc(data, `${from} ${entryName}`); pcm = v.pcm; rate = v.rate; kind = 'Creative Voice file, decoded'; }
  put(`${folder}/${name}.wav`, wav(pcm, rate), voiceDir);
  samples += pcm.length; sourceBytes += data.length;
  sounds.push({ file: `${folder}/${name}.wav`, source: from, entry: entryName, sourceBytes: data.length, format: kind, rate, samples: pcm.length, seconds: +(pcm.length / rate).toFixed(2) });
}
// spoken lines: on the disc only
const image = need(path.join(dgDir, 'jadg.gog'));
const lineArchives = ['96A', '96B', '96C'];
const disc = isoFiles(image, 'MIC', lineArchives);
const spoken = new Map();   // line -> [name]
for (const name of lineArchives) {
  if (!disc.has(name)) fail(`${image} has no \\MIC\\${name}`);
  for (const [entry, data] of archive(disc.get(name), `\\MIC\\${name}`)) {
    const m = /^MIC(\d+)([A-Z]?)\.(8|VOC)$/.exec(entry);
    if (!m) { warn(`\\MIC\\${name}: entry ${entry} is not a line of Micky; left out`); continue; }
    const id = +m[1], out = m[1] + m[2];
    if (spoken.has(id) && spoken.get(id).includes(out)) { warn(`\\MIC\\${name}: line ${out} is there twice; the first is kept`); continue; }
    putSound('speech', out, entry, data, `jadg.gog \\MIC\\${name}`);
    if (!spoken.has(id)) spoken.set(id, []);
    spoken.get(id).push(out);
  }
}
const silent = lines.filter(l => !spoken.has(l.id)).map(l => l.id);
const noText = [...spoken.keys()].filter(id => id >= lines.length).sort((a, b) => a - b);
const halves = [...spoken].filter(([, names]) => names.some(n => /[A-Z]$/.test(n))).sort((a, b) => a[0] - b[0]);
if (silent.length) warn(`lines without a recording: ${silent.join(', ')}`);
if (noText.length) warn(`recordings without a line of text: ${noText.join(', ')}`);
// a line with an amount needs the part before it (A); the part after it (B) only when words follow
for (const l of lines) {
  const m = /\$(AMOUNT|AMOUNTBID|BUYAMOUNT)\$/.exec(l.text), names = spoken.get(l.id) || [];
  if (!m) { if (names.some(n => /[A-Z]$/.test(n))) warn(`line ${l.id} has no amount but is recorded in parts (${names.join(', ')})`); continue; }
  const before = /[A-Za-z]/.test(l.text.slice(0, m.index)), after = /[A-Za-z]/.test(l.text.slice(m.index + m[0].length));
  const wanted = [before && `${l.id}A`, after && `${l.id}B`].filter(Boolean), extra = names.filter(n => !wanted.includes(n)), missing = wanted.filter(n => !names.includes(n));
  if (missing.length || extra.length) warn(`line ${l.id} (amount ${before ? 'after words' : 'first'}${after ? ', words follow' : ''}): recorded as ${names.join(', ') || 'nothing'}${missing.length ? `; missing ${missing.join(', ')}` : ''}`);
}
const spokenFiles = sounds.length;
console.log(`speech: ${spokenFiles} recordings for ${spoken.size} lines (${halves.length} lines in parts: ${halves.map(([, n]) => n.join('+')).join(' ')})`);
// spoken amounts: installed
for (const name of ['96M1', '96M2']) {
  const from = `MIC\\${name}`;
  for (const [entry, data] of archive(fs.readFileSync(need(path.join(dgDir, 'MIC', name))), from)) {
    const m = /^([A-Z0-9]+)\.(8|VOC)$/.exec(entry);
    if (!m) { warn(`${from}: entry ${entry} left out`); continue; }
    putSound('amounts', m[1].toLowerCase(), entry, data, from);
  }
}
console.log(`amounts: ${sounds.length - spokenFiles} recordings (${sounds.slice(spokenFiles).map(s => path.basename(s.file, '.wav')).join(' ')})`);
const soundsJson = '{\n'
  + `  "about": ${JSON.stringify('Micky\'s recordings, copied from Deadly Games by editor/tools/extract-dg-micky.mjs: WAV, 8-bit unsigned mono. speech/<line>.wav is the whole line; <line>A is the part before the amount, <line>B the part after it; the amount is spoken from amounts/ (number, then "dollars"; "and" between the thousands and the rest).')},\n`
  + `  "totals": ${JSON.stringify({ files: sounds.length, samples, sourceBytes, seconds: Math.round(sounds.reduce((t, s) => t + s.samples / s.rate, 0)) })},\n`
  + `  "linesWithoutRecording": ${JSON.stringify(silent)},\n`
  + '  "sounds": [\n' + sounds.map(s => '    ' + JSON.stringify(s)).join(',\n') + '\n  ]\n}\n';
put('sounds.json', Buffer.from(soundsJson, 'utf8'), voiceDir);

console.log(`${listOnly ? 'Would write' : 'Wrote'} ${files} files (${bytes} bytes, ${(bytes / 1048576).toFixed(1)} MB) ${listOnly ? 'to' : 'in'} ${outDir}`);
console.log(`Sound: ${sounds.length} recordings, ${samples} samples from ${sourceBytes} source bytes`);
for (const [name, p] of Object.entries(palettes)) console.log(`Palette ${name} (${p.from}) against this game's ${p.own}: ${p.differing === null ? 'not compared' : p.differing === 0 ? 'all 256 colours equal' : `${p.differing} colours differ`}`);
if (warnings.length) console.log(`${warnings.length} warning(s), see above`);
