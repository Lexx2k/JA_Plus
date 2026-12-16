(() => {
  'use strict';

  const north = 1, east = 2, south = 4, west = 8;
  // Loc_720B4 builds eight neighbor bits. Only the four cardinal bits
  // affect loc_10A7EC. Here a set bit means the adjoining material differs.
  const edgeTile = [9, 6, 10, 7, 12, 20, 13, 14, 8, 5, 19, 18, 11, 17, 16, 15];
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
    const tile = waterBase + edgeTile[landMask & 15];
    if (tile === 112) {
      const choice = Number.isInteger(variant) ? ((variant % 3) + 3) % 3 : 0;
      return (depth === 'deep' ? 154 : 151) + choice;
    }
    return tile + (depth === 'deep' ? 23 : 0);
  }

  // DG loc_70F70 uses the same edge table for tracks, ground cover and
  // both water sets. Plain grass has four variants and no edge pieces.
  function paintTerrain({ width, height, points, tile, read, write, random = Math.random, smooth = true }) {
    const family = editorGroundType(tile);
    if (!family || family === 3) return;
    const waves = family === 9;
    const type = waves ? 8 : family;
    const base = typeBase[type];
    const shallow = tile >= 128 && tile <= 130;
    const changes = new Map();
    const within = (x, y) => x >= 0 && y >= 0 && x < width && y < height;
    const current = (x, y) => changes.get(y * width + x) ?? read(x, y);
    const rand = n => Math.floor(random() * n);
    const set = (x, y, value) => changes.set(y * width + x, value);
    const brushPoints = typeof points === 'function' ? points(current) : points;

    for (const { x, y } of brushPoints) {
      if (!Number.isInteger(x) || !Number.isInteger(y) || !within(x, y)) continue;
      if (!smooth) {
        set(x, y, type === 8 ? (waves ? 154 : 128) + rand(3) : tile);
        continue;
      }

      let mask = 0;
      const neighbors = [];
      for (const direction of edgeDirections) {
        const nx = x + direction.dx, ny = y + direction.dy;
        if (!within(nx, ny)) continue;
        const raw = current(nx, ny);
        const normalized = raw - variantOf(raw);
        const adjacent = editorGroundType(normalized);
        if (adjacent !== type) mask |= direction.mask;
        neighbors.push({ nx, ny, raw, normalized, adjacent, direction });
      }
      const center = type === 1 ? 1 + rand(4) : base + edgeTile[mask];
      set(x, y, waves ? center + 23 : center);

      // Loc_7116C–loc_7166C repair E, W, N, S. A neighbor of a different
      // material takes its own edge back, including its original shore style.
      for (const { nx, ny, raw, normalized, adjacent, direction } of neighbors) {
        const neighborBase = typeBase[adjacent];
        if (neighborBase < 0) continue;
        const relative = normalized - neighborBase;
        const same = adjacent === type;
        let correction;
        if (same && relative === direction.flat) {
          // DG draws a variant even when water then uses a temporary center.
          correction = [21, 22, 23, 9][rand(4)];
          if (type === 8) correction = 9;
        } else {
          correction = same ? direction.matching[relative - direction.matchingStart]
            : direction.other[relative - direction.otherStart];
        }
        if (correction) {
          const dark = same ? waves : editorGroundType(raw) === 9;
          set(nx, ny, neighborBase + correction + (dark ? 23 : 0));
        }
      }

      // Loc_71FB4 / loc_72000 resolve temporary full-water tiles in raster
      // order. Bound both axes so the right edge never touches the next row.
      if (type === 8) {
        for (let ny = Math.max(y - 1, 0); ny <= Math.min(y + 1, height - 1); ny++) {
          for (let nx = Math.max(x - 1, 0); nx <= Math.min(x + 1, width - 1); nx++) {
            const value = current(nx, ny);
            if (value === 112 || value === 135) {
              set(nx, ny, (value === 135 ? 154 : shallow ? 128 : 151) + rand(3));
            }
          }
        }
      }
    }

    for (const [index, value] of changes) {
      const x = index % width, y = Math.floor(index / width);
      if (read(x, y) !== value) write(x, y, value);
    }
  }

  function paintWater(options) {
    const waves = options.shore === undefined ? options.depth === 'deep' : options.shore === 'waves';
    paintTerrain({ ...options, tile: waves ? 135 : 112 });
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

  function* terrainSpans({ width, height, x, y, read, clearFloorRoof, joinWater = false }) {
    const within = (px, py) => px >= 0 && py >= 0 && px < width && py < height;
    if (!Number.isInteger(x) || !Number.isInteger(y) || !within(x, y)) return;
    const startType = editorGroundType(read(x, y));
    if (!startType) return;

    const visited = new Uint8Array(width * height);
    const pending = [{ x, y }];
    function matches(px, py) {
      if (!within(px, py) || visited[py * width + px]) return false;
      const type = editorGroundType(read(px, py));
      return type === startType || (joinWater && type >= 8 && startType >= 8);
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

  function floodTerrain({ width, height, x, y, tile, read, write, random = Math.random,
    smooth = true, hasStructure, clearFloorRoof }) {
    if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= width || y >= height ||
        hasStructure?.(x, y)) return;

    const target = editorGroundType(tile);
    if (!target || target === 3) return;
    const ground = read(x, y);
    // Both depths use the same plain banks. Switching between them only
    // needs to change the interior, even if the fill starts on a bank.
    if (target === 8 && tile >= 128 && editorGroundType(ground) === 8) {
      paintDepth({ width, height, read, write, random, depth: tile <= 130 ? 'shallow' : 'medium',
        points: terrainSpans({ width, height, x, y, read }) });
      return;
    }
    // Loc_71998 stages a plain fill on a shallow interior through waves first.
    // The interactive fill normally does nothing on its destination class.
    const stages = tile === 112 && ground >= 128 && ground <= 130 ? [135, tile] : [tile];
    const changes = new Map();
    const roofs = new Set();
    const stagedGround = (px, py) => changes.get(py * width + px) ?? read(px, py);
    const rememberRoof = clearFloorRoof && ((px, py) => roofs.add(py * width + px));

    for (const stage of stages) {
      const startType = editorGroundType(stagedGround(x, y));
      if (!startType || startType === editorGroundType(stage)) continue;
      paintTerrain({ width, height, tile: stage, read: stagedGround, random, smooth,
        write: (px, py, value) => changes.set(py * width + px, value),
        points: currentGround => terrainSpans({ width, height, x, y, read: currentGround,
          clearFloorRoof: rememberRoof, joinWater: target < 8 }),
      });
    }

    for (const [index, value] of changes) {
      const px = index % width, py = Math.floor(index / width);
      if (read(px, py) !== value) write(px, py, value);
    }
    for (const index of roofs) clearFloorRoof(index % width, Math.floor(index / width));
  }

  function floodWater(options) {
    floodTerrain({ ...options, tile: options.shore === 'waves' ? 135 : 112 });
  }

  const api = { waterTile, paintWater, paintDepth, floodWater, paintTerrain, floodTerrain, editorGroundType };
  if (typeof module === 'object') module.exports = api;
  else window.JAMapWater = api;
})();
