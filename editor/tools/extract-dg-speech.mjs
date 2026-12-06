// Copies the spoken item descriptions of Jagged Alliance: Deadly Games for the items this game
// took over from it (added items, 136 and up) into the data folder, as ordinary WAV files:
//
//     <data>\speech\<item>.wav        the description (for stackable items: of one unit)
//     <data>\speech\<item>_<n>.wav    stackable items: the description of a stack of n (2 and up)
//
// The game host (host-mods-speech.c) packs these into speech archives for the game at start.
// The Deadly Games folder is only ever opened for reading.
//
//   node tools/extract-dg-speech.mjs [--dg <dir>] [--data <dir>] [--map 136=5,137=9,...] [--list]
//
// dg:    an installed Deadly Games.  Default: %JA_DG_INSTALL% or D:\Games\Jagged Alliance - DG
// data:  the data folder.            Default: %JA_DATA_DIR% or ..\game\data
// map:   item of this game = item of Deadly Games, for items the name match below gets wrong
// list:  only print what would be written
//
// Which Deadly Games item an added item came from is found by its text: items.json is compared
// with Deadly Games' EDT\INV.EDT, first by name and description, then by name alone.
//
// Formats. A speech archive (INV\1_35, 36_71, 72_125 in Deadly Games; INV\1_54, 55_81, 82_135
// here) is a Sir-tech archive like DAT\MAIN.DAT: 80 places of 32 bytes; place 0 is the header
// (name, places at +16, places in use including the header at +20), the others are entries
// (name[16], offset, size). An entry is the bare sound: 8-bit unsigned mono at 22050 Hz, no
// header. Deadly Games names every entry <item>_<n>.8, n being the number of units in the stack
// (1 for items that do not stack); this game asks for <item>.8 when the item does not stack.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import '../app/data-format.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const dgDir = path.resolve(arg('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG'));
const dataDir = path.resolve(arg('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const listOnly = args.includes('--list');
const FIRST_ADDED_ITEM = 136, ITEM_TEXT_RECORD = 270, ITEM_NAME_BYTES = 30, RATE = 22050;
const ARCHIVES = ['1_35', '36_71', '72_125'];
// The items the editor imports from Deadly Games (DG_LIKE in app.js); they win when two Deadly
// Games items carry the same text.
const IMPORTED = new Set([5, 9, 11, 15, 19, 20, 27, 32, 53, 68, 80, 114, 122, 123, 124, 125, ...Array.from({ length: 15 }, (_, i) => 99 + i)]);

// ---- Deadly Games recordings: item -> stack size -> sound ------------------------------------
const recordings = new Map();
for (const name of ARCHIVES) {
  const file = path.join(dgDir, 'INV', name);
  if (!fs.existsSync(file)) { console.error(`Not found: ${file}`); process.exit(1); }
  const data = fs.readFileSync(file);
  const places = data.readUInt32LE(16), used = data.readUInt32LE(20);
  if (places * 32 > data.length || used > places) { console.error(`${file} is not a speech archive`); process.exit(1); }
  for (let i = 1; i < used; i++) {
    const e = i * 32;
    const entry = data.toString('latin1', e, e + 16).split('\0')[0];
    const offset = data.readUInt32LE(e + 16), size = data.readUInt32LE(e + 20);
    const m = /^(\d+)_(\d+)\.8$/.exec(entry);
    if (!m || offset + size > data.length) continue;
    if (!recordings.has(+m[1])) recordings.set(+m[1], new Map());
    recordings.get(+m[1]).set(+m[2], data.subarray(offset, offset + size));
  }
}

// ---- which Deadly Games item is which added item ----------------------------------------------
const edt = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s; };
const norm = (s) => String(s || '').toLowerCase().replace(/[^a-z0-9]+/g, '');
const dgText = fs.readFileSync(path.join(dgDir, 'EDT', 'INV.EDT'));
const dgItems = [];
for (let i = 0; i < Math.floor(dgText.length / ITEM_TEXT_RECORD); i++) {
  const rec = dgText.subarray(i * ITEM_TEXT_RECORD, (i + 1) * ITEM_TEXT_RECORD);
  dgItems.push({ id: i, name: norm(edt(rec.subarray(0, ITEM_NAME_BYTES))), text: norm(edt(rec.subarray(ITEM_NAME_BYTES))) });
}
const itemsFile = path.join(dataDir, 'items.json');
if (!fs.existsSync(itemsFile)) { console.error(`Not found: ${itemsFile}`); process.exit(1); }
const items = JSON.parse(fs.readFileSync(itemsFile, 'utf8')).items.filter(i => i.id >= FIRST_ADDED_ITEM && i.id <= 255 && i.name);
const tableFile = path.join(dataDir, 'stringtable.xml');
const table = fs.existsSync(tableFile) ? globalThis.JADATA.stringtableValues(fs.readFileSync(tableFile, 'utf8')) : {};
const forced = new Map(String(arg('--map', '')).split(',').filter(Boolean).map(p => p.split('=').map(Number)));
const pick = (list) => list.find(d => IMPORTED.has(d.id) && recordings.has(d.id)) || list.find(d => recordings.has(d.id)) || list[0];
const source = (item) => {
  if (forced.has(item.id)) return { id: forced.get(item.id), how: 'given' };
  const name = norm(table[item.name] ?? item.name), text = norm(table[item.description] ?? item.description);
  // names and descriptions in items.json may be cut to this game's record sizes
  const sameName = dgItems.filter(d => d.name && name && (d.name === name || d.name.startsWith(name)));
  const both = sameName.filter(d => text && d.text && (d.text === text || d.text.startsWith(text)));
  if (both.length) return { id: pick(both).id, how: 'name and description' };
  if (sameName.length) return { id: pick(sameName).id, how: sameName.length > 1 ? `name (${sameName.length} candidates)` : 'name' };
  return null;
};

// ---- write -------------------------------------------------------------------------------------
const wav = (pcm) => {
  const h = Buffer.alloc(44);
  h.write('RIFF', 0); h.writeUInt32LE(36 + pcm.length, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16);
  h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(RATE, 24); h.writeUInt32LE(RATE, 28);
  h.writeUInt16LE(1, 32); h.writeUInt16LE(8, 34); h.write('data', 36); h.writeUInt32LE(pcm.length, 40);
  return Buffer.concat([h, pcm]);
};
const outDir = path.join(dataDir, 'speech');
if (!listOnly) fs.mkdirSync(outDir, { recursive: true });
let files = 0, bytes = 0, withSpeech = 0;
for (const item of items) {
  const from = source(item);
  const sounds = from && recordings.get(from.id);
  if (!sounds) { console.log(`${item.id}  ${table[item.name] ?? item.name}: no Deadly Games ${from ? `recording (item ${from.id}, by ${from.how})` : 'item with this name'}`); continue; }
  ++withSpeech;
  const made = [];
  for (const [n, pcm] of [...sounds].sort((a, b) => a[0] - b[0])) {
    const name = n === 1 ? `${item.id}.wav` : `${item.id}_${n}.wav`;
    const content = wav(pcm), target = path.join(outDir, name);
    if (!listOnly && !(fs.existsSync(target) && fs.readFileSync(target).equals(content))) fs.writeFileSync(target, content);
    made.push(`${name} ${(pcm.length / RATE).toFixed(1)}s`);
    ++files; bytes += content.length;
  }
  console.log(`${item.id}  ${table[item.name] ?? item.name}  <-  Deadly Games ${from.id} (by ${from.how}): ${made.join(', ')}`);
}
console.log(`${listOnly ? 'Would write' : 'Wrote'} ${files} recordings (${bytes} bytes) for ${withSpeech} of ${items.length} added items ${listOnly ? 'to' : 'in'} ${outDir}`);
