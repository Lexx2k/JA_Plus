'use strict';

const fs = require('node:fs');
const path = require('node:path');

const sectorCount = 59;
const rows = 16;
const recordSize = 512;
const archiveRecordSize = 11928;
const gridOffset = 0x114;
const gridCells = 56 * 56;
const startChoices = 3;
const bytes = rows * startChoices * 2;
const maxWaypoints = 9;
const routeSize = 1 + maxWaypoints * 2;
const routeBytes = rows * routeSize;

function decodeRoutes(data) {
  if (data && data.length !== routeBytes) throw Error('Invalid patrol route data.');
  return Array.from({ length: rows }, (_, slot) => {
    if (!data) return [];
    const at = slot * routeSize;
    const count = data[at];
    if (count > maxWaypoints) throw Error('Invalid patrol waypoint count.');
    const points = Array.from({ length: count }, (_, i) => data.readUInt16LE(at + 1 + i * 2));
    if (points.some(point => point >= gridCells)) throw Error('Invalid patrol waypoint.');
    return points;
  });
}

function encodeRoutes(routes) {
  if (!Array.isArray(routes) || routes.length !== rows) throw Error('Invalid enemy patrol routes.');
  const data = Buffer.alloc(routeBytes);
  for (const [slot, points] of routes.entries()) {
    if (!Array.isArray(points) || points.length > maxWaypoints ||
        points.some(point => !Number.isInteger(point) || point < 0 || point >= gridCells))
      throw Error('Invalid patrol waypoint.');
    const at = slot * routeSize;
    data[at] = points.length;
    points.forEach((point, i) => data.writeUInt16LE(point, at + 1 + i * 2));
  }
  return routes.some(points => points.length) ? data : null;
}

function stockEnemyPositions({ disc, install }, sector) {
  if (!Number.isInteger(sector) || sector < 1 || sector > sectorCount) return null;
  let archive;
  for (const root of [disc, install]) {
    try { archive = fs.readFileSync(path.join(root, 'DAT', 'XRA.DAT')); break; }
    catch (error) { if (error.code !== 'ENOENT') throw error; }
  }
  if (archive?.length !== sectorCount * archiveRecordSize) throw Error('The original sector enemy archive DAT/XRA.DAT is missing or invalid.');
  const position = Buffer.alloc(bytes);
  for (let i = 0; i < rows; i++) {
    const at = archiveRecordSize * (sector - 1) + recordSize * i + gridOffset;
    archive.copy(position, i * startChoices * 2, at, at + startChoices * 2);
  }
  return position;
}

function decodeEnemyPositions(data) {
  if (!data) return [];
  return Array.from({ length: rows }, (_, slot) => ({
    slot, variant: Math.floor(slot / 8) + 1, number: slot % 8 + 1,
    starts: Array.from({ length: startChoices }, (_, choice) => data.readUInt16LE((slot * startChoices + choice) * 2)),
  }));
}

function editEnemyPositions(data, edits) {
  if (!data || !Array.isArray(edits) || edits.length > rows * startChoices) throw Error('This sector has no editable stock enemy roster.');
  const positions = Buffer.from(data);
  const slots = new Set();
  for (const { slot, choice, index } of edits) {
    if (!Number.isInteger(choice) || choice < 0 || choice >= startChoices) throw Error('Invalid enemy start choice.');
    const at = slot * startChoices + choice;
    if (!Number.isInteger(slot) || slot < 0 || slot >= rows || slots.has(at) ||
        !Number.isInteger(index) || index < 0 || (index >= gridCells && index !== 3137)) throw Error('Invalid enemy start position.');
    slots.add(at);
    positions.writeUInt16LE(index, 2 * at);
  }
  return positions;
}

module.exports = { stockEnemyPositions, decodeEnemyPositions, editEnemyPositions, bytes,
  decodeRoutes, encodeRoutes, routeBytes, maxWaypoints };
