// Run with node editor/tools/test-map-styles.mjs. No game installation needed.
import assert from 'node:assert/strict';
import generator from '../app/map-generator.js';
import openings from '../app/map-openings.js';
import preview from '../app/map-preview.js';

const room = { width: 56, height: 56, x0: 10, y0: 10, x1: 15, y1: 14, random: () => 0 };
const tile = (cells, x, y) => cells.find(c => c.x === x && c.y === y)?.value;
const original = generator.planBuilding(room);
assert.equal(tile(original.walls, 11, 9), 87);
assert.equal(tile(original.walls, 11, 14), 56);
assert.equal(tile(original.cover, 9, 8), 82);
// Old preferences must never force an exterior face onto an interior wall, or vice versa.
for (const wallStyle of [7, 8]) {
  for (const roofStyle of [18, 19, 20]) {
    const plan = generator.planBuilding({ ...room, wallStyle, roofStyle });
    assert.equal(plan.error, undefined);
    assert.deepEqual(plan.walls, original.walls);
    assert.deepEqual(plan.objects, original.objects);
    assert.equal(tile(plan.walls, 9, 11), 88);
    assert.equal(tile(plan.walls, 15, 11), 57);
    assert.equal(tile(plan.objects, 11, 8), 74);
    assert.equal(tile(plan.objects, 11, 13), 65);
    assert.deepEqual(plan.shade, original.shade);
    assert.deepEqual(plan.cover, original.cover.map(c => ({ ...c, value: c.value + 11 * (roofStyle - 18) })));
  }
}

// Growing, shrinking and reversing a drag must preserve each cell's texture.
let draws = 0;
const drag = { ...room, roofStyle: 20, variants: new Map(), random: () => (draws++ % 4) / 4 };
const small = generator.planBuilding(drag);
const grown = generator.planBuilding({ ...drag, x1: 18, y1: 17 });
for (const { x, y, value } of small.ground) assert.equal(tile(grown.ground, x, y), value);
assert.equal(tile(grown.cover, 12, 11), tile(small.cover, 12, 11));
assert.deepEqual(generator.planBuilding({
  ...drag, x0: room.x1, x1: room.x0, y0: room.y1, y1: room.y0, random: () => assert.fail('Re-rolled a preview tile'),
}), small);

// An attached floor keeps the old roof family unless the user picks a replacement.
const extension = { ...room, floor: (x, y) => x === 9 && y >= 10 && y <= 14, cover: () => 98 };
assert.equal(tile(generator.planBuilding(extension).cover, 9, 8), 94);
assert.equal(tile(generator.planBuilding(extension).cover, 8, 8), undefined);
assert.equal(tile(generator.planBuilding({ ...extension, roofStyle: 20 }).cover, 8, 8), 104);

// Extend a 7 x 7 room using the same wall, floor and accessory reads as the editor.
const baseRoom = generator.planBuilding({ ...room, x1: 16, y1: 16 });
function fixture(base, [x0, y0, x1, y1]) {
  const read = (cells, empty = 0) => (x, y) => tile(cells, x, y) ?? empty;
  const structure = read(base.walls);
  return {
    ...room, x0, y0, x1, y1, structure, object: read(base.objects), shade: read(base.shade, 99), cover: read(base.cover),
    wall: (x, y) => !!structure(x, y), floor: (x, y) => tile(base.ground, x, y) >= 24,
  };
}
function combined(base, changes) {
  return Object.fromEntries(Object.keys(base).map(layer => [layer, [...changes[layer], ...base[layer]]]));
}
function extend(x0, y0, x1, y1, base = baseRoom) {
  const plan = generator.planBuilding(fixture(base, [x0, y0, x1, y1]));
  assert.equal(plan.error, undefined);
  return plan;
}

// DG changes the last vertical piece as well as the two inward turns.
const north = extend(12, 7, 14, 9);
assert.equal(tile(north.walls, 11, 8), 103);
assert.equal(tile(north.walls, 11, 9), 101);
assert.equal(tile(north.walls, 14, 8), 78);
assert.equal(tile(north.walls, 14, 9), 105);
assert.equal(tile(north.objects, 14, 8), 76);
assert.equal(tile(north.objects, 12, 8), 0);
assert.equal(tile(north.walls, 12, 9), 0);
const west = extend(7, 12, 9, 14);
assert.equal(tile(west.walls, 9, 10), 103);
assert.equal(tile(west.walls, 9, 11), 101);
assert.equal(tile(west.walls, 9, 14), 104);
assert.equal(tile(west.objects, 9, 13), 75);
assert.deepEqual(extend(9, 14, 7, 12), west);

// A retained partition uses its inward face and leaves no outside shadow on the floor.
const east = extend(17, 12, 19, 14);
assert.equal(tile(east.walls, 16, 11), 86);
assert.equal(tile(east.walls, 16, 12), 88);
assert.equal(tile(east.walls, 16, 14), 55);
assert.equal(tile(east.shade, 17, 12), 99);
assert.equal(tile(east.shade, 17, 15), 71);
const south = extend(12, 17, 14, 19);
assert.equal(tile(south.walls, 11, 16), 86);
assert.equal(tile(south.walls, 12, 16), 87);
assert.equal(tile(south.objects, 12, 15), 74);
assert.equal(tile(south.walls, 14, 16), 55);
assert.equal(tile(extend(12, 16, 14, 19).walls, 12, 16), 0);

// Sector 17 has T-junctions in a straight-looking perimeter, and a light
// mounted on the west wall. Only the part under the new wing should go.
const house = structuredClone(baseRoom);
for (const [x, y, value] of [[11, 9, 86], [12, 9, 129], [13, 16, 60], [14, 16, 62], [9, 12, 125]]) {
  house.walls.find(c => c.x === x && c.y === y).value = value;
}
house.objects.find(c => c.x === 11 && c.y === 8).value = 73;
house.walls.push({ x: 11, y: 10, value: 88 });
const wing = extend(6, 9, 9, 16, house);
assert.equal(tile(wing.walls, 9, 8), 80);
assert.equal(tile(wing.walls, 9, 9), 105);
assert.equal(tile(wing.walls, 9, 12), 0);
assert.equal(tile(wing.objects, 9, 8), 76);
assert.ok([...wing.walls, ...wing.objects].every(c => c.x <= 9));
assert.deepEqual(extend(10, 10, 16, 16, house).walls, []);

// Drag a second wing down from the first without covering the shared wall.
const joined = combined(house, wing);
const secondWing = extend(6, 17, 8, 21, joined);
assert.equal(tile(secondWing.walls, 5, 16), 86);
assert.equal(tile(secondWing.walls, 6, 16), 87);
assert.equal(tile(secondWing.objects, 6, 15), 74);
assert.equal(tile(secondWing.walls, 8, 16), 55);
assert.equal(tile(secondWing.walls, 8, 18), 57);
assert.ok([...secondWing.walls, ...secondWing.objects].every(c => c.x <= 8 && c.y >= 15));

// The Wall brush uses the same face when adding an interior partition.
const partition = generator.planWall({
  ...room, x0: 11, x1: 14, y0: 12, y1: 12,
  floor: (x, y) => !!tile(baseRoom.ground, x, y),
});
assert.equal(tile(partition.walls, 12, 12), 87);
assert.equal(tile(partition.objects, 12, 11), 74);

// Remove the same extension in reverse. Only the terrain under the new
// floor is replaced with fresh ground. The building must match the original.
function checkRemoval(base, plan, bounds) {
  const enlarged = combined(base, plan);
  const [x0, y0, x1, y1] = bounds;
  const removed = generator.planRoomRemoval(fixture(enlarged, [x1, y1, x0, y0]));
  assert.equal(removed.error, undefined);
  assert.deepEqual(removed.removedDoors, []);
  assert.equal(removed.ground.length, plan.ground.length);
  assert.ok(removed.ground.every(c => c.value >= 1 && c.value <= 4));
  const result = combined(enlarged, removed);
  for (const layer of ['walls', 'objects', 'cover', 'shade']) {
    const empty = layer === 'shade' ? 99 : 0;
    for (const { x, y } of result[layer]) {
      assert.equal(tile(result[layer], x, y) ?? empty, tile(base[layer], x, y) ?? empty, layer + ' at ' + x + ',' + y);
    }
  }
}
for (const bounds of [[12, 7, 14, 9], [17, 12, 19, 14], [12, 17, 14, 19], [7, 12, 9, 14], [6, 7, 9, 17]]) {
  checkRemoval(baseRoom, extend(...bounds), bounds);
}

// Both cells of a paired opening change face together. These fixtures use
// the same orientations as Sector 17's southern door and eastern window.
function withOpening(side, kind, state, alternate = false) {
  const base = structuredClone(baseRoom);
  const [x, y] = side === 'south' ? [13, 16] : [16, 11];
  const cells = openings.featureCells(kind, side, x, y, state);
  if (alternate) cells.at(-1).structure = openings.doors[side].alternate;
  for (const cell of cells) {
    base.walls.find(c => c.x === cell.x && c.y === cell.y).value = cell.structure;
    if (cell.object) base.objects.push({ x: cell.x, y: cell.y, value: cell.object });
  }
  return base;
}
for (const [side, facing] of [['south', 'north'], ['east', 'west']]) {
  const horizontal = side === 'south';
  const [x, y] = horizontal ? [13, 16] : [16, 11];
  const bounds = horizontal ? [8, 17, 18, 21] : [17, 10, 21, 16];
  for (const [kind, state, alternate] of [
    ['door', 'open', false], ['door', 'closed', false], ['door', 'closed', true], ['window', 'closed', false],
  ]) {
    const base = withOpening(side, kind, state, alternate);
    const plan = extend(...bounds, base);
    const read = (px, py) => tile(plan.walls, px, py) ?? tile(base.walls, px, py) ?? 0;
    const feature = openings.findFeature(x, y, read);
    assert.deepEqual([feature.kind, feature.state, feature.x, feature.y, feature.side], [kind, state, x, y, facing]);
    if (alternate) assert.equal(read(x, y), openings.doors[facing].alternate);
    if (horizontal) {
      for (const cell of feature.cells) assert.equal(tile(plan.objects, cell.x, cell.y - 1), 74);
    } else if (state === 'open') assert.equal(tile(plan.objects, x, y - 1), 78);
    checkRemoval(base, plan, bounds);
    if (!horizontal) {
      // The new corner below this opening only changes plain vertical trim.
      const shortened = generator.planRoomRemoval(fixture(base, [10, 13, 16, 16]));
      assert.equal(shortened.error, undefined);
      assert.equal(tile(shortened.walls, x, y), undefined);
      assert.equal(tile(shortened.walls, x, y - 1), undefined);
    }
  }
}

// A stepped extension starts at the top half of the vertical window.
// The old frame and its cap must give way to a continuous T-junction.
const windowRoom = withOpening('east', 'window', 'closed');
const shared = combined(windowRoom, extend(17, 10, 21, 16, windowRoom));
for (const [bounds, intactRow] of [[[17, 12, 21, 16], 10], [[17, 10, 21, 10], 11]]) {
  const cut = generator.planRoomRemoval(fixture(shared, bounds));
  assert.equal(cut.error, undefined);
  assert.equal(tile(cut.walls, 16, intactRow), 88);
  for (const y of [10, 11]) assert.ok(tile(cut.walls, 16, y) < 115);
}
windowRoom.objects.push({ x: 16, y: 9, value: 66 }, { x: 16, y: 10, value: 66 });
const step = extend(17, 11, 21, 16, windowRoom);
assert.equal(tile(step.walls, 16, 10), 86);
assert.equal(tile(step.objects, 16, 9), 73);
assert.equal(tile(step.walls, 16, 11), 88);
assert.equal(tile(step.objects, 16, 10), 0);
const lowerStep = extend(17, 12, 21, 16, windowRoom);
assert.equal(tile(lowerStep.walls, 16, 10), 57);
assert.equal(tile(lowerStep.walls, 16, 11), 86);
const cutDoor = withOpening('south', 'door', 'closed');
const invalid = generator.planBuilding({
  ...room, x0: 13, y0: 17, x1: 18, y1: 21,
  floor: (x, y) => !!tile(cutDoor.ground, x, y),
  structure: (x, y) => tile(cutDoor.walls, x, y) ?? 0,
  wall: (x, y) => !!tile(cutDoor.walls, x, y),
});
assert.match(invalid.error, /doorway/);
assert.deepEqual(invalid.walls, []);
const demolished = generator.planRoomRemoval(fixture(cutDoor, [10, 10, 16, 16]));
assert.deepEqual(demolished.removedDoors, [16 * 56 + 13]);
for (const layer of ['walls', 'objects', 'cover', 'shade']) {
  for (const { x, y } of cutDoor[layer]) {
    assert.equal(tile(demolished[layer], x, y), layer === 'shade' ? 99 : 0);
  }
}
const partial = generator.planRoomRemoval(fixture(cutDoor, [13, 16, 15, 16]));
assert.match(partial.error, /doorway/);
assert.deepEqual(partial.walls, []);
assert.ok(generator.planRoomRemoval(fixture(baseRoom, [5, 6, 8, 8])).error);

// DG's four backing walls. Only a matching brush may remove an opening.
for (const [side, wall] of Object.entries({ north: 87, east: 57, south: 56, west: 88 })) {
  for (const [kind, state, alternate] of [
    ['window', 'closed'], ['door', 'open'], ['door', 'closed'], ['door', 'closed', true],
  ]) {
    const cells = openings.featureCells(kind, side, 11, 12, state);
    if (alternate) cells.at(-1).structure = openings.doors[side].alternate;
    const read = (x, y) => cells.find(c => c.x === x && c.y === y);
    for (const { x, y } of cells) {
      const input = { x, y, kind, read, remove: true };
      const result = openings.plan(input);
      assert.deepEqual(result.hinge, kind === 'door' ? { x: 11, y: 12 } : undefined);
      assert.deepEqual(result.cells, cells.map(({ x, y, object }) =>
        object ? { x, y, structure: wall, object: 0 } : { x, y, structure: wall }));
      const other = kind === 'door' ? 'window' : 'door';
      assert.deepEqual(openings.plan({ ...input, kind: other }).cells, []);
      assert.deepEqual(openings.plan({ ...input, read: () => wall }).cells, []);
      const decorated = (x, y) => ({ ...read(x, y), object: 12 });
      assert.ok(openings.plan({ ...input, read: decorated }).cells.every(c => c.object === undefined));
    }
  }
}

const base = Uint8Array.from({ length: 768 }, (_, i) => i % 256);
const originalColors = base.slice();
const at = (tick, index) => preview.cycleColors(base, tick).slice(index * 3, index * 3 + 3);
assert.equal(preview.cycleMs, 200);
assert.deepEqual(at(1, 172), at(0, 173));
assert.deepEqual(at(1, 178), at(0, 172));
assert.deepEqual(at(1, 165), at(0, 165));
assert.deepEqual(at(2, 165), at(0, 166));
assert.deepEqual(at(2, 171), at(0, 165));
assert.deepEqual(at(6, 164), at(0, 164));
assert.deepEqual(at(6, 179), at(0, 179));
assert.deepEqual(preview.cycleColors(base, 14), originalColors);
assert.deepEqual(base, originalColors);
console.log('Wall faces, extensions, room removal, paired openings, roofs, drag textures and palette cycles passed.');
