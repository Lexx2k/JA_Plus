'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { archive, pcx, indexedPng, pngSignature, pngUrl } = require('../tools/asset-format.cjs');
const maps = require('./maps.cjs');

const width = 320;
const height = 146;
const columns = 10;
const rows = 6;
const cellWidth = 31;
const cellHeight = 23;
const originX = 5;
const originY = 3;
// The four records at loc_95BA4 use zero-based sector numbers.
const processingPlants = new Set([27, 31, 54, 60]);

function readMainPicture({ install, disc }, name, w, h) {
  for (const root of [install, disc]) {
    if (!root) continue;
    let stored;
    try { stored = fs.readFileSync(path.join(root, 'DAT', 'MAIN.DAT')); }
    catch (error) { if (error.code === 'ENOENT') continue; throw error; }
    const entry = archive(stored).get(name);
    if (entry?.length >= 897 && entry[0] === 10 && entry[2] === 1 &&
        entry[3] === 8 && entry[65] === 1 && entry[entry.length - 769] === 12) {
      const image = pcx(entry);
      if (image.w === w && image.h === h) return image;
    }
  }
  throw new Error('The original ' + name + ' was not found in DAT/MAIN.DAT.');
}

function mapArtwork({ install, disc, artDir }) {
  if (artDir) {
    const file = path.join(artDir, 'modern', 'pcx', 'install', 'DAT', 'MAIN.DAT', 'MAP.PCC.png');
    try {
      const image = fs.readFileSync(file);
      if (image.length >= 33 && image.subarray(0, 8).equals(pngSignature) &&
          image.toString('ascii', 12, 16) === 'IHDR' &&
          image.readUInt32BE(16) === width && image.readUInt32BE(20) === height) return image;
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
    }
  }
  return indexedPng(readMainPicture({ install, disc }, 'MAP.PCC', width, height));
}

function sectorIcons(paths) {
  const sheet = readMainPicture(paths, 'PANELS.PCC', 320, 160);
  function sprite(x, y, width, height) {
    const px = Buffer.alloc(width * height);
    for (let row = 0; row < height; row++) {
      const start = (y + row) * sheet.w + x;
      sheet.px.copy(px, row * width, start, start + width);
    }
    return { url: pngUrl(px, width, height, sheet.pal, 0), width, height };
  }
  // loc_93732 entries 29 and 114, as used by loc_419BC and loc_664FC.
  return { tree: sprite(251, 74, 3, 3), plant: sprite(238, 131, 14, 7) };
}

function getMetavira(paths, dataDir) {
  const png = mapArtwork(paths).toString('base64');
  const trees = maps.listSectorTreeCounts(paths, dataDir);
  // The MAP.PCC grid begins at (5, 3). Loc_41410 establishes the row-major IDs.
  const regions = Array.from({ length: columns * rows }, (_, index) => ({
    id: index + 1,
    x: originX + (index % columns) * cellWidth,
    y: originY + Math.floor(index / columns) * cellHeight,
    width: cellWidth,
    height: cellHeight,
    trees: trees[index],
    plant: processingPlants.has(index + 1),
  }));
  return { width, height, png, regions, icons: sectorIcons(paths) };
}

module.exports = { getMetavira };
