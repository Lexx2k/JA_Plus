'use strict';

const fs = require('node:fs');
const path = require('node:path');

const cellCount = 56 * 56;
const xraSectorCount = 59;
const xraIndexOffset = 0x2000;
const xraPoolOffset = 0x2c40;
const xraItemCount = 50;
const xraItemSize = 12;
const xraRecordSize = xraPoolOffset + xraItemCount * xraItemSize;
const supplyOffset = 0xdd03c;
const supplyCount = 11;
const supplyRecordSize = 8;
const xraItemBytes = xraRecordSize - xraIndexOffset;
const trapBytes = xraItemCount * 6;
const supplyBytes = supplyCount * supplyRecordSize;
const crateItemStructureIds = Object.freeze(Array.from({ length: 18 }, (_, i) => 154 + i));
const storyContainerStructureIds = Object.freeze([142, 143]);
// loc_3D24F and loc_3D267 test these tileset flags before offering "open crate".
const crateFirstGroupTilesets = new Set([0, 1, 2, 3, 5, 6, 8, 9]);
const crateSecondGroupTilesets = new Set([0, 1, 2, 3, 8, 9]);

function asBuffer(bytes, label) {
  if (!(bytes instanceof Uint8Array)) throw new Error(label + ' must contain binary data');
  return Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength);
}

function decodeXraItems(bytes, sector) {
  const archive = asBuffer(bytes, 'XRA.DAT');
  if (archive.length !== xraSectorCount * xraRecordSize) throw new Error('Invalid JA1 XRA.DAT length');
  if (!Number.isInteger(sector) || sector < 1 || sector > xraSectorCount) {
    throw new Error('XRA.DAT sector must be in 1–59');
  }
  const base = (sector - 1) * xraRecordSize;
  return decodeItemData(archive.subarray(base + xraIndexOffset, base + xraRecordSize), sector);
}

function decodeItemData(data, sector) {
  if (sector === 60) return decodeSupplyTable(data);
  if (data.length !== xraItemBytes) throw Error('Invalid XRA item table length');
  const used = new Set();
  const result = [];
  for (let index = 0; index < cellCount; index++) {
    // loc_2ED70 reads consecutive file indices into the game grid from last to first.
    const slot = data[cellCount - 1 - index];
    if (slot === 255) continue;
    if (slot >= xraItemCount || used.has(slot)) throw new Error(`Invalid XRA.DAT item index in sector ${sector}`);
    used.add(slot);
    const at = cellCount + slot * xraItemSize;
    const itemId = data[at];
    if (!itemId) throw new Error(`XRA.DAT item slot ${slot} has no item in sector ${sector}`);
    result.push({
      index, slot, itemId,
      quantity: data[at + 1],
      condition: data.readInt8(at + 2),
      conditionByte: data[at + 2],
      revealState: data.readInt8(at + 6),
      source: 'xra',
    });
  }
  return result;
}

function readSupplyTable(bytes) {
  const executable = asBuffer(bytes, 'JA.EXE');
  // JA.EXE loc_95F98, read by loc_2ACAC during the initial Sector 60 visit.
  const end = supplyOffset + supplyBytes;
  if (executable.length < end || executable.readUInt16LE(supplyOffset) !== 526 ||
      executable.readUInt16LE(supplyOffset + 2) !== 87) {
    throw new Error('The JA.EXE starting supply table does not match the supported release');
  }
  return executable.subarray(supplyOffset, end);
}

function decodeSupplyTable(data) {
  if (data.length !== supplyBytes) throw Error('Invalid starting supply table length');
  const result = [];
  for (let slot = 0; slot < supplyCount; slot++) {
    const at = slot * supplyRecordSize;
    const index = data.readUInt16LE(at);
    const itemId = data.readUInt16LE(at + 2);
    const quantity = data.readUInt16LE(at + 4);
    const condition = data.readInt16LE(at + 6);
    if (!itemId) continue;
    if (index >= cellCount || itemId > 255 || quantity > 127 || condition < -128 || condition > 127) {
      throw new Error(`Invalid JA.EXE starting supply row ${slot + 1}`);
    }
    result.push({ index, slot, itemId, quantity, condition, conditionByte: condition & 255,
      revealState: 0, source: 'starting-supplies' });
  }
  return result;
}

function readItemData({ install, disc }, sector) {
  if (!Number.isInteger(sector) || sector < 1 || sector > 60) throw new Error('Metavira sector must be in 1–60');
  if (sector === 60) return readSupplyTable(fs.readFileSync(path.join(install, 'JA.EXE')));
  for (const root of [install, disc]) {
    if (!root) continue;
    try {
      const archive = fs.readFileSync(path.join(root, 'DAT', 'XRA.DAT'));
      if (archive.length !== xraSectorCount * xraRecordSize) throw Error('Invalid JA1 XRA.DAT length');
      const base = (sector - 1) * xraRecordSize;
      return archive.subarray(base + xraIndexOffset, base + xraRecordSize);
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
    }
  }
  throw new Error('Missing Jagged Alliance resource DAT/XRA.DAT');
}

function editItemData(base, sector, edits, rules) {
  const data = Buffer.from(base);
  const existing = new Map(decodeItemData(data, sector).map(row => [row.index, row]));
  const starting = sector === 60;
  const capacity = starting ? supplyCount : xraItemCount;
  const used = new Set([...existing.values()].map(row => row.slot));
  const changes = new Set();
  for (const { index, itemId, quantity, condition, revealState } of edits) {
    if (!Number.isInteger(index) || index < 0 || index >= cellCount || changes.has(index) ||
        !Number.isInteger(itemId) || itemId < 0 || itemId > 255 ||
        !Number.isInteger(quantity) || quantity < 0 || quantity > 127 ||
        !Number.isInteger(condition) || condition < -128 || condition > 127) throw Error('Invalid map item edit.');
    if (revealState !== undefined && (starting || !itemId || ![-1, 0, 1].includes(revealState))) {
      throw Error('Invalid map item visibility.');
    }
    changes.add(index);
    const old = existing.get(index);
    if (!itemId) {
      if (!old) continue;
      used.delete(old.slot);
      if (starting) data.writeUInt16LE(0, old.slot * supplyRecordSize + 2);
      else {
        data[cellCount - 1 - index] = 255;
        data.fill(0, cellCount + old.slot * xraItemSize, cellCount + (old.slot + 1) * xraItemSize);
      }
    } else {
      const rule = rules[itemId];
      if (itemId !== old?.itemId && !rule?.stackSize) throw Error('Choose a defined game item.');
      if (rule?.stackSize > 1 && (quantity < 1 || quantity > Math.min(5, rule.stackSize))) {
        throw Error('The quantity exceeds the native stack size.');
      }
    }
  }
  for (const { index, itemId, quantity, condition, revealState } of edits) {
    if (!itemId) continue;
    const old = existing.get(index);
    let slot = old?.slot;
    if (slot == null) {
      slot = Array.from({ length: capacity }, (_, i) => i).find(i => !used.has(i));
      if (slot == null) throw Error('All native item slots in this sector are in use.');
      used.add(slot);
    }
    if (starting) {
      const at = slot * supplyRecordSize;
      data.writeUInt16LE(index, at);
      data.writeUInt16LE(itemId, at + 2);
      data.writeUInt16LE(quantity, at + 4);
      data.writeInt16LE(condition, at + 6);
    } else {
      const at = cellCount + slot * xraItemSize;
      if (!old) {
        data.fill(0, at, at + xraItemSize);
        data[at + 6] = 255;
      }
      if (itemId !== old?.itemId || (itemId !== 44 && itemId !== 63 &&
          (quantity !== old.quantity || condition !== old.condition))) data.fill(0, at + 3, at + 6);
      if ((itemId === 87 || itemId === 88) && quantity > 1) {
        const alreadyPresent = itemId === old?.itemId ? old.quantity : 1;
        for (let piece = Math.max(1, alreadyPresent); piece < quantity; piece++) data[at + 7 + piece] = condition;
      }
      data[cellCount - 1 - index] = slot;
      data[at] = itemId;
      data[at + 1] = quantity;
      data.writeInt8(condition, at + 2);
      if (revealState !== undefined) data.writeInt8(revealState, at + 6);
    }
  }
  return data;
}

const readItemLocations = (roots, sector) => decodeItemData(readItemData(roots, sector), sector);
const decodeStartingSupplies = bytes => decodeSupplyTable(readSupplyTable(bytes));
const itemCapacity = sector => sector === 60 ? supplyCount : xraItemCount;

function encodeTraps(traps, locations) {
  if (!Array.isArray(traps) || traps.length > xraItemCount) throw Error('Invalid sector trap list.');
  const records = Buffer.alloc(trapBytes);
  const items = new Map(locations.map(row => [row.index, row.itemId]));
  const seen = new Set();
  const groups = [0, 0, 0, 0];
  for (const [slot, { index, itemId, kind, level, channel }] of traps.entries()) {
    if (!Number.isInteger(index) || index < 0 || index >= cellCount || seen.has(index) ||
        !itemId || itemId !== items.get(index) || ![1, 2, 3, 4].includes(kind) ||
        !Number.isInteger(level) || level < 0 || level > 100 ||
        (kind === 1 && (!level || channel !== 0 || [17, 18, 19, 44].includes(itemId))) ||
        (kind !== 1 && ![1, 2, 3].includes(channel)) ||
        (kind === 2 && (!level || itemId !== 33)) || (kind >= 3 && (level || itemId !== 64)))
      throw Error('Invalid trap or switch at tile ' + index + '.');
    seen.add(index);
    if (channel) groups[channel] |= kind === 2 ? 1 : 2;
    const at = slot * 6;
    records.writeUInt16LE(index, at);
    records[at + 2] = itemId;
    records[at + 3] = kind;
    records[at + 4] = level;
    records[at + 5] = channel;
  }
  if (groups.some(group => group && group !== 3)) throw Error('Each link needs a switch or step trigger and at least one charge.');
  return traps.length ? records : null;
}

function decodeTraps(data) {
  if (data.length !== trapBytes) throw Error('Invalid sector trap data length.');
  const traps = [];
  for (let at = 0; at < data.length; at += 6) {
    if (data[at + 3]) traps.push({ index: data.readUInt16LE(at), itemId: data[at + 2], kind: data[at + 3],
      level: data[at + 4], channel: data[at + 5] });
  }
  return traps;
}

function crateIdsForTileset(tileset) {
  const first = crateFirstGroupTilesets.has(tileset);
  const second = crateSecondGroupTilesets.has(tileset);
  return crateItemStructureIds.filter(id => id < 166 ? first : second);
}

function classifyItemLocation(structureId, tileset) {
  const crateIds = tileset === undefined ? crateItemStructureIds : crateIdsForTileset(tileset);
  if (crateIds.includes(structureId)) return 'crate';
  if (storyContainerStructureIds.includes(structureId)) return 'container';
  if (structureId >= 117) return 'fixture';
  return 'ground';
}

module.exports = { readItemLocations, decodeXraItems, decodeStartingSupplies, classifyItemLocation,
  crateIdsForTileset, crateItemStructureIds, storyContainerStructureIds,
  readItemData, decodeItemData, editItemData, itemCapacity, xraItemBytes, supplyBytes,
  trapBytes, encodeTraps, decodeTraps };
