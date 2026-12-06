// Takes from a Jagged Alliance: Deadly Games installation what the weapon patch
// (patch-weapons.ps1 + host-mods-weapons.c) needs for the Deadly Games weapons added to the game:
//
//   node extract-dg-weapons.mjs [--dg <Deadly Games folder>] [--data <game data folder>] [--keep-json]
//
//   <data>\sounds\<name>.wav   the tactical sounds the first game does not have, from FX\OVER
//                              (8-bit mono, 11025 Hz): i15 grenade launcher, i16 mortar, 44, 44m,
//                              uzi, uzm, hdg hedge trimmer, chs chain saw, chb, br vegetation
//                              breaking, chp machete chop, cam 35mm camera shutter
//   <data>\weapon-anim.bin     animation scripts of the Deadly Games states 46..54 (launcher
//                              standing and crouched, mortar from standing and from crouched,
//                              saw raise, aim, cut, lower, machete chop) from DAT\BIN.DAT, and
//                              the soldier pictures they use: frames 196..227 of each of the
//                              8 directions from DAT\SH.DAT (32x28, 8-bit)
//   <data>\weapons.json        the Deadly Games values per added item (sounds, loudness, kind
//                              of launcher, armour, pockets). Not overwritten with --keep-json.
//
// weapon-anim.bin (little endian): "JA1WPN01", u32 first frame (196), frames per direction (32),
// directions (8), bytes per frame (896), script rows (9), bytes per row (80); then the rows, then
// directions x frames x 896 bytes of pixels.
//
// In the first game the scripts are played as variants of its own states (launcher: rifle raise
// 30; mortar: throw 39; saws: knife states 34..37; chop: knife stab 36), so "go to state 51"
// (the saw's aim state) becomes "go to state 35".
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const option = (name, fallback) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : fallback; };
const dgRoot = option('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG');
const dataRoot = option('--data', process.env.JA_DATA_DIR || path.join(here, '..', '..', 'game', 'data'));
const keepJson = args.includes('--keep-json');

// Three original tactical cursor records from the DG SET cursor bank.
const cursorSet = fs.readFileSync(path.join(dgRoot, 'DAT', 'SET00.DAT'));
const setCount = cursorSet.readUInt32LE(0);
const cursorBank = (0x13c7f4 - 0x13c180) / 4;
const cursorIndices = [0x90, 0xa3, 0xba].map(id => cursorBank + id);
const cursorBase = 4 + setCount * 4;
if (setCount <= cursorIndices[2] + 1 || cursorBase > cursorSet.length)
    throw new Error('SET00.DAT does not contain the Deadly Games cursor bank');
const cursorRecords = cursorIndices.map(index => {
    const start = cursorBase + cursorSet.readUInt32LE(4 + index * 4);
    const end = cursorBase + cursorSet.readUInt32LE(8 + index * 4);
    if (start >= end || end > cursorSet.length)
        throw new Error('Invalid powered-tool cursor record ' + index);
    return cursorSet.subarray(start, end);
});
const cursorHeader = Buffer.alloc(20);
cursorHeader.write('JA1CUR01');
cursorRecords.forEach((record, i) => cursorHeader.writeUInt32LE(record.length, 8 + i * 4));
fs.writeFileSync(path.join(dataRoot, 'powered-tool-cursor.bin'), Buffer.concat([cursorHeader, ...cursorRecords]));

// ---- sounds ---------------------------------------------------------------------------
const SOUNDS = ['i15', 'i16', '44', '44m', 'uzi', 'uzm', 'hdg', 'chs', 'chb', 'br', 'chp', 'cam'];
const archive = fs.readFileSync(path.join(dgRoot, 'FX', 'OVER'));
const places = archive.readUInt32LE(0x14);            // counts the header as place 0
const entries = new Map();
for (let i = 1; i < places; ++i) {
    const at = i * 32;
    const name = archive.subarray(at, at + 16).toString('latin1').replace(/\0.*$/, '').toLowerCase();
    entries.set(name, archive.subarray(archive.readUInt32LE(at + 16), archive.readUInt32LE(at + 16) + archive.readUInt32LE(at + 20)));
}
fs.mkdirSync(path.join(dataRoot, 'sounds'), { recursive: true });
for (const name of SOUNDS) {
    const samples = entries.get(`${name}.8`);
    if (!samples) throw new Error(`FX\\OVER has no entry ${name}.8`);
    const header = Buffer.alloc(44);
    header.write('RIFF', 0, 'ascii'); header.writeUInt32LE(36 + samples.length, 4); header.write('WAVEfmt ', 8, 'ascii');
    header.writeUInt32LE(16, 16); header.writeUInt16LE(1, 20); header.writeUInt16LE(1, 22);          // PCM, mono
    header.writeUInt32LE(11025, 24); header.writeUInt32LE(11025, 28); header.writeUInt16LE(1, 32); header.writeUInt16LE(8, 34);
    header.write('data', 36, 'ascii'); header.writeUInt32LE(samples.length, 40);
    const pad = samples.length & 1 ? Buffer.alloc(1, 0x80) : Buffer.alloc(0);
    fs.writeFileSync(path.join(dataRoot, 'sounds', `${name}.wav`), Buffer.concat([header, samples, pad]));
    console.log(`sounds\\${name}.wav: ${samples.length} samples`);
}

// ---- animation scripts and pictures -----------------------------------------------------
const FIRST_FRAME = 196, FRAME_COUNT = 32, DIRECTIONS = 8, FRAME_BYTES = 32 * 28;
const DG_FRAMES_PER_DIRECTION = 228, DG_SCRIPT_OFFSET = 480, DG_STATES = 88, ROW_BYTES = 80;
const DG_FIRST_STATE = 46, ROWS = 9;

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
const used = new Set();
for (let row = 0; row < ROWS; ++row) {
    const state = DG_FIRST_STATE + row;
    const words = [];
    for (let i = 0; i < ROW_BYTES / 2; ++i) words.push(bin.readUInt16LE(DG_SCRIPT_OFFSET + state * ROW_BYTES + i * 2));
    const end = words.indexOf(999);
    if (end < 0) throw new Error(`script of state ${state} has no end word`);
    for (let i = 0; i < end; ++i) {
        const word = words[i];
        if (word === 551) words[i] = 535;                       // saw aim state 51 -> knife aim state 35
        else if (word >= 500 && word !== 504 && word !== 505 && word !== 535) throw new Error(`script of state ${state} goes to unexpected state ${word - 500}`);
        else if (word >= 182 && word < 350) {
            if (word < FIRST_FRAME || word >= FIRST_FRAME + FRAME_COUNT) throw new Error(`script of state ${state} uses frame ${word}`);
            used.add(word);
        }
    }
    words.forEach((word, i) => rows.writeUInt16LE(word, row * ROW_BYTES + i * 2));
    console.log(`row ${row} (DG state ${state}): ${words.slice(0, end + 1).join(' ')}`);
}
console.log(`frames used: ${[...used].sort((a, b) => a - b).join(' ')}`);

const header = Buffer.alloc(32);
header.write('JA1WPN01', 0, 'ascii');
[FIRST_FRAME, FRAME_COUNT, DIRECTIONS, FRAME_BYTES, ROWS, ROW_BYTES].forEach((value, i) => header.writeUInt32LE(value, 8 + i * 4));
const parts = [header, rows];
for (let direction = 0; direction < DIRECTIONS; ++direction)
    for (let i = 0; i < FRAME_COUNT; ++i) parts.push(frame(direction * DG_FRAMES_PER_DIRECTION + FIRST_FRAME + i));
fs.writeFileSync(path.join(dataRoot, 'weapon-anim.bin'), Buffer.concat(parts));
console.log(`weapon-anim.bin: ${Buffer.concat(parts).length} bytes`);

// ---- values per added item --------------------------------------------------------------
// Read from DG.EXE 1.13: fire sound table loc_108EF0 (sound place, volume per item), shot
// loudness loc_105FFC, impact loudness loc_106011 (read only for items up to 18, loc_5F5xx),
// body armour words at loc_105FF4 + 2 x item, armour wear words at loc_105FE8 + 2 x item, the
// threat word at +6 of the weapon record loc_1088A6 + 8 x item (loc_983C8).
// Sound places 48..59 of Deadly Games are the files extracted above.
// A Deadly Games item takes no values from an original item (items.json "deadlyGames",
// host-mods.c), so every value it needs is listed here; see docs\deadly-games-item-behaviour.md.
const exe = fs.readFileSync(path.join(dgRoot, 'DG.EXE'));
const DATA = 0x632A4;                                            // data address + this = file offset
const DG_SOUND_NAMES = { 48: 'i15', 49: 'i16', 51: '44', 52: '44m', 53: 'uzi', 54: 'uzm', 55: 'hdg', 56: 'chs', 58: 'br', 59: 'chp' };
const threat = (dg) => exe.readUInt16LE(0x1088A6 + DATA + dg * 8 + 6);
const armourWord = (dg) => exe.readUInt16LE(0x105FF4 + DATA + 2 * dg);
const wearWord = (dg) => exe.readUInt16LE(0x105FE8 + DATA + 2 * dg);
const gun = (id, dg) => {
    const slot = exe[0x108EF0 + DATA + dg * 2], volume = exe[0x108EF0 + DATA + dg * 2 + 1];
    if (!DG_SOUND_NAMES[slot]) throw new Error(`Deadly Games item ${dg} has fire sound ${slot}, which is not one of the extracted ones`);
    const entry = { id, fireSound: DG_SOUND_NAMES[slot], fireVolume: volume, shotNoise: exe[0x105FFC + DATA + dg] };
    if (dg <= 18) { entry.hitNoise = exe[0x106011 + DATA + dg]; entry.reloadSound = dg < 10 ? 15 : 14; }
    return entry;
};
// Blades (items 21, 22, 122..125): no impact noise (only items up to 18 have one), and the wear
// on a hit is halved for the combat knife (22) and the machete (123) only (loc_43CA2).
const blade = (id, dg) => ({ id, hitNoise: 0, ...(dg === 22 || dg === 123 ? { halfBladeWear: 1 } : {}) });
// Our item -> Deadly Games item (game\data\items.json "deadlyGames").
const DG_ITEMS = { 136: 5, 137: 9, 138: 11, 139: 15, 140: 19, 141: 20, 142: 27, 143: 32, 144: 53, 145: 68, 146: 80, 162: 114, 163: 122, 164: 123, 165: 124, 166: 125, 167: 58 };
for (let id = 147; id <= 161; ++id) DG_ITEMS[id] = id - 48;      // mission objects 99..113
const own = {
    136: gun(136, 5), 137: gun(137, 9), 138: gun(138, 11), 139: gun(139, 15),
    140: { ...gun(140, 19), fires: 1, minRange: 75 },
    141: { ...gun(141, 20), fires: 2, minRange: 150 },
    143: { id: 143, explosion: 3, hitNoise: 20 },
    // Leather Vest (53): never wears (loc_492xx skips item 0x35), shows 5 (loc_5D55C, first case).
    144: { id: 144, armour: armourWord(53), armourWear: 0, armourShown: 5 },
    163: blade(163, 122),
    164: { ...blade(164, 123), cuts: 1 },
    165: { ...blade(165, 124), cuts: 2, swingSound: 'hdg' },
    166: { ...blade(166, 125), cuts: 3, swingSound: 'chs' },
    // Ultra Shield Vest (58): worn in the vest place like the first game's 49 (loc_491A9 tests
    // 0x3A), armour and wear from the word tables, shows 20 (loc_5D630), three pockets.
    167: { id: 167, armour: armourWord(58), armourWear: wearWord(58), armourShown: 20, pockets: 3 },
};
// Enemy threat rating of the hand item (host-mods-weapons.c "threat"). Deadly Games' own value
// (the word at +6 of the weapon record) is on another scale than the first game's rule (guns
// 3 x item number = 3..42, knives 2 and 5, thrown items 15), and the rest of the threat formula
// here is the first game's, so the Deadly Games weapons are placed on the first game's scale
// (decided 2026-11-30, docs\deadly-games-item-behaviour.md): guns and blades by class and
// damage next to the original weapons, the launcher by Deadly Games' ratio to a grenade, the
// mortar above every gun because it fires from out of sight through a spotter, the shell 0
// (Deadly Games gives the shell in the hand the mortar's 50, which looks like a mistake: a shell
// in the hand cannot be fired). Items not listed keep Deadly Games' value (all 0).
const FIRST_GAME_SCALE = { 136: 21, 137: 24, 138: 24, 139: 27, 140: 18, 141: 45, 143: 0, 163: 2, 164: 5, 165: 5, 166: 8 };
const items = Object.keys(DG_ITEMS).map(Number).sort((a, b) => a - b)
    .map((id) => ({ ...(own[id] || { id }), threat: FIRST_GAME_SCALE[id] ?? threat(DG_ITEMS[id]) }));
const jsonPath = path.join(dataRoot, 'weapons.json');
if (keepJson && fs.existsSync(jsonPath)) console.log('weapons.json kept');
else {
    fs.writeFileSync(jsonPath, `{\n  "items": [\n${items.map((item) => `    ${JSON.stringify(item)}`).join(',\n')}\n  ]\n}\n`);
    console.log(`weapons.json: ${items.length} items`);
}
