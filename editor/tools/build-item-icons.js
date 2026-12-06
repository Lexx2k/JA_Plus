// Builds data\item-icons.bin, the small map icons (an item lying on the ground) of the Deadly Games
// items, from a Jagged Alliance: Deadly Games installation and data\items.json.
//
//   node build-item-icons.js [<Deadly Games folder>] [<data folder>]
//
// An item's map icon in both games is entry <item picture> of DAT\SINV.DAT (the first game: 118
// entries, Deadly Games: 132), a drawing program in the tile program format (mov byte/word/dword
// [edi+d8], imm / add edi, ebx / ret; see host-llasm.c). Deadly Games numbers its pictures
// differently, so each added item of items.json whose picture is 118 or more is matched by name
// with Deadly Games' item texts (EDT\INV.EDT, 270 bytes per item, name in the first 30) and gets
// the icon of that item's Deadly Games picture (byte 2 of its 16-byte record in DG.EXE at
// 0x16c1be). Pictures without a Deadly Games match keep the borrowed original icon.
//
// File layout (little endian):
//   0   8 bytes  "JA1ICN01"
//   8   u32      count
//   12  count x (u32 our picture number, u32 offset from the file start, u32 length), then the programs
const fs = require('fs');
const path = require('path');
require('../app/data-format.js');

const dgRoot = process.argv[2] || 'D:/Games/Jagged Alliance - DG';
const dataDir = process.argv[3] || path.join(__dirname, '..', '..', 'game', 'data');
const output = path.join(dataDir, 'item-icons.bin');

const DG_ITEM_TABLE = 0x16c1be, DG_ITEM_RECORD = 16, TEXT_RECORD = 270, NAME_BYTES = 30, FIRST_PICTURE = 118;

const edt = (b) => { let s = ''; for (const c of b) { if (!c) break; s += String.fromCharCode(c === 32 ? 32 : c - 1); } return s.trim(); };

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

const exe = fs.readFileSync(path.join(dgRoot, 'DG.EXE'));
if (exe[DG_ITEM_TABLE + DG_ITEM_RECORD] !== 146 || exe[DG_ITEM_TABLE + DG_ITEM_RECORD + 1] !== 3)
    throw new Error('DG.EXE is not the version this script knows (1.13)');
const text = fs.readFileSync(path.join(dgRoot, 'EDT', 'INV.EDT'));
const sinv = fs.readFileSync(path.join(dgRoot, 'DAT', 'SINV.DAT'));
const icons = sinv.readUInt32LE(0), base = 4 + icons * 4;

const dgPicture = new Map();   // name -> Deadly Games picture
for (let i = 0; i < Math.floor(text.length / TEXT_RECORD); ++i) {
    const name = edt(text.subarray(i * TEXT_RECORD, i * TEXT_RECORD + NAME_BYTES));
    if (name && !dgPicture.has(name)) dgPicture.set(name, exe[DG_ITEM_TABLE + i * DG_ITEM_RECORD + 2]);
}

const items = JSON.parse(fs.readFileSync(path.join(dataDir, 'items.json'), 'utf8'));
const list = Array.isArray(items) ? items : items.items;
const tableFile = path.join(dataDir, 'stringtable.xml');
const table = fs.existsSync(tableFile) ? globalThis.JADATA.stringtableValues(fs.readFileSync(tableFile, 'utf8')) : {};
const chosen = new Map();      // our picture -> Deadly Games picture
for (const item of list) {
    if (item.picture < FIRST_PICTURE || item.picture > 254 || chosen.has(item.picture)) continue;
    const name = table[item.name] ?? item.name;
    const picture = dgPicture.get(String(name).trim());
    if (picture === undefined || picture === 0 || picture >= icons) { console.log(`picture ${item.picture} (${name}): no Deadly Games icon, keeps the borrowed one`); continue; }
    chosen.set(item.picture, picture);
}

const entries = [...chosen].sort((a, b) => a[0] - b[0]);
const programs = [];
let offset = 12 + entries.length * 12;
const head = Buffer.alloc(offset);
head.write('JA1ICN01', 0, 'ascii');
head.writeUInt32LE(entries.length, 8);
entries.forEach(([ours, dg], i) => {
    const start = base + sinv.readUInt32LE(4 + dg * 4);
    const length = programLength(sinv, start);
    head.writeUInt32LE(ours, 12 + i * 12);
    head.writeUInt32LE(offset, 16 + i * 12);
    head.writeUInt32LE(length, 20 + i * 12);
    programs.push(sinv.subarray(start, start + length));
    offset += length;
    console.log(`picture ${ours}: Deadly Games icon ${dg}`);
});
const file = Buffer.concat([head, ...programs]);
fs.writeFileSync(output, file);
console.log(`${output}: ${file.length} bytes, ${entries.length} icons`);
