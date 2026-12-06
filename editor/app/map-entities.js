(() => {
  'use strict';

  function structureAt(model, index) {
    let structure = model.cells[index * model.stride + 1];
    for (const group of model.placements ?? []) {
      if (group.kind !== 'crate') continue;
      const crate = group.rows.find(row => row.index === index);
      if (crate) structure = crate.structureId;
    }
    return structure;
  }

  function locationAt(model, index) {
    const structure = structureAt(model, index);
    const crateIds = model.crateIdsByTileset?.[model.environment] ?? [];
    return crateIds.includes(structure) ? 'Crate'
      : model.containerIds?.includes(structure) ? 'Container' : structure >= 117 ? 'Fixture' : 'Ground';
  }

  function closedCrateAt(model, index) {
    const structure = structureAt(model, index);
    // Closed crate sprites are followed by their open versions in the terrain table.
    return structure % 2 === 0 && Boolean(model.crateIdsByTileset?.[model.environment]?.includes(structure));
  }

  function itemsByCell(model) {
    const cells = new Map();
    function add(row) {
      if (row.index == null || !row.itemId) return;
      if (!cells.has(row.index)) cells.set(row.index, []);
      cells.get(row.index).push({ ...row, location: locationAt(model, row.index) });
    }
    for (const row of model.itemLocations ?? []) add(row);
    for (const group of model.placements ?? []) {
      if (group.kind === 'item') for (const row of group.rows) add({ ...row, source: 'mission', group: group.name });
    }
    return cells;
  }

  const api = { itemsByCell, locationAt, closedCrateAt };
  if (typeof module === 'object') module.exports = api;
  else window.JAMapEntities = api;
})();
