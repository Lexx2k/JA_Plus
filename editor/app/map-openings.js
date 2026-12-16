(() => {
  'use strict';

  // Doors are anchored at the half the engine interacts with. The paired frame
  // occupies the cell to its left or above. Stock closed variants are accepted
  // when identifying a door; new doors use the prevailing stock variant.
  const doors = {
    north: { dx: -1, dy: 0, closed: [91, 93], alternate: 92, open: [89, 90] },
    east: { dx: 0, dy: -1, closed: [68, 67], alternate: 69, open: [66, 65], openFrameObject: 69 },
    south: { dx: -1, dy: 0, closed: [60, 62], alternate: 61, open: [58, 59] },
    west: { dx: 0, dy: -1, closed: [99, 98], alternate: 100, open: [97, 96], openFrameObject: 78 },
  };

  // Native vertical windows have a separate upper frame. The lower tile is the
  // one with the window-specific directional classification.
  const windows = {
    north: { dx: 0, dy: 0, ids: [129] },
    east: { dx: 0, dy: -1, ids: [115, 128] },
    south: { dx: 0, dy: 0, ids: [127] },
    west: { dx: 0, dy: -1, ids: [116, 130] },
  };

  const sides = ['north', 'east', 'south', 'west'];
  const straight = { north: 87, east: 57, south: 56, west: 88 };
  const inside = (x, y, width, height) =>
    Number.isInteger(x) && Number.isInteger(y) && x >= 0 && y >= 0 && x < width && y < height;

  function featureCells(kind, side, x, y, state = 'closed', width = 56, height = 56) {
    if (!sides.includes(side) || !inside(x, y, width, height)) return null;
    const door = kind === 'door';
    if ((!door && kind !== 'window') || (door && state !== 'open' && state !== 'closed')) return null;
    const definition = door ? doors[side] : windows[side];
    const ids = door ? definition[state] : definition.ids;
    const anchor = { x, y, structure: ids[ids.length - 1] };
    if (ids.length === 1) return [anchor];

    const frameX = x + definition.dx, frameY = y + definition.dy;
    if (!inside(frameX, frameY, width, height)) return null;
    const frame = { x: frameX, y: frameY, structure: ids[0] };
    if (door && definition.openFrameObject !== undefined) {
      // Opening adds trim to the upper half, and closing clears it.
      frame.object = state === 'open' ? definition.openFrameObject : 0;
    }
    return [frame, anchor];
  }

  function findFeature(x, y, readStructure, width = 56, height = 56) {
    if (!inside(x, y, width, height)) return null;
    for (const kind of ['door', 'window']) {
      const definitions = kind === 'door' ? doors : windows;
      const states = kind === 'door' ? ['closed', 'open'] : ['closed'];
      for (const side of sides) {
        const definition = definitions[side];
        for (const state of states) {
          const offsets = definition.dx || definition.dy ? [[0, 0], [definition.dx, definition.dy]] : [[0, 0]];
          for (const [dx, dy] of offsets) {
            const anchorX = x - dx, anchorY = y - dy;
            const cells = featureCells(kind, side, anchorX, anchorY, state, width, height);
            if (!cells) continue;
            const matches = cells.every((cell, i) => {
              const id = readStructure(cell.x, cell.y);
              return id === cell.structure || (state === 'closed' && i === cells.length - 1 && definition.alternate !== undefined && id === definition.alternate);
            });
            if (matches) return { kind, side, state, x: anchorX, y: anchorY, cells };
          }
        }
      }
    }
    return null;
  }

  // Keep the hinge at its original cell. The lock table is keyed by that
  // position, and the two closed variants have distinct matching faces.
  function faceFeature(feature, facing, readStructure, width, height) {
    const { kind, side, x, y, state } = feature;
    const cells = featureCells(kind, facing, x, y, state, width, height);
    if (kind === 'door' && state === 'closed' && readStructure(x, y) === doors[side].alternate) {
      cells.at(-1).structure = doors[facing].alternate;
    }
    return cells;
  }

  function plan({ x, y, width = 56, height = 56, kind, open = false, remove = false, read }) {
    const failure = error => ({ cells: [], error });
    if (!Number.isInteger(width) || !Number.isInteger(height) || !inside(x, y, width, height) ||
        typeof read !== 'function' || (kind !== 'door' && kind !== 'window')) {
      return failure('Select a wall cell inside the map.');
    }

    const readStructure = (column, row) => {
      const value = read(column, row);
      return typeof value === 'number' ? value : value?.structure;
    };
    const previous = findFeature(x, y, readStructure, width, height);
    if (remove) {
      if (previous?.kind !== kind) return { cells: [] };
      // DG loc_7D2B0 restores the straight wall of the opening's own face.
      // The JA1 open vertical door also has trim on the upper frame.
      const cells = previous.cells.map(({ x, y, object }) => {
        const cell = { x, y, structure: straight[previous.side] };
        if (object && read(x, y)?.object === object) cell.object = 0;
        return cell;
      });
      return kind === 'door' ? { cells, hinge: { x: previous.x, y: previous.y } } : { cells };
    }
    const side = previous?.side || sides.find(direction => straight[direction] === readStructure(x, y));
    if (!side) return failure('Select a straight wall or an existing door or window.');

    const definition = kind === 'door' ? doors[side] : windows[side];
    const state = kind === 'door' && open ? 'open' : 'closed';
    const candidates = previous ? [[previous.x, previous.y]] : [[x, y]];
    if (!previous && (definition.dx || definition.dy)) candidates.push([x - definition.dx, y - definition.dy]);
    const sameTile = (a, b) => a.x === b.x && a.y === b.y;
    const previouslyOccupied = cell => previous?.cells.some(old => sameTile(old, cell));
    let trimConflicts = false;
    for (const [anchorX, anchorY] of candidates) {
      const cells = featureCells(kind, side, anchorX, anchorY, state, width, height);
      if (!cells || cells.some(cell => !previouslyOccupied(cell) && readStructure(cell.x, cell.y) !== straight[side])) {
        continue;
      }

      const previousTrim = previous?.kind === 'door' && previous.state === 'open' &&
        doors[side].openFrameObject !== undefined ? previous.cells[0] : null;
      const newFrame = cells[0];
      if (Object.hasOwn(newFrame, 'object')) {
        const existingObject = read(newFrame.x, newFrame.y)?.object;
        const oldTrim = previousTrim && sameTile(previousTrim, newFrame) &&
          (existingObject === previousTrim.object || existingObject == null);
        if (newFrame.object && existingObject && !oldTrim) {
          trimConflicts = true;
          continue;
        }
        if (!newFrame.object && !oldTrim) delete newFrame.object;
      }

      if (previous) {
        for (const old of previous.cells) {
          const replacement = cells.find(cell => sameTile(old, cell));
          if (!replacement) cells.push({ x: old.x, y: old.y, structure: straight[side] });
          else if (previous.kind === kind && previous.state === state) {
            replacement.structure = readStructure(old.x, old.y);
          }
        }
        if (previousTrim && kind === 'window') {
          const tile = cells.find(cell => sameTile(cell, previousTrim));
          const existingObject = read(tile.x, tile.y)?.object;
          if (existingObject === previousTrim.object || existingObject == null) tile.object = 0;
        }
      }

      return kind === 'door' ? { cells, hinge: { x: anchorX, y: anchorY } } : { cells };
    }

    return failure(trimConflicts ? 'The upper door frame contains another object.'
      : 'The opening needs two adjacent cells of the same straight wall.');
  }

  function lockedDoors(model) {
    const { width, height, stride, cells } = model;
    const readStructure = (x, y) => cells[(y * width + x) * stride + 1];
    return Object.entries(model.doorLocks ?? {}).flatMap(([cell, code]) => {
      const index = Number(cell);
      if (!Number.isInteger(index) || index < 0 || index >= width * height || code <= 0) return [];
      const x = index % width, y = Math.floor(index / width);
      const door = findFeature(x, y, readStructure, width, height);
      if (door?.kind !== 'door' || door.state !== 'closed') return [];
      const horizontal = door.side === 'north' || door.side === 'south';
      return [{ index, code, type: code > 100 ? 'padlock' : 'key', dx: horizontal ? -4 : 4, dy: -12 }];
    });
  }

  const openings = { plan, doors, windows, featureCells, findFeature, faceFeature, lockedDoors };
  if (typeof module === 'object') module.exports = openings;
  else window.JAMapOpenings = openings;
})();
