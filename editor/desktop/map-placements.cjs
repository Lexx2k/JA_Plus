'use strict';

const width = 56;
const cellCount = width * width;

const crateStructureIds = Object.freeze([158, 160, 162, 164, 166, 168, 170]);
const placementsBySector = new Map();
const placementByName = new Map();

function register(sector, kind, slots, diskSlots = slots) {
  const number = String(sector - 1).padStart(2, '0');
  const name = `${kind === 'item' ? 'ITEM' : 'CRATE'}${number}.BIN`;
  const descriptor = Object.freeze({ name, kind, slots, diskSlots });
  if (!placementsBySector.has(sector)) placementsBySector.set(sector, []);
  placementsBySector.get(sector).push(descriptor);
  placementByName.set(name, descriptor);
}

// The crate-quest table at loc_95CC0 supplies the loop bounds for both files.
// The plant-quest table at loc_95BA4 supplies the item bounds for its three sectors.
register(4, 'item', 8, 10);
register(4, 'crate', 8, 10);
register(18, 'item', 10);
register(18, 'crate', 10);
register(27, 'item', 11);
register(31, 'item', 9);
register(36, 'item', 9, 10);
register(36, 'crate', 9, 10);
register(43, 'item', 10);
register(43, 'crate', 10);
register(54, 'item', 10);

function placementFiles(sector) {
  if (!Number.isInteger(sector) || sector < 1 || sector > 60) {
    throw new Error('Metavira sector must be in 1–60');
  }
  return [...(placementsBySector.get(sector) || [])];
}

function placementFormat(file, bytes) {
  const name = typeof file === 'string' ? file : file?.name;
  const descriptor = placementByName.get(name);
  if (!descriptor) throw new Error('Unknown JA1 placement file');
  const stride = descriptor.kind === 'item' ? 14 : 4;
  const size = stride * descriptor.diskSlots;
  if (!(bytes instanceof Uint8Array) || bytes.length !== size) {
    throw new Error(`${name} must contain exactly ${size} bytes`);
  }
  return { descriptor, stride };
}

function decodePlacements(file, bytes) {
  const { descriptor, stride } = placementFormat(file, bytes);
  const input = Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  return Array.from({ length: descriptor.slots }, (_, slot) => {
    const offset = slot * stride;
    const gridIndex = input.readUInt16LE(offset);
    const record = descriptor.kind === 'item'
      ? { itemId: input[offset + 2], quantity: input[offset + 3], condition: input[offset + 4] }
      : { structureId: input.readUInt16LE(offset + 2) };
    const enabled = gridIndex > 0 && gridIndex < cellCount && record.itemId !== 0;
    return { slot, index: enabled ? gridIndex : null, enabled, ...record };
  });
}

function checkInteger(value, min, max, label) {
  if (!Number.isInteger(value) || value < min || value > max) {
    throw new Error(`${label} must be in ${min}–${max}`);
  }
}

function encodePlacements(file, bytes, edits) {
  const { descriptor, stride } = placementFormat(file, bytes);
  if (!Array.isArray(edits) || edits.length > descriptor.slots) {
    throw new Error(`Invalid ${descriptor.name} edits`);
  }
  const output = Buffer.from(bytes);
  const touched = new Set();
  for (const edit of edits) {
    const slot = edit?.slot;
    checkInteger(slot, 0, descriptor.slots - 1, 'Placement slot');
    if (touched.has(slot)) throw new Error(`Duplicate placement slot ${slot}`);
    touched.add(slot);
    const offset = slot * stride;
    if (edit.index === null) {
      const index = output.readUInt16LE(offset);
      if (index > 0 && index < cellCount) output.writeUInt16LE(cellCount, offset);
    } else if (edit.index !== undefined) {
      checkInteger(edit.index, 1, cellCount - 1, 'Placement grid index');
      output.writeUInt16LE(edit.index, offset);
    }
    const gridIndex = output.readUInt16LE(offset);
    const hasLocation = gridIndex > 0 && gridIndex < cellCount;

    if (descriptor.kind === 'item') {
      for (const [key, field, max] of [['itemId', 2, 255], ['quantity', 3, 127], ['condition', 4, 255]]) {
        if (edit[key] === undefined) continue;
        checkInteger(edit[key], 0, max, key);
        output[offset + field] = edit[key];
      }
      if (hasLocation && edit.index !== undefined && output[offset + 2] === 0) {
        throw new Error('Choose an item before enabling its placement');
      }
      if (hasLocation && output[offset + 2] !== 0) {
        checkInteger(output[offset + 3], 1, 127, 'Item quantity');
      }
    } else {
      if (edit.structureId !== undefined) {
        if (!crateStructureIds.includes(edit.structureId)) throw new Error('Choose a stock crate structure');
        output.writeUInt16LE(edit.structureId, offset + 2);
      }
      if (hasLocation && edit.index !== undefined && !crateStructureIds.includes(output.readUInt16LE(offset + 2))) {
        throw new Error('Choose a crate structure before enabling its placement');
      }
    }
  }
  return output;
}

module.exports = { crateStructureIds, placementFiles, decodePlacements, encodePlacements };
