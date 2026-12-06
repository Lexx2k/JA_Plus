'use strict';

// Usage: node editor/tools/build-tree-stumps.cjs <base-game disc root> <base-game install root>
const fs = require('node:fs');
const path = require('node:path');
const { readTileset } = require('../desktop/map-format.cjs');
const { pngUrl } = require('./asset-format.cjs');

const [disc, install] = process.argv.slice(2);
if (!disc || !install) throw new Error('Provide the base-game disc and install roots.');
const root = path.resolve(__dirname, '../..');
const preview = path.join(root, 'source/resources/tree-stumps');
const width = 32, height = 28, firstRow = 20, baseRow = 22, transparent = 255;

function copyBase(atlas, tile, left, pixels) {
  const tileX = tile % atlas.columns * 16;
  const tileY = Math.floor(tile / atlas.columns) * 14;
  for (let y = baseRow; y < height; y++) {
    for (let x = 0; x < 16; x++) {
      const source = (tileY + y - 14) * atlas.width + tileX + x;
      if (atlas.rgba[source * 4 + 3]) {
        const index = atlas.indices[source];
        if (index === transparent) throw new Error('An opaque trunk pixel uses the reserved index 255.');
        pixels[y * width + left + x] = index;
      }
    }
  }
}

function keepRoot(pixels) {
  // Follow the connected trunk up from its ground contact, dropping stray fragments of canopy.
  const last = pixels.findLastIndex(index => index !== transparent);
  if (last < 0) throw new Error('Tree has no trunk pixels in the stump area.');
  const keep = new Set([last]);
  for (const at of keep) {
    const x = at % width, y = Math.floor(at / width);
    for (let dy = -1; dy <= 1; dy++) {
      for (let dx = -1; dx <= 1; dx++) {
        if (x + dx < 0 || x + dx >= width || y + dy < baseRow || y + dy >= height) continue;
        const neighbor = at + dy * width + dx;
        if (pixels[neighbor] !== transparent) keep.add(neighbor);
      }
    }
  }
  for (let i = baseRow * width; i < pixels.length; i++) {
    if (!keep.has(i)) pixels[i] = transparent;
  }
}

function nearest(palette, [r, g, b]) {
  let best = -1, distance = Infinity;
  for (let i = 0; i < transparent; i++) {
    const value = (palette[3*i] - r)**2 + (palette[3*i+1] - g)**2 + (palette[3*i+2] - b)**2;
    if (value < distance) {
      distance = value;
      best = i;
    }
  }
  return best;
}

function stump(atlas, id, [light, mid, dark]) {
  const pixels = Buffer.alloc(width * height, transparent);
  copyBase(atlas, 157 + id, 16, pixels);
  copyBase(atlas, 431 + 3 * (id - 39), 0, pixels);
  keepRoot(pixels);
  const top = pixels.findIndex(index => index !== transparent);
  const y = Math.floor(top / width);
  const row = pixels.subarray(y * width, (y + 1) * width);
  const x = Math.floor((top % width + row.findLastIndex(index => index !== transparent) + 1) / 2);
  // The cut surface is the same six-pixel profile as the approved palm stump.
  pixels.set([mid, light], (y - 2) * width + x - 1);
  pixels.set([mid, light, mid, dark], (y - 1) * width + x - 2);
  return pixels;
}

const data = [Buffer.from('JA1STMP1')];
for (let set = 0; set < 10; set++) {
  const atlas = readTileset({ disc, install }, set);
  const browns = [[149, 105, 40], [105, 60, 32], [28, 8, 0]].map(rgb => nearest(atlas.colors, rgb));
  const folder = path.join(preview, 'tileset-' + set);
  fs.mkdirSync(folder, { recursive: true });
  for (let id = 42; id <= 54; id++) {
    const pixels = stump(atlas, id, browns);
    data.push(pixels.subarray(firstRow * width));
    const png = pngUrl(pixels, width, height, atlas.colors, transparent).split(',')[1];
    fs.writeFileSync(path.join(folder, 'structure-' + id + '-stump.png'), Buffer.from(png, 'base64'));
  }
}
fs.writeFileSync(path.join(root, 'game/data/tree-stumps.bin'), Buffer.concat(data));
