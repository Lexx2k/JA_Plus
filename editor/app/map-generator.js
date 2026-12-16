(() => {
  'use strict';

  const openings = typeof module === 'object' && module.exports ? require('./map-openings.js') : window.JAMapOpenings;

  // The native tool treats the selection as floor. Its wall coordinates are on
  // the four corners of floor cells, one grid unit north and west from them.
  const N = 1, E = 2, S = 4, W = 8;
  const directions = [[0, -1, N, S], [1, 0, E, W], [0, 1, S, N], [-1, 0, W, E]];
  const wallNeighbors = [
    ['NW', -1, -1], ['N', 0, -1], ['NE', 1, -1], ['W', -1, 0],
    ['E', 1, 0], ['SW', -1, 1], ['S', 0, 1], ['SE', 1, 1],
  ];
  const empty = () => ({ ground: [], walls: [], objects: [], cover: [], shade: [] });
  const failure = error => ({ ...empty(), error });

  // Ordinary wall and corner IDs shared by the native JA1/DG cell layouts.
  const plainWall = { 3: 74, 5: 57, 6: 55, 9: 70, 10: 56, 12: 73 };
  const roofFamilies = Object.freeze([18, 19, 20]);
  const plainVariants = new Set([55, 56, 57, 70, 71, 72, 73, 74, 75, 76, 78, 80, 82, 83,
    86, 87, 88, 101, 102, 103, 104, 105, 106, 107, 109, 110, 111, 113, 114]);

  // DG loc_7D908 and loc_7AA58 put wall caps on the row above the wall
  // and sample the matching east or south shade cells. The indices below
  // are shared with the stock JA1 building examples.
  const cap = { 55: 64, 56: 65, 58: 65, 59: 65, 60: 65, 61: 65, 62: 65, 71: 64, 73: 66, 74: 67, 80: 66,
    86: 73, 87: 74, 89: 74, 90: 74, 91: 74, 92: 74, 93: 74, 102: 73, 104: 75, 105: 76, 111: 75,
    117: 74, 118: 74, 119: 74, 120: 74, 121: 74, 127: 65, 129: 74 };
  const wallShades = {
    55: [[1, 1, 71]],
    56: [[0, 1, 72]],
    57: [[1, 0, 70]],
    70: [[1, 0, 70], [0, 1, 72], [1, 1, 73]],
    71: [[1, 1, 71]],
    72: [[1, 0, 70]],
    73: [[1, 0, 75]],
    74: [[0, 1, 74]],
    78: [[1, 0, 70]],
    80: [[1, 0, 75]],
  };

  for (const id of [58, 59, 60, 61, 62, 127]) wallShades[id] = wallShades[56];
  for (const id of [65, 66, 67, 68, 69, 115, 128]) wallShades[id] = wallShades[57];

  // DG loc_7D908 uses the same floor-neighbor test for either input family.
  // Bits are NW,N,NE,W,E,SW,S,SE. Both jump tables select the inside face
  // for every mask with SE set and these additional masks below 128.
  const insideMasks = new Set([12, 13, 17, 21, 29, 34, 35, 36, 37, 39, 44, 45, 48, 49, 50, 51, 52, 53, 55,
    61, 65, 68, 69, 76, 77, 81, 85, 93, 97, 99, 101, 103, 109, 113, 115, 117, 119, 125]);
  function wallFace(x, y, floor, outside) {
    if (floor(x + 1, y + 1)) return outside + 31;
    const mask = wallNeighbors.reduce((bits, [, dx, dy], i) => floor(x + dx, y + dy) ? bits | (1 << i) : bits, 0);
    return insideMasks.has(mask) ? outside + 31 : outside;
  }

  // At a wall vertex the four adjacent floor cells determine which edges
  // continue through it. The next vertex down also changes the upper trim.
  function boundary(x, y, floor) {
    const nw = floor(x, y), ne = floor(x + 1, y), sw = floor(x, y + 1), se = floor(x + 1, y + 1);
    return (nw !== ne ? N : 0) | (ne !== se ? E : 0) | (sw !== se ? S : 0) | (nw !== sw ? W : 0);
  }
  function wallShape(mask, below, inside) {
    // At a partition the south/east pieces supply the visible join.
    if (mask === (N | S | W) && below === (N | E)) return 72;
    if ((mask & (S | E)) === (S | E)) mask = S | E;
    else if ((mask & (W | E)) === (W | E)) mask = W | E;
    else if ((mask & (N | S)) === (N | S)) mask = N | S;
    if (below === (N | W)) {
      if (mask === (N | S)) return 72;
      if (mask === (E | S) && !inside) return 71;
    }
    if (below === (N | E)) {
      if (mask === (N | S)) return 78;
      if (mask === (W | S)) return 80;
    }
    return plainWall[mask];
  }

  function tileVariants(width, variants, random) {
    // One cache per drag keeps the texture on each cell stable as the boundary moves.
    return function variant(kind, x, y) {
      const key = kind + (y * width + x);
      if (variants?.has(key)) return variants.get(key);
      const choice = Math.min(3, Math.floor(random() * 4));
      variants?.set(key, choice);
      return choice;
    };
  }

  function finishWalls(plan, changes, { width, height, structure, object, shade, hasFloor }) {
    const within = (x, y) => x >= 0 && y >= 0 && x < width && y < height;
    const index = (x, y) => y * width + x;
    // Remove only trim and shadows belonging to a replaced wall. Clear
    // them before stamping the new shadows so adjacent corners can overlap.
    const shadows = new Map();
    const setShadow = (x, y, value) => shadows.set(index(x, y), { x, y, value });
    for (const { x, y, value } of changes.values()) {
      const former = structure(x, y);
      plan.walls.push({ x, y, value });
      // Vertical exterior windows sometimes carry the right-edge cap on
      // either half. Clear that trim when the window moves indoors.
      const trim = former === 115 || former === 128 ? 66 : cap[former];
      if (cap[value] || (trim && object(x, y - 1) === trim)) {
        plan.objects.push({ x, y: y - 1, value: cap[value] || 0 });
      }
      for (const [dx, dy, shadow] of wallShades[former] || []) {
        if (shade(x + dx, y + dy) === shadow) setShadow(x + dx, y + dy, 99);
      }
    }
    for (const { x, y } of plan.ground) {
      const old = shade(x, y);
      if (old >= 70 && old <= 75) setShadow(x, y, 99);
    }
    // A changed corner can uncover the shadow of a neighboring wall that
    // did not itself change. Resolve the three possible sources in order.
    const updatedWall = (x, y) => within(x, y) ? changes.get(index(x, y))?.value ?? structure(x, y) : 0;
    for (const { x, y, value } of changes.values()) {
      if (value === 74 || structure(x, y) === 74) {
        if (shade(x, y) === 73 || value === 74) setShadow(x, y, 99);
      }
      for (const [dx, dy] of wallShades[value] || []) {
        if (within(x + dx, y + dy) && !hasFloor(x + dx, y + dy)) setShadow(x + dx, y + dy, 99);
      }
      if ([56, 74].includes(value) || [56, 74].includes(structure(x, y))) {
        if (updatedWall(x + 1, y + 1) === 74) setShadow(x + 1, y + 1, 99);
      }
    }
    for (const cell of shadows.values()) {
      const { x, y } = cell;
      if (hasFloor(x, y)) continue;
      for (const [dx, dy] of [[1, 0], [0, 1], [1, 1]]) {
        const source = updatedWall(x - dx, y - dy);
        const mask = wallShades[source]?.find(([sx, sy]) => sx === dx && sy === dy);
        if (mask) cell.value = mask[2];
      }
      if (updatedWall(x, y) === 74 && [56, 74].includes(updatedWall(x - 1, y - 1))) cell.value = 73;
    }
    for (const [id, cell] of shadows) {
      if (cell.value === shade(cell.x, cell.y)) shadows.delete(id);
    }
    plan.shade = [...shadows.values()];
  }

  function affectedRoofs(ground, width, height) {
    const roof = new Set();
    for (const { x, y } of ground) {
      for (const [dx, dy] of [[-2, -1], [-1, -1], [0, -1], [-1, -2], [0, -2]]) {
        const px = x + dx, py = y + dy;
        if (px >= 0 && py >= 0 && px < width && py < height) roof.add(py * width + px);
      }
    }
    return roof;
  }

  // A floor projects one tile northwest, plus a strip above its north edge.
  function roofTile(x, y, hasFloor, previous, offset, variant) {
    const left = !hasFloor(x - 1, y);
    if (!hasFloor(x, y)) {
      if (!hasFloor(x, y + 1)) return 0;
      return offset + (hasFloor(x - 1, y + 1) ? 83 : 82);
    }
    if (!hasFloor(x, y + 1)) return offset + (left ? 85 : 84);
    if (left) return offset + 86;
    if (!hasFloor(x + 1, y)) return offset + 92;
    const tiles = [87, 88, 89, 92];
    if (tiles.includes(previous - offset)) return previous;
    return offset + tiles[variant('roof', x - 1, y - 1)];
  }

  function planRoomRemoval({ width, height, x0, y0, x1, y1,
    floor = () => false, wall = () => false, blocked = () => false, occupied = () => false,
    structure = () => 0, object = () => 0, shade = () => 99, cover = () => 0,
    variants, random = Math.random }) {
    const plan = empty();
    const within = (x, y) => x >= 0 && y >= 0 && x < width && y < height;
    const index = (x, y) => y * width + x;
    const oldFloor = (x, y) => within(x, y) && floor(x, y);
    const removed = new Set(), affected = new Set();
    const variant = tileVariants(width, variants, random);
    for (let y = Math.max(0, Math.min(y0, y1)); y <= Math.min(height - 1, Math.max(y0, y1)); y++) {
      for (let x = Math.max(0, Math.min(x0, x1)); x <= Math.min(width - 1, Math.max(x0, x1)); x++) {
        if (!oldFloor(x, y)) continue;
        removed.add(index(x, y));
        plan.ground.push({ x, y, value: 1 + variant('ground', x, y) });
        for (let dy = -2; dy <= 0; dy++) {
          for (let dx = -1; dx <= 0; dx++) {
            if (within(x + dx, y + dy)) affected.add(index(x + dx, y + dy));
          }
        }
      }
    }
    if (!removed.size) return failure('Drag over the floor of the room to remove.');
    const remains = (x, y) => oldFloor(x, y) && !removed.has(index(x, y));
    const supported = (x, y) => remains(x, y) || remains(x + 1, y) || remains(x, y + 1) || remains(x + 1, y + 1);
    const changes = new Map(), handled = new Set(), splitWindows = new Set();
    plan.removedDoors = [];
    function exposedSide(x, y) {
      const mask = boundary(x, y, remains);
      if (mask === (W | E)) return remains(x, y) ? 'south' : 'north';
      if (mask === (N | S)) return remains(x, y) ? 'east' : 'west';
    }
    for (const id of affected) {
      const x = id % width, y = Math.floor(id / width);
      if (handled.has(id) || !wall(x, y) || plainVariants.has(structure(x, y))) continue;
      if (supported(x, y) && boundary(x, y, oldFloor) === boundary(x, y, remains)) continue;
      const feature = openings.findFeature(x, y, structure, width, height);
      if (!feature) continue;
      const horizontal = feature.side === 'north' || feature.side === 'south';
      const gone = feature.cells.every(c => !supported(c.x, c.y));
      const side = exposedSide(x, y);
      if (!gone && (!side || horizontal !== (side === 'north' || side === 'south') ||
          !feature.cells.every(c => exposedSide(c.x, c.y) === side))) {
        if (feature.kind === 'door') return failure('Adjust the rectangle to keep or remove the entire doorway.');
        // A window split by a new corner gives way to the backing wall.
        for (const c of feature.cells) {
          splitWindows.add(index(c.x, c.y));
          affected.add(index(c.x, c.y));
        }
        continue;
      }
      const cells = gone ? feature.cells : openings.faceFeature(feature, side, structure, width, height);
      if (gone && feature.kind === 'door') plan.removedDoors.push(index(feature.x, feature.y));
      for (const cell of cells) {
        const { x, y } = cell;
        const spot = index(x, y);
        handled.add(spot);
        changes.set(spot, { x, y, value: gone ? 0 : cell.structure });
        if (cell.object) {
          const trim = object(x, y);
          if (trim && trim !== feature.cells[0].object && trim !== cell.object) {
            return failure('The upper door frame contains another object.');
          }
          plan.objects.push({ x, y, value: gone ? 0 : cell.object });
        }
      }
    }

    for (const id of affected) {
      if (handled.has(id)) continue;
      const x = id % width, y = Math.floor(id / width);
      const old = boundary(x, y, oldFloor), next = boundary(x, y, remains);
      const former = structure(x, y);
      if (!next) {
        if (wall(x, y) && !supported(x, y) && (old || oldFloor(x, y))) {
          changes.set(id, { x, y, value: 0 });
        } else if (splitWindows.has(id)) {
          // The other half of a vertical window can still lie inside a partition.
          changes.set(id, { x, y, value: 88 });
        }
        continue;
      }
      const below = boundary(x, y + 1, remains);
      if (!splitWindows.has(id) && old === next) {
        // A new turn below can reshape plain trim, never half of an opening.
        if (!(next & S) || !plainVariants.has(former) || below === boundary(x, y + 1, oldFloor)) continue;
      }
      if (next === (N | E | S | W)) return failure('Leave a connected corner between the remaining rooms.');
      if (!wall(x, y) && (former || blocked(x, y) || occupied(x, y))) return failure('An object blocks the new outside wall.');
      let mask = next;
      // Preserve a partition that continues into the surviving room.
      for (const [dx, dy, bit] of directions) {
        const nx = x + dx, ny = y + dy;
        if (within(nx, ny) && wall(nx, ny) && remains(nx, ny) && !boundary(nx, ny, remains)) mask |= bit;
      }
      const shape = wallShape(mask, below, remains(x + 1, y + 1));
      const value = wallFace(x, y, remains, shape);
      if (value !== former) changes.set(id, { x, y, value });
    }
    finishWalls(plan, changes, { width, height, structure, object, shade, hasFloor: remains });
    for (const id of affectedRoofs(plan.ground, width, height)) {
      const x = id % width, y = Math.floor(id / width), previous = cover(x, y);
      if (previous < 82 || previous > 114) continue;
      const offset = Math.floor((previous - 82) / 11) * 11;
      const value = roofTile(x + 1, y + 1, remains, previous, offset, variant);
      if (value !== previous) plan.cover.push({ x, y, value });
    }
    return plan;
  }

  function planBuilding({ width, height, x0, y0, x1, y1,
    floor = () => false, wall = () => false, blocked = () => false,
    structure = () => 0, object = () => 0, shade = () => 99, cover = () => 0, occupied = () => false,
    roofStyle, variants, random = Math.random }) {
    const left = Math.min(x0, x1), right = Math.max(x0, x1);
    const top = Math.min(y0, y1), bottom = Math.max(y0, y1);
    if (left === right || top === bottom) return failure('Drag a floor at least two cells wide and two cells high.');
    if (left < 2 || top < 2 || right >= width - 1 || bottom >= height - 1) {
      return failure('Leave room for the walls and roof around the floor.');
    }
    const within = (x, y) => x >= 0 && y >= 0 && x < width && y < height;
    const index = (x, y) => y * width + x;
    const variant = tileVariants(width, variants, random);
    const selected = (x, y) => x >= left && x <= right && y >= top && y <= bottom;
    const component = new Set();
    const cells = [];
    const plan = empty();
    for (let y = top; y <= bottom; y++) {
      for (let x = left; x <= right; x++) {
        if (blocked(x, y) || occupied(x, y)) return failure('A blocked cell is inside the building floor.');
        cells.push([x, y]);
        component.add(index(x, y));
        if (!floor(x, y)) plan.ground.push({ x, y, value: 24 + variant('floor', x, y) });
      }
    }
    // Follow attached floor cells. A separate floor inside the one-cell margin
    // would leave incompatible wall/roof geometry between two buildings.
    for (let i = 0; i < cells.length; i++) {
      const [x, y] = cells[i];
      for (const [dx, dy] of directions) {
        const nx = x + dx, ny = y + dy;
        if (!within(nx, ny) || component.has(index(nx, ny)) || !floor(nx, ny)) continue;
        component.add(index(nx, ny));
        cells.push([nx, ny]);
      }
    }
    const hasFloor = (x, y) => within(x, y) && component.has(index(x, y));
    const attached = cells.some(([x, y]) => !selected(x, y) || floor(x, y));
    // Only vertices incident to a new floor, and the trim one row above,
    // can change. Redrawing the whole connected perimeter erases hand-built
    // junctions, openings and caps far away from the stroke.
    const oldFloor = (x, y) => hasFloor(x, y) && floor(x, y);
    const affected = new Set();
    for (const { x, y } of plan.ground) {
      for (let dy = -2; dy <= 0; dy++) {
        affected.add(index(x - 1, y + dy));
        affected.add(index(x, y + dy));
      }
    }
    const changes = new Map();
    const filledWindows = new Map();
    // Resolve openings as a unit before choosing corners. The new floor can
    // touch just the frame while the other half lies outside the stroke.
    for (const id of affected) {
      const x = id % width, y = Math.floor(id / width);
      if (!wall(x, y) || plainVariants.has(structure(x, y)) || changes.has(id) || filledWindows.has(id)) continue;
      const old = boundary(x, y, oldFloor);
      if (!old || old === boundary(x, y, hasFloor)) continue;
      const feature = openings.findFeature(x, y, structure, width, height);
      if (!feature) continue;
      const partition = feature.cells.every(c => !selected(c.x, c.y) && !boundary(c.x, c.y, hasFloor));
      if (!partition) {
        if (feature.kind === 'door') return failure('Leave the whole doorway in the shared wall or move it before building.');
        // A window cannot occupy a turn. Restore the backing wall on both
        // cells, then let the contour supply the new corner and upper trim.
        const horizontal = feature.side === 'north' || feature.side === 'south';
        for (const cell of feature.cells) {
          const spot = index(cell.x, cell.y);
          filledWindows.set(spot, horizontal ? 56 : 57);
          affected.add(spot);
        }
        continue;
      }
      const facing = feature.side === 'south' || feature.side === 'north' ? 'north' : 'west';
      const cells = openings.faceFeature(feature, facing, structure, width, height);
      for (const cell of cells) {
        const { x, y, structure: value } = cell;
        if (structure(x, y) !== value) changes.set(index(x, y), { x, y, value });
        if (cell.object) {
          const trim = object(x, y);
          if (trim && trim !== feature.cells[0].object && trim !== cell.object) {
            return failure('The upper door frame contains another object.');
          }
          plan.objects.push({ x, y, value: cell.object });
        }
      }
    }
    function joinedBoundary(x, y, next) {
      if (!wall(x, y) || selected(x, y)) return next;
      const old = boundary(x, y, oldFloor);
      for (const [dx, dy, bit] of directions) {
        if ((old & bit) && !selected(x + dx, y + dy) && wall(x + dx, y + dy)) next |= bit;
      }
      return next;
    }
    for (const id of affected) {
      if (changes.has(id)) continue;
      const x = id % width, y = Math.floor(id / width);
      const old = boundary(x, y, oldFloor), next = boundary(x, y, hasFloor);
      const below = boundary(x, y + 1, hasFloor);
      const lower = joinedBoundary(x, y + 1, below);
      if (old === next && !filledWindows.has(id)) {
        if (!(next & S)) continue;
        const wasBelow = boundary(x, y + 1, oldFloor);
        if (below === wasBelow) continue;
        // A retained horizontal partition still meets the old vertical trim.
        if ((lower & E) && ((wasBelow & E) || (lower & W))) continue;
      }
      const former = filledWindows.get(id) ?? structure(x, y);
      if (!next) {
        // DG stamps floor over the wall cell itself. A shared wall outside
        // the stroke remains a partition, even when both sides now have floor.
        if (selected(x, y) && (plainVariants.has(former) || (former >= 117 && former <= 126))) {
          changes.set(id, { x, y, value: 0 });
        } else if (plainVariants.has(former)) {
          // Keep the join, but face the newly enclosed partition inward.
          const shape = former >= 86 ? former - 31 : former;
          const value = wallFace(x, y, hasFloor, shape === 72 || shape === 78 ? 57 : shape);
          if (value !== structure(x, y)) changes.set(id, { x, y, value });
        }
        continue;
      }
      if (blocked(x, y) || occupied(x, y)) return failure('A blocked cell is on the building boundary.');
      if (wall(x, y) && !attached) return failure('Attach the floor to that building or leave at least one clear tile.');
      for (const [dx, dy] of directions) {
        if (within(x + dx, y + dy) && floor(x + dx, y + dy) && !hasFloor(x + dx, y + dy)) {
          return failure('Attach the floor to that building or leave at least one clear tile.');
        }
      }
      if (wall(x, y) && !plainVariants.has(former)) continue;
      if (next === (N | E | S | W)) return failure('That floor connection creates a wall junction the native layout cannot classify.');
      const shape = wallShape(joinedBoundary(x, y, next), lower, hasFloor(x + 1, y + 1));
      const value = wallFace(x, y, hasFloor, shape);
      if (structure(x, y) !== value) changes.set(id, { x, y, value });
    }

    // The original floor stroke clears class-6 vegetation in the painted cell
    // and its eight neighbors before it selects the floor art.
    for (let y = top - 1; y <= bottom + 1; y++) {
      for (let x = left - 1; x <= right + 1; x++) {
        const old = structure(x, y);
        if (old >= 39 && old <= 54 && !changes.has(index(x, y))) {
          plan.walls.push({ x, y, value: 0 });
        }
      }
    }

    finishWalls(plan, changes, { width, height, structure, object, shade, hasFloor });

    // Roofs project northwest of the floor. A roof family contains eleven
    // consecutive IDs, as confirmed by both games' accessory class tables.
    const localRoof = !roofFamilies.includes(roofStyle) && attached;
    if (localRoof) {
      const frequencies = [0, 0, 0];
      for (const [x, y] of cells) {
        if (!floor(x, y)) continue;
        const old = cover(x - 1, y - 1);
        if (old >= 82 && old <= 114) frequencies[Math.floor((old - 82) / 11)]++;
      }
      roofStyle = 18 + frequencies.indexOf(Math.max(...frequencies));
    }
    const style = roofFamilies.includes(roofStyle) ? roofStyle : 18;
    const offset = 11 * (style - 18);
    const roof = new Map();
    for (const [x, y] of cells) {
      const px = x - 1, py = y - 1;
      if (within(px, py)) {
        const value = roofTile(x, y, hasFloor, cover(px, py), offset, variant);
        roof.set(index(px, py), { x: px, y: py, value });
      }
    }
    for (const [x, y] of cells) {
      const px = x - 1, py = y - 2;
      if (!within(px, py) || hasFloor(x, y - 1)) continue;
      const id = index(px, py);
      if (!roof.has(id)) {
        roof.set(id, { x: px, y: py, value: roofTile(x, y - 1, hasFloor, cover(px, py), offset, variant) });
      }
    }
    if (localRoof) {
      const changed = affectedRoofs(plan.ground, width, height);
      for (const id of changed) {
        if (roof.has(id)) plan.cover.push(roof.get(id));
      }
    } else plan.cover = [...roof.values()];
    return plan;
  }

  function traceWallStamp({ x, y, width, height, structure, blocked, object, shade, floor, cover, occupied }) {
    if (x < 3 || y < 3 || x + 3 >= width || y + 3 >= height || structure(x, y)) return null;
    const neighbors = [];
    for (const [name, dx, dy] of wallNeighbors) {
      const id = structure(x + dx, y + dy);
      if (!id) continue;
      if (!plainVariants.has(id)) return null;
      neighbors.push([name, id]);
    }
    if (neighbors.length > 2) return null;

    // These DG traces assume a clear buffer around up to two uncapped wall
    // cells. Other surroundings require the wall, door or roof path of the
    // original dispatcher and are left to the regular Metavira brush.
    for (let dy = -3; dy <= 3; dy++) {
      for (let dx = -3; dx <= 3; dx++) {
        const px = x + dx, py = y + dy;
        if (Math.max(Math.abs(dx), Math.abs(dy)) > 1 && structure(px, py)) return null;
        if (blocked(px, py) || floor(px, py) || occupied(px, py) || object(px, py) || cover(px, py) || shade(px, py) !== 99) return null;
      }
    }

    const plan = empty();
    const pattern = neighbors.map(([name]) => name).join('_') || 'empty';
    const first = neighbors[0]?.[1], second = neighbors[1]?.[1];
    const transition = nativeWallTransitions[pattern]?.find(([a, b]) =>
      (!a || a.includes(first)) && (!b || b.includes(second)));
    if (!transition) return plan;
    const [walls, objects, shadeValues] = nativeWallFootprints[transition[2]];
    for (const [layer, values] of [[plan.walls, walls], [plan.objects, objects], [plan.shade, shadeValues]]) {
      for (let i = 0; i < values.length; i += 3) {
        layer.push({ x: x + values[i], y: y + values[i + 1], value: values[i + 2] });
      }
    }
    return plan;
  }

  function planWall({ width, height, x0, y0, x1, y1, wall = () => false, erase = false,
    structure = () => 0, blocked = () => false, object = () => 0, shade = () => 99, floor = () => false,
    cover = () => 0, occupied = () => false }) {
    if (!erase && x0 === x1 && y0 === y1) {
      const stamp = traceWallStamp({ x: x0, y: y0, width, height, structure, blocked, object, shade, floor, cover, occupied });
      if (stamp) return stamp;
    }
    const plan = empty();
    const horizontal = Math.abs(x1 - x0) >= Math.abs(y1 - y0);
    const left = horizontal ? Math.min(x0, x1) : x0, right = horizontal ? Math.max(x0, x1) : x0;
    const top = horizontal ? y0 : Math.min(y0, y1), bottom = horizontal ? y0 : Math.max(y0, y1);
    const within = (x, y) => x >= 0 && y >= 0 && x < width && y < height;
    const index = (x, y) => y * width + x;
    const changed = new Map(), affected = new Map();
    for (let y = top; y <= bottom; y++) {
      for (let x = left; x <= right; x++) {
        if (!within(x, y) || blocked(x, y)) continue;
        const previous = structure(x, y);
        if ((previous && !plainVariants.has(previous)) || (erase && !wall(x, y))) continue;
        changed.set(index(x, y), !erase);
        affected.set(index(x, y), [x,y]);
        for (const [dx, dy] of directions) {
          if (within(x + dx, y + dy)) affected.set(index(x + dx, y + dy), [x+dx, y+dy]);
        }
      }
    }
    const exists = (x, y) => within(x, y) && (changed.get(index(x, y)) ?? wall(x, y));
    for (const [id, [x,y]] of affected) {
      const previous = structure(x, y);
      if (changed.has(id) && erase) {
        plan.walls.push({ x, y, value: 0 });
        if (cap[previous] && within(x, y - 1) && object(x, y - 1) === cap[previous]) {
          plan.objects.push({ x, y: y - 1, value: 0 });
        }
        for (const [dx, dy, value] of wallShades[previous] || []) {
          if (within(x + dx, y + dy) && shade(x + dx, y + dy) === value) {
            plan.shade.push({ x: x + dx, y: y + dy, value: 99 });
          }
        }
        continue;
      }
      if (!exists(x, y) || (previous && !plainVariants.has(previous))) continue;
      const mask = directions.reduce((value,[dx,dy,bit]) => exists(x+dx,y+dy) ? value | bit : value, 0);
      const shape = wallShape(mask, 0, false) || plainWall[(mask === N || mask === S || (!mask && !horizontal)) ? N|S : E|W];
      const value = wallFace(x, y, floor, shape);
      if (value === previous) continue;
      plan.walls.push({ x, y, value });
      if (within(x, y - 1) && cap[value] !== cap[previous] &&
          (!object(x, y - 1) || object(x, y - 1) === cap[previous])) {
        plan.objects.push({ x, y: y - 1, value: cap[value] || 0 });
      }
      for (const [dx, dy, state] of wallShades[value] || []) {
        if (within(x + dx, y + dy) && !floor(x + dx, y + dy)) {
          plan.shade.push({ x: x + dx, y: y + dy, value: state });
        }
      }
    }
    return plan;
  }

  // Sparse DG Wall transitions recorded from loc_744E4 and its wall and
  // shade writers. Each footprint has structure, object and shade triples
  // measured relative to the brush cell. Selectors match the occupied
  // neighbor positions in reading order and filter their structure IDs.
  const nativeWallFootprints = [
    [[0, 0, 74, 1, 0, 75], [0, -1, 67, 1, -1, 68], [2, 0, 75, 0, 1, 74, 1, 1, 72, 2, 1, 73]],
    [[-1, -1, 56, 0, -1, 73, 0, 0, 76], [-1, -2, 65, 0, -2, 66], [1, -1, 75, -1, 0, 72, 0, 0, 73, 1, 0, 70, 0, 1, 74, 1, 1, 73]],
    [[-1, -1, 78, -1, 0, 74, 0, 0, 75], [0, -1, 68], [0, -1, 70, 1, 0, 75, -1, 1, 74, 0, 1, 72, 1, 1, 73]],
    [[0, -1, 57, 0, 0, 76], [], [1, -1, 70, 1, 0, 70, 0, 1, 74, 1, 1, 73]],
    [[0, -1, 55, 1, -1, 56, 0, 0, 76], [0, -2, 64, 1, -2, 65], [1, 0, 71, 0, 1, 74, 1, 1, 73]],
    [[1, -1, 72, 0, 0, 74, 1, 0, 70], [0, -1, 67], [2, -1, 70, 2, 0, 70, 0, 1, 74, 1, 1, 72, 2, 1, 73]],
    [[-1, 0, 56, 0, 0, 75], [-1, -1, 65, 0, -1, 68], [1, 0, 75, -1, 1, 72, 0, 1, 72, 1, 1, 73]],
    [[0, 0, 74, 1, 0, 56], [0, -1, 67, 1, -1, 65], [0, 1, 74, 1, 1, 72]],
    [[-1, 0, 55, 0, 0, 75, -1, 1, 78], [-1, -1, 64, 0, -1, 68], [1, 0, 75, 0, 1, 71, 1, 1, 73]],
    [[-1, 0, 71, 0, 0, 75, -1, 1, 70], [-1, -1, 64, 0, -1, 68], [1, 0, 75, 0, 1, 71, 1, 1, 73, -1, 2, 72, 0, 2, 73]],
    [[0, 0, 73, 0, 1, 57], [0, -1, 66], [1, 0, 75, 1, 1, 70]],
    [[0, 0, 74, 1, 0, 73, 1, 1, 57], [0, -1, 67, 1, -1, 66], [2, 0, 75, 0, 1, 74, 2, 1, 70]],
    [[0, 0, 80, 0, 1, 74, 1, 1, 56], [0, -1, 66, 0, 0, 67, 1, 0, 65], [1, 0, 75, 0, 2, 74, 1, 2, 72]],
    [[0, 0, 74, 1, 0, 73, 1, 1, 78], [0, -1, 67, 1, -1, 66], [2, 0, 75, 0, 1, 74, 2, 1, 70]],
    [[0, -1, 73, 0, 0, 76], [0, -2, 66], [1, -1, 75, 1, 0, 70, 0, 1, 74, 1, 1, 73]],
    [[0, -1, 57, 0, 0, 76], [], [1, -1, 70, 0, 0, 73, 1, 0, 70, 0, 1, 74, 1, 1, 73]],
    [[0, -1, 73, 0, 0, 76], [0, -2, 66], [1, -1, 75, 0, 0, 73, 1, 0, 70, 0, 1, 74, 1, 1, 73]],
    [[-1, -1, 56, 0, -1, 55, 1, -1, 56, 0, 0, 76], [-1, -2, 65, 0, -2, 64, 1, -2, 65], [-1, 0, 72, 0, 0, 73, 1, 0, 71, 0, 1, 74, 1, 1, 73]],
    [[-1, 0, 74, 0, 0, 75], [-1, -1, 67, 0, -1, 68], [1, 0, 75, -1, 1, 74, 0, 1, 72, 1, 1, 73]],
    [[-1, -1, 72, -1, 0, 56, 0, 0, 75], [-1, -1, 65, 0, -1, 68], [0, -1, 70, 1, 0, 75, -1, 1, 72, 0, 1, 72, 1, 1, 73]],
    [[-1, -1, 78, -1, 0, 74, 0, 0, 75], [-1, -1, 67, 0, -1, 68], [0, -1, 70, 0, 0, 70, 1, 0, 75, -1, 1, 74, 0, 1, 72, 1, 1, 73]],
    [[-1, -1, 80, -1, 0, 56, 0, 0, 75], [-1, -2, 66, -1, -1, 65, 0, -1, 68], [0, -1, 75, 1, 0, 75, -1, 1, 72, 0, 1, 72, 1, 1, 73]],
    [[-1, -1, 80, -1, 0, 74, 0, 0, 75], [-1, -2, 66, -1, -1, 67, 0, -1, 68], [0, -1, 75, 1, 0, 75, -1, 1, 74, 0, 1, 72, 1, 1, 73]],
    [[-1, -1, 56, 0, -1, 80, 0, 0, 74, 1, 0, 56], [-1, -2, 65, 0, -2, 66, 0, -1, 67, 1, -1, 65], [1, -1, 75, -1, 0, 72, 0, 0, 73, 0, 1, 74, 1, 1, 72]],
    [[-1, -1, 78, -1, 0, 74, 0, 0, 56, 1, 0, 56], [-1, -1, 67, 0, -1, 65, 1, -1, 65], [0, -1, 70, -1, 1, 74, 0, 1, 72, 1, 1, 72]],
    [[-1, -1, 56, 0, -1, 73, 0, 0, 57], [-1, -2, 65, 0, -2, 66], [1, -1, 75, -1, 0, 72, 1, 0, 70]],
    [[-1, -1, 56, 0, -1, 73, 0, 0, 57, 0, 1, 57], [-1, -2, 65, 0, -2, 66], [1, -1, 75, -1, 0, 72, 1, 0, 70, 1, 1, 70]],
    [[-1, -1, 56, 0, -1, 73, 0, 0, 57, 0, 1, 72], [-1, -2, 65, 0, -2, 66], [1, -1, 75, -1, 0, 72, 1, 0, 70, 1, 1, 70]],
    [[0, 0, 73], [0, -1, 66], [1, 0, 75]],
    [[0, 0, 73, 0, 1, 78], [0, -1, 66, 0, 1, 67], [1, 0, 75, 1, 1, 70]],
    [[0, -1, 55, 0, 0, 76], [0, -2, 64], [1, 0, 71, 0, 1, 74, 1, 1, 73]],
    [[0, -1, 72, -1, 0, 56, 0, 0, 70], [-1, -1, 65], [1, -1, 70, 1, 0, 70, -1, 1, 72, 0, 1, 72, 1, 1, 73]],
    [[0, -1, 78, 0, 0, 74, 1, 0, 56], [0, -1, 67, 1, -1, 65], [1, -1, 70, 0, 1, 74, 1, 1, 72]],
    [[0, -1, 57, 0, 0, 76], [], [1, -1, 70, 1, 0, 70, 0, 1, 70, 1, 1, 73]],
    [[0, -1, 57, 0, 0, 72, -1, 1, 55, 0, 1, 70], [-1, 0, 64], [1, -1, 70, 1, 0, 70, 1, 1, 70, 0, 2, 71, 1, 2, 73]],
    [[0, -1, 57, 0, 0, 72, -1, 1, 56, 0, 1, 70], [-1, 0, 65], [1, -1, 70, 1, 0, 70, 1, 1, 70, -1, 2, 72, 0, 2, 72, 1, 2, 73]],
    [[0, -1, 57, 0, 0, 57, 0, 1, 57], [], [1, -1, 70, 1, 0, 70, 1, 1, 70]],
    [[-1, 0, 56, 0, 0, 75], [-1, -1, 65, 0, -1, 68], [1, 0, 72, -1, 1, 72, 0, 1, 72, 1, 1, 73]],
    [[1, -1, 71, 0, 0, 74, 1, 0, 70], [1, -2, 64, 0, -1, 67], [2, 0, 71, 0, 1, 74, 1, 1, 72, 2, 1, 73]],
    [[0, 0, 74, 1, 0, 70], [0, -1, 67], [2, 0, 70, 0, 1, 74, 1, 1, 72, 2, 1, 73]],
    [[0, 0, 74, 1, 0, 70], [1, -2, 64, 0, -1, 67], [2, 0, 71, 0, 1, 74, 1, 1, 72, 2, 1, 73]],
    [[1, -1, 80, 0, 0, 74, 1, 0, 70], [1, -2, 66, 0, -1, 67], [2, -1, 75, 2, 0, 70, 0, 1, 74, 1, 1, 72, 2, 1, 73]],
    [[0, -1, 55, 1, -1, 56, 0, 0, 57, 0, 1, 57], [0, -2, 64, 1, -2, 65], [1, 0, 71, 1, 1, 70]],
    [[1, -1, 72, 0, 0, 55, 1, 0, 70, 0, 1, 56], [0, -1, 64, 0, 0, 65], [2, -1, 70, 2, 0, 70, 1, 1, 71, 2, 1, 73, 0, 2, 72]],
    [[-1, 0, 56, 0, 0, 56, 1, 0, 56], [-1, -1, 65, 0, -1, 65, 1, -1, 65], [-1, 1, 72, 0, 1, 72, 1, 1, 72]],
    [[-1, 0, 55, 0, 0, 75], [-1, -1, 64, 0, -1, 68], [1, 0, 75, 0, 1, 71, 1, 1, 73]],
    [[-1, 0, 71, 0, 0, 75], [-1, -1, 64, 0, -1, 68], [1, 0, 75, 0, 1, 71, 1, 1, 73]],
    [[-1, 0, 56, 0, 0, 73, 0, 1, 57], [-1, -1, 65, 0, -1, 66], [1, 0, 75, -1, 1, 72, 1, 1, 70]],
    [[-1, 0, 56, 0, 0, 73], [-1, -1, 65, 0, -1, 66], [1, 0, 75, -1, 1, 72]],
    [[-1, 0, 56, 0, 0, 56, 1, 0, 73, 1, 1, 57], [-1, -1, 65, 0, -1, 65, 1, -1, 66], [2, 0, 75, -1, 1, 72, 0, 1, 72, 2, 1, 70]],
    [[-1, 0, 56, 0, 0, 56, 1, 0, 73, 1, 1, 78], [-1, -1, 65, 0, -1, 65, 1, -1, 66, 1, 1, 67], [2, 0, 75, -1, 1, 72, 0, 1, 72, 2, 1, 70]],
    [[0, 0, 74, 1, 0, 56], [0, -1, 67, 1, -1, 65], [0, 1, 70, 1, 1, 72]],
    [[-1, 0, 55, 0, 0, 56, 1, 0, 56, -1, 1, 57], [-1, -1, 64, 0, -1, 65, 1, -1, 65], [0, 1, 71, 1, 1, 72]],
    [[-1, 0, 55, 0, 0, 56, 1, 0, 56, -1, 1, 78], [-1, -1, 64, 0, -1, 65, 1, -1, 65, -1, 1, 67], [0, 1, 71, 1, 1, 72]],
    [[0, 0, 55, 1, 0, 56], [0, -1, 64, 1, -1, 65], [1, 1, 71]],
    [[0, 0, 55, 1, 0, 56, 0, 1, 57], [0, -1, 64, 1, -1, 65], [1, 1, 71]],
    [[0, 0, 55, 1, 0, 56, 0, 1, 72], [0, -1, 64, 1, -1, 65], [1, 1, 71]],
    [[0, 0, 74], [0, -1, 67], [0, 1, 74]],
    [[0, 0, 74], [0, -1, 67], [0, 1, 74, 1, 1, 73]],
    [[0, 0, 80, 0, 1, 70], [0, -1, 66], [1, 0, 75, 1, 1, 70, 0, 2, 71, 1, 2, 73]],
    [[0, 0, 80, 0, 1, 70], [0, -1, 66], [1, 0, 75, 1, 1, 70, 0, 2, 72, 1, 2, 73]],
    [[0, 0, 80], [0, -1, 66], [1, 0, 75]],
  ];
  const nativeWallTransitions = {
    empty: [
      [null, null, 0],
    ],
    NW: [
      [[75, 106], null, 1],
      [[76, 107], null, 2],
    ],
    N: [
      [[76, 107], null, 3],
    ],
    NE: [
      [[74, 105], null, 4],
      [[76, 107], null, 5],
    ],
    W: [
      [[75, 106], null, 6],
    ],
    E: [
      [[74, 105], null, 7],
    ],
    SW: [
      [[73, 80, 104, 110, 111], null, 8],
      [[75, 106], null, 9],
    ],
    S: [
      [[73, 80, 104, 110, 111], null, 10],
    ],
    SE: [
      [[73, 104], null, 11],
      [[74, 105], null, 12],
      [[80, 110, 111], null, 13],
    ],
    NW_N: [
      [[55, 57, 70, 71, 72, 73, 75, 76, 78, 80, 82, 83, 86, 88, 101, 102, 103, 104, 106, 107, 109, 110, 111, 113, 114], [70, 101], 3],
      [[55, 57, 70, 71, 72, 73, 75, 76, 78, 80, 82, 83, 86, 88, 101, 102, 103, 104, 106, 107, 109, 110, 111, 113, 114], [75, 106], 14],
      [[56, 74, 87, 105], [70, 101], 15],
      [[56, 74, 87, 105], [75, 106], 16],
    ],
    NW_NE: [
      [[75, 106], [74, 105], 17],
    ],
    NW_W: [
      [[55, 56, 70, 71, 72, 74, 75, 76, 78, 80, 82, 83, 86, 87, 101, 102, 103, 105, 106, 107, 109, 110, 111, 113, 114], [70, 101], 6],
      [[55, 56, 70, 71, 72, 74, 75, 76, 78, 80, 82, 83, 86, 87, 101, 102, 103, 105, 106, 107, 109, 110, 111, 113, 114], [76, 107], 18],
      [[57, 88], [70, 101], 19],
      [[57, 88], [76, 107], 20],
      [[73, 104], [70, 101], 21],
      [[73, 104], [76, 107], 22],
    ],
    NW_E: [
      [[70, 101], [74, 105], 7],
      [[75, 106], [74, 105], 23],
      [[76, 107], [74, 105], 24],
    ],
    NW_S: [
      [[75, 106], [55, 56, 57, 70, 71, 72, 74, 75, 76, 78, 82, 83, 86, 87, 88, 101, 102, 103, 105, 106, 107, 109, 113, 114], 25],
      [[75, 106], [73, 104], 26],
      [[75, 106], [80, 110, 111], 27],
      [[76, 107], [55, 56, 57, 70, 71, 72, 74, 75, 76, 78, 82, 83, 86, 87, 88, 101, 102, 103, 105, 106, 107, 109, 113, 114], 28],
      [[76, 107], [73, 104], 10],
      [[76, 107], [80, 110, 111], 29],
    ],
    N_NE: [
      [[74, 105], null, 30],
    ],
    N_W: [
      [[76, 107], [75, 106], 31],
    ],
    N_E: [
      [[76, 107], [74, 105], 32],
    ],
    N_SW: [
      [[76, 107], [55, 56, 71, 74, 80, 82, 83, 86, 87, 88, 101, 102, 103, 105, 107, 109, 110, 111, 113, 114], 3],
      [[76, 107], [57, 70, 72, 76, 78], 33],
      [[76, 107], [73, 104], 34],
      [[76, 107], [75, 106], 35],
    ],
    N_S: [
      [[76, 107], [73, 80, 104, 110, 111], 36],
    ],
    N_SE: [
      [[76, 107], null, 3],
    ],
    NE_W: [
      [[55, 57, 71, 72, 73, 74, 76, 78, 80, 82, 83, 86, 87, 88, 101, 102, 103, 104, 105, 106, 107, 109, 110, 111, 113, 114], [75, 106], 6],
      [[56, 70, 75], [75, 106], 37],
    ],
    NE_E: [
      [null, [74, 105], 7],
      [[55, 86], [76, 107], 38],
      [[56, 70, 72, 74, 75, 76, 78, 80, 82, 83, 87, 101, 102, 103, 105, 106, 107, 109, 110, 111, 113, 114], [76, 107], 39],
      [[57, 88], [76, 107], 5],
      [[71], [76, 107], 40],
      [[73, 104], [76, 107], 41],
    ],
    NE_S: [
      [[74, 105], [73, 104], 42],
      [[76, 107], [73, 104], 43],
    ],
    W_E: [
      [[75, 106], [74, 105], 44],
    ],
    W_SW: [
      [[73, 104], [55, 56, 57, 71, 72, 73, 74, 75, 76, 78, 80, 82, 83, 86, 87, 88, 102, 103, 104, 105, 106, 107, 109, 110, 111, 113, 114], 45],
      [[73, 80, 104, 110, 111], [70, 101], 46],
    ],
    W_S: [
      [[75, 106], [73, 104], 47],
      [[75, 106], [80, 110, 111], 48],
    ],
    W_SE: [
      [[75, 106], [73, 104], 49],
      [[75, 106], [80, 110, 111], 50],
    ],
    E_SW: [
      [[74, 105], [55, 56, 71, 74, 75, 82, 83, 86, 87, 88, 101, 102, 103, 105, 106, 107, 109, 110, 113, 114], 7],
      [[74, 105], [57, 70, 72, 76, 78], 51],
      [[74, 105], [73, 104], 52],
      [[74, 105], [80, 111], 53],
    ],
    E_S: [
      [[74, 105], [55, 56, 57, 70, 71, 72, 74, 75, 76, 78, 82, 83, 86, 87, 88, 101, 102, 103, 105, 106, 107, 109, 113, 114], 54],
      [[74, 105], [73, 104], 55],
      [[74, 105], [80, 110, 111], 56],
    ],
    E_SE: [
      [[55, 73, 80, 86, 104, 110, 111], [55, 56, 57, 70, 71, 72, 73, 75, 78, 80, 82, 83, 86, 87, 88, 101, 102, 103, 104, 106, 109, 110, 111, 113, 114], 57],
      [[55, 73, 80, 86, 104, 110, 111], [74, 76, 105, 107], 58],
    ],
    SW_S: [
      [null, [73, 104], 10],
      [[55, 71], [75, 106], 59],
      [null, [80, 110, 111], 29],
      [[56, 57, 70, 72, 73, 74, 75, 76, 78, 80, 82, 83, 86, 87, 88, 101, 102, 103, 104, 105, 106, 107, 109, 110, 111, 113, 114], [75, 106], 60],
    ],
    S_SE: [
      [[55, 71, 74, 86, 102, 105], null, 61],
    ],
  };

  const api = Object.freeze({ planBuilding, planRoomRemoval, planWall, roofFamilies });
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else window.JAMapGenerator = api;
})();
