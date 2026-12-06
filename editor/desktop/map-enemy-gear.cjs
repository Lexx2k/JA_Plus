'use strict';

const fs = require('node:fs');
const path = require('node:path');

const sectorCount = 59;
const sectorSize = 11928;
const soldierCount = 8;
const rosterVariants = 2;
const soldierSize = 0x200;
const firstDropOffset = 0x54;
const slotsPerSoldier = 5;
const itemSize = 12;
const overrideSize = 1 + itemSize;
const stockSize = soldierCount * rosterVariants * slotsPerSoldier * itemSize;
const bytes = soldierCount * slotsPerSoldier * overrideSize;
const hands = 2;
const equipmentBytes = soldierCount * hands * 2;

function readStockEnemyRoster({ disc, install }, sector) {
  if (!Number.isInteger(sector) || sector < 1 || sector > sectorCount) return null;
  let archive;
  for (const root of [disc, install]) {
    if (!root) continue;
    try {
      archive = fs.readFileSync(path.join(root, 'DAT', 'XRA.DAT'));
      break;
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
    }
  }
  if (archive?.length !== sectorCount * sectorSize) {
    throw new Error('The original sector enemy archive DAT/XRA.DAT is missing or invalid.');
  }
  const base = (sector - 1) * sectorSize;
  return archive.subarray(base, base + soldierCount * rosterVariants * soldierSize);
}

function readStockEnemyGear(roots, sector, offset = firstDropOffset, slots = slotsPerSoldier) {
  const roster = readStockEnemyRoster(roots, sector);
  if (!roster) return null;
  const stock = Buffer.alloc(soldierCount * rosterVariants * slots * itemSize);
  for (let slot = 0; slot < soldierCount * rosterVariants; slot++) {
    const at = slot * soldierSize + offset;
    roster.copy(stock, slot * slots * itemSize, at, at + slots * itemSize);
  }
  return stock;
}

function decodeItem(data, offset) {
  const itemId = data[offset];
  return {
    itemId,
    quantity: itemId ? data[offset + 1] : 0,
    condition: itemId ? data.readInt8(offset + 2) : 0,
  };
}

function decodeEnemyGear(stock, overrides) {
  if (!stock) return [];
  if (stock.length !== stockSize || (overrides && overrides.length !== bytes)) {
    throw new Error('Invalid sector enemy drop data.');
  }
  return Array.from({ length: soldierCount }, (_, slot) => ({
    slot,
    number: slot + 1,
    drops: Array.from({ length: slotsPerSoldier }, (_, dropSlot) => {
      const index = slot * slotsPerSoldier + dropSlot;
      const at = index * overrideSize;
      const original = Array.from({ length: rosterVariants }, (_, variant) =>
        decodeItem(stock, (index + variant * soldierCount * slotsPerSoldier) * itemSize));
      const overridden = overrides?.[at] === 1;
      const current = overridden ? decodeItem(overrides, at + 1)
        : { itemId: null, quantity: null, condition: null };
      return { dropSlot, overridden, ...current, original };
    }),
  }));
}

function editEnemyGear(overrides, edits, items) {
  if ((overrides && overrides.length !== bytes) || !Array.isArray(edits) ||
      edits.length > soldierCount * slotsPerSoldier) {
    throw new Error('Invalid sector enemy drop edits.');
  }
  const result = overrides ? Buffer.from(overrides) : Buffer.alloc(bytes);
  const changed = new Set();
  for (const { slot, dropSlot, itemId, quantity, condition } of edits) {
    const index = slot * slotsPerSoldier + dropSlot;
    if (!Number.isInteger(slot) || slot < 0 || slot >= soldierCount ||
        !Number.isInteger(dropSlot) || dropSlot < 0 || dropSlot >= slotsPerSoldier ||
        changed.has(index)) {
      throw new Error('Invalid or duplicate enemy drop slot.');
    }
    changed.add(index);
    const at = index * overrideSize;
    result.fill(0, at, at + overrideSize);
    // Null leaves the live slot untouched. Zero explicitly suppresses the drop.
    if (itemId === null) continue;
    const item = items?.[itemId];
    if (!Number.isInteger(itemId) || itemId < 0 || itemId > 255 || item?.id !== itemId) {
      throw new Error('Invalid enemy drop item.');
    }
    result[at] = 1;
    if (itemId === 0) continue;
    // The spill routine expands stack condition values into the four trailing bytes.
    const stacked = item.stackSize > 1;
    const maxUnits = stacked ? Math.min(item.stackSize, 5) : item.unitsWhenNew;
    const units = quantity ?? Math.min(item.unitsWhenNew, maxUnits);
    const status = condition ?? 100;
    if (!Number.isInteger(maxUnits) || maxUnits < 0 || maxUnits > 127 ||
        !Number.isInteger(units) || units < (stacked ? 1 : 0) || units > maxUnits ||
        !Number.isInteger(status) || status < -100 || status > 100) {
      throw new Error('Invalid enemy drop quantity or condition.');
    }
    result[at + 1] = itemId;
    result[at + 2] = units;
    result.writeInt8(status, at + 3);
  }
  return result;
}

const readStockEnemyEquipment = (roots, sector) => readStockEnemyGear(roots, sector, 0, hands);

function decodeEnemyEquipment(stock, overrides) {
  if (!stock) return [];
  if (stock.length !== soldierCount * rosterVariants * hands * itemSize ||
      (overrides && overrides.length !== equipmentBytes)) throw Error('Invalid enemy equipment table.');
  return Array.from({ length: soldierCount }, (_, slot) =>
    Array.from({ length: hands }, (_, hand) => {
      const index = slot * hands + hand;
      return { itemId: overrides?.[index * 2] === 1 ? overrides[index * 2 + 1] : null,
        original: Array.from({ length: rosterVariants }, (_, variant) =>
          stock[(index + variant * soldierCount * hands) * itemSize]) };
    }));
}

function editEnemyEquipment(overrides, edits, items) {
  if (!Array.isArray(edits) || edits.length > soldierCount * hands ||
      (overrides && overrides.length !== equipmentBytes)) throw Error('Invalid enemy equipment edits.');
  const result = overrides ? Buffer.from(overrides) : Buffer.alloc(equipmentBytes);
  const changed = new Set();
  for (const { slot, hand, itemId } of edits) {
    const index = slot * hands + hand;
    if (!Number.isInteger(slot) || slot < 0 || slot >= soldierCount ||
        !Number.isInteger(hand) || hand < 0 || hand >= hands || changed.has(index)) {
      throw Error('Invalid or duplicate enemy hand.');
    }
    if (itemId !== null && (!Number.isInteger(itemId) || itemId < 0 || itemId > 255 ||
        (itemId !== 0 && !items[itemId]?.stackSize))) throw Error('Choose a defined equipment item.');
    changed.add(index);
    result[index * 2] = itemId === null ? 0 : 1;
    result[index * 2 + 1] = itemId ?? 0;
  }
  return result;
}

module.exports = { readStockEnemyGear, decodeEnemyGear, editEnemyGear, bytes, slotsPerSoldier,
  readStockEnemyEquipment, decodeEnemyEquipment, editEnemyEquipment, equipmentBytes, readStockEnemyRoster };
