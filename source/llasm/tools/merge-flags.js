// Merges instruction_flags.sci files (OR of set and clear masks per address), sorted by address.
const fs = require('fs'); const m = new Map();
for (const f of process.argv.slice(2)) for (const l of fs.readFileSync(f, 'latin1').split(/\r?\n/)) {
  const r = /^loc_([0-9A-F]+),\s*(0x[0-9a-f]+|\d+)\s*,\s*(0x[0-9a-f]+|\d+)/i.exec(l); if (!r) continue;
  const a = parseInt(r[1], 16), e = m.get(a) || [0, 0]; e[0] |= Number(r[2]); e[1] |= Number(r[3]); m.set(a, e);
}
for (const a of [...m.keys()].sort((x, y) => x - y)) console.log(`loc_${a.toString(16).toUpperCase()},0x${m.get(a)[0].toString(16)},0x${m.get(a)[1].toString(16)}`);
