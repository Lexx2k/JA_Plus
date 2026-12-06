// Builds data\blood-stains.bin, the blood stain pictures of Deadly Games, for the "Blood Stains"
// option (host-zoom.c, HookBloodDraw) from a Jagged Alliance: Deadly Games installation.
//
//   node build-blood-data.js [<Deadly Games folder>] [<output file>]
//
// Deadly Games keeps its stains in the tile sets DAT\SET00.DAT .. SET17.DAT. Sets 0-9 are the first
// game's DAT\TILES0.DAT .. TILES9.DAT with 82 more entries (same palette indexes), so their stains
// fit the first game's tile sets one to one. A set file is a u32 count, count u32 offsets
// (relative to the end of that table) and x86 drawing programs: mov byte/word/dword [edi+d8], imm /
// add edi, ebx / ret, each after a u16 width and u16 height. Entries 1292-1331 are the stain
// table Deadly Games reads at loc_13D5B4 (40 programs, index = the tile's stain byte):
//   0-3, 4-7, 8-11, 12-15   four sizes, four shapes each (0 is empty), red rim
//   16                      a large stain Deadly Games does not place
//   17-19                   crosshair markers, never drawn by Deadly Games
//   20                      a red ring; Deadly Games shows it when a dark-rim stain 24 fades
//   21-23, 24-27 .. 32-35   the same sizes with a darker rim: Deadly Games adds 20 on terrain class 3
//   36                      the dark-rim twin of 16; 37-39 empty
//
// File layout (little endian):
//   0   8 bytes  "JA1BLD01"
//   8   u32      sets (10)
//   12  u32      programs per set (40)
//   16  sets x programs x (u32 offset from the file start, u32 length), then the programs
const fs = require('fs');
const path = require('path');

const dgRoot = process.argv[2] || 'D:/Games/Jagged Alliance - DG';
const output = process.argv[3] || path.join(__dirname, '..', '..', 'game', 'data', 'blood-stains.bin');

const SETS = 10, PROGRAMS = 40, FIRST_ENTRY = 1292, DG_ENTRIES = 1409;

// The length of a drawing program up to and with its ret; throws on anything else.
function programLength(d, start) {
    let p = start;
    for (;;) {
        if (p >= d.length) throw new Error(`program at ${start} runs past the file`);
        const b = d[p];
        if (b === 0xc3) return p + 1 - start;
        if (b === 0x03 && d[p + 1] === 0xfb) p += 2;
        else if (b === 0xc6 && d[p + 1] === 0x47) p += 4;
        else if (b === 0x66 && d[p + 1] === 0xc7 && d[p + 2] === 0x47) p += 6;
        else if (b === 0xc7 && d[p + 1] === 0x47) p += 7;
        else throw new Error(`program at ${start}: unexpected byte ${b.toString(16)} at ${p}`);
    }
}

const table = [], programs = [];
let offset = 16 + SETS * PROGRAMS * 8;
for (let set = 0; set < SETS; ++set) {
    const name = `SET${String(set).padStart(2, '0')}.DAT`;
    const d = fs.readFileSync(path.join(dgRoot, 'DAT', name));
    const count = d.readUInt32LE(0);
    if (count !== DG_ENTRIES) throw new Error(`${name} holds ${count} entries; this is not the Deadly Games file`);
    const base = 4 + count * 4;
    for (let i = 0; i < PROGRAMS; ++i) {
        const start = base + d.readUInt32LE(4 + (FIRST_ENTRY + i) * 4);
        const length = programLength(d, start);
        const bytes = d.subarray(start, start + length);
        table.push([offset, length]);
        programs.push(bytes);
        offset += length;
    }
}

const header = Buffer.alloc(16 + SETS * PROGRAMS * 8);
header.write('JA1BLD01', 0, 'ascii');
header.writeUInt32LE(SETS, 8);
header.writeUInt32LE(PROGRAMS, 12);
table.forEach(([at, length], i) => { header.writeUInt32LE(at, 16 + i * 8); header.writeUInt32LE(length, 20 + i * 8); });
const file = Buffer.concat([header, ...programs]);
fs.mkdirSync(path.dirname(output), { recursive: true });
fs.writeFileSync(output, file);
console.log(`${output}: ${file.length} bytes, ${SETS} sets of ${PROGRAMS} stain pictures`);
