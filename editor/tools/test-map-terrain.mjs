// Run with node editor/tools/test-map-terrain.mjs. No game installation needed.
import assert from 'node:assert/strict';
import terrain from '../app/map-water.js';
import brushes from '../app/map-brush.js';

function grid(start = 1) {
  const size = 9;
  const rows = Array.from({ length: size }, () => Array(size).fill(start));
  const options = {
    width: size, height: size, random: () => 0.4,
    read: (x, y) => rows[y][x],
    write: (x, y, tile) => { rows[y][x] = tile; },
  };
  return {
    rows,
    paint(tile, x, y, width = 1, height = 1) {
      const points = Array.from({ length: width * height }, (_, i) =>
        ({ x: x + i % width, y: y + Math.floor(i / width) }));
      terrain.paintTerrain({ ...options, tile, points });
    },
    fill(tile, x, y) { terrain.floodTerrain({ ...options, tile, x, y }); },
  };
}

// DG loc_10A7EC. Each entry describes a different set of matching
// neighbors, with N, E, S, W in bits 0 through 3.
const shapes = [15, 16, 17, 11, 18, 19, 5, 8, 14, 13, 20, 12, 7, 10, 6, 9];
const neighbors = [[0, -1], [1, 0], [0, 1], [-1, 0]];
for (const [tile, base] of [[21, 0], [36, 27], [55, 46], [74, 65], [93, 84], [128, 103], [151, 103], [154, 126]]) {
  for (const [mask, shape] of shapes.entries()) {
    const { rows, paint } = grid();
    neighbors.forEach(([dx, dy], i) => {
      if (mask & (1 << i)) paint(tile, 4 + dx, 4 + dy);
    });
    paint(tile, 4, 4);
    assert.equal(rows[4][4], tile >= 128 && mask === 15 ? tile + 1 : base + shape);
    // Replacing the center with plain grass gives each adjoining tile
    // its original isolated shape, even on a wave bank.
    paint(1, 4, 4);
    assert.equal(rows[4][4], 2);
    neighbors.forEach(([dx, dy], i) => {
      assert.equal(rows[4 + dy][4 + dx], mask & (1 << i) ? base + 15 : 1);
    });
  }
}

const road = grid();
road.paint(6, 1, 2, 7, 1);
assert.deepEqual(road.rows[2], [1, 17, 20, 20, 20, 20, 20, 14, 1]);
road.paint(21, 4, 3, 1, 4);
assert.equal(road.rows[2][4], 6);
assert.equal(road.rows[3][4], 19);
road.paint(1, 4, 2);
assert.deepEqual(road.rows[2], [1, 17, 20, 14, 2, 17, 20, 14, 1]);
assert.equal(road.rows[3][4], 18);
road.fill(74, 1, 2);
assert.deepEqual(road.rows[2], [1, 82, 85, 79, 2, 17, 20, 14, 1]);

const pond = grid();
pond.paint(128, 1, 1, 6, 6);
assert.deepEqual(pond.rows[1], [1, 108, 109, 109, 109, 109, 110, 1, 1]);
assert.equal(pond.rows[3][3], 129);
pond.fill(151, 1, 1);
assert.equal(pond.rows[3][3], 152);
assert.equal(pond.rows[1][1], 108);
pond.paint(154, 3, 2, 3, 3);
assert.equal(pond.rows[3][3], 155);
pond.fill(1, 1, 1);
assert.ok(pond.rows.flat().every(id => id >= 1 && id <= 4));

// Filling across variants must stop at a floor, and paintings at either
// edge of the map must never change the opposite end of the next row.
const land = grid(3);
land.rows[1][2] = 4;
land.rows[3].fill(24);
land.fill(21, 1, 1);
assert.equal(land.rows[1][2], 22);
assert.equal(land.rows[2][2], 12);
assert.equal(land.rows[3][2], 24);
assert.equal(land.rows[4][2], 3);
land.rows[6][0] = 112;
land.paint(154, 8, 5);
assert.equal(land.rows[6][0], 112);
assert.equal(land.rows[5][8], 143);

assert.deepEqual(brushes.presets.filter(m => m.group === 'Water').map(m => m.value), [128, 151, 154]);
console.log('Smart terrain shapes, road junctions, mixed fills, depths, shore repair and map boundaries passed.');
