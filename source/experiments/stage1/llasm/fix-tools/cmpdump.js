// stage1 fix: compares two dumps (x64 build vs llasm build) of the guest data segment etc.
// usage: node cmpdump.js a.bin b.bin [max]   Differences that are a relocated data pointer are ignored.
const fs = require('fs');
function load(p) {
  const b = fs.readFileSync(p); const regs = []; let o = 0;
  while (o < b.length) { const base = b.readUInt32LE(o), size = b.readUInt32LE(o + 4); regs.push({ base, size, data: b.subarray(o + 8, o + 8 + size) }); o += 8 + size; }
  return regs;
}
const A = load(process.argv[2]), B = load(process.argv[3]); const max = +(process.argv[4] || 40);
const dA = A[0], dB = B[0]; const delta = (dB.base - dA.base) >>> 0;
const inA = v => v >= dA.base && v < dA.base + dA.size;
console.log('dseg x64 %s llasm %s delta %s', dA.base.toString(16), dB.base.toString(16), delta.toString(16));
for (let r = 0; r < Math.min(A.length, B.length); ++r) {
  const a = A[r].data, b = B[r].data; let n = 0, shown = 0, i = 0; const n4 = Math.min(a.length, b.length);
  while (i < n4) {
    if (a[i] === b[i]) { ++i; continue; }
    // try relocated pointer at any of the 4 windows covering i
    let ok = false;
    for (let s = Math.max(0, i - 3); s <= i && s + 4 <= n4; ++s) {
      const va = a.readUInt32LE(s), vb = b.readUInt32LE(s);
      if (inA(va) && ((va + delta) >>> 0) === vb) { ok = true; i = s + 4; break; }
    }
    if (ok) continue;
    ++n;
    if (shown < max) { ++shown; const s = i & ~3;
      console.log('region %d off %s (guest-x64 %s) x64 %s ll %s', r, i.toString(16), (A[r].base + i).toString(16),
        a.subarray(s, s + 16).toString('hex'), b.subarray(s, s + 16).toString('hex')); }
    ++i;
  }
  console.log('region %d base %s size %s: %d differing bytes', r, A[r].base.toString(16), A[r].size.toString(16), n);
}
