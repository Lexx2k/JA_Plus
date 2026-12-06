// Face animation data for the editor's merc portraits (called by extract.mjs). One script per
// merc in app\data\faces\<merc>.js, loaded by the page when it shows that merc:
//
//   (window.JA_FACES ||= {})[merc] = { morf, lines: [{ line, text, rate, parts: [base64 PCM, ...] }] }
//
// morf: the ten 28 x 25 frames in which the small face turns into a skull when the merc dies
// (MORF<merc>.PCC in DAT\MF1.DAT, mercs below 30, or DAT\MF2.DAT; added mercs:
// portraits\<merc>-talk.png), as a PNG data URL of 280 x 25 in the colours the game shows them in.
// lines: the merc's A.I.M. screen lines (the video call, where the game shows the talking
// portrait; the natives have none): original mercs from the disc archive AIM\<merc> (entries <merc>AIM<line>[A|B].8,
// 8-bit unsigned mono PCM at 22050 Hz) with the texts of EDT\AIMQUOTE.EDT (14 records of 200
// bytes per merc); added mercs from voices\<merc>\aim\<line>[a|b]*.wav with the texts of
// voices\<merc>\stringtable.xml. Synthetic recordings (*_gen.wav) are left out: only real recordings.
// An added merc without own lines or strip has none in its file; the page then uses those of the
// merc he speaks as, as the game does.
//
// The scripts are only rewritten when their sources change (the first line holds a key of the
// sources' sizes and times), so starting the editor stays quick.
import fs from 'node:fs';
import { voiceKey, voiceValues } from './voice-stringtable.mjs';
import path from 'node:path';
import crypto from 'node:crypto';
import assetFormat from './asset-format.cjs';
import '../app/data-format.js';

const { archive, pcx, pngUrl } = assetFormat;
const VERSION = 1, AIM_LINES = 14, TEXT_RECORD = 200, FIRST_ADDED = 67, LAST_ADDED = 98, ORIGINAL = 60;

const edt = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s.trim(); };
const stat = (file) => { try { const s = fs.statSync(file); return `${file}|${s.size}|${s.mtimeMs}`; } catch { return `${file}|-`; } };

// 8-bit or 16-bit PCM WAV -> { rate, pcm: 8-bit unsigned mono }
function wavRead(b) {
  if (b.toString('latin1', 0, 4) !== 'RIFF' || b.toString('latin1', 8, 12) !== 'WAVE') throw new Error('not a WAV file');
  let p = 12, rate = 22050, bits = 8, channels = 1, data = null;
  while (p + 8 <= b.length) {
    const tag = b.toString('latin1', p, p + 4), len = b.readUInt32LE(p + 4), body = b.subarray(p + 8, p + 8 + len);
    if (tag === 'fmt ') { channels = body.readUInt16LE(2); rate = body.readUInt32LE(4); bits = body.readUInt16LE(14); }
    else if (tag === 'data') data = body;
    p += 8 + len + (len & 1);
  }
  if (!data) throw new Error('no sound data');
  const step = (bits / 8) * channels, n = Math.floor(data.length / step), pcm = Buffer.alloc(n);
  for (let i = 0; i < n; i++) pcm[i] = bits === 16 ? (data.readInt16LE(i * step) >> 8) + 128 : data[i * step];
  return { rate, pcm };
}

function addedTexts(folder) {
  const values = voiceValues(folder);
  return new Map(Array.from({ length: 14 }, (_, cue) => [cue, values[voiceKey('aim', cue)]]));
}

// tacticalPalette: 768 bytes, the colours the game draws the death strips with (or null: the
// colours stored in each strip).
export function writeFaceData({ install, disc, dataDir, outDir, mercIds, mercPacks = {}, tacticalPalette, warnings }) {
  fs.mkdirSync(outDir, { recursive: true });
  const mf = [path.join(install, 'DAT/MF1.DAT'), path.join(install, 'DAT/MF2.DAT')];
  const quotes = path.join(install, 'EDT/AIMQUOTE.EDT');
  const palKey = tacticalPalette ? crypto.createHash('sha1').update(tacticalPalette).digest('hex') : '-';
  let archives = null, texts;
  const load = () => {
    if (archives) return;
    archives = new Map();
    for (const f of mf) { try { for (const [k, v] of archive(fs.readFileSync(f))) archives.set(k, v); } catch { warnings.push(`Face animations not found: ${f}`); } }
    try { texts = fs.readFileSync(quotes); } catch { texts = null; warnings.push(`A.I.M. line texts not found: ${quotes}`); }
  };
  const strip = (img) => pngUrl(img.px, img.w, img.h, img.pal);
  let written = 0;
  const keep = new Set();
  for (const id of mercIds) {
    const pack = mercPacks[id];
    const added = !!pack || id >= FIRST_ADDED && id <= LAST_ADDED;
    const file = path.join(outDir, `${id}.js`);
    keep.add(`${id}.js`);
    const voiceDir = pack ? pack.record.voiceSet && globalThis.JADATA.mercPackKey.test(pack.record.voiceSet)
      ? path.join(dataDir, 'voices', 'mercs', pack.record.voiceSet)
      : path.join(dataDir, 'mercs', pack.folder, 'voices') : path.join(dataDir, 'voices', String(id));
    const talk = pack ? path.join(dataDir, 'mercs', pack.folder, 'portrait-talk.png') : path.join(dataDir, 'portraits', `${id}-talk.png`);
    const aimDir = path.join(voiceDir, 'aim');
    const sources = added
      ? [stat(talk), stat(path.join(voiceDir, 'stringtable.xml')), ...(fs.existsSync(aimDir) ? fs.readdirSync(aimDir).sort().map(n => stat(path.join(aimDir, n))) : [])]
      : [...mf.map(stat), stat(quotes), stat(path.join(disc, 'AIM', String(id)))];
    const key = crypto.createHash('sha1').update(JSON.stringify([VERSION, palKey, sources])).digest('hex');
    const head = `// faces ${key}\n`;
    try { const fd = fs.openSync(file, 'r'), b = Buffer.alloc(head.length); fs.readSync(fd, b, 0, b.length, 0); fs.closeSync(fd); if (b.toString('latin1') === head) continue; } catch { /* write it */ }
    const face = { morf: null, lines: [] };
    try {
      if (added) {
        if (fs.existsSync(talk)) face.morf = 'data:image/png;base64,' + fs.readFileSync(talk).toString('base64');
        const lineTexts = addedTexts(voiceDir), byLine = new Map();
        if (fs.existsSync(aimDir)) for (const name of fs.readdirSync(aimDir).sort()) {
          const m = /^(\d+)([ab])?.*\.wav$/i.exec(name);
          if (!m || /_gen\.wav$/i.test(name)) continue;
          const w = wavRead(fs.readFileSync(path.join(aimDir, name))), n = Number(m[1]);
          if (!byLine.has(n)) byLine.set(n, { line: n, text: lineTexts.get(n) || '', rate: w.rate, parts: [] });
          byLine.get(n).parts.push(w.pcm.toString('base64'));
        }
        face.lines = [...byLine.values()];
      } else {
        load();
        const morf = archives.get(`MORF${id}.PCC`);
        if (morf) { const img = pcx(morf); if (tacticalPalette) img.pal = tacticalPalette; face.morf = strip(img); }
        const aimFile = path.join(disc, 'AIM', String(id));
        if (fs.existsSync(aimFile)) {
          const a = archive(fs.readFileSync(aimFile));
          for (let n = 0; n < AIM_LINES; n++) {
            const parts = [`${id}AIM${n}.8`, `${id}AIM${n}A.8`, `${id}AIM${n}B.8`].map(k => a.get(k)).filter(Boolean);
            if (!parts.length) continue;
            const at = (id * AIM_LINES + n) * TEXT_RECORD;
            const text = texts && at + TEXT_RECORD <= texts.length ? edt(texts.subarray(at, at + TEXT_RECORD)) : '';
            face.lines.push({ line: n, text, rate: 22050, parts: parts.map(p => p.toString('base64')) });
          }
        } else if (id < ORIGINAL) warnings.push(`Speech of merc ${id} not found: ${aimFile}`);
      }
    } catch (err) { warnings.push(`Face animation of merc ${id} was not read: ${err.message}`); }
    fs.writeFileSync(file, head + `(window.JA_FACES = window.JA_FACES || {})[${id}] = ${JSON.stringify(face)};\n`);
    written++;
  }
  for (const name of fs.readdirSync(outDir)) if (/^\d+\.js$/.test(name) && !keep.has(name)) fs.rmSync(path.join(outDir, name));
  return written;
}
