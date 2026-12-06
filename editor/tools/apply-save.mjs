// Writes a save that the editor handed over as a download (ja-editor-save.json) into the game's
// data folder. Browsers that cannot write folders themselves (Firefox) save this way.
//   node tools/apply-save.mjs [file] [--data <folder>] [--keep]
// Without a file it takes the newest ja-editor-save*.json in the Downloads folder. The file is
// deleted after it has been applied (--keep leaves it).
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const opt = (name) => { const i = args.indexOf(name); return i >= 0 ? args.splice(i, 2)[1] : undefined; };
const dataDir = path.resolve(opt('--data') || process.env.JA_DATA_DIR || path.join(here, '../../game/data'));
const keep = args.includes('--keep');
let file = args.find(a => !a.startsWith('--'));
if (!file) {
  const downloads = path.join(os.homedir(), 'Downloads');
  const found = fs.existsSync(downloads) ? fs.readdirSync(downloads).filter(n => /^ja-editor-save.*[.]json$/i.test(n)).map(n => path.join(downloads, n)) : [];
  if (!found.length) { console.log('No saved changes waiting in ' + downloads + '.'); process.exit(0); }
  found.sort((a, b) => fs.statSync(b).mtimeMs - fs.statSync(a).mtimeMs);
  file = found[0];
  if (!keep) for (const older of found.slice(1)) fs.rmSync(older); // superseded saves
}
const save = JSON.parse(fs.readFileSync(file, 'utf8'));
if (save.kind !== 'ja-editor-save') { console.error(file + ' is not a save of the editor.'); process.exit(1); }
// Only the files the editor writes, and only inside the data folder.
const allowed = /^(mercs[.]json|items[.]json|recipes[.]json|micky[.]json|stringtable[.]xml|portraits[/][0-9]+(-face)?[.]png|pictures[/][0-9]+[.]png|mercs[/][a-z0-9_-](?:[a-z0-9_.-]{0,61}[a-z0-9_-])?[/](?:merc[.]json|stringtable[.]xml|portrait(?:-face)?[.]png))$/;
let written = 0, removed = 0;
for (const [name, b64] of Object.entries(save.files || {})) {
  if (!allowed.test(name)) { console.error('Skipped unexpected file name: ' + name); continue; }
  const target = path.join(dataDir, name);
  fs.mkdirSync(path.dirname(target), { recursive: true });
  fs.writeFileSync(target, Buffer.from(b64, 'base64'));
  written++;
}
for (const name of save.remove || []) {
  if (!allowed.test(name)) { console.error('Skipped unexpected file name: ' + name); continue; }
  const target = path.join(dataDir, name);
  if (fs.existsSync(target)) { fs.rmSync(target); removed++; }
}
if (!keep) fs.rmSync(file);
console.log('Applied the save of ' + save.saved + ': ' + written + ' files written, ' + removed + ' removed in ' + dataDir);
