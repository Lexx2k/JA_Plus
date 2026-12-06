// Copies the voices of the Jagged Alliance: Deadly Games mercs this game took over (added mercs,
// 67 and up) into the data folder, as ordinary WAV files plus one text file per merc:
//
//     <data>\voices\<merc>\stringtable.xml           the text of every spoken line (see below)
//     <data>\voices\<merc>\aim\<line> <what>.wav     A.I.M. screen lines        (AIM\<merc> in the game)
//     <data>\voices\<merc>\day\<line> <what>.wav     lines said in the field    (DAY\<merc>)
//     <data>\voices\<merc>\pst\<line> <what>.wav     end-of-day lines           (PST\<merc>)
//     <data>\voices\<merc>\battle\<sound>.wav        attack hit ok die good bad nothing empty hmm (SNDS\<merc>)
//     <data>\voices\<merc>\names\<other> <name>.wav  this merc saying the name of merc <other> (NAMES\<merc>)
//
// <line> is the line number of THIS game (Jagged Alliance 1); a letter after it (08b) is the
// part of a line that is spoken around a name ("<name> is thinking about leaving": name, then
// part b). The words after the number are only there for people. For original mercs (0-59)
// only names\ is written: the Deadly Games recordings of them saying the names of added mercs.
// The game host (host-mods-voices.c) packs all this into speech archives for the game at start.
// The Deadly Games folder is only ever opened for reading.
//
//   node tools/extract-dg-voices.mjs [--dg <dir>] [--dgdisc <dir>] [--install <dir>] [--data <dir>]
//                                    [--map 67=60,68=62,...] [--gaps silent|borrow] [--approx] [--list]
//
// dg:      an installed Deadly Games.  Default: %JA_DG_INSTALL% or D:\Games\Jagged Alliance - DG
// dgdisc:  its disc, already unpacked. Default: unpacked from <dg>\jadg.gog with Windows' tar into a
//          temporary folder (only the archives needed)
// install: this game, installed.       Default: %JA_INSTALL% or D:\Games\Jagged Alliance (texts for --gaps silent)
// data:    the data folder.            Default: %JA_DATA_DIR% or ..\game\data
// map:     merc of this game = merc of Deadly Games, where matching by name gets it wrong
// gaps:    what a line gets that Deadly Games has no recording for. Where Deadly Games has the
//          merc's text for the situation but no recording, the voice table gets that text
//          (shown without sound). Otherwise:
//          borrow (default): nothing is written; the game then takes that one line, text and
//                  voice, from the merc named in "speaks as", as it did for every line before
//          silent: the voice table gets the text of the "speaks as" merc and there is no sound; edit
//                  stringtable.xml to reword it. (Not when that merc is Ivan: his texts need his
//                  Cyrillic letters, so those lines stay borrowed whole.)
// approx:  also use the lines marked "approx" below (Deadly Games recorded them for a similar, not
//          the same, situation). Off by default: those lines are gaps, filled by the exact-fit
//          generated lines of tools\generate-voice-lines.py.
// The stringtable keeps the separate generated subtitle package that generate-voice-lines.py writes (between its
// "# ---- generated lines" and "# ---- end of generated lines" comments); the .wav files that tool
// wrote ("..._gen.wav") are never touched here.
// list:    only print what would be written
//
// Line numbers. Both games number a merc's lines per archive, but Deadly Games renumbered and
// replaced many. The tables below give, for every line of this game, the Deadly Games line said
// in the same situation (worked out from the code that picks the lines here and from the texts
// of the 60 mercs both games share: where a shared merc has the same sentence in both games,
// the two numbers mean the same situation). null = Deadly Games has no such line.
//
// Formats. A speech archive is a Sir-tech archive like DAT\MAIN.DAT: 80 places of 32 bytes;
// place 0 is the header (name, places at +16, places in use including the header at +20), the
// others are entries (name[16], offset, size). ".8" entries are bare sound: 8-bit unsigned mono,
// 22050 Hz for spoken lines, 11025 Hz for the battle sounds. ".VOC" entries are Creative Voice
// files (8-bit mono; names at 22050 Hz, battle sounds at 11025 Hz). Texts are in EDT\*.EDT:
// records of 200 bytes, every character stored one higher, spaces as they are, zero-terminated.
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
const installDir = path.resolve(arg('--install', process.env.JA_INSTALL || 'D:/Games/Jagged Alliance'));
const dataDir = path.resolve(arg('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const listOnly = args.includes('--list'), strict = !args.includes('--approx');
const gaps = arg('--gaps', 'borrow');
if (gaps !== 'silent' && gaps !== 'borrow') { console.error('--gaps takes silent or borrow'); process.exit(1); }
const CYRILLIC_MERC = 18, FIRST_ADDED = 67, LAST_ADDED = 98, TEXT_RECORD = 200;

// ---- line tables: [line here, what it is, Deadly Games line or null, 'approx' when the fit is loose]
const CLASSES = {
  aim: { title: 'A.I.M. screen', dgArchive: (m) => `AIM/${m}`, dgTag: 'AIM', dgText: 'AIM.EDT', dgPerMerc: 33, text: 'AIMQUOTE.EDT', perMerc: 14, lines: [
    [0, 'wants proof first', null],            // your standing is below what the merc asks for; Deadly Games line 0 is "busy today"
    [1, 'refuses too many deaths', 1],
    [2, 'refuses too many changes', 2],
    [3, 'refuses losing streak', 3],
    [4, 'refuses unpaid mercs', null],
    [5, 'friend fired wants double', null],    // Deadly Games 5 refuses outright and names one fixed friend
    [6, 'refuses over burial of friend', null],
    [7, 'refuses hated merc on team', 7],
    [8, 'refuses was fired before', 8],
    [9, 'dismissed', 9],
    [10, 'joins', 10],
    [11, 'wants debt paid threefold', null],
    [12, 'refuses saw burial', null],          // Deadly Games 32 is "quit when a fixed friend was fired"
    [13, 'debt paid', null],
  ] },
  day: { title: 'in the field', dgArchive: (m) => `DAY/${m}_B`, dgTag: 'DAY', dgText: 'DAY.EDT', dgPerMerc: 44, text: 'DAYQUOTE.EDT', perMerc: 33, lines: [
    [0, 'sees enemy unnoticed', 0],
    [1, 'under fire', 41],
    [2, 'enemies sighted', 2],
    [3, 'sees an item', 3],
    [4, 'suspects mines', 4],
    [5, 'out of ammo', 5],
    [6, 'failed at it', 6],
    [7, 'left behind', 7],                     // Deadly Games has the text but recorded it for no new merc
    [8, 'asked to shoot teammate', 8],
    [9, 'dying', 9],
    [10, 'drowning', 10],
    [11, 'story Brenda found dead', null],
    [12, 'story Brenda dead reaction', null],
    [13, 'no way there', 13],
    [14, 'hands off', 14],
    [15, 'item broke', 15],
    [16, 'gun jammed', 16],
    [17, 'will not leave the wounded', null],
    [18, 'story found the purifier', null],
    [19, 'booby trap', 19],
    [20, 'story found Brenda body', null],
    [21, 'story found lab coat', null],
    [22, 'sector cleared', 22],
    [23, 'cannot open', 23],
    [24, 'story Brenda rescued', null],
    [25, 'story escort needed', null],
    [26, 'story escort volunteer', null],
    [27, 'story got the sapling', 43, 'approx'], // Deadly Games 43: got the mission item, now bring it back
    [28, 'story building will blow', null],
    [29, 'story we did it', null],
    [30, 'out of breath', 30],
    [31, 'story found the journal', null],
    [32, 'day nearly over', 32],
  ] },
  pst: { title: 'end of day', dgArchive: (m) => `PST/${m}`, dgTag: 'PST', dgText: 'POST.EDT', dgPerMerc: 15, text: 'PSTQUOTE.EDT', perMerc: 15, lines: [
    [0, 'was not paid', null],
    [1, 'quits too many deaths', 1],
    [2, 'quits too many changes', 2],
    [3, 'quits losing streak', 3],
    [4, 'quits unpaid mercs', null],
    [5, 'quits over what was done to a merc', null], // Deadly Games 14 names one fixed friend who was fired
    [6, 'wants hated merc gone', 6],
    [7, 'informer opening', 7],
    [8, 'informer deaths', 8],
    [9, 'informer changes', 9],
    [10, 'informer losing', 10],
    [11, 'informer unpaid', null],
    [12, 'runs off', 12],
    [13, 'accepts raise', 0],
    [14, 'refuses raise', 11, 'approx'],         // Deadly Games 11: the talks about money have failed
  ] },
};
// SNDS\<merc>: entry in the archive -> file name here. Deadly Games also has HUH.VOC, which this game never asks for.
const BATTLE = [['ATT.8', 'attack'], ['HIT.8', 'hit'], ['OK.8', 'ok'], ['DIE.8', 'die'], ['GOOD.VOC', 'good'], ['BAD.VOC', 'bad'], ['NOTHING.VOC', 'nothing'], ['EMPTY.VOC', 'empty'], ['HMM.VOC', 'hmm']];

// ---- helpers -----------------------------------------------------------------------------------
const fail = (message) => { console.error(message); process.exit(1); };
const decodeText = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s.trim(); };
const isPlaceholder = (t) => !t || /^member \d+\b.*bug/i.test(t) || /^bug!*/i.test(t);
const textOf = (file, perMerc, merc, line) => {
  const at = (merc * perMerc + line) * TEXT_RECORD;
  return at + TEXT_RECORD <= file.length ? decodeText(file.subarray(at, at + TEXT_RECORD)) : '';
};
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
const nominal = (rate) => { for (const r of [11025, 22050, 44100]) if (Math.abs(rate - r) / r < 0.02) return r; return Math.round(rate); };
// The samples of a Creative Voice file (sound blocks of 8-bit PCM joined) and its rate.
function readVoc(b, what) {
  if (b.toString('latin1', 0, 19) !== 'Creative Voice File') fail(`${what}: not a Creative Voice file`);
  let at = b.readUInt16LE(20), rate = 0, extended = 0;
  const parts = [];
  while (at < b.length && b[at] !== 0) {
    const type = b[at], length = b[at + 1] | (b[at + 2] << 8) | (b[at + 3] << 16), body = at + 4;
    if (type === 1) {
      if (b[body + 1] !== 0) fail(`${what}: packed sound (codec ${b[body + 1]}) is not handled`);
      if (!rate) rate = extended || 1000000 / (256 - b[body]);
      parts.push(b.subarray(body + 2, body + length));
    } else if (type === 2) parts.push(b.subarray(body, body + length));
    else if (type === 9) {   // newer block: rate, bits, channels, codec, four spare bytes, sound
      if (b[body + 4] !== 8 || b[body + 5] !== 1 || b.readUInt16LE(body + 6) !== 0) fail(`${what}: only 8-bit mono PCM is handled`);
      if (!rate) rate = b.readUInt32LE(body);
      parts.push(b.subarray(body + 12, body + length));
    } else if (type === 8) {
      if (b[body + 2] !== 0 || b[body + 3] !== 0) fail(`${what}: packed or stereo sound is not handled`);
      extended = 256000000 / (65536 - b.readUInt16LE(body));
    }
    at = body + length;
  }
  if (!parts.length) fail(`${what}: no sound in it`);
  return { pcm: Buffer.concat(parts), rate: nominal(rate) };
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
const fileSafe = (s) => String(s).replace(/[^A-Za-z0-9 .'-]+/g, ' ').replace(/\s+/g, ' ').trim();

// ---- this game's mercs and their Deadly Games sources ------------------------------------------
const mercsFile = path.join(dataDir, 'mercs.json');
if (!fs.existsSync(mercsFile)) fail(`Not found: ${mercsFile}`);
const mercs = sourceMercs(dataDir);
const mercById = new Map(mercs.map(m => [m.id, m]));
const dgProfiles = fs.readFileSync(path.join(dgDir, 'EDT', 'PROF.EDT'));
const DG_PROFILE = 144, dgCount = Math.floor(dgProfiles.length / DG_PROFILE);
const dgProfileText = (i) => dgProfiles.toString('latin1', i * DG_PROFILE, (i + 1) * DG_PROFILE);
const forced = new Map(String(arg('--map', '')).split(',').filter(Boolean).map(p => p.split('=').map(Number)));
const dgOf = new Map();   // merc here -> Deadly Games merc
for (const merc of mercs) {
  if (merc.id < FIRST_ADDED || merc.id > LAST_ADDED || !merc.name) continue;
  if (forced.has(merc.id)) { dgOf.set(merc.id, forced.get(merc.id)); continue; }
  // the full name may be cut to this game's profile field, so compare its start
  const start = merc.name.slice(0, 16);
  for (let i = 60; i < dgCount; i++) if (dgProfileText(i).includes(start)) { dgOf.set(merc.id, i); break; }
}
const hereOf = new Map([...dgOf].map(([id, dg]) => [dg, id]));          // Deadly Games merc -> merc here
const hereOfDg = (dg) => dg < 60 ? dg : hereOf.get(dg);                    // 0-59 are the same people in both games
if (!dgOf.size) fail('No added merc of mercs.json was found in Deadly Games (see --map).');

// ---- the Deadly Games disc ---------------------------------------------------------------------
let disc = arg('--dgdisc', '');
if (!disc) {
  const image = path.join(dgDir, 'jadg.gog');
  if (!fs.existsSync(image)) fail(`Not found: ${image} (or give --dgdisc)`);
  const tar = path.join(process.env.SystemRoot || 'C:/Windows', 'System32', 'tar.exe');
  const listed = execFileSync(tar, ['-tf', image], { encoding: 'latin1', maxBuffer: 1 << 26 }).split(/\r?\n/).map(s => s.trim()).filter(Boolean);
  if (listed.some(n => /^[\\/]|^[A-Za-z]:|(^|[\\/])\.\.([\\/]|$)/.test(n))) fail('Unexpected path in the disc image.');
  const want = new Set(['NAMES']);
  for (const dg of dgOf.values()) for (const c of Object.values(CLASSES)) want.add(c.dgArchive(dg));
  const members = listed.filter(n => want.has(n) || n.startsWith('NAMES/'));
  disc = fs.mkdtempSync(path.join(os.tmpdir(), 'jadg-voices-'));
  const list = path.join(disc, 'members.txt');
  fs.writeFileSync(list, members.join('\n') + '\n');
  execFileSync(tar, ['-xf', image, '-C', disc, '-T', list]);
  process.on('exit', () => fs.rmSync(disc, { recursive: true, force: true }));
}
const dgTexts = Object.fromEntries(Object.entries(CLASSES).map(([k, c]) => [k, fs.readFileSync(path.join(dgDir, 'EDT', c.dgText))]));
const ownTexts = {};
for (const [k, c] of Object.entries(CLASSES)) {
  const f = path.join(installDir, 'EDT', c.text);
  ownTexts[k] = fs.existsSync(f) ? fs.readFileSync(f) : Buffer.alloc(0);
}
const voices = path.join(dataDir, 'voices');
const report = [], unreadable = new Set();

// ---- spoken lines and battle sounds of the added mercs -----------------------------------------
for (const [id, dg] of [...dgOf].sort((a, b) => a[0] - b[0])) {
  const merc = mercById.get(id), folder = mercVoiceFolder(dataDir, merc);
  const like = Number.isInteger(merc.speaksAs) ? merc.speaksAs : 0;
  const subtitles = [];
  const summary = [];
  for (const [kind, c] of Object.entries(CLASSES)) {
    const archiveFile = path.join(disc, c.dgArchive(dg));
    const entries = fs.existsSync(archiveFile) ? readArchive(archiveFile) : new Map();
    let recorded = 0;
    const missing = [];

    for (const [line, what, dgLine, loose] of c.lines) {
      const use = dgLine !== null && !(strict && loose);
      const base = `${dg}${c.dgTag}${dgLine}`;
      const parts = !use ? [] : entries.has(`${base}.8`) ? [['', entries.get(`${base}.8`)]]
        : ['A', 'B'].filter(p => entries.has(`${base}${p}.8`)).map(p => [p.toLowerCase(), entries.get(`${base}${p}.8`)]);
      const dgTextLine = dgLine === null ? '' : textOf(dgTexts[kind], c.dgPerMerc, dg, dgLine);
      if (parts.length) {
        for (const [part, pcm] of parts) put(path.join(folder, kind, `${two(line)}${part} ${what}.wav`), wav(pcm, 22050));
        ++recorded;
        subtitles.push({ id: voiceKey(kind, line), text: dgTextLine, note: `Deadly Games line ${dgLine}${loose ? ' (similar situation)' : ''}` });
        continue;
      }
      // No recording. Deadly Games may still have this merc's text for the situation.
      const ownText = use && !isPlaceholder(dgTextLine) ? dgTextLine : '';
      const borrowed = textOf(ownTexts[kind], c.perMerc, like, line);
      missing.push(`${line} ${what}${ownText ? ' (Deadly Games text, no recording)' : ''}`);
      if (gaps === 'borrow' && !ownText) continue;
      // Ivan's texts are written for the game's Cyrillic letters, which only he is shown in
      const readable = like !== CYRILLIC_MERC && !isPlaceholder(borrowed);
      const shown = ownText || (readable ? borrowed : '');
      if (!shown) { if (like === CYRILLIC_MERC) unreadable.add(id); continue; }   // left to the host: borrowed whole
      subtitles.push({ id: voiceKey(kind, line), text: shown, note: ownText ? `Deadly Games line ${dgLine}, text only` : `Text of merc ${like}, no recording` });

    }
    summary.push(`${kind} ${recorded}/${c.lines.length}`);
    if (missing.length) report.push(`${id} ${merc.shortName} ${kind}: no recording for ${missing.join('; ')}`);
  }
  const snds = path.join(dgDir, 'SNDS', String(dg));
  let battle = 0;
  if (fs.existsSync(snds)) {
    const entries = readArchive(snds);
    for (const [entry, name] of BATTLE) {
      if (!entries.has(entry)) { report.push(`${id} ${merc.shortName} battle: no ${name}`); continue; }
      const sound = entry.endsWith('.VOC') ? readVoc(entries.get(entry), `${snds} ${entry}`) : { pcm: entries.get(entry), rate: 11025 };
      put(path.join(folder, 'battle', `${name}.wav`), wav(sound.pcm, sound.rate));
      ++battle;
    }
  } else report.push(`${id} ${merc.shortName} battle: ${snds} not found`);
  const table = replaceVoicePackage(voiceTable(folder), 'VoiceSubtitles', subtitles);
  put(path.join(folder, 'stringtable.xml'), Buffer.from(table, 'utf8'));
  console.log(`${id}  ${merc.name}  <-  Deadly Games ${dg}: ${summary.join(', ')}, battle ${battle}/${BATTLE.length}`);
}

// ---- names: who says whose name ----------------------------------------------------------------
const namesDir = path.join(disc, 'NAMES');
for (const file of fs.existsSync(namesDir) ? fs.readdirSync(namesDir).filter(n => /^\d+$/.test(n)).sort((a, b) => a - b) : []) {
  const speaker = hereOfDg(+file);
  if (speaker === undefined || !mercById.has(speaker)) continue;   // not a merc of this game (the arms dealer, a merc not taken over)
  const entries = readArchive(path.join(namesDir, file));
  let count = 0;
  for (const [entry, voc] of entries) {
    const m = /^(\d+)\.VOC$/.exec(entry);
    const named = m ? hereOfDg(+m[1]) : undefined;
    // an original merc already has the names of the original mercs in its own archive
    if (named === undefined || !mercById.has(named) || (speaker < 60 && named < FIRST_ADDED)) continue;
    // Deadly Games' own disc has a few damaged entries (no sound file where the list points)
    if (voc.toString('latin1', 0, 19) !== 'Creative Voice File') { report.push(`${speaker} ${mercById.get(speaker).shortName} names: Deadly Games NAMES/${file} entry ${entry} (merc ${named}, ${mercById.get(named).shortName}) is damaged on the disc, left out`); continue; }
    const sound = readVoc(voc, `NAMES/${file} ${entry}`);
    put(path.join(mercVoiceFolder(dataDir, mercById.get(speaker), speaker), 'names', `${two(named)} ${fileSafe(mercById.get(named).shortName)}.wav`), wav(sound.pcm, sound.rate));
    ++count;
  }
  if (count) console.log(`${speaker}  ${mercById.get(speaker).name} says ${count} names  <-  Deadly Games NAMES\\${file}`);
}

for (const line of report) console.log(`  ${line}`);
if (gaps === 'silent') for (const id of unreadable) console.log(`  ${id} ${mercById.get(id).shortName}: speaks as Ivan, whose texts only read right in his own letters; lines without a recording stay borrowed from him, text and voice. Another "speaks as" gives them a readable text.`);
console.log(`${listOnly ? 'Would write' : 'Wrote'} ${files} files (${bytes} bytes) ${listOnly ? 'to' : 'in'} ${voices}`);
