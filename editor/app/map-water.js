(() => {
  'use strict';

  const north = 1, east = 2, south = 4, west = 8;
  // Loc_720B4 builds eight neighbor bits. Loc_10A7EC uses the four cardinal
  // bits for water; the separate second pass repairs the neighboring banks.
  const bank = [112, 109, 113, 110, 115, 123, 116, 117, 111, 108, 122, 121, 114, 120, 119, 118];
  const edgeDirections = [
    {
      dx: 1, dy: 0, mask: east, flat: 8, matchingStart: 5, otherStart: 6,
      matching: [6, 0, 0, 0, 0, 0, 12, 0, 0, 0, 14, 13, 20, 7, 10],
      other: [5, 18, 0, 8, 19, 0, 11, 16, 15, 0, 0, 0, 0, 0, 17, 8, 8, 8],
    },
    {
      dx: -1, dy: 0, mask: west, flat: 10, matchingStart: 7, otherStart: 5,
      matching: [6, 0, 0, 0, 0, 0, 12, 20, 17, 11, 0, 5, 8],
      other: [18, 7, 0, 19, 10, 0, 16, 13, 0, 0, 0, 0, 15, 0, 0, 14, 10, 10, 10],
    },
    {
      dx: 0, dy: -1, mask: north, flat: 12, matchingStart: 11, otherStart: 5,
      matching: [8, 0, 10, 7, 18, 19, 5, 0, 0, 6],
      other: [17, 20, 14, 11, 12, 13, 0, 0, 0, 0, 0, 0, 0, 15, 16, 0, 12, 12, 12],
    },
    {
      dx: 0, dy: 1, mask: south, flat: 6, matchingStart: 5, otherStart: 8,
      matching: [8, 0, 10, 0, 0, 0, 0, 0, 0, 13, 16, 0, 11, 19, 0, 12],
      other: [5, 6, 7, 17, 20, 14, 0, 0, 15, 0, 0, 18, 0, 6, 6, 6],
    },
  ];
  // Loc_71868 normalizes cosmetic and depth variants into the working grid.
  const variantOffset = [
    16, 15, 12, 11, 4, 4, 4, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23,
    23, 23, 23, 23, 23, 23, 39, 38, 35, 34, 27, 27, 27, 30, 30, 30,
  ];
  const typeLimits = [0, 4, 23, 31, 50, 69, 88, 107, 130, 156];
  const typeBase = [-1, -1, 0, -1, 27, 46, 65, 84, 103, 126];
  const waterBase = typeBase[8];
  const depthBase = Object.freeze({ shallow: 128, medium: 151, deep: 154 });

  function editorGroundType(tile) {
    // The editor groups these three dark interiors with shallow water.
    if (tile >= 151 && tile <= 153) return 8;
    const type = typeLimits.findIndex(limit => tile <= limit);
    return Math.max(type, 0);
  }

  function variantOf(tile) {
    return variantOffset[tile - 124] || 0;
  }

  function waterTile(landMask, depth, variant = 0) {
    const tile = bank[landMask & 15];
    if (tile === 112) {
      const choice = Number.isInteger(variant) ? ((variant % 3) + 3) % 3 : 0;
      return (depth === 'deep' ? 154 : 151) + choice;
    }
    return tile + (depth === 'deep' ? 23 : 0);
  }

  function paintWater({ width, height, points, shore, depth, read, write, random = Math.random, smooth = true }) {
    const count = width * height;
    const raw = new Uint8Array(count);
    const working = new Uint8Array(count);
    const offsets = new Uint8Array(count);
    const changed = new Set();
    const waves = shore === undefined ? depth === 'deep' : shore === 'waves';
    const rand = n => Math.floor(random() * n);

    function normalize(index) {
      const tile = raw[index];
      const offset = variantOf(tile);
      working[index] = tile - offset;
      offsets[index] = offset;
    }

    for (let i = 0; i < count; i++) {
      raw[i] = read(i % width, Math.floor(i / width));
      normalize(i);
    }

    function set(index, tile, darken) {
      raw[index] = darken && tile < 124 ? tile + 23 : tile;
      normalize(index);
      changed.add(index);
    }

    function neighbors(x, y) {
      return edgeDirections.map(direction => {
        const nx = x + direction.dx, ny = y + direction.dy;
        return nx < 0 || ny < 0 || nx >= width || ny >= height ? -1 : ny * width + nx;
      });
    }

    const brushPoints = typeof points === 'function' ? points((x, y) => raw[y * width + x]) : points;
    for (const { x, y } of brushPoints) {
      if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= width || y >= height) continue;
      const index = y * width + x;
      if (!smooth) {
        set(index, (waves ? 154 : 128) + rand(3), false);
        continue;
      }

      const sides = neighbors(x, y);
      let landMask = 0;
      for (let side = 0; side < sides.length; side++) {
        const adjacent = sides[side];
        if (adjacent >= 0 && editorGroundType(working[adjacent]) !== 8) landMask |= edgeDirections[side].mask;
      }
      set(index, bank[landMask], waves);

      // Loc_7116C–loc_7166C rewrite E, W, N, S in that order. When two
      // compatible banks meet, a full-water placeholder is installed first.
      for (let side = 0; side < sides.length; side++) {
        const adjacent = sides[side];
        if (adjacent < 0) continue;
        const direction = edgeDirections[side];
        const neighborClass = editorGroundType(working[adjacent]);
        const neighborBase = typeBase[neighborClass];
        const matching = neighborClass === 8 || neighborBase === -1;
        if (matching) {
          const relative = working[adjacent] - waterBase;
          if (relative === direction.flat) {
            rand(4); // DG consumes one draw before replacing the temporary variant with 112.
            set(adjacent, 112, waves);
          } else {
            const correction = direction.matching[relative - direction.matchingStart];
            if (correction) set(adjacent, waterBase + correction, waves);
          }
        } else {
          const relative = working[adjacent] - neighborBase;
          const correction = direction.other[relative - direction.otherStart];
          if (correction) set(adjacent, neighborBase + correction, false);
        }
      }

      // Loc_71FB4 visits the nine linear offsets in raster order. Loc_72000
      // replaces the center/neighbor placeholders with the original variants.
      for (let dy = -1; dy <= 1; dy++) {
        for (let dx = -1; dx <= 1; dx++) {
          const nearby = index + dy * width + dx;
          if (nearby < 0 || nearby >= count) continue;
          const tile = raw[nearby];
          if (tile === 112 || tile === 135) {
            set(nearby, (tile === 112 ? 151 : 154) + rand(3), waves);
          } else if (editorGroundType(tile) !== 8) {
            const withDepth = working[nearby] + offsets[nearby];
            if (tile !== withDepth) set(nearby, withDepth, false);
          }
        }
      }
    }

    for (const i of changed) {
      const x = i % width, y = Math.floor(i / width);
      if (read(x, y) !== raw[i]) write(x, y, raw[i]);
    }
  }

  function paintDepth({ width, height, points, depth, read, write, random = Math.random }) {
    const base = depthBase[depth];
    if (base === undefined) return;
    for (const { x, y } of points) {
      if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= width || y >= height) continue;
      const tile = read(x, y);
      if (editorGroundType(tile) < 8) continue;
      const variant = Math.floor(random() * 3);
      // Loc_7315C only changes normalized interiors. Banks retain their shape.
      const normalized = tile - variantOf(tile);
      if (normalized === 112 || (normalized >= 124 && normalized <= 126)) write(x, y, base + variant);
    }
  }

  function* floodWaterSpans({ width, height, x, y, read, clearFloorRoof }) {
    const within = (px, py) => px >= 0 && py >= 0 && px < width && py < height;
    if (!Number.isInteger(x) || !Number.isInteger(y) || !within(x, y)) return;
    const startType = editorGroundType(read(x, y));
    if (!startType) return;

    const visited = new Uint8Array(width * height);
    const pending = [{ x, y }];
    function matches(px, py) {
      return within(px, py) && !visited[py * width + px] && editorGroundType(read(px, py)) === startType;
    }

    // Loc_71C68 paints a complete span left to right, then checks the spans
    // above and below against the ground as it exists after those changes.
    while (pending.length) {
      const seed = pending.pop();
      if (!matches(seed.x, seed.y)) continue;
      let left = seed.x, right = seed.x;
      while (matches(left - 1, seed.y)) left--;
      while (matches(right + 1, seed.y)) right++;
      for (let px = left; px <= right; px++) {
        visited[seed.y * width + px] = 1;
        if (clearFloorRoof && px > 0 && seed.y > 0 && editorGroundType(read(px, seed.y)) === 3) {
          clearFloorRoof(px - 1, seed.y - 1);
        }
        yield { x: px, y: seed.y };
      }
      for (const py of [seed.y + 1, seed.y - 1]) {
        for (let px = right; px >= left; px--) {
          if (matches(px, py)) pending.push({ x: px, y: py });
        }
      }
    }
  }

  function floodWater({ width, height, x, y, shore: selectedShore, read, write, random = Math.random,
    smooth = true, hasStructure, clearFloorRoof }) {
    if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= width || y >= height ||
        hasStructure?.(x, y)) return;

    const shore = selectedShore === 'waves' ? 'waves' : 'plain';
    const ground = read(x, y);
    // Loc_71998 stages a plain fill on a shallow interior through waves first.
    // The interactive fill normally does nothing on its destination class.
    const stages = shore === 'plain' && ground >= 128 && ground <= 130 ? ['waves', 'plain'] : [shore];
    const changes = new Map();
    const roofs = new Set();
    const stagedGround = (px, py) => changes.get(py * width + px) ?? read(px, py);
    const rememberRoof = clearFloorRoof && ((px, py) => roofs.add(py * width + px));

    for (const stage of stages) {
      const startType = editorGroundType(stagedGround(x, y));
      if (!startType || startType === (stage === 'waves' ? 9 : 8)) continue;
      paintWater({ width, height, shore: stage, read: stagedGround, random, smooth,
        write: (px, py, value) => changes.set(py * width + px, value),
        points: currentGround => floodWaterSpans({ width, height, x, y, read: currentGround,
          clearFloorRoof: rememberRoof }),
      });
    }

    for (const [index, value] of changes) {
      const px = index % width, py = Math.floor(index / width);
      if (read(px, py) !== value) write(px, py, value);
    }
    for (const index of roofs) clearFloorRoof(index % width, Math.floor(index / width));
  }

  const api = { waterTile, paintWater, paintDepth, floodWater };
  if (typeof module === 'object') module.exports = api;
  else window.JAMapWater = api;
})();
