// Extracts object 1 (code) of the DOS/4GW-bound LE executable JA.EXE as raw bytes, following
// SR_loader.c (skip the MZ/BW stub chain, then copy the pages one after the other from
// DataPagesOffset, which counts from the MZ header of the LE program). Stage 1 helper; reads the exe only.
const fs = require('fs');
const file = fs.readFileSync(process.argv[2]);
let mz = 0;
const u16 = o => file.readUInt16LE(o), u32 = o => file.readUInt32LE(o);
if (u16(mz + 0x18) !== 0x40 || u16(mz + 0x3c) === 0) {
  for (;;) {
    let next = u16(mz + 2) + 512 * u16(mz + 4);
    if (u16(mz) === 0x5a4d) next -= 512; else if (u16(mz) !== 0x5742) throw new Error('bad stub chain');
    mz += next;
    if (u16(mz) === 0x5a4d && u16(mz + 0x18) === 0x40 && u16(mz + 0x3c) !== 0) break;
  }
}
const le = mz + u32(mz + 0x3c);
if (u32(le) !== 0x454c) throw new Error('no LE header');
const objTab = le + u32(le + 0x40), dataPages = mz + u32(le + 0x80);
const size = u32(objTab), base = u32(objTab + 4);
fs.writeFileSync(process.argv[3], file.subarray(dataPages, dataPages + size));
console.log(`object 1 base 0x${base.toString(16)} size 0x${size.toString(16)}`);
