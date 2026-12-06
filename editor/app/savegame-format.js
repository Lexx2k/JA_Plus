// Jagged Alliance save files (quick.sav, DAY.SAV, OFFICE.SAV, game0.sav): layout, reading and writing.
// The layout is the order of the fwrite calls in the game's save routines (loc_2D880 for quick.sav,
// loc_4EBC8 for DAY.SAV and OFFICE.SAV); docs\savegame-format.md describes every block.
// Used by savegame.js in the page and by tools\test-savegame.mjs in Node.
(function (root) {
  // Fixed part of each kind of file. Offsets are file offsets.
  const LAYOUTS = {
    quick: {
      label: 'Tactical save (quick.sav)',
      soldiers: 0x0002, soldierCount: 48,
      profiles: 0x6002,
      sectorTable: 0x751a,   // 60 x 9 bytes
      sectors: 0x7736,       // 60 x 177 bytes
      state: 0xa0b2,         // 0x356 bytes
      replayCount: 0xc3b2,   // u16: 3-byte replay records stored near the end
      openingCash: 0xc3b4,   // loc_229AC0: cash before the tactical day's income and expenses
      fixedEnd: 0x14d9a,
    },
    day: {
      label: 'Day / office save (DAY.SAV, OFFICE.SAV)',
      soldiers: 0x001c, soldierCount: 8,
      profiles: 0x101c,
      sectorTable: 0x2534,
      sectors: 0x2750,
      state: 0x50cc,
      replayCount: null,
      openingCash: null,
      fixedEnd: 0x5491,
    },
  };
  const SOLDIER = 0x200, PROFILE = 90, PROFILES = 60, SECTORS = 60, SECTOR = 177, SECTOR_ROW = 9, STATE = 0x356;
  const SECTOR_COPY = 0xc40 * 5 + 0x960; // one sector map as in secNN.tmp: 3136 x 5 tile bytes + 200 ground items x 12
  const STOCK_KINDS = 0x88, ITEM = 12, SLOTS = 12;
  const SLOT_NAMES = ['Main hand', 'Other hand', 'Helmet', 'Eyes', 'Ears', 'Body armour', 'Vest', 'Pocket 1', 'Pocket 2', 'Pocket 3', 'Pocket 4', 'Pocket 5'];

  // Soldier record (0x200 bytes). Slots 0-7 are the team, 8-15 sector guards, 16-39 other people, 40-47 enemies.
  const SOLDIER_FIELDS = [
    { key: 'salary', label: 'Contract salary ($ / day)', off: 0x110, type: 'u16' },
    { key: 'name', label: 'Name', off: 0x16e, len: 11, type: 'str' },
    { key: 'profile', label: 'Profile (merc number)', off: 0x179, type: 'u8', merc: true },
    { key: 'slot', label: 'Slot', off: 0x17a, type: 'u8', readOnly: true },
    { key: 'body', label: 'Inventory body model', off: 0x17c, type: 'u8', max: 9 },
    { key: 'active', label: 'Active (on the map)', off: 0x182, type: 'u8' },
    { key: 'life', label: 'Health', off: 0x183, type: 'u8', bar: true },
    { key: 'maxlife', label: 'Health maximum', off: 0x184, type: 'u8', bar: true },
    { key: 'breath', label: 'Energy', off: 0x18a, type: 'u8', bar: true },
    { key: 'agility', label: 'Agility', off: 0x18b, type: 'u8', bar: true },
    { key: 'dexterity', label: 'Dexterity', off: 0x18c, type: 'u8', bar: true },
    { key: 'wisdom', label: 'Wisdom', off: 0x18d, type: 'u8', bar: true },
    { key: 'medical', label: 'Medical', off: 0x18e, type: 'u8', bar: true },
    { key: 'explosives', label: 'Explosives', off: 0x18f, type: 'u8', bar: true },
    { key: 'mechanical', label: 'Mechanical', off: 0x190, type: 'u8', bar: true },
    { key: 'marksmanship', label: 'Marksmanship', off: 0x191, type: 'u8', bar: true },
    { key: 'level', label: 'Experience level', off: 0x192, type: 'u8', max: 10 },
    { key: 'quirk', label: 'Quirk', off: 0x19c, type: 'u8' },
    { key: 'tile', label: 'Map tile (row × 56 + column)', off: 0x114, type: 'u16', readOnly: true },
    { key: 'sight', label: 'Opponents in sight', off: 0x1d5, type: 'u8' },
  ];
  // Profile record (90 bytes, the same layout as EDT\NEWPROF.EDT). The save holds the campaign's copy of profiles 0-59.
  const PROFILE_FIELDS = [
    { key: 'nick', label: 'Short name', off: 0, len: 10, type: 'str' },
    { key: 'fullname', label: 'Full name', off: 10, len: 30, type: 'str' },
    { key: 'fee', label: 'Fee $ / day', off: 40, type: 'u16' },
    { key: 'health', label: 'Health', off: 42, type: 'u8', bar: true },
    { key: 'pool', label: 'Energy', off: 43, type: 'u8', bar: true },
    { key: 'agility', label: 'Agility', off: 44, type: 'u8', bar: true },
    { key: 'marksmanship', label: 'Marksmanship', off: 45, type: 'u8', bar: true },
    { key: 'wisdom', label: 'Wisdom', off: 46, type: 'u8', bar: true },
    { key: 'medical', label: 'Medical', off: 64, type: 'u8', bar: true },
    { key: 'mechanical', label: 'Mechanical', off: 65, type: 'u8', bar: true },
    { key: 'dexterity', label: 'Dexterity', off: 66, type: 'u8', bar: true },
    { key: 'explosives', label: 'Explosives', off: 67, type: 'u8', bar: true },
    { key: 'level', label: 'Experience level', off: 68, type: 'u8', max: 10 },
    { key: 'quirk', label: 'Quirk', off: 47, type: 'u8' },
    { key: 'avail', label: 'Availability (0 free, 1-49 days away, 50 on the team)', off: 75, type: 'u8' },
    { key: 'owed', label: 'Pay owed $', off: 62, type: 'u16' },
    { key: 'grudge1', label: 'Grudge (merc)', off: 59, type: 'u8', merc: true },
    { key: 'hatesnow', label: 'Refuses / hates now (merc)', off: 60, type: 'u8', merc: true },
    { key: 'noreturn', label: 'Refuses to return', off: 61, type: 'u8' },
    { key: 'trend', label: 'Skill trend (0 same, 1 better, 2 worse)', off: 74, type: 'u8' },
    { key: 'hireNeeds', label: 'Hiring requirement', off: 53, type: 'u8' },
    { key: 'quitsAtDeaths', label: 'Deaths tolerated', off: 54, type: 'u8' },
    { key: 'quitsAtTurnover', label: 'Turnover tolerated', off: 55, type: 'u8' },
    { key: 'badDays', label: 'Bad days tolerated', off: 56, type: 'u8' },
    { key: 'quitsAtUnpaid', label: 'Unpaid days tolerated', off: 57, type: 'u8' },
    { key: 'body', label: 'Inventory body model', off: 73, type: 'u8', max: 9 },
    ...SLOT_NAMES.slice(0, 10).map((label, i) => ({ key: 'equipment' + i, label: 'Starting ' + label.toLowerCase(), off: 80 + i, type: 'u8', item: true })),
  ];
  // Campaign state block (0x356 bytes at loc_229FA0). Offsets inside the block.
  const STATE_FIELDS = [
    { key: 'day', label: 'Day', off: 0x04, type: 'i32' },
    { key: 'cash', label: 'Cash balance ($)', off: 0x24, type: 'i32' },
    { key: 'balance', label: 'Projected balance ($)', off: 0x28, type: 'i32', readOnly: true },
    { key: 'sector', label: 'Sector of the squad', off: 0x99, type: 'u8' },
    { key: 'hour', label: 'Clock: hour (1-12)', off: 0x156, type: 'u8', max: 12 },
    { key: 'minute', label: 'Clock: minute', off: 0x155, type: 'u8', max: 59 },
    { key: 'hours', label: 'Hours into the day', off: 0x154, type: 'u8' },
    { key: 'minutes', label: 'Minutes into the day', off: 0x157, type: 'i32' },
    { key: 'treePrice', label: 'Price per tapped tree ($)', off: 0x10, type: 'i32', min: 0, max: 1000000 },
    { key: 'workerPay', label: 'Native wage ($ / day)', off: 0x54, type: 'i32', min: 0, max: 1000000 },
  ];
  // Nine-byte sector row (loc_22979C + 9 x sector).
  const SECTOR_ROW_FIELDS = [
    { key: 'flags', label: 'Flags (bit 0: held by your team)', off: 0, type: 'u8', hex: true },
    { key: 'enemies', label: 'Enemies', off: 1, type: 'u8' },
    { key: 'mercs', label: 'Mercs', off: 2, type: 'u8' },
    { key: 'row3', label: '+3', off: 3, type: 'u8' },
    { key: 'guards', label: 'Guards', off: 4, type: 'u8' },
    { key: 'guardsComing', label: 'Guards on the way', off: 5, type: 'u8' },
    { key: 'trees', label: 'Trees', off: 6, type: 'u8' },
    { key: 'row7', label: '+7 (trees tapped?)', off: 7, type: 'u8' },
    { key: 'row8', label: '+8', off: 8, type: 'u8' },
  ];
  // 177-byte sector record (loc_222B74 + 177 x sector): only the understood bytes.
  const SECTOR_RECORD_FIELDS = [
    ...Array.from({ length: 8 }, (_, i) => ({ key: 'enemy' + i, label: 'Enemy ' + (i + 1), off: 150 + i, type: 'u8', choices: { 255: 'none', 1: 'alive', 254: 'dead' } })),
    { key: 'quest', label: 'Quest item', off: 158, type: 'u8', item: true },
    { key: 'copy', label: 'Map stored in the save (visited today)', off: 169, type: 'u8', readOnly: true },
  ];

  const u16 = (b, o) => b[o] | (b[o + 1] << 8);
  const i32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24));
  const marker = (b, o, name) => [...name].every((c, i) => b[o + i] === c.charCodeAt(0));

  function kindFromName(name) {
    const n = String(name || '').toLowerCase().split(/[\\/]/).pop();
    if (n === 'quick.sav') return 'quick';
    if (n === 'day.sav' || n === 'office.sav' || /^game\d*\.sav$/.test(n)) return 'day';
    return null;
  }

  // Walks the variable tail. Returns null when the file does not fit the layout.
  function walk(b, L) {
    if (b.length < L.fixedEnd) return null;
    let o = L.fixedEnd;
    const copies = [];
    for (let s = 0; s < SECTORS; s++) if (b[L.sectors + s * SECTOR + 169]) { copies.push({ sector: s, off: o }); o += SECTOR_COPY; }
    if (o + STOCK_KINDS > b.length) return null;
    const stockAt = o, counts = b.subarray(o, o + STOCK_KINDS);
    let total = 0; for (const c of counts) total += c;
    o += STOCK_KINDS;
    const stockEnd = o + total * 3;
    if (stockEnd > b.length) return null;
    o = stockEnd;
    const replay = L.replayCount != null ? u16(b, L.replayCount) : 0;
    const replayAt = o; o += replay * 3;
    if (o > b.length) return null;
    const rest = o;
    const micky = b.length - o >= 12 && String.fromCharCode(...b.subarray(o, o + 5)) === 'MICKY' ? o : null;
    return { copies, stockAt, stockEnd, replay, replayAt, rest, micky };
  }
  const plausible = (b, L) => {
    // Profile 0 and 1 names are printable text; soldier slot numbers match their places.
    const text = (o) => { for (let i = 0; i < 10 && b[o + i]; i++) if (b[o + i] < 32 || b[o + i] > 126) return false; return b[o] >= 32; };
    if (!text(L.profiles) || !text(L.profiles + PROFILE)) return false;
    for (let s = 0; s < L.soldierCount; s++) { const slot = b[L.soldiers + s * SOLDIER + 0x17a]; if (slot !== s && slot !== 0) return false; }
    return true;
  };

  function parse(bytes, name) {
    const b = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    const guess = kindFromName(name);
    const order = guess ? [guess, ...Object.keys(LAYOUTS).filter(k => k !== guess)] : Object.keys(LAYOUTS);
    for (const kind of order) {
      const L = LAYOUTS[kind];
      if (b.length < L.fixedEnd || !plausible(b, L)) continue;
      const tail = walk(b, L);
      if (!tail) continue;
      return { kind, layout: L, name, bytes: new Uint8Array(b), tail, ...readStock(b, tail) };
    }
    throw new Error('Not a Jagged Alliance save of a known layout (' + b.length + ' bytes)');
  }
  function readStock(b, tail) {
    const counts = Array.from(b.subarray(tail.stockAt, tail.stockAt + STOCK_KINDS));
    const stock = [];
    for (let o = tail.stockAt + STOCK_KINDS; o < tail.stockEnd; o += 3) stock.push([b[o], b[o + 1], b[o + 2]]);
    return { stockCounts: counts, stock };
  }

  function savedProfiles(save) {
    const b = save.bytes, t = save.tail;
    const profiles = new Map(Array.from({ length: PROFILES }, (_, id) => [id, save.layout.profiles + id * PROFILE]));
    let at = t.micky == null ? t.rest : t.micky + 12 + (i32(b, t.micky + 8) >>> 0);
    if (at + 12 + PROFILE > b.length || !marker(b, at, 'JACMERC')) return profiles;
    const version = b[at + 7], customCreated = b[at + 8] === 2;
    if (version !== 1 && version !== 2) return profiles;
    const customEnd = at + 12 + PROFILE + (version === 2 && customCreated ? 64 : 0);
    if (customEnd > b.length) return profiles;
    if (customCreated) profiles.set(98, at + 12);
    at = customEnd;
    // The host reads up to six length-prefixed extension blocks after the custom merc.
    for (let block = 0; block < 6 && at + 12 <= b.length; block++) {
      const length = i32(b, at + 8) >>> 0;
      const end = at + 12 + length;
      if (end > b.length) break;
      if (marker(b, at, 'JAROSTR') && b[at + 7] === 1 && length % (PROFILE + 1) === 0) {
        for (let p = at + 12; p < end; p += PROFILE + 1) if (b[p] >= 67 && b[p] < 98) profiles.set(b[p], p + 1);
      }
      at = end;
    }
    return profiles;
  }

  // Field access on a parsed save. base = file offset of the record.
  function get(save, base, f) {
    const b = save.bytes, o = base + f.off;
    if (f.type === 'str') { let s = ''; for (let i = 0; i < f.len && b[o + i]; i++) s += String.fromCharCode(b[o + i]); return s; }
    if (f.type === 'u16') return u16(b, o);
    if (f.type === 'i32') return i32(b, o);
    if (f.type === 'i8') return (b[o] << 24) >> 24;
    return b[o];
  }
  function set(save, base, f, value) {
    const b = save.bytes, o = base + f.off;
    if (f.type === 'str') { const t = String(value).slice(0, f.len - 1); for (let i = 0; i < f.len; i++) b[o + i] = i < t.length ? t.charCodeAt(i) & 255 : 0; return; }
    const v = Math.round(Number(value) || 0);
    if (f.type === 'u16') { b[o] = v & 255; b[o + 1] = (v >> 8) & 255; return; }
    if (f.type === 'i32') { for (let i = 0; i < 4; i++) b[o + i] = (v >> (8 * i)) & 255; return; }
    b[o] = v & 255;
  }
  const soldierAt = (save, slot) => save.layout.soldiers + slot * SOLDIER;
  const profileAt = (save, id) => id >= 0 && id < PROFILES ? save.layout.profiles + id * PROFILE : savedProfiles(save).get(id);
  const stateAt = (save) => save.layout.state;
  const sectorRowAt = (save, s) => save.layout.sectorTable + s * SECTOR_ROW;
  const sectorAt = (save, s) => save.layout.sectors + s * SECTOR;
  const stateField = key => STATE_FIELDS.find(f => f.key === key);
  const soldierField = key => SOLDIER_FIELDS.find(f => f.key === key);
  const MIN_CASH = -2147483648, MAX_CASH = 2147483647;

  function cashLimits(save) {
    const base = stateAt(save);
    const cash = get(save, base, stateField('cash'));
    const projectedDelta = get(save, base, stateField('balance')) - cash;
    const openingDelta = save.layout.openingCash == null ? 0 : i32(save.bytes, save.layout.openingCash) - cash;
    return {
      min: MIN_CASH - Math.min(0, projectedDelta, openingDelta),
      max: MAX_CASH - Math.max(0, projectedDelta, openingDelta),
    };
  }

  function setCash(save, value) {
    if (!Number.isFinite(value)) return;
    const base = stateAt(save);
    const cash = stateField('cash'), balance = stateField('balance');
    const { min, max } = cashLimits(save);
    const next = Math.max(min, Math.min(max, Math.round(value)));
    const delta = next - get(save, base, cash);
    if (!delta) return;
    set(save, base, cash, next);
    set(save, base, balance, get(save, base, balance) + delta);
    if (save.layout.openingCash != null) {
      const opening = { off: save.layout.openingCash, type: 'i32' };
      set(save, 0, opening, get(save, 0, opening) + delta);
    }
  }

  function setContractSalary(save, slot, value) {
    const base = soldierAt(save, slot);
    const salary = Math.max(0, Math.min(65535, Math.round(value)));
    set(save, base, soldierField('salary'), salary);
    const assignment = save.bytes[base + 0x17e];
    set(save, base, { off: 0x112, type: 'u16' }, assignment === 1 || assignment === 4 ? Math.ceil(salary / 2) : salary);
  }

  function healSoldier(save, slot) {
    const base = soldierAt(save, slot);
    const life = soldierField('life'), maxLife = soldierField('maxlife');
    if (!get(save, base, life) || save.bytes[base + 0x188]) return;
    set(save, base, life, get(save, base, maxLife));
    save.bytes.fill(0, base + 0x185, base + 0x187);
  }

  function reviveSoldier(save, slot, profileHealth) {
    const b = save.bytes, base = soldierAt(save, slot);
    if (save.kind !== 'day' || slot >= 8 || !b[base + 0x182] || b[base + 0x183]) {
      throw new Error('Revival requires a fallen merc whose team slot is still present in a day or office save.');
    }
    const health = b[base + 0x184] || profileHealth;
    if (!Number.isInteger(health) || health < 15 || health > 100) throw new Error('Set a valid health maximum first.');
    b[base + 0x183] = b[base + 0x184] = health;
    b.fill(0, base + 0x185, base + 0x189);
    b[base + 0x18a] = 100;
    b[base + 0x1ac] = 2;
    set(save, base, { off: 0x10c, type: 'u16' }, 0);
  }

  function canMoveSoldier(save, slot) {
    if (save.kind !== 'quick' || slot >= 8) return false;
    const b = save.bytes, base = soldierAt(save, slot);
    return b[base + 0x182] && b[base + 0x138] && b[base + 0x183] >= 15 && !b[base + 0x188] &&
      b[base + 0x1b8] && !b[base + 0x1be] && !b[base + 0x1bf] &&
      u16(b, base + 0x114) < 3136 && u16(b, base + 0x120) >= 3136 && u16(b, base + 0x12a) >= 3136;
  }

  function moveSoldier(save, slot, tile) {
    if (!canMoveSoldier(save, slot)) throw new Error('Choose a stationary team member in a tactical save.');
    if (!Number.isInteger(tile) || tile < 0 || tile >= 3136) throw new Error('Choose a tile from 0 to 3135.');
    const b = save.bytes, base = soldierAt(save, slot), from = u16(b, base + 0x114);
    if (tile === from) return;
    const map = save.layout.fixedEnd - 0x6200; // loc_100A18 is the last fixed tactical block
    const oldCell = map + from * 8, newCell = map + tile * 8;
    if ((b[oldCell + 5] & 0x7f) !== slot) throw new Error('The saved map does not show this merc on the original tile.');
    if (b[newCell + 5] !== 0x40 || b[newCell + 6] !== 0xff) throw new Error('Choose an empty tile with no ground items or hazards.');
    // Keep the native terrain and posture caches valid by moving only onto matching open ground.
    if (b[newCell] !== b[oldCell] || b[newCell] >= 108 || b[newCell + 1] || b[newCell + 2] ||
        b[oldCell + 1] || b[oldCell + 2]) throw new Error('Choose open ground of the same terrain type.');
    const write = (off, value) => set(save, base, { off, type: 'u16' }, value);
    for (const off of [0xf4, 0x114, 0x124]) write(off, tile);
    for (const off of [0x116, 0x126]) write(off, (tile % 56) * 16 + 5);
    for (const off of [0x118, 0x128]) write(off, Math.floor(tile / 56) * 14 + 5);
    b[oldCell + 5] = (b[oldCell + 5] & 0x80) | 0x40;
    b[newCell + 5] = slot;
  }

  // The day is kept twice: as the first two bytes of the file and in the state block.
  function setDay(save, day) {
    set(save, stateAt(save), STATE_FIELDS[0], day);
    set(save, 0, { off: 0, type: 'u16' }, day);
  }

  // Item record (12 bytes): item, units (rounds in a gun, count in a stack, 99 = single item),
  // signed condition, attached item (+3..+5: item, units, condition, e.g. a launcher's round),
  // +6 a flag (visibility on the ground), +7 unknown, +8..+11 condition of units 2-5 of a stack.
  function itemRecord(save, base) { return Array.from(save.bytes.subarray(base, base + ITEM)); }
  function setItemRecord(save, base, rec) { save.bytes.set(rec.slice(0, ITEM).map(v => v & 255), base); }

  // The base stock: 136 counts and one 3-byte record (item, units, condition) per piece, grouped by item.
  // Writing it changes the length of the file; everything after it is moved along unchanged.
  function setStock(save, list) {
    const recs = list.filter(r => r[0] > 0 && r[0] < STOCK_KINDS).map(r => r.map(v => v & 255));
    recs.sort((a, b) => a[0] - b[0]);
    const counts = new Array(STOCK_KINDS).fill(0);
    for (const r of recs) counts[r[0]]++;
    if (counts.some(c => c > 255)) throw new Error('At most 255 pieces of one item can be in the base stock');
    const b = save.bytes, t = save.tail;
    const middle = new Uint8Array(STOCK_KINDS + recs.length * 3);
    middle.set(counts, 0); recs.forEach((r, i) => middle.set(r, STOCK_KINDS + i * 3));
    const out = new Uint8Array(t.stockAt + middle.length + (b.length - t.stockEnd));
    out.set(b.subarray(0, t.stockAt), 0); out.set(middle, t.stockAt); out.set(b.subarray(t.stockEnd), t.stockAt + middle.length);
    const tail = walk(out, save.layout);
    Object.assign(save, { bytes: out, tail }, readStock(out, tail));
  }

  root.JASAVE = {
    LAYOUTS, SOLDIER, PROFILE, PROFILES, SECTORS, SECTOR, SECTOR_ROW, STATE, SECTOR_COPY, STOCK_KINDS, ITEM, SLOTS, SLOT_NAMES,
    SOLDIER_FIELDS, PROFILE_FIELDS, STATE_FIELDS, SECTOR_ROW_FIELDS, SECTOR_RECORD_FIELDS,
    kindFromName, parse, get, set, setDay, cashLimits, setCash, setContractSalary, healSoldier, reviveSoldier, canMoveSoldier, moveSoldier,
    soldierAt, profileAt, savedProfiles, stateAt, sectorRowAt, sectorAt, itemRecord, setItemRecord, setStock,
  };
  if (typeof module === 'object' && module.exports) module.exports = root.JASAVE;
})(typeof window !== 'undefined' ? window : globalThis);
