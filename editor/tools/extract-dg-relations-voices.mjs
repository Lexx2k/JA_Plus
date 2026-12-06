// Copies the two Deadly Games lines that go with the "likes" relation into the data folder, for
// every merc that likes someone (mercs.json, field "likes"; 99 = nobody):
//
//     <data>\voices\<merc>\rel\00 joins for friend.wav   Deadly Games A.I.M. line 15: joins although
//                                                          he would refuse, because the merc he likes
//                                                          is on the team
//     <data>\voices\<merc>\rel\01 friend died.wav        Deadly Games field line 11: a teammate he
//                                                          likes has died
//     <data>\voices\<merc>\stringtable.xml              STR_JAP_VOICE_REL_0 and STR_JAP_VOICE_REL_1
//
// These are a fourth kind of spoken line, "rel", next to aim, day and pst: the game host
// (host-mods-relvoices.c) packs them into REL\<merc> and EDT\RELQUOTE.EDT (4 records per merc)
// and the game speaks them through its own speech routine (patch-relvoices.ps1).
//
// Where Deadly Games has the merc's text but no recording, the stringtable gets the text (shown without
// sound). Where it has neither (its text is a "Member n Bug" placeholder), the text comes from
// game\data\voices\generated-lines.json (kind "rel", source "generated"; written for this mod in
// the merc's style); without such an entry the line is left out and reported.
//
// This tool replaces the RelationSubtitles package and keeps the other packages.
// The Deadly Games folder is only read.
//
//   node tools/extract-dg-relations-voices.mjs [--dg <dir>] [--dgdisc <dir>] [--data <dir>] [--list]
//
// dg:      an installed Deadly Games. Default: %JA_DG_INSTALL% or D:\Games\Jagged Alliance - DG
// dgdisc:  its disc, already unpacked (needs AIM\<n> and DAY\<n>_B). Default: unpacked from
//          <dg>\jadg.gog with Windows' tar into a temporary folder (only those archives)
// data:    the data folder. Default: %JA_DATA_DIR% or ..\game\data
// list:    only print what would be written
import fs from 'node:fs';
import { voiceKey, voiceTable, replaceVoicePackage } from './voice-stringtable.mjs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { sourceMercs, mercVoiceFolder } from './merc-source.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const arg = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const dgDir = path.resolve(arg('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG'));
const dataDir = path.resolve(arg('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const listOnly = args.includes('--list');
const fail = (message) => { console.error(message); process.exit(1); };

// rel line here -> Deadly Games source
const LINES = [
  { line: 0, what: 'joins for friend', situation: 'A.I.M.: would refuse for the player\'s record, but joins because MERC, whom he likes, is on the team',
    archive: (dg) => `AIM/${dg}`, tag: 'AIM', dgLine: 15, text: 'AIM.EDT', perMerc: 33 },
  { line: 1, what: 'friend died', situation: 'in the field: MERC, a teammate he likes, has just died',
    archive: (dg) => `DAY/${dg}_B`, tag: 'DAY', dgLine: 11, text: 'DAY.EDT', perMerc: 44 },
];
const TEXT_RECORD = 200, DG_PROFILE = 144, NICK = 0x24;

const decodeText = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s.trim(); };
const isPlaceholder = (t) => !t || /^member \d+\b.*bug/i.test(t) || /^bug!*/i.test(t);
function readArchive(file) {
  const data = fs.readFileSync(file), entries = new Map();
  const places = data.readUInt32LE(16), used = data.readUInt32LE(20);
  if (places * 32 > data.length || used > places) fail(`${file} is not a speech archive`);
  for (let i = 1; i < used; i++) {
    const e = i * 32, name = data.toString('latin1', e, e + 16).split('\0')[0].toUpperCase();
    const offset = data.readUInt32LE(e + 16), size = data.readUInt32LE(e + 20);
    if (offset + size <= data.length) entries.set(name, data.subarray(offset, offset + size));
  }
  return entries;
}
const wav = (pcm, rate) => {
  const h = Buffer.alloc(44);
  h.write('RIFF', 0); h.writeUInt32LE(36 + pcm.length, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16);
  h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(rate, 24); h.writeUInt32LE(rate, 28);
  h.writeUInt16LE(1, 32); h.writeUInt16LE(8, 34); h.write('data', 36); h.writeUInt32LE(pcm.length, 40);
  return Buffer.concat([h, pcm]);
};
let files = 0, bytes = 0;
function put(target, content) {
  ++files; bytes += content.length;
  if (listOnly) return;
  fs.mkdirSync(path.dirname(target), { recursive: true });
  if (!(fs.existsSync(target) && fs.readFileSync(target).equals(content))) fs.writeFileSync(target, content);
}
const two = (n) => String(n).padStart(2, '0');

// ---- mercs here and in Deadly Games (matched by short name, as import-dg-relations.mjs does) ----
const mercsFile = path.join(dataDir, 'mercs.json');
if (!fs.existsSync(mercsFile)) fail(`Not found: ${mercsFile}`);
const mercs = sourceMercs(dataDir);
const mercById = new Map(mercs.map(m => [m.id, m]));
const prof = fs.readFileSync(path.join(dgDir, 'EDT', 'PROF.EDT'));
const nick = (i) => { let s = ''; for (let k = i * DG_PROFILE + NICK; k < i * DG_PROFILE + NICK + 10 && prof[k]; k++) s += String.fromCharCode(prof[k]); return s; };
const dgOf = new Map();
for (let i = 0; i < Math.min(70, Math.floor(prof.length / DG_PROFILE)); i++) {
  const m = mercs.find(x => x.shortName === nick(i) && (x.id < 64 || x.id >= 67));
  if (m && !dgOf.has(m.id)) dgOf.set(m.id, i);
}
const likers = mercs.filter(m => Number.isInteger(m.likes) && m.likes !== 99 && dgOf.has(m.id)).sort((a, b) => a.id - b.id);
const notInDg = mercs.filter(m => Number.isInteger(m.likes) && m.likes !== 99 && !dgOf.has(m.id));

// ---- the Deadly Games disc -----------------------------------------------------------------------
let disc = arg('--dgdisc', '');
if (!disc) {
  const image = path.join(dgDir, 'jadg.gog');
  if (!fs.existsSync(image)) fail(`Not found: ${image} (or give --dgdisc)`);
  const tar = path.join(process.env.SystemRoot || 'C:/Windows', 'System32', 'tar.exe');
  const listed = execFileSync(tar, ['-tf', image], { encoding: 'latin1', maxBuffer: 1 << 26 }).split(/\r?\n/).map(s => s.trim()).filter(Boolean);
  if (listed.some(n => /^[\\/]|^[A-Za-z]:|(^|[\\/])\.\.([\\/]|$)/.test(n))) fail('Unexpected path in the disc image.');
  const want = new Set();
  for (const m of likers) for (const l of LINES) want.add(l.archive(dgOf.get(m.id)));
  const members = listed.filter(n => want.has(n));
  disc = fs.mkdtempSync(path.join(os.tmpdir(), 'jadg-rel-'));
  const list = path.join(disc, 'members.txt');
  fs.writeFileSync(list, members.join('\n') + '\n');
  execFileSync(tar, ['-xf', image, '-C', disc, '-T', list]);
  process.on('exit', () => fs.rmSync(disc, { recursive: true, force: true }));
}
const dgTexts = Object.fromEntries(LINES.map(l => [l.text, fs.readFileSync(path.join(dgDir, 'EDT', l.text))]));
const generatedFile = path.join(dataDir, 'voices', 'generated-lines.json');
const generated = fs.existsSync(generatedFile) ? JSON.parse(fs.readFileSync(generatedFile, 'utf8')) : { mercs: {} };
const generatedText = (id, line) => {
  const e = (generated.mercs[String(id)]?.lines || []).find(x => x.kind === 'rel' && x.line === line);
  return e ? { text: e.text, source: e.source, files: e.files || [] } : null;
};

// ---- per merc --------------------------------------------------------------------------------------
const voices = path.join(dataDir, 'voices');
const table = [], missing = [];
const archives = new Map();
for (const m of likers) {
  const dg = dgOf.get(m.id), folder = mercVoiceFolder(dataDir, m);
  const friend = mercById.get(m.likes)?.shortName || `merc ${m.likes}`;
  const subtitles = [];
  const row = [m.id, m.shortName, friend];
  for (const l of LINES) {
    const file = path.join(disc, l.archive(dg));
    if (!archives.has(file)) archives.set(file, fs.existsSync(file) ? readArchive(file) : new Map());
    const entries = archives.get(file);
    const base = `${dg}${l.tag}${l.dgLine}`;
    const parts = entries.has(`${base}.8`) ? [['', entries.get(`${base}.8`)]]
      : ['A', 'B'].filter(p => entries.has(`${base}${p}.8`)).map(p => [p.toLowerCase(), entries.get(`${base}${p}.8`)]);
    const at = (dg * l.perMerc + l.dgLine) * TEXT_RECORD;
    const dgText = decodeText(dgTexts[l.text].subarray(at, at + TEXT_RECORD));
    const gen = generatedText(m.id, l.line);
    if (parts.length && !isPlaceholder(dgText)) {
      for (const [part, pcm] of parts) put(path.join(folder, 'rel', `${two(l.line)}${part} ${l.what}.wav`), wav(pcm, 22050));
      subtitles.push({ id: voiceKey('rel', l.line), text: dgText, note: `Deadly Games ${l.tag} line ${l.dgLine} (recording)` });
      row.push('recording');
    } else if (!isPlaceholder(dgText)) {
      subtitles.push({ id: voiceKey('rel', l.line), text: dgText, note: `Deadly Games ${l.tag} line ${l.dgLine}, text only` });
      row.push('DG text only');
      missing.push(`${m.id} ${m.shortName} rel ${l.line}: Deadly Games text, no recording`);
    } else if (gen) {
      subtitles.push({ id: voiceKey('rel', l.line), text: gen.text, note: `${gen.source} line${gen.files.length ? '' : ' (text only)'}` });
      row.push(gen.files.length ? 'generated voice' : 'generated text only');
      if (!gen.files.length) missing.push(`${m.id} ${m.shortName} rel ${l.line}: generated text, no recording yet`);
    } else {
      row.push('none');
      missing.push(`${m.id} ${m.shortName} rel ${l.line}: no Deadly Games text or recording and no generated line, left out`);
    }
  }
  const xml = replaceVoicePackage(voiceTable(folder), 'RelationSubtitles', subtitles);
  put(path.join(folder, 'stringtable.xml'), Buffer.from(xml, 'utf8'));
  table.push(row);
}

console.log('merc | likes | rel 0 joins for friend (DG A.I.M. 15) | rel 1 friend died (DG field 11)');
for (const r of table) console.log(r.join(' | '));
for (const s of missing) console.log('  ' + s);
for (const m of notInDg) console.log(`  ${m.id} ${m.shortName}: likes ${m.likes}, but is not a Deadly Games merc; no lines`);
console.log(`${listOnly ? 'Would write' : 'Wrote'} ${files} files (${bytes} bytes) in ${voices}`);
