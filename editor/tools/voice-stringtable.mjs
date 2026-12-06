import fs from 'node:fs';
import path from 'node:path';
import '../app/data-format.js';

const J = globalThis.JADATA;
const keyPattern = /<Key\s+ID="([^"]+)">[\s\S]*?<\/Key>/g;
export const voiceKey = (archive, cue) => `STR_JAP_VOICE_${archive.toUpperCase()}_${String(cue).toUpperCase()}`;

export function voiceTable(folder) {
  const file = path.join(folder, 'stringtable.xml');
  return fs.existsSync(file) ? fs.readFileSync(file, 'utf8') : '';
}

export function voiceValues(folder) {
  return J.stringtableValues(voiceTable(folder));
}

export function replaceVoicePackage(xml, name, entries) {
  const table = xml || '<?xml version="1.0" encoding="UTF-8"?>\n<Project name="JA Plus">\n</Project>\n';
  const packagePattern = new RegExp(`[ \\t]*<Package name="${name}">[\\s\\S]*?</Package>(?:\\r?\\n)?`);
  const records = new Map([...table.matchAll(keyPattern)].map(match => [match[1], match[0]]));
  const otherKeys = new Set([...table.replace(packagePattern, '').matchAll(keyPattern)].map(match => match[1]));
  const seen = new Set();
  const rows = [];
  for (const { id, text, note } of entries) {
    if (seen.has(id)) throw Error(`Duplicate voice cue ${id}`);
    seen.add(id);
    if (otherKeys.has(id)) continue;
    if (note) rows.push(`    <!-- ${note.replace(/-{2,}/g, '-').replace(/-$/, '- ')} -->`);
    const record = records.get(id) ?? `<Key ID="${id}"><English></English></Key>`;
    rows.push('    ' + J.setStringtableValues(record, { [id]: text }));
  }
  const updated = rows.length ? `  <Package name="${name}">\n${rows.join('\n')}\n  </Package>\n` : '';
  if (packagePattern.test(table)) return table.replace(packagePattern, () => updated);
  if (!table.includes('</Project>')) throw Error('Voice stringtable has no closing Project element');
  return table.replace('</Project>', () => updated + '</Project>');
}
