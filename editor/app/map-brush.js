(() => {
  'use strict';

  const north = 1, east = 2, south = 4, west = 8;
  const horizontal = east | west, vertical = north | south;
  const wall = {
    northWest: 86, north: 87, northEast: 73,
    west: 88, east: 57,
    westBeforeSouth: 109, eastBeforeSouth: 72,
    southWest: 74, south: 56, southEast: 70,
  };
  const floor = [24, 25, 26, 27];

  // The corner/edge mask marks land edges, while the enclosed ground remains water.
  const shallowWater = [
    [128, 129, 130], [109], [113], [110, 125],
    [115], [123], [116, 127], [117],
    [111], [108, 124], [122], [121],
    [114, 126], [120], [119], [118],
  ];
  const deepFill = [153, 154, 155, 156];
  const darkBankOffset = 23;
  const woodShade = { east: 70, southWest: 74, south: 72, southEast: 73 };

  const materials = [
    { id: 'grass', label: 'Grass', group: 'Ground', layer: 0, value: 1, variants: [1, 2, 3, 4] },
    { id: 'bare-ground', label: 'Bare ground', group: 'Ground', layer: 0, value: 20, variants: [20, 21, 22, 23] },
    { id: 'floor', label: 'Building floor', group: 'Ground', layer: 0, value: 24, variants: floor },
    { id: 'vegetation-ground', label: 'Vegetated ground', group: 'Ground', layer: 0, value: 32, variants: [32, 33, 34, 35] },
    { id: 'bush', label: 'Bush', group: 'Vegetation', layer: 1, value: 39, variants: [39, 40, 41] },
    { id: 'tree', label: 'Tree', group: 'Vegetation', layer: 1, value: 42, variants: [42, 43, 44, 45, 46, 47, 48, 49, 50, 51] },
    { id: 'sap-tree', label: 'Sap tree', group: 'Vegetation', layer: 1, value: 54, variants: [54] },
  ];
  const presets = [
    ...materials,
    ...['north', 'east', 'south', 'west'].map(edge => ({
      id: 'wall-' + edge, label: edge[0].toUpperCase() + edge.slice(1) + ' wall',
      group: 'Wall', layer: 1, value: wall[edge],
    })),
    { id: 'water-shallow', label: 'Shallow water', group: 'Water', layer: 0, value: 128 },
    { id: 'water-deep', label: 'Deep water', group: 'Water', layer: 0, value: 153 },
    { id: 'water-north', label: 'Water bank north', group: 'Water', layer: 0, value: 109 },
    { id: 'water-east', label: 'Water bank east', group: 'Water', layer: 0, value: 113 },
    { id: 'water-south', label: 'Water bank south', group: 'Water', layer: 0, value: 115 },
    { id: 'water-west', label: 'Water bank west', group: 'Water', layer: 0, value: 111 },
  ];

  function waterTile(landMask, depth, variant = 0) {
    const mask = landMask & 15;
    const original = depth === 'deep' && mask === 0 ? deepFill : shallowWater[mask];
    const index = Number.isInteger(variant) ? (variant % original.length + original.length) % original.length : 0;
    // The darker bank art still has the game's normal swimming behavior.
    return original[index] + (depth === 'deep' && mask ? darkBankOffset : 0);
  }

  function wallTile(mask, orientation, existing) {
    const connections = mask & 15;
    switch (connections) {
      case north | east: return wall.southWest;
      case north | west: return wall.southEast;
      case south | east: return wall.northWest;
      case south | west: return wall.northEast;
    }
    const wantsVertical = orientation === 'vertical' || orientation === 'west' || orientation === 'east';
    const axis = connections === vertical || connections === south || connections === north ? vertical
      : connections === horizontal || connections === east || connections === west ? horizontal
      : wantsVertical ? vertical : horizontal;
    if (axis === vertical) {
      if (orientation === 'west' || orientation === 'east') return wall[orientation];
      return existing === wall.east || existing === wall.eastBeforeSouth ? wall.east : wall.west;
    }
    if (orientation === 'north' || orientation === 'south') return wall[orientation];
    return existing === wall.north ? wall.north : wall.south;
  }

  function* rectangle(x0, y0, x1, y1) {
    if (![x0, y0, x1, y1].every(value => Number.isInteger(value) && value >= 0 && value < 56)) return;
    const left = Math.min(x0, x1), right = Math.max(x0, x1);
    const top = Math.min(y0, y1), bottom = Math.max(y0, y1);
    if (right - left < 2 || bottom - top < 2) return;
    for (let y = top; y <= bottom; y++) {
      for (let x = left; x <= right; x++) {
        let structure = 0;
        if (y === top) structure = x === left ? wall.northWest : x === right ? wall.northEast : wall.north;
        else if (y === bottom) structure = x === left ? wall.southWest : x === right ? wall.southEast : wall.south;
        else if (x === left) structure = y === bottom - 1 ? wall.westBeforeSouth : wall.west;
        else if (x === right) structure = y === bottom - 1 ? wall.eastBeforeSouth : wall.east;
        const ground = y === top || x === left ? null : floor[(x + y) % floor.length];
        yield { x, y, ground, structure };
      }
    }
  }

  const brush = { materials, presets, wall, floor, woodShade, waterTile, wallTile, rectangle };
  if (typeof module === 'object') module.exports = brush;
  else window.JAMapBrush = brush;
})();
