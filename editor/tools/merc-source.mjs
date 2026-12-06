import fs from 'node:fs';
import path from 'node:path';
import '../app/data-format.js';

const J = globalThis.JADATA;

export function sourceMercs(dataDir) {
  const mercs = JSON.parse(fs.readFileSync(path.join(dataDir, 'mercs.json'), 'utf8')).mercs;
  const sharedXml = path.join(dataDir, 'stringtable.xml');
  const shared = fs.existsSync(sharedXml) ? J.stringtableValues(fs.readFileSync(sharedXml, 'utf8')) : {};
  for (const merc of mercs)
    for (const field of ['name', 'shortName', 'biography']) merc[field] = shared[merc[field]] ?? merc[field];
  const root = path.join(dataDir, 'mercs');
  if (!fs.existsSync(root)) return mercs;
  const used = new Set(mercs.map(merc => merc.id));
  for (const dir of fs.readdirSync(root, { withFileTypes: true })) {
    if (!dir.isDirectory() || !J.mercPackKey.test(dir.name)) continue;
    const folder = path.join(root, dir.name);
    const profile = path.join(folder, 'merc.json');
    if (!fs.existsSync(profile)) continue;
    const merc = JSON.parse(fs.readFileSync(profile, 'utf8'));
    const id = J.shippedMercSlot(merc.id);
    if (id === null || used.has(id)) continue;
    const xml = path.join(folder, 'stringtable.xml');
    const local = fs.existsSync(xml) ? J.stringtableValues(fs.readFileSync(xml, 'utf8')) : {};
    for (const field of ['name', 'shortName', 'biography']) merc[field] = local[merc[field]] ?? shared[merc[field]] ?? merc[field];
    mercs.push({ ...merc, id, folder });
    used.add(id);
  }
  return mercs;
}

export function mercVoiceFolder(dataDir, merc, id = merc.id) {
  return merc?.folder ? path.join(merc.folder, 'voices') : path.join(dataDir, 'voices', String(id));
}
