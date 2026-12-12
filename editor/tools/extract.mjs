// Reads Jagged Alliance 1 game files and writes editor/app/data/game-data.js for the editor page.
// The game files are only ever opened for reading.
//
//   node tools/extract.mjs [--install <dir>] [--disc <dir>] [--data <dir>] [--dg <dir>]
//
// install: the installed game (JA.EXE, EDT\, DAT\).   Default: %JA_INSTALL% or D:\Games\Jagged Alliance
// disc:    the extracted game disc (DAT\INV.DAT).     Default: %JA_CD_ROOT% or ..\temp\disc
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';
import assetFormat from './asset-format.cjs';
import metavira from '../desktop/metavira.cjs';
import maps from '../desktop/maps.cjs';
import { writeFaceData } from './extract-faces.mjs';

const { archive, pcx, pngUrl } = assetFormat;

const here = path.dirname(fileURLToPath(import.meta.url));
const editorDir = path.resolve(here, '..');
new Function(fs.readFileSync(path.join(editorDir, 'app', 'data-format.js'), 'utf8'))();
const J = globalThis.JADATA;
const args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const install = path.resolve(arg('--install', process.env.JA_INSTALL || 'D:/Games/Jagged Alliance'));
const disc = path.resolve(arg('--disc', process.env.JA_CD_ROOT || path.join(editorDir, '../temp/disc')));

// Offsets below are for this exact executable (English GOG release, version 1.13).
// overlay: where the editor saves changed copies and where our Windows build looks first.
const overlay = path.resolve(arg('--overlay', process.env.JA_WRITE_ROOT || path.join(editorDir, '../temp/runtime-saves')));
// dg: an installed Jagged Alliance: Deadly Games, read as a second, read-only source.
const dgDir = path.resolve(arg('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG'));
// data: the editable data files the game reads and the editor saves (mercs.json, items.json,
//       recipes.json, portraits\, pictures\). Default: %JA_DATA_DIR% or ..\game\data
const dataDir = path.resolve(arg('--data', process.env.JA_DATA_DIR || path.join(editorDir, '../game/data')));
const KNOWN_EXE = '93c51ff785d228c31837cd8048319a9a7e01e13e7cb06af62c0be61476559fe6';
const EXE = { itemTable: 0xdbe9e, itemRecord: 12, weaponTable: 0xdbcdb, weaponRecord: 6, weaponCount: 16, comboTable: 0xdbb4e, comboCount: 82, comboCapacity: 128 };
const SHADOW_INDEX = 23; // item pictures use this bright cyan entry where the game draws their shadow
const ITEM_SLOTS = 256, FIRST_ADDED_ITEM = 136; // item numbers are one byte; 136 and up are added items
const MERC_SLOTS = J.SIZES.mercSlots, FIRST_ADDED = J.SIZES.firstAddedMerc;
const pad = (buf, size) => (buf.length >= size ? buf : Buffer.concat([buf, Buffer.alloc(size - buf.length)]));
const MERC_RECORD = 90, ITEM_TEXT_RECORD = 270, ITEM_NAME_BYTES = 30, BIO_RECORD = 320;

const warnings = [];
const readOptional = (file, what) => {
  try { return fs.readFileSync(file); } catch { warnings.push(`${what} not found: ${file}`); return null; }
};

// ---- formats -------------------------------------------------------------------------------
function crop(img, x0, y0, w, h) {
  const px = Buffer.alloc(w * h);
  for (let y = 0; y < h; y++) img.px.copy(px, y * w, (y0 + y) * img.w + x0, (y0 + y) * img.w + x0 + w);
  return px;
}
// PNG file -> { w, h, rgba }. Handles 8-bit grey, RGB, palette, grey+alpha and RGBA, not interlaced.
function pngRead(file) {
  const b = fs.readFileSync(file);
  let p = 8, w = 0, h = 0, type = 0, depth = 8, interlace = 0, pal = null, trns = null; const idat = [];
  while (p < b.length) {
    const len = b.readUInt32BE(p), tag = b.toString('latin1', p + 4, p + 8), body = b.subarray(p + 8, p + 8 + len);
    if (tag === 'IHDR') { w = body.readUInt32BE(0); h = body.readUInt32BE(4); depth = body[8]; type = body[9]; interlace = body[12]; }
    else if (tag === 'PLTE') pal = body; else if (tag === 'tRNS') trns = body; else if (tag === 'IDAT') idat.push(body);
    p += 12 + len;
  }
  if (depth !== 8 || interlace) throw new Error('only 8-bit, non-interlaced PNG files are read');
  const bpp = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[type], stride = w * bpp, raw = zlib.inflateSync(Buffer.concat(idat)), px = Buffer.alloc(stride * h);
  for (let y = 0; y < h; y++) {
    const filter = raw[y * (stride + 1)];
    for (let i = 0; i < stride; i++) {
      const v = raw[y * (stride + 1) + 1 + i], left = i >= bpp ? px[y * stride + i - bpp] : 0, up = y ? px[(y - 1) * stride + i] : 0, ul = y && i >= bpp ? px[(y - 1) * stride + i - bpp] : 0;
      let pred = 0;
      if (filter === 1) pred = left; else if (filter === 2) pred = up; else if (filter === 3) pred = (left + up) >> 1;
      else if (filter === 4) { const q = left + up - ul, pa = Math.abs(q - left), pb = Math.abs(q - up), pc = Math.abs(q - ul); pred = pa <= pb && pa <= pc ? left : pb <= pc ? up : ul; }
      px[y * stride + i] = (v + pred) & 255;
    }
  }
  const rgba = Buffer.alloc(w * h * 4);
  for (let i = 0; i < w * h; i++) {
    const s = i * bpp, t = i * 4;
    if (type === 6) px.copy(rgba, t, s, s + 4);
    else if (type === 2) { px.copy(rgba, t, s, s + 3); rgba[t + 3] = 255; }
    else if (type === 3) { const c = px[s]; rgba[t] = pal[c * 3]; rgba[t + 1] = pal[c * 3 + 1]; rgba[t + 2] = pal[c * 3 + 2]; rgba[t + 3] = trns && c < trns.length ? trns[c] : 255; }
    else { rgba[t] = rgba[t + 1] = rgba[t + 2] = px[s]; rgba[t + 3] = type === 4 ? px[s + 1] : 255; }
  }
  return { w, h, rgba };
}
// RGBA -> colour numbers: the nearest of the allowed palette entries. With alphaRules, see-through
// pixels become colour 0 and half see-through ones the shadow colour, as the game host does.
function toPalette(img, pal, allowed, alphaRules) {
  const out = Buffer.alloc(img.w * img.h), cache = new Map();
  for (let i = 0; i < img.w * img.h; i++) {
    const r = img.rgba[i * 4], g = img.rgba[i * 4 + 1], b = img.rgba[i * 4 + 2], a = img.rgba[i * 4 + 3];
    if (alphaRules && a < 64) { out[i] = 0; continue; }
    if (alphaRules && a < 200) { out[i] = SHADOW_INDEX; continue; }
    const key = (r << 16) | (g << 8) | b;
    let best = cache.get(key);
    if (best === undefined) { let dist = Infinity; for (const c of allowed) { const d = (pal[c * 3] - r) ** 2 + (pal[c * 3 + 1] - g) ** 2 + (pal[c * 3 + 2] - b) ** 2; if (d < dist) { dist = d; best = c; } } cache.set(key, best); }
    out[i] = best;
  }
  return out;
}
function pcxWrite(px, w, h, header, pal) {
  const out = [...header];
  for (let y = 0; y < h; y++) for (let i = 0; i < w;) {
    const v = px[y * w + i]; let n = 1;
    while (i + n < w && n < 63 && px[y * w + i + n] === v) n++;
    if (n > 1 || (v & 192) === 192) out.push(192 | n, v); else out.push(v);
    i += n;
  }
  out.push(12, ...pal);
  return Buffer.from(out);
}
const plain = (b) => { const end = b.indexOf(0); return b.toString('latin1', 0, end < 0 ? b.length : end); };
// .EDT text: every character is stored +1 (spaces are not), ends at a zero byte, rest of the record is filler.
const edt = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s; };
const bytes = (b) => Array.from(b);

// ---- read ----------------------------------------------------------------------------------
const data = { generated: new Date().toISOString(), install, disc, overlay, warnings, files: {}, originalFiles: {}, tablePatches: [], sprites: [], mercs: [], items: [], recipes: [], exeKnown: false };

const profiles = readOptional(path.join(install, 'EDT/NEWPROF.EDT'), 'Merc profiles');
const bios = readOptional(path.join(install, 'EDT/BIOQUOTE.EDT'), 'Merc biographies');
const itemText = readOptional(path.join(install, 'EDT/INVQUOTE.EDT'), 'Item texts');
const exe = readOptional(path.join(install, 'JA.EXE'), 'Game executable');
const mainDat = readOptional(path.join(install, 'DAT/MAIN.DAT'), 'Portrait archive');
const invDat = readOptional(path.join(disc, 'DAT/INV.DAT'), 'Item pictures (game disc)');

// Keep dialogue reference data in the generated editor data alongside biographies.
data.quotes = [];
for (const [prefix, label, perMerc] of [
  ['AIM', 'A.I.M.', 14], ['DAY', 'In the field', 33], ['PST', 'After the day', 15],
  ['INT', 'Introduction'], ['JAC', 'Jack'], ['BRE', 'Brenda'], ['SAN', 'Santino'],
  ['NAT', 'Islanders'], ['QST', 'Quest dialogue'], ['SIG', 'Signs'], ['WAL', 'Wall messages'],
]) {
  const file = path.join(install, 'EDT', prefix + 'QUOTE.EDT');
  if (!fs.existsSync(file)) continue;
  const buf = fs.readFileSync(file);
  const lines = Array.from({ length: Math.floor(buf.length / 200) }, (_, index) => edt(buf.subarray(index * 200, (index + 1) * 200)).trim());
  data.quotes.push({ label, perMerc, lines });
}

// The three text files go to the page whole: once as installed, once as the game currently
// loads them (the saved copy in the overlay folder when there is one).
for (const [name, buf] of [['EDT/NEWPROF.EDT', profiles], ['EDT/BIOQUOTE.EDT', bios], ['EDT/INVQUOTE.EDT', itemText]]) {
  if (!buf) continue;
  const size = name === 'EDT/NEWPROF.EDT' ? MERC_SLOTS * MERC_RECORD : name === 'EDT/BIOQUOTE.EDT' ? MERC_SLOTS * BIO_RECORD : ITEM_SLOTS * ITEM_TEXT_RECORD;
  data.originalFiles[name] = pad(buf, size).toString('base64');
  const saved = path.join(overlay, name);
  const cur = fs.existsSync(saved) ? fs.readFileSync(saved) : null;
  data.files[name] = cur && cur.length >= buf.length ? pad(cur, size).toString('base64') : data.originalFiles[name];
}
try {
  const saved = JSON.parse(fs.readFileSync(path.join(overlay, 'ja-tables.json'), 'utf8'));
  if (saved.exe === KNOWN_EXE && Array.isArray(saved.patches)) data.tablePatches = saved.patches;
  if (saved.added) data.addedItems = saved.added;
} catch { /* no saved table changes */ }
const main = mainDat ? archive(mainDat) : new Map();
// Portraits and small faces of added mercs live in the saved copies (overlay): MAIN.DAT entries
// "67".. and ja-faces.bin (28x29 cells in rows of 11, 320 wide, starting with merc 67).
const savedMain = fs.existsSync(path.join(overlay, 'DAT/MAIN.DAT')) ? archive(fs.readFileSync(path.join(overlay, 'DAT/MAIN.DAT'))) : new Map();
const savedFaces = fs.existsSync(path.join(overlay, 'ja-faces.bin')) ? fs.readFileSync(path.join(overlay, 'ja-faces.bin')) : null;
const cell = (px, width, index, cols = 11) => { const out = Buffer.alloc(28 * 29), x0 = (index % cols) * 28, y0 = Math.floor(index / cols) * 29; for (let y = 0; y < 29; y++) px.copy(out, y * 28, (y0 + y) * width + x0, (y0 + y) * width + x0 + 28); return out; };
data.added = {};
data.firstAdded = FIRST_ADDED; data.mercSlots = MERC_SLOTS;
if (mainDat) data.mainDat = mainDat.toString('base64');
if (main.has('0')) { const p = main.get('0'); data.portraitHeader = p.subarray(0, 128).toString('base64'); data.portraitPalette = p.subarray(p.length - 768).toString('base64'); }
if (main.has('FACES.PCX')) {
  const sheet = pcx(main.get('FACES.PCX'));
  data.facePalette = Buffer.from(sheet.pal).toString('base64');
  const used = new Set(); for (let i = 0; i < 66; i++) for (const c of cell(sheet.px, sheet.w, i)) used.add(c);
  data.faceColours = [...used].sort((a, b) => a - b);
}
{ const used = new Set(); for (let i = 0; i < 60; i++) if (main.has(String(i))) for (const c of crop(pcx(main.get(String(i))), 0, 0, 56, 50)) used.add(c); data.portraitColours = [...used].sort((a, b) => a - b); }
if (profiles) {
  const all = pad(profiles, MERC_SLOTS * MERC_RECORD);
  for (let i = 0; i < MERC_SLOTS; i++) {
    if (i >= 64 && i < FIRST_ADDED) continue;
    if (i >= J.SIZES.legacyMercSlots && !J.mercPackSlot(i)) continue;
    const rec = all.subarray(i * MERC_RECORD, (i + 1) * MERC_RECORD);
    const merc = { id: i, raw: bytes(rec), bio: '', portrait: null };
    if (i === J.SIZES.customMercId) { data.mercs.push(merc); continue; }
    if (bios && (i + 1) * BIO_RECORD <= bios.length) merc.bio = edt(bios.subarray(i * BIO_RECORD, (i + 1) * BIO_RECORD));
    const art = i < J.SIZES.legacyMercSlots && (main.get(String(i)) || savedMain.get(String(i)));
    if (art) { const img = pcx(art); if (img.w >= 56 && img.h >= 50) merc.portrait = pngUrl(crop(img, 0, 0, 56, 50), 56, 50, img.pal); }
    if (i >= FIRST_ADDED && i < J.SIZES.legacyMercSlots && savedMain.has(String(i))) {
      const k = i - FIRST_ADDED, small = savedFaces && savedFaces.length >= 320 * 87 ? cell(savedFaces, 320, k) : Buffer.alloc(28 * 29);
      data.added[i] = { pcx: savedMain.get(String(i)).toString('base64'), small: small.toString('base64') };
    }
    data.mercs.push(merc);
  }
}

if (exe) {
  data.exeKnown = crypto.createHash('sha256').update(exe).digest('hex') === KNOWN_EXE;
  if (!data.exeKnown) warnings.push('JA.EXE is not the version this editor knows (English GOG 1.13). Item statistics, weapon data and pictures that depend on it are left out.');
}
const sprites = [];
if (invDat) { // u32 count, count u32 offsets, then raw 8-bit pictures 16 pixels tall
  const count = invDat.readUInt32LE(0), base = 4 + count * 4;
  const pal = main.has('PANELS.PCC') ? pcx(main.get('PANELS.PCC')).pal : null;
  if (!pal) warnings.push('PANELS.PCC palette not found; item pictures left out.');
  for (let i = 0; pal && i < count; i++) {
    const start = base + invDat.readUInt32LE(4 + i * 4), end = i + 1 < count ? base + invDat.readUInt32LE(8 + i * 4) : invDat.length;
    const w = (end - start) / 16;
    sprites.push(Number.isInteger(w) && w > 0 && w <= 64 ? { url: pngUrl(invDat.subarray(start, end), w, 16, pal, 0, SHADOW_INDEX), w } : null);
  }
}
if (itemText) {
  const allText = pad(itemText, ITEM_SLOTS * ITEM_TEXT_RECORD);
  for (let i = 0; i < ITEM_SLOTS; i++) {
    const rec = allText.subarray(i * ITEM_TEXT_RECORD, (i + 1) * ITEM_TEXT_RECORD);
    const item = { id: i, name: edt(rec.subarray(0, ITEM_NAME_BYTES)), description: edt(rec.subarray(ITEM_NAME_BYTES)).trim(), raw: null, weapon: null, picture: null };
    if (exe && data.exeKnown && i < FIRST_ADDED_ITEM) {
      const o = EXE.itemTable + i * EXE.itemRecord;
      item.raw = bytes(exe.subarray(o, o + EXE.itemRecord));
      if (i >= 1 && i <= EXE.weaponCount) { const w = EXE.weaponTable + (i - 1) * EXE.weaponRecord; item.weapon = bytes(exe.subarray(w, w + EXE.weaponRecord)); }
    }
    data.items.push(item);
  }
}
if (exe && data.exeKnown) {
  // 82 recipes are in the executable; our game build has room for 128 (patch-recipes.ps1), the rest start empty.
  for (let i = 0; i < EXE.comboCapacity; i++) data.recipes.push({ id: i, raw: i < EXE.comboCount ? bytes(exe.subarray(EXE.comboTable + i * 4, EXE.comboTable + i * 4 + 4)) : [0, 0, 0, 0] });
}
data.sprites = sprites;
data.firstAddedItem = FIRST_ADDED_ITEM;
// Pictures of added items (picture numbers 118 and up): ja-item-pictures.bin in the overlay.
data.addedPics = {};
data.firstAddedPicture = 118;
if (main.has('PANELS.PCC')) data.itemPalette = Buffer.from(pcx(main.get('PANELS.PCC')).pal).toString('base64');
try {
  const f = fs.readFileSync(path.join(overlay, 'ja-item-pictures.bin'));
  for (let i = 0, at = 1; i < f[0] && at + 3 <= f.length; i++) { const n = f[at], w = f[at + 1], icon = f[at + 2]; data.addedPics[n] = { w, icon, px: f.subarray(at + 3, at + 3 + w * 16).toString('base64') }; at += 3 + w * 16; }
} catch { /* none saved */ }
if (!data.addedItems) data.addedItems = { items: [], weapons: [], like: [] };

// ---- game\data: what was saved --------------------------------------------------------------
// The page keeps the game's current data as: the three text files, a list of changed table bytes
// ([offset in JA.EXE, value]; recipe places 82 and up continue past the original list), the
// records of added items, and the pictures of added mercs and items. All of it is rebuilt here
// from the data files; without them it is the original game.
data.dataDir = dataDir;
data.files = { ...data.originalFiles };
data.tablePatches = [];
data.addedItems = { items: [], weapons: [], like: [], extra: [] };
data.added = {};
data.addedPics = {};
// Own recordings of added mercs: voices\<merc>\aim|day|pst|battle|names (see host-mods-voices.c) and
// the talking face portraits\<merc>-talk.png. A line or sound found here is his own in the game; the
// "speaks as" merc only fills in what is missing.
data.ownVoices = {};
for (const merc of data.mercs) {
  if (merc.id < FIRST_ADDED) continue;
  const dir = path.join(dataDir, 'voices', String(merc.id)), own = {};
  for (const kind of ['aim', 'day', 'pst', 'battle', 'names']) {
    const sub = path.join(dir, kind);
    if (!fs.existsSync(sub)) continue;
    const wavs = fs.readdirSync(sub).filter((n) => /\.wav$/i.test(n));
    const count = kind === 'battle' || kind === 'names' ? wavs.length : new Set(wavs.map((n) => parseInt(n, 10)).filter((n) => n >= 0)).size;
    if (count) own[kind] = count;
  }
  if (fs.existsSync(path.join(dataDir, 'portraits', merc.id + '-talk.png'))) own.face = true;
  if (Object.keys(own).length) data.ownVoices[merc.id] = own;
}
const readJson = (name) => {
  const file = path.join(dataDir, name);
  if (!fs.existsSync(file)) return null;
  try { return JSON.parse(fs.readFileSync(file, 'utf8')); } catch (err) { warnings.push(`${name} could not be read and was ignored: ${err.message}`); return null; }
};
const mercsJson = readJson('mercs.json'), itemsJson = readJson('items.json'), recipesJson = readJson('recipes.json');
const stringtableFile = path.join(dataDir, 'stringtable.xml');
data.stringtable = fs.existsSync(stringtableFile) ? fs.readFileSync(stringtableFile, 'utf8') : '';
data.stringtableRefs = { mercs: {}, items: {} };
const english = J.stringtableValues(data.stringtable);
function resolveContentText(kind, id, field, text) {
  if (typeof text !== 'string' || !J.stringtableKey.test(text)) return text;
  (data.stringtableRefs[kind][id] ??= {})[field] = text;
  return english[text];
}
data.micky = J.mickyFromJson(readJson('micky.json'));
if (profiles && bios) {
  const prof = Buffer.from(data.originalFiles['EDT/NEWPROF.EDT'], 'base64'), bio = Buffer.from(data.originalFiles['EDT/BIOQUOTE.EDT'], 'base64');
  for (const o of mercsJson?.mercs || []) {
    if (!Number.isInteger(o.id) || o.id < 0 || o.id >= J.SIZES.legacyMercSlots) continue;
    const fields = { ...o };
    for (const field of ['shortName', 'name', 'biography'])
      fields[field] = resolveContentText('mercs', o.id, field, o[field]);
    const text = J.mercFromJson(fields, prof.subarray(o.id * MERC_RECORD, (o.id + 1) * MERC_RECORD));
    if (text !== undefined) J.encodeText(text, bio, o.id * BIO_RECORD, BIO_RECORD);
  }
  const packsDir = path.join(dataDir, 'mercs');
  const packs = fs.existsSync(packsDir) ? fs.readdirSync(packsDir, { withFileTypes: true })
    .filter(e => e.isDirectory() && J.mercPackKey.test(e.name))
    .map(e => ({ folder: e.name, record: readJson(`mercs/${e.name}/merc.json`) }))
    .filter(p => typeof p.record?.id === 'string' && J.mercPackKey.test(p.record.id)) : [];
  const keyCounts = new Map();
  for (const p of packs) keyCounts.set(p.record.id, (keyCounts.get(p.record.id) || 0) + 1);
  packs.sort((a, b) => a.record.id < b.record.id ? -1 : a.record.id > b.record.id ? 1 : 0);
  for (const p of packs) {
    if (keyCounts.get(p.record.id) > 1) { warnings.push(`Duplicate merc pack ID ${p.record.id}`); continue; }
    const shipped = J.shippedMercSlot(p.record.id);
    const merc = data.mercs.find(m => (shipped === null ? J.mercPackSlot(m.id) && m.id >= FIRST_ADDED + 9 : m.id === shipped) &&
      !prof[m.id * MERC_RECORD + 42]);
    if (!merc) { warnings.push(`No roster slot for ${p.record.id}`); continue; }
    const localXml = path.join(packsDir, p.folder, 'stringtable.xml');
    p.xml = fs.existsSync(localXml) ? fs.readFileSync(localXml, 'utf8') : '';
    const local = J.stringtableValues(p.xml);
    const fields = { ...p.record };
    for (const name of ['name', 'shortName', 'biography'])
      if (typeof fields[name] === 'string' && J.stringtableKey.test(fields[name])) fields[name] = local[fields[name]] ?? english[fields[name]];
    if (!fields.name || !fields.shortName || !Number(fields.health)) { warnings.push(`Invalid merc pack ${p.record.id}`); continue; }
    merc.pack = p;
    const row = prof.subarray(merc.id * MERC_RECORD, (merc.id + 1) * MERC_RECORD);
    for (const field of J.mercRelationFields) if (!Number.isInteger(fields[field])) fields[field] = 99;
    J.mercFromJson(fields, row);
    if (fields.biography !== undefined) J.encodeText(fields.biography, bio, merc.id * BIO_RECORD, BIO_RECORD);
    const voice = typeof p.record.voiceSet === 'string' && J.mercPackKey.test(p.record.voiceSet) ? path.join(dataDir, 'voices', 'mercs', p.record.voiceSet)
      : path.join(packsDir, p.folder, 'voices');
    const own = {};
    for (const kind of ['aim', 'day', 'pst', 'names', 'battle', 'rel']) {
      const cues = new Set();
      for (const dir of [path.join(voice, 'hd', kind), path.join(voice, kind)]) {
        if (!fs.existsSync(dir)) continue;
        for (const name of fs.readdirSync(dir)) {
          if (!/\.wav$/i.test(name)) continue;
          const cue = name.match(/^(\d+)([ab]?)(?=[ ._-])/i);
          cues.add(cue ? Number(cue[1]) + cue[2].toLowerCase() : name.toLowerCase());
        }
      }
      if (cues.size) own[kind] = cues.size;
    }
    if (fs.existsSync(path.join(packsDir, p.folder, 'portrait-talk.png'))) own.face = true;
    if (Object.keys(own).length) data.ownVoices[merc.id] = own;
  }
  for (const merc of data.mercs.filter(m => m.pack)) {
    const relations = {};
    for (const field of J.mercRelationFields) {
      const key = merc.pack.record[field];
      if (typeof key === 'string') relations[field] = data.mercs.find(m => m.pack?.record.id === key)?.id ?? 99;
    }
    J.mercFromJson(relations, prof.subarray(merc.id * MERC_RECORD, (merc.id + 1) * MERC_RECORD));
  }
  data.files['EDT/NEWPROF.EDT'] = prof.toString('base64'); data.files['EDT/BIOQUOTE.EDT'] = bio.toString('base64');
}
if (itemsJson && itemText) {
  const inv = Buffer.from(data.originalFiles['EDT/INVQUOTE.EDT'], 'base64');
  for (const o of itemsJson.items || []) {
    const id = o.id;
    if (!Number.isInteger(id) || id < 0 || id >= ITEM_SLOTS - 1) continue;
    const isAdded = id >= FIRST_ADDED_ITEM, tables = exe && data.exeKnown;
    const at = EXE.itemTable + id * EXE.itemRecord, wat = EXE.weaponTable + (id - 1) * EXE.weaponRecord;
    const raw = isAdded ? Buffer.alloc(EXE.itemRecord) : tables ? Buffer.from(exe.subarray(at, at + EXE.itemRecord)) : null;
    const weapon = isAdded ? Buffer.alloc(EXE.weaponRecord) : tables && id >= 1 && id <= EXE.weaponCount ? Buffer.from(exe.subarray(wat, wat + EXE.weaponRecord)) : null;
    const r = J.itemFromJson(o, raw, weapon);
    r.name = resolveContentText('items', id, 'name', r.name);
    r.description = resolveContentText('items', id, 'description', r.description);
    if (r.name !== undefined) J.encodeText(r.name, inv, id * ITEM_TEXT_RECORD, ITEM_NAME_BYTES);
    if (r.description !== undefined) J.encodeText(r.description, inv, id * ITEM_TEXT_RECORD + ITEM_NAME_BYTES, ITEM_TEXT_RECORD - ITEM_NAME_BYTES);
    if (r.extra.some((v, k) => v !== J.extraDefaults(id)[k])) data.addedItems.extra.push([id, ...r.extra]);
    if (isAdded) {
      data.addedItems.items.push([id, ...raw]); data.addedItems.like.push([id, Number.isInteger(r.like) ? r.like : 67, r.dg]);
      if (weapon[0]) data.addedItems.weapons.push([id, ...weapon]);
    } else {
      if (raw) raw.forEach((v, k) => { if (v !== exe[at + k]) data.tablePatches.push([at + k, v]); });
      if (weapon) weapon.forEach((v, k) => { if (v !== exe[wat + k]) data.tablePatches.push([wat + k, v]); });
    }
  }
  data.files['EDT/INVQUOTE.EDT'] = inv.toString('base64');
}
if (recipesJson && exe && data.exeKnown) { // the file defines the whole list
  const list = recipesJson.recipes || [];
  for (let i = 0; i < EXE.comboCapacity; i++) {
    const at = EXE.comboTable + i * 4, original = i < EXE.comboCount ? bytes(exe.subarray(at, at + 4)) : [0, 0, 0, 0], row = [0, 0, 0, 0];
    if (list[i]) J.recipeFromJson(list[i], row);
    row.forEach((v, k) => { if (v !== original[k]) data.tablePatches.push([at + k, v]); });
  }
}
data.tablePatches.sort((a, b) => a[0] - b[0]);
// Portraits and small faces of added mercs: portraits\<merc>.png (the 148x69 sheet, or just a
// 56x50 face) and portraits\<merc>-face.png (28x29; made from the face when missing).
const sheetFromFace = (face) => {
  const px = Buffer.alloc(148 * 69);
  const copy = (sx, sy, w, h, dx, dy) => { for (let y = 0; y < h; y++) face.copy(px, (dy + y) * 148 + dx, (sy + y) * 56 + sx, (sy + y) * 56 + sx + w); };
  copy(0, 0, 56, 50, 0, 0);
  for (let k = 0; k < 3; k++) { copy(5, 5, 44, 23, 56, k * 23); copy(3, 30, 48, 20, 100, k * 20); }
  return px;
};
const facePal = data.facePalette ? Buffer.from(data.facePalette, 'base64') : null, portPal = data.portraitPalette ? Buffer.from(data.portraitPalette, 'base64') : null;
for (const merc of data.mercs) {
  if (merc.id < FIRST_ADDED) continue;
  merc.portrait = null;
  const file = merc.pack ? path.join(dataDir, 'mercs', merc.pack.folder, 'portrait.png') : path.join(dataDir, 'portraits', merc.id + '.png');
  const face = merc.pack ? path.join(dataDir, 'mercs', merc.pack.folder, 'portrait-face.png') : path.join(dataDir, 'portraits', merc.id + '-face.png');
  if (!fs.existsSync(file) || !portPal || !facePal) continue;
  try {
    const img = pngRead(file);
    let sheet;
    if (img.w === 148 && img.h === 69) sheet = toPalette(img, portPal, data.portraitColours);
    else if (img.w === 56 && img.h === 50) sheet = sheetFromFace(toPalette(img, portPal, data.portraitColours));
    else throw new Error('a portrait must be 148x69 (sheet) or 56x50 (face)');
    let small;
    if (fs.existsSync(face)) { const f = pngRead(face); if (f.w !== 28 || f.h !== 29) throw new Error('a small face must be 28x29'); small = toPalette(f, facePal, data.faceColours); }
    else { const f = { w: 28, h: 29, rgba: Buffer.alloc(28 * 29 * 4) }; for (let y = 0; y < 29; y++) for (let xx = 0; xx < 28; xx++) img.rgba.copy(f.rgba, (y * 28 + xx) * 4, (Math.floor(y * 50 / 29) * img.w + xx * 2) * 4, (Math.floor(y * 50 / 29) * img.w + xx * 2) * 4 + 4); small = toPalette(f, facePal, data.faceColours); }
    data.added[merc.id] = { pcx: pcxWrite(sheet, 148, 69, Buffer.from(data.portraitHeader, 'base64'), portPal).toString('base64'), small: small.toString('base64') };
  } catch (err) { warnings.push(`Portrait of merc ${merc.id} was not read: ${err.message}`); }
}
// Pictures of added items: pictures\<number>.png, 16 high and 42, 30 or 16 wide.
const itemPal = data.itemPalette ? Buffer.from(data.itemPalette, 'base64') : null;
const solid = Array.from({ length: 255 }, (_, i) => i + 1).filter(c => c !== SHADOW_INDEX);
if (itemPal && fs.existsSync(path.join(dataDir, 'pictures'))) for (const name of fs.readdirSync(path.join(dataDir, 'pictures'))) {
  const m = /^(\d+)\.png$/.exec(name); if (!m) continue;
  try {
    const img = pngRead(path.join(dataDir, 'pictures', name));
    if (img.h !== 16 || ![42, 30, 16].includes(img.w)) throw new Error('an item picture must be 16 high and 42, 30 or 16 wide');
    data.addedPics[m[1]] = { w: img.w, icon: 0, px: toPalette(img, itemPal, solid, true).toString('base64') };
  } catch (err) { warnings.push(`Item picture ${m[1]} was not read: ${err.message}`); }
}

// ---- Deadly Games (read-only source) ---------------------------------------------------------
// PROF.EDT: 96 records of 144 bytes. 0x20 fee (32-bit), 0x24 short name, 0x2E full name,
// 0x4C sex, 0x4D colour, 0x4E body picture, 0x4F level, 0x50 health, agility, dexterity, wisdom,
// marksmanship, medical, mechanical, explosives, 0x6C three equipment kits of 12 item numbers.
// 88 skill trend, 89 quirk, 95 quits at deaths, 96 quits at turnover, 98 likes, 99 comes to hate,
// 100 refuses to join (merc numbers, 99 = nobody); found by comparing the 60 mercs both games share.
// DG.EXE (1.13): item table 126 x 16 bytes (the 12 bytes of the first game, then price and one
// more 16-bit value), weapon table 8 bytes per item from item 1.
const DG = { profRecord: 144, itemTable: 0x16c1be, itemRecord: 16, weaponTable: 0x16bb52, weaponRecord: 8, weaponCount: 125 };
if (fs.existsSync(path.join(dgDir, 'EDT/PROF.EDT'))) {
  const dg = { install: dgDir, mercs: [], items: [] };
  const prof = fs.readFileSync(path.join(dgDir, 'EDT/PROF.EDT'));
  const dgBio = readOptional(path.join(dgDir, 'EDT/BIO.EDT'), 'Deadly Games biographies');
  const dgText = readOptional(path.join(dgDir, 'EDT/INV.EDT'), 'Deadly Games item texts');
  const dgExe = readOptional(path.join(dgDir, 'DG.EXE'), 'Deadly Games executable');
  const dgMainDat = readOptional(path.join(dgDir, 'DAT/MAIN.DAT'), 'Deadly Games portrait archive');
  const dgInv = readOptional(path.join(dgDir, 'DAT/INV.DAT'), 'Deadly Games item pictures');
  const dgMain = dgMainDat ? archive(dgMainDat) : new Map();
  const dgFaces = dgMain.has('FACES.PCX') ? pcx(dgMain.get('FACES.PCX')) : null;
  const dgMorf = fs.existsSync(path.join(dgDir, 'DAT/MF2.DAT')) ? archive(fs.readFileSync(path.join(dgDir, 'DAT/MF2.DAT'))) : new Map();
  for (let i = 0; i < Math.floor(prof.length / DG.profRecord); i++) {
    const r = prof.subarray(i * DG.profRecord, (i + 1) * DG.profRecord);
    const name = plain(r.subarray(0x2e, 0x4c));
    if (!name) continue; // unused slots
    const merc = { id: i, nick: plain(r.subarray(0x24, 0x2e)), name, fee: r.readUInt32LE(0x20), sex: r[0x4c], level: r[0x4f], stats: bytes(r.subarray(0x50, 0x58)),
      kits: [0, 1, 2].map(k => bytes(r.subarray(0x6c + k * 12, 0x78 + k * 12))), bio: '', portrait: null,
      traits: [r[88], r[89], r[95], r[96], r[98], r[99], r[100]] }; // skill trend, quirk, quits at deaths, quits at turnover, likes, comes to hate, refuses to join
    if (dgBio && (i + 1) * BIO_RECORD <= dgBio.length) merc.bio = edt(dgBio.subarray(i * BIO_RECORD, (i + 1) * BIO_RECORD));
    const art = dgMain.get(String(i));
    if (art) { try { const img = pcx(art); if (img.w === 148 && img.h === 69) { merc.portrait = pngUrl(crop(img, 0, 0, 56, 50), 56, 50, img.pal); merc.pcx = art.toString('base64'); } } catch { /* not a picture */ } }
    if (dgFaces && i < 70) merc.small = cell(dgFaces.px, dgFaces.w, i).toString('base64');
    // No portrait (Gus is not an A.I.M. merc there): preview with the first frame of his small face animation.
    if (!merc.portrait && dgMorf.has('MORF' + i + '.PCC')) { try { const strip = pcx(dgMorf.get('MORF' + i + '.PCC')); merc.portrait = pngUrl(crop(strip, 0, 0, 28, Math.min(25, strip.h)), 28, Math.min(25, strip.h), strip.pal); } catch { /* ignore */ } }
    dg.mercs.push(merc);
  }
  const dgSprites = [];
  const dgPanels = dgMain.get('PANELS.PCX') || dgMain.get('PANELS.PCC');
  const dgPal = dgPanels ? pcx(dgPanels).pal : (main.has('PANELS.PCC') ? pcx(main.get('PANELS.PCC')).pal : null);
  // Deadly Games colour numbers translated to the nearest colour of this game's item palette
  // (0 stays see-through, 23 stays the shadow colour).
  const ownPal = main.has('PANELS.PCC') ? pcx(main.get('PANELS.PCC')).pal : null;
  const toOwn = new Uint8Array(256);
  if (dgPal && ownPal) for (let c = 0; c < 256; c++) { let best = 1, dist = Infinity; for (let k = 1; k < 256; k++) { if (k === 23) continue; const d = (ownPal[k * 3] - dgPal[c * 3]) ** 2 + (ownPal[k * 3 + 1] - dgPal[c * 3 + 1]) ** 2 + (ownPal[k * 3 + 2] - dgPal[c * 3 + 2]) ** 2; if (d < dist) { dist = d; best = k; } } toOwn[c] = c === 0 || c === 23 ? c : best; }
  const dgRaw = [];
  if (dgInv && dgPal) {
    const count = dgInv.readUInt32LE(0), base = 4 + count * 4;
    for (let i = 0; i < count; i++) {
      const start = base + dgInv.readUInt32LE(4 + i * 4), end = i + 1 < count ? base + dgInv.readUInt32LE(8 + i * 4) : dgInv.length;
      const w = (end - start) / 16;
      const ok = Number.isInteger(w) && w > 0 && w <= 42;
      dgSprites.push(ok ? pngUrl(dgInv.subarray(start, end), w, 16, dgPal, 0, SHADOW_INDEX) : null);
      dgRaw.push(ok && ownPal ? { w, px: Buffer.from(dgInv.subarray(start, end)).map(c => toOwn[c]).toString('base64') } : null);
    }
  }
  const tablesOk = dgExe && dgExe[DG.itemTable + DG.itemRecord] === 146 && dgExe[DG.itemTable + DG.itemRecord + 1] === 3;
  if (dgExe && !tablesOk) warnings.push('DG.EXE is not the version this editor knows (1.13); Deadly Games item statistics and pictures are left out.');
  if (dgText) {
    for (let i = 0; i < Math.floor(dgText.length / ITEM_TEXT_RECORD); i++) {
      const rec = dgText.subarray(i * ITEM_TEXT_RECORD, (i + 1) * ITEM_TEXT_RECORD);
      const item = { id: i, name: edt(rec.subarray(0, ITEM_NAME_BYTES)), description: edt(rec.subarray(ITEM_NAME_BYTES)).trim(), raw: null, weapon: null, picture: null };
      if (tablesOk) {
        const o = DG.itemTable + i * DG.itemRecord;
        item.raw = bytes(dgExe.subarray(o, o + DG.itemRecord));
        if (i >= 1 && i <= DG.weaponCount) { const w = DG.weaponTable + (i - 1) * DG.weaponRecord; item.weapon = bytes(dgExe.subarray(w, w + DG.weaponRecord)); }
        if (item.raw[2] > 0) { item.picture = dgSprites[item.raw[2]] || null; item.sprite = dgRaw[item.raw[2]] || null; }
      }
      dg.items.push(item);
    }
  }
  // Deadly Games' recipe list (same 4-byte format, Deadly Games item numbers), up to the first row that is not a recipe.
  dg.recipes = [];
  if (tablesOk) for (let i = 0; i < 128; i++) { const r = bytes(dgExe.subarray(0x16b9da + i * 4, 0x16b9da + i * 4 + 4)); if (r[3] > 6 || r[0] > 125 || r[1] > 125 || r[2] > 125) break; dg.recipes.push(r); }
  try { data.dgSaved = JSON.parse(fs.readFileSync(path.join(overlay, 'ja-deadly-games-items.json'), 'utf8')).edits || {}; } catch { data.dgSaved = {}; }
  data.dg = dg;
  console.log(`Deadly Games: ${dg.mercs.length} mercs, ${dg.items.length} items`);
}
try {
  data.metavira = metavira.getMetavira({ install, disc, artDir: path.join(editorDir, '../game/art') }, dataDir);
} catch (error) {
  warnings.push('Metavira artwork is unavailable: ' + error.message);
}
if (data.metavira) try {
  data.metaviraItems = maps.listItemLocations({ install, disc }, dataDir);
} catch (error) {
  warnings.push('Metavira item search is unavailable: ' + error.message);
}
data.exeHash = KNOWN_EXE;
data.layout = { mercRecord: MERC_RECORD, itemTextRecord: ITEM_TEXT_RECORD, itemNameBytes: ITEM_NAME_BYTES, exe: EXE };

const outDir = path.join(editorDir, 'app', 'data');
fs.mkdirSync(outDir, { recursive: true });
// Blinking, talking and dying portraits: app\data\faces\<merc>.js (see extract-faces.mjs).
try {
  const mercPacks = Object.fromEntries(data.mercs.filter(m => m.pack).map(m => [m.id, m.pack]));
  const mercIds = data.mercs.filter(m => m.pack || m.id < J.SIZES.legacyMercSlots).map(m => m.id);
  const faces = writeFaceData({ install, disc, dataDir, outDir: path.join(outDir, 'faces'), mercIds, mercPacks, tacticalPalette: data.facePalette ? Buffer.from(data.facePalette, 'base64') : null, warnings });
  if (faces) console.log(`Face animations written: ${faces}`);
} catch (error) { warnings.push('Face animations are unavailable: ' + error.message); }
fs.writeFileSync(path.join(outDir, 'game-data.js'), 'window.JA_DATA = ' + JSON.stringify(data) + ';\n');
console.log(`Mercs: ${data.mercs.length}   Items: ${data.items.length}   Item pictures: ${sprites.filter(Boolean).length}   Portraits: ${data.mercs.filter(m => m.portrait).length}`);
for (const w of warnings) console.log('Note: ' + w);
if (!data.mercs.length && !data.items.length) { console.error('No game data was read. Check the install folder: ' + install); process.exit(1); }
