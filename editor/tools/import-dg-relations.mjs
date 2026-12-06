// Takes the merc relations from Deadly Games into game\data\mercs.json:
//  - "likes" for every merc both games have (Deadly Games added this relation; our profiles keep
//    it in byte 79, which the original game does not read),
//  - for the mercs that came from Deadly Games (matched by short name): skill trend, quirk, the
//    two quit thresholds, "comes to hate" and "refuses to join" from their own profile.
// Merc numbers are translated to ours by short name; a merc we do not have becomes 99 (nobody).
//   node tools/import-dg-relations.mjs [--dg <Deadly Games folder>] [--data <data folder>] [--list]
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const opt = (name, fallback) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : fallback; };
const dgDir = opt('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG');
const dataDir = path.resolve(opt('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const listOnly = args.includes('--list');

globalThis.window = globalThis;
new Function(fs.readFileSync(path.join(here, '../app/data-format.js'), 'utf8'))();
const J = globalThis.JADATA;

const RECORD = 144, NICK = 0x24, FIRST_ADDED = J.SIZES.firstAddedMerc;
const prof = fs.readFileSync(path.join(dgDir, 'EDT/PROF.EDT'));
const nick = (i) => { let s = ''; for (let k = i * RECORD + NICK; k < i * RECORD + NICK + 10 && prof[k]; k++) s += String.fromCharCode(prof[k]); return s; };
const file = path.join(dataDir, 'mercs.json');
const doc = JSON.parse(fs.readFileSync(file, 'utf8'));
const tableFile = path.join(dataDir, 'stringtable.xml');
const table = fs.existsSync(tableFile) ? J.stringtableValues(fs.readFileSync(tableFile, 'utf8')) : {};
const nickname = (merc) => table[merc?.shortName] ?? merc?.shortName;
const mercs = doc.mercs.filter(m => m.id < 64 || m.id >= FIRST_ADDED); // A.I.M. mercs, the four natives (Hamous is in both games) and added mercs
const byNick = new Map(mercs.map(m => [nickname(m), m]));
const ours = (dgId) => (dgId >= 99 ? dgId : byNick.has(nick(dgId)) ? byNick.get(nick(dgId)).id : 99);
const name = (id) => (id === 99 ? 'nobody' : nickname(doc.mercs.find(m => m.id === id)) || '#' + id);

let changed = 0;
for (let i = 0; i < Math.floor(prof.length / RECORD) && i < 70; i++) {
  const m = byNick.get(nick(i));
  if (!m) continue;
  const r = prof.subarray(i * RECORD, (i + 1) * RECORD);
  const next = { likes: ours(r[98]) };
  if (m.id >= FIRST_ADDED) Object.assign(next, { skillTrend: r[88], quirk: r[89], quitsAtDeaths: r[95], quitsAtTurnover: r[96], comesToHate: ours(r[99]), refusesToJoin: ours(r[100]) });
  const diff = Object.entries(next).filter(([k, v]) => m[k] !== v);
  if (diff.length) { changed++; if (listOnly || m.id >= FIRST_ADDED) console.log(`${m.id} ${nickname(m)}: ` + diff.map(([k, v]) => `${k} ${['likes', 'comesToHate', 'refusesToJoin'].includes(k) ? name(v) : v}`).join(', ')); }
  if (!listOnly) Object.assign(m, next);
}
for (const m of doc.mercs) if (m.likes === undefined && !listOnly) m.likes = 99; // natives and custom mercs: nobody
if (!listOnly) fs.writeFileSync(file, J.lines('mercs', doc.mercs));
console.log(`${changed} mercs ${listOnly ? 'would change' : 'updated'} in ${file}`);
