// Builds data\crouch-fire.bin for the "shoot while crouched" patch (patch-crouch-fire.ps1 + host-mods.c)
// from a Jagged Alliance: Deadly Games installation.
//
//   node build-crouch-data.js [<Deadly Games folder>] [<output file>]
//
// Taken from Deadly Games:
//   DAT\SH.DAT   frames 182-195 of each of the 8 directions (228 frames per direction): the crouched
//                rifle raise/aim/fire (182-188) and pistol raise/aim/fire (189-195) pictures, 32x28, 8-bit
//   DAT\BIN.DAT  the animation scripts of states 38-45 (80 bytes each, table at file offset 480):
//                crouched pistol raise, aim, fire, lower and the same four for rifles
//
// In the first game these scripts are the crouched variants of states 26-33 (rows 68-75 of the script
// table), so their "go to state" words are rewritten: 500+38..45 becomes 500+26..33, and the "back to
// standing" word 504 at the end of the two lowering scripts becomes 505 (crouched idle).
//
// File layout (little endian):
//   0   8 bytes  "JA1CRF01"
//   8   u32      first frame index (182)
//   12  u32      frames per direction (14)
//   16  u32      directions (8)
//   20  u32      bytes per frame (896)
//   24  u32      script rows (8)
//   28  u32      bytes per script row (80)
//   32  rows x 80 bytes of scripts, then directions x frames x 896 bytes of pixels
const fs = require('fs');
const path = require('path');

const dgRoot = process.argv[2] || 'D:/Games/Jagged Alliance - DG';
const output = process.argv[3] || path.join(__dirname, 'data', 'crouch-fire.bin');

const FIRST_FRAME = 182, FRAME_COUNT = 14, DIRECTIONS = 8, FRAME_BYTES = 32 * 28;
const DG_FRAMES_PER_DIRECTION = 228, DG_SCRIPT_OFFSET = 480, DG_STATES = 88, ROW_BYTES = 80;
const DG_FIRST_STATE = 38, ROWS = 8, JA_FIRST_STATE = 26;

const sh = fs.readFileSync(path.join(dgRoot, 'DAT', 'SH.DAT'));
const count = sh.readUInt32LE(0);
if (count < DIRECTIONS * DG_FRAMES_PER_DIRECTION) throw new Error(`SH.DAT holds ${count} frames; this is not the Deadly Games file`);
const base = 4 + count * 4;
const frame = (number) => {
    const start = base + sh.readUInt32LE(4 + number * 4);
    const end = number + 1 < count ? base + sh.readUInt32LE(8 + number * 4) : sh.length;
    if (end - start !== FRAME_BYTES) throw new Error(`frame ${number} has ${end - start} bytes, expected ${FRAME_BYTES}`);
    return sh.subarray(start, end);
};

const bin = fs.readFileSync(path.join(dgRoot, 'DAT', 'BIN.DAT'));
if (bin.length < DG_SCRIPT_OFFSET + DG_STATES * ROW_BYTES) throw new Error('BIN.DAT is too short');
const rows = Buffer.alloc(ROWS * ROW_BYTES);
for (let row = 0; row < ROWS; ++row) {
    const words = [];
    for (let i = 0; i < ROW_BYTES / 2; ++i) words.push(bin.readUInt16LE(DG_SCRIPT_OFFSET + (DG_FIRST_STATE + row) * ROW_BYTES + i * 2));
    const end = words.indexOf(999);
    if (end < 0) throw new Error(`script of state ${DG_FIRST_STATE + row} has no end word`);
    for (let i = 0; i < end; ++i) {
        const word = words[i];
        if (word >= 500 + DG_FIRST_STATE && word < 500 + DG_FIRST_STATE + ROWS) words[i] = word - DG_FIRST_STATE + JA_FIRST_STATE;
        else if (word === 504) words[i] = 505;
        else if (word >= 500) throw new Error(`script of state ${DG_FIRST_STATE + row} goes to unexpected state ${word - 500}`);
        else if (word >= FIRST_FRAME + FRAME_COUNT && word < 350) throw new Error(`script of state ${DG_FIRST_STATE + row} uses frame ${word}`);
    }
    words.forEach((word, i) => rows.writeUInt16LE(word, row * ROW_BYTES + i * 2));
    console.log(`row ${68 + row} (variant of state ${JA_FIRST_STATE + row}, from DG state ${DG_FIRST_STATE + row}): ${words.slice(0, end + 1).join(' ')}`);
}

const header = Buffer.alloc(32);
header.write('JA1CRF01', 0, 'ascii');
[FIRST_FRAME, FRAME_COUNT, DIRECTIONS, FRAME_BYTES, ROWS, ROW_BYTES].forEach((value, i) => header.writeUInt32LE(value, 8 + i * 4));
const parts = [header, rows];
for (let direction = 0; direction < DIRECTIONS; ++direction)
    for (let i = 0; i < FRAME_COUNT; ++i) parts.push(frame(direction * DG_FRAMES_PER_DIRECTION + FIRST_FRAME + i));
fs.mkdirSync(path.dirname(output), { recursive: true });
fs.writeFileSync(output, Buffer.concat(parts));
console.log(`${output}: ${Buffer.concat(parts).length} bytes`);
