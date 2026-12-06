'use strict';

const fs = require('node:fs');
const path = require('node:path');

const width = 56;
const height = 56;
const sectorCount = 60;
const bytesPerCell = 5;
const cellsLength = width * height * bytesPerCell;
const recordSize = cellsLength + 1;
const tileWidth = 16;
const tileHeight = 14;
const groundRange = 156;
const liveSapTree = 0x36;
const diseasedSapTree = 0x35;
const tileCount = 669;
const tileArchiveCount = 1327;
const firstShadowMask = 1293;
const shadowDefinitionCount = 82;
const editableShadeIds = Object.freeze([
  ...Array.from({ length: 16 }, (_, i) => i * 4 + 3),
  ...Array.from({ length: 18 }, (_, i) => i + 64),
  99,
]);
const shadowTableOffset = 0x3470 + 28 * 256;
const columns = 32;

// The first three fields index three different pointer tables within TILES*.DAT.
// The fourth and fifth fields store state used by the engine, including roof and shade data.
const layers = Object.freeze([
  Object.freeze({ id: 0, key: 'ground', label: 'Ground', min: 1, max: groundRange, offset: 0, empty: null }),
  Object.freeze({ id: 1, key: 'structure', label: 'Structures', min: 0, max: 255, offset: 157, empty: 0 }),
  Object.freeze({ id: 2, key: 'object', label: 'Objects', min: 0, max: 81, offset: 413, empty: 0 }),
  Object.freeze({ id: 3, key: 'cover', label: 'Roof and overlay', min: 82, max: 172, offset: 413, empty: 0 }),
  Object.freeze({ id: 4, key: 'flags', label: 'Shadows', min: 3, max: 81, offset: null, empty: 99, values: editableShadeIds }),
]);

function checkedBytes(bytes, length, label) {
  if (!(bytes instanceof Uint8Array) || bytes.length !== length) {
    throw new Error(`${label} must contain exactly ${length} bytes`);
  }
  return bytes;
}

function sectorOffset(sector) {
  if (!Number.isInteger(sector) || sector < 1 || sector > sectorCount) {
    throw new Error(`Metavira sector must be in 1–${sectorCount}`);
  }
  return (sector - 1) * recordSize;
}

function readSector(archiveBytes, sector) {
  const archive = checkedBytes(archiveBytes, sectorCount * recordSize, 'TERRAIN.DAT');
  const offset = sectorOffset(sector);
  return Buffer.from(archive.subarray(offset, offset + recordSize));
}

function reverseCells(source, target) {
  for (let i = 0, destination = cellsLength - bytesPerCell; i < cellsLength; i += bytesPerCell, destination -= bytesPerCell) {
    target.set(source.subarray(i, i + bytesPerCell), destination);
  }
}

function decodeMap(bytes) {
  const source = checkedBytes(bytes, recordSize, 'JA1 terrain record');
  const cells = new Uint8Array(cellsLength);
  // loc_2A9FC reads the archive from first to last, storing game cells from last to first.
  reverseCells(source, cells);
  return { width, height, cells, environment: source[cellsLength] };
}

function encodeMap(map) {
  if (map?.width !== width || map.height !== height) throw new Error('JA1 maps must be 56 × 56');
  const cells = checkedBytes(map.cells, cellsLength, 'JA1 map cells');
  if (!Number.isInteger(map.environment) || map.environment < 0 || map.environment > 9) {
    throw new Error('JA1 tileset must be in 0–9');
  }
  const output = Buffer.alloc(recordSize);
  reverseCells(cells, output);
  output[cellsLength] = map.environment;
  return output;
}

function replaceSector(archiveBytes, sector, mapBytes) {
  const archive = checkedBytes(archiveBytes, sectorCount * recordSize, 'TERRAIN.DAT');
  const record = checkedBytes(mapBytes, recordSize, 'JA1 terrain record');
  const output = Buffer.from(archive);
  output.set(record, sectorOffset(sector));
  return output;
}

function readSectorTreeCount(catalogueBytes, sector) {
  const catalogue = checkedBytes(catalogueBytes, 22696, 'JAGGED.DAT');
  return catalogue[0x40 + 2 * (sectorOffset(sector) / recordSize)];
}

function countSapTrees(map) {
  const cells = checkedBytes(map?.cells, cellsLength, 'JA1 map cells');
  let live = 0;
  let diseased = 0;
  for (let i = 1; i < cells.length; i += bytesPerCell) {
    if (cells[i] === liveSapTree) live++;
    if (cells[i] === diseasedSapTree) diseased++;
  }
  return { live, diseased };
}

function adjustSectorTreeCount(originalCount, originalMap, editedMap) {
  if (!Number.isInteger(originalCount) || originalCount < 0 || originalCount > 255) {
    throw new Error('Invalid original campaign sap-tree count');
  }
  // Several stock sectors have deliberate differences between the campaign table and
  // the terrain. Retain the catalogue value and apply only the map edit's difference.
  const count = originalCount + countSapTrees(editedMap).live - countSapTrees(originalMap).live;
  if (count < 0 || count > 255) throw new Error('Sector sap-tree count must remain in 0–255');
  return count;
}

function readResource({ disc, install }, folder, name) {
  for (const root of [disc, install]) {
    if (!root) continue;
    try {
      return fs.readFileSync(path.join(root, folder, name));
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
    }
  }
  throw new Error(`Jagged Alliance resource missing: ${folder}/${name}`);
}

function decodeTile(program, index, { hasDimensions = true } = {}) {
  const end = program.length - (hasDimensions ? 4 : 0);
  if (end < 1 || (hasDimensions &&
      (program.readUInt16LE(end) !== tileWidth || program.readUInt16LE(end + 2) !== tileHeight))) {
    throw new Error(`Unexpected tile dimensions at atlas index ${index}`);
  }
  const indices = new Uint8Array(tileWidth * tileHeight);
  const coverage = new Uint8Array(indices.length);
  let row = 0;
  let pos = 0;
  while (pos < end) {
    if (program[pos] === 0xc3 && row === tileHeight - 1 &&
        program.subarray(pos + 1, end).every(byte => byte === 0x90)) {
      return { indices, coverage };
    }
    if (program[pos] === 0x03 && program[pos + 1] === 0xfb) {
      pos += 2;
      if (++row >= tileHeight) break;
      continue;
    }
    let count;
    if (program[pos] === 0xc6) {
      count = 1;
    } else if (program[pos] === 0xc7) {
      count = 4;
    } else if (program[pos] === 0x66 && program[pos + 1] === 0xc7) {
      count = 2;
      pos++;
    } else {
      break;
    }
    pos++;
    const x = program[pos + 1];
    if (program[pos] !== 0x47 || x + count > tileWidth || pos + 2 + count > end) break;
    pos += 2;
    const offset = row * tileWidth + x;
    indices.set(program.subarray(pos, pos + count), offset);
    coverage.fill(255, offset, offset + count);
    pos += count;
  }
  throw new Error(`Invalid drawing routine at atlas index ${index}`);
}

function shadowData(roots, tiles, offsets, catalogue, remapping, number) {
  // These tables are in the original English GOG JA.EXE data object.
  const executable = readResource({ install: roots.install }, '', 'JA.EXE');
  const structures = executable.subarray(0xdabf0, 0xdacf0);
  const roofs = executable.subarray(0xdacf0, 0xdadf0);
  // loc_163F8 reads a DWORD and shifts by 24 bits. Its labels point three bytes before the data.
  const definitionOffset = 0xdcf08;
  const definitions = executable.subarray(definitionOffset, definitionOffset + shadowDefinitionCount * 3);
  if (structures.length !== 256 || roofs.length !== 256 || definitions.length !== shadowDefinitionCount * 3 ||
      structures.some(value => value > 1) || roofs.some(value => value > 1) ||
      definitions.some((value, byte) => byte % 3 === 0 && value >= tileArchiveCount - firstShadowMask)) {
    throw new Error('Unrecognized JA.EXE terrain rendering tables');
  }

  const masks = new Uint8Array((tileArchiveCount - firstShadowMask) * tileWidth * tileHeight);
  for (let i = firstShadowMask; i < tileArchiveCount; i++) {
    const block = tiles.subarray(offsets[i], offsets[i + 1]);
    if (block.length !== tileWidth * tileHeight) throw new Error(`Invalid shadow mask ${i}`);
    masks.set(block, (i - firstShadowMask) * tileWidth * tileHeight);
  }

  const lookup = Uint8Array.from(catalogue.subarray(shadowTableOffset, shadowTableOffset + 256));
  for (let index = 0; index < lookup.length; index++) {
    const original = remapping[index];
    if (original === 255) continue;
    if (index === 0xa2 || index === 0xa3) lookup[index] = 0xa3;
    else if ((number === 7 || number === 9) && index === 0xb9) lookup[index] = 0xbd;
    else if (index === 0x2e) lookup[index] = 0x2f;
    else if (index === 0xf5 || index === 0xf7 || index === 0xf9) lookup[index] = 0xf9;
    else lookup[index] = original;
  }

  return {
    groundUnderStructure: Uint8Array.from(structures),
    groundUnderRoof: Uint8Array.from(roofs),
    shadow: { definitions: Int8Array.from(definitions), masks, lookup },
  };
}

function readTileset(roots, number) {
  if (!Number.isInteger(number) || number < 0 || number > 9) throw new Error('JA1 tileset must be in 0–9');
  const tiles = readResource(roots, 'DAT', `TILES${number}.DAT`);
  const palette = checkedBytes(readResource(roots, 'MISC', `TILE${number}.PAL`), 768, 'VGA palette');
  const remapping = checkedBytes(readResource(roots, 'MISC', `TILESET${number}.LST`), 256, 'Tileset remapping table');
  const catalogue = checkedBytes(readResource(roots, 'DAT', 'JAGGED.DAT'), 22696, 'JAGGED.DAT');
  const classes = {
    ground: Uint8Array.from(catalogue.subarray(0x5670, 0x570d)),
    structure: Uint8Array.from(catalogue.subarray(0x570d, 0x580d)),
    object: new Uint8Array(256),
  };
  classes.object.set(catalogue.subarray(0x580d));
  if (palette.some(value => value > 63)) throw new Error('Tileset palette contains non-VGA color values');
  const first = 4 + tileArchiveCount * 4;
  if (tiles.length < first || tiles.readUInt32LE(0) !== tileArchiveCount) throw new Error('Unknown JA1 tile archive format');
  const offsets = Array.from({ length: tileArchiveCount }, (_, i) => first + tiles.readUInt32LE(4 + i * 4));
  offsets.push(tiles.length);
  for (let i = 0; i < tileArchiveCount; i++) {
    if (offsets[i] < first || offsets[i + 1] <= offsets[i] || offsets[i + 1] > tiles.length) {
      throw new Error(`Invalid tile extent ${i}`);
    }
  }

  const atlasWidth = columns * tileWidth;
  const atlasHeight = Math.ceil(tileCount / columns) * tileHeight;
  const indices = new Uint8Array(atlasWidth * atlasHeight);
  const rgba = new Uint8Array(indices.length * 4);
  const rgb = palette.map(value => Math.floor(value * 255 / 63));
  for (let index = 0; index < tileCount; index++) {
    const tile = decodeTile(tiles.subarray(offsets[index], offsets[index + 1]), index);
    const left = index % columns * tileWidth;
    const top = Math.floor(index / columns) * tileHeight;
    for (let y = 0; y < tileHeight; y++) {
      for (let x = 0; x < tileWidth; x++) {
        const i = y * tileWidth + x;
        if (!tile.coverage[i]) continue;
        const color = tile.indices[i] * 3;
        const target = (top + y) * atlasWidth + left + x;
        indices[target] = tile.indices[i];
        const out = target * 4;
        rgba[out] = rgb[color];
        rgba[out + 1] = rgb[color + 1];
        rgba[out + 2] = rgb[color + 2];
        rgba[out + 3] = 255;
      }
    }
  }
  return {
    number, width: atlasWidth, height: atlasHeight, tileWidth, tileHeight,
    columns, count: tileCount, indices, rgba, classes, colors: Uint8Array.from(rgb),
    ...shadowData(roots, tiles, offsets, catalogue, remapping, number),
  };
}

module.exports = {
  width, height, sectorCount, bytesPerCell, recordSize, layers, liveSapTree, diseasedSapTree,
  readSector, decodeMap, encodeMap, replaceSector, readTileset, decodeTile, readSectorTreeCount, countSapTrees, adjustSectorTreeCount,
};
