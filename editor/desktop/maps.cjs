'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const format = require('./map-format.cjs');
const placements = require('./map-placements.cjs');
const enemies = require('./map-enemies.cjs');
const gear = require('./map-enemy-gear.cjs');
const profiles = require('./map-enemy-profile.cjs');
const items = require('./map-item-locations.cjs');
const mapEntities = require('../app/map-entities.js');
const { pngUrl } = require('../tools/asset-format.cjs');
const dgMapArt = require('./dg-map-art.json');

const sapLayer = 1;
const sapId = 0x36;
const sickSapId = 0x35;
const headerLength = 8;
const magic = 'JAM1';
const patrolMagic = 'JAM2';
const trapMagic = 'JAM3';
const crateLockMagic = 'JAM4';
const extensionRoutes = 1;
const extensionTraps = 2;
const lockTableOffset = 0xb8;
const lockBytes = 48;
const crateLockOffset = lockTableOffset + format.sectorCount * lockBytes;
const crateLockBytes = 40;
const maxCrateDifficulty = 70;
const hasDoorLocks = 1;
const hasEnemyPositions = 2;
const hasPlayerStart = 4;
const hasEnemyDrops = 8;
const hasEnemyCount = 16;
const hasItemData = 32;
const hasEnemyEquipment = 64;
const hasEnemyProfiles = 128;

function readSource(roots, name, preferDisc = false) {
  for (const root of preferDisc ? [roots.disc, roots.install] : [roots.install, roots.disc]) {
    if (!root) continue;
    try { return fs.readFileSync(path.join(root, 'DAT', name)); }
    catch (error) { if (error.code !== 'ENOENT') throw error; }
  }
  throw Error('Missing Jagged Alliance resource DAT/' + name);
}

function overridePath(dataDir, sector) {
  if (!Number.isInteger(sector) || sector < 1 || sector > format.sectorCount) throw Error('Choose a sector from 1 to 60.');
  return path.join(dataDir, 'maps', 'sector-' + String(sector).padStart(2, '0') + '.jam');
}

function originalMap(roots, id) {
  return format.decodeMap(format.readSector(readSource(roots, 'TERRAIN.DAT'), id));
}

function campaignData(roots, id, original) {
  const table = readSource(roots, 'JAGGED.DAT', true);
  return { originalTotal: format.readSectorTreeCount(table, id), originalMapTotal: format.countSapTrees(original).live };
}

function placementBytes(group) {
  return group.diskSlots * (group.kind === 'item' ? 14 : 4);
}

function basePlacement(roots, group) {
  for (const root of [roots.install, roots.disc]) {
    try { return fs.readFileSync(path.join(root, 'MISC', group.name)); }
    catch (error) { if (error.code !== 'ENOENT') throw error; }
  }
  throw Error('Missing Jagged Alliance resource MISC/' + group.name);
}

function stockPlayerStart(roots, sector) {
  const executable = fs.readFileSync(path.join(roots.install, 'JA.EXE'));
  const offset = 0xdcd74 + (sector - 1) * 4;
  if (executable.length < offset + 4 || executable.readUInt32LE(offset) >= format.width * format.height) {
    throw Error('The original player deployment table does not match this game.');
  }
  return executable.readUInt32LE(offset);
}

function stockLocks(roots, sector, tableOffset, recordBytes) {
  const start = tableOffset + (sector - 1) * recordBytes;
  const bytes = readSource(roots, 'JAGGED.DAT', true).subarray(start, start + recordBytes);
  if (bytes.length !== recordBytes) throw Error('Campaign lock table is incomplete.');
  return bytes;
}

function decodeLocks(bytes) {
  const locks = {};
  for (let at = 0; at < bytes.length; at += 4) {
    const cell = bytes.readUInt16LE(at);
    if (cell < format.width * format.height && !Object.hasOwn(locks, cell)) {
      locks[cell] = bytes.readInt16LE(at + 2);
    }
  }
  return locks;
}

function deadlyGamesEditorSprites(atlas) {
  const sprite = encoded => {
    const { indices, coverage } = format.decodeTile(Buffer.from(encoded, 'base64'));
    return pngUrl(indices, 16, 14, atlas.colors, -1, -1, coverage);
  };
  return {
    ...dgMapArt.sprites,
    charge: sprite(dgMapArt.mapItemPrograms.charge),
    switch: sprite(dgMapArt.mapItemPrograms.switch),
  };
}

function publishLocks(bytes, changes, maxCode, kind, vacantCode = 0) {
  if (!Array.isArray(changes) || changes.length > format.width * format.height) throw Error('Invalid ' + kind + ' lock changes.');
  const output = Buffer.from(bytes);
  const vacant = format.width * format.height;
  const changed = new Set();
  const ordered = [...changes].sort((a, b) => Number(a.code !== 0) - Number(b.code !== 0));
  for (const { index, code } of ordered) {
    if (!Number.isInteger(index) || index < 0 || index >= vacant ||
        !Number.isInteger(code) || code < 0 || code > maxCode || changed.has(index)) {
      throw Error('Invalid native ' + kind + ' lock record.');
    }
    changed.add(index);
    let found = -1, free = -1;
    for (let at = 0; at < output.length; at += 4) {
      const cell = output.readUInt16LE(at);
      if (cell === index && found < 0) found = at;
      if (cell === vacant && free < 0) free = at;
    }
    if (!code) {
      // The game treats a missing record as unlocked. Release all records for this cell.
      for (let at = 0; at < output.length; at += 4) {
        if (output.readUInt16LE(at) === index) {
          output.writeUInt16LE(vacant, at);
          output.writeInt16LE(vacantCode, at + 2);
        }
      }
      continue;
    }
    const at = found >= 0 ? found : free;
    if (at < 0) throw Error('This sector already uses all ' + output.length / 4 + ' native ' + kind + ' lock slots.');
    output.writeUInt16LE(index, at);
    output.writeInt16LE(code, at + 2);
  }
  return output;
}

function dropItemRules(roots, dataDir) {
  const exe = fs.readFileSync(path.join(roots.install, 'JA.EXE'));
  const rules = Array.from({ length: 136 }, (_, id) => ({
    id, behavesLike: id, unitsWhenNew: exe[0xdbe9e + id * 12 + 3], stackSize: exe[0xdbe9e + id * 12 + 4],
  }));
  let saved;
  try { saved = JSON.parse(fs.readFileSync(path.join(dataDir, 'items.json'), 'utf8')).items; }
  catch (error) { if (error.code !== 'ENOENT') throw error; }
  for (const item of saved ?? []) {
    const { id } = item;
    if (!Number.isInteger(id) || id < 0 || id > 255) continue;
    rules[id] = {
      id, behavesLike: item.behavesLike ?? id, unitsWhenNew: item.unitsWhenNew ?? rules[id]?.unitsWhenNew ?? 0,
      stackSize: item.stackSize ?? rules[id]?.stackSize ?? 1,
    };
  }
  return rules;
}

function savedRecord(dataDir, sector) {
  const file = overridePath(dataDir, sector);
  let bytes;
  try { bytes = fs.readFileSync(file); }
  catch (error) { if (error.code === 'ENOENT') return null; throw error; }
  const version = bytes.toString('ascii', 0, 4);
  const hasCrateLocks = version === crateLockMagic;
  const mapStart = headerLength + Number(hasCrateLocks);
  const mapEnd = mapStart + format.recordSize;
  const extension = hasCrateLocks ? bytes[headerLength] : 0;
  const hasTraps = version === trapMagic || Boolean(extension & extensionTraps);
  const hasRoutes = version === patrolMagic || version === trapMagic || Boolean(extension & extensionRoutes);
  if (bytes.length < mapEnd || ![magic, patrolMagic, trapMagic, crateLockMagic].includes(version) ||
      (extension & ~(extensionRoutes | extensionTraps)))
    throw Error('Sector override is invalid. Restore the original or replace the override.');
  const extras = new Map();
  let end = mapEnd;
  const groups = placements.placementFiles(sector);
  for (const [kind, slots] of [['item', bytes[5]], ['crate', bytes[6]]]) {
    if (!slots) continue;
    const group = groups.find(group => group.kind === kind);
    if (!group || slots !== group.diskSlots) throw Error('Sector placement override does not match its native slot table.');
    const length = placementBytes(group);
    extras.set(group.name, bytes.subarray(end, end + length));
    end += length;
  }
  const lockTable = (bytes[7] & hasDoorLocks) ? bytes.subarray(end, end + lockBytes) : null;
  if (lockTable) end += lockBytes;
  const enemyPositions = (bytes[7] & hasEnemyPositions) ? bytes.subarray(end, end + enemies.bytes) : null;
  if (enemyPositions) end += enemies.bytes;
  const playerStart = (bytes[7] & hasPlayerStart) && bytes.length >= end + 2 ? bytes.readUInt16LE(end) : null;
  if (bytes[7] & hasPlayerStart) end += 2;
  const drops = (bytes[7] & hasEnemyDrops) ? bytes.subarray(end, end + gear.bytes) : null;
  if (drops) end += gear.bytes;
  const enemyCount = (bytes[7] & hasEnemyCount) ? bytes[end++] : null;
  const itemLength = sector === 60 ? items.supplyBytes : items.xraItemBytes;
  const itemData = (bytes[7] & hasItemData) ? bytes.subarray(end, end + itemLength) : null;
  if (itemData) end += itemLength;
  const equipment = (bytes[7] & hasEnemyEquipment) ? bytes.subarray(end, end + gear.equipmentBytes) : null;
  if (equipment) end += gear.equipmentBytes;
  const profile = (bytes[7] & hasEnemyProfiles) ? bytes.subarray(end, end + profiles.bytes) : null;
  if (profile) end += profiles.bytes;
  const routes = hasRoutes ? enemies.decodeRoutes(bytes.subarray(end, end + enemies.routeBytes)) : null;
  if (routes) end += enemies.routeBytes;
  const traps = hasTraps ? items.decodeTraps(bytes.subarray(end, end + items.trapBytes)) : null;
  if (traps) end += items.trapBytes;
  const crateLocks = hasCrateLocks ? bytes.subarray(end, end + crateLockBytes) : null;
  if (crateLocks) end += crateLockBytes;
  if (end !== bytes.length ||
      (playerStart != null && playerStart >= format.width * format.height) ||
      (enemyCount != null && (enemyCount < 1 || enemyCount > 8)) ||
      ((enemyPositions || drops || enemyCount || equipment || profile || routes || traps) && sector === 60)) throw Error('Sector override has an invalid length.');
  return { map: bytes.subarray(mapStart, mapEnd), treeCount: bytes[4], extras, lockTable, crateLocks, enemyPositions, playerStart, drops, enemyCount, itemData, equipment, profile, routes, traps };
}

function listSectorTreeCounts(roots, dataDir) {
  const catalogue = readSource(roots, 'JAGGED.DAT', true);
  return Array.from({ length: format.sectorCount }, (_, index) => {
    const sector = index + 1;
    const saved = dataDir ? savedRecord(dataDir, sector) : null;
    return saved?.treeCount ?? format.readSectorTreeCount(catalogue, sector);
  });
}

function deploymentSprites(roots, palette) {
  const shapes = readSource(roots, 'SH.DAT', true);
  const campaign = readSource(roots, 'JAGGED.DAT', true);
  const count = shapes.readUInt32LE(0);
  if (count !== 1456) throw Error('The original soldier graphics do not match this game.');
  const base = 4 + count * 4;
  const remapOffset = 7984 + 0x1540;
  const sprite = (index, direction = 0) => {
    const frameIndex = direction * 182;
    const start = base + shapes.readUInt32LE(4 + frameIndex * 4);
    const end = base + shapes.readUInt32LE(8 + frameIndex * 4);
    if (end - start !== 400 || end > shapes.length) throw Error('Unexpected soldier frame size.');
    const frame = shapes.subarray(start, end);
    const remap = campaign.subarray(remapOffset + 256 * index, remapOffset + 256 * (index + 1));
    const mapped = frame.map(pixel => pixel === 24 || pixel === 28 ? pixel : remap[pixel]);
    return pngUrl(mapped, 20, 20, palette, 24, 28);
  };
  return { enemy: sprite(17), player: sprite(9), enemyFacing: Array.from({ length: 8 }, (_, i) => sprite(17, i)) };
}

function tacticalItemSprites(roots, atlas, dataDir) {
  const file = readSource(roots, 'SINV.DAT', true);
  const count = file.readUInt32LE(0), base = 4 + count * 4;
  if (count !== 118 || base > file.length) throw Error('Unexpected tactical item sprite archive.');
  const sprite = ({ indices, coverage }) => pngUrl(indices, atlas.tileWidth, atlas.tileHeight, atlas.colors, -1, -1, coverage);
  const icons = Array.from({ length: count }, (_, picture) => {
    const start = base + file.readUInt32LE(4 + picture * 4);
    const end = picture + 1 === count ? file.length : base + file.readUInt32LE(8 + picture * 4);
    if (start < base || start >= end || end > file.length) throw Error('Invalid tactical item sprite offset.');
    const tile = format.decodeTile(file.subarray(start, end), picture);
    return tile.coverage.some(Boolean) ? sprite(tile) : null;
  });
  if (!dataDir) return icons;
  let added;
  try { added = fs.readFileSync(path.join(dataDir, 'item-icons.bin')); }
  catch (error) { if (error.code === 'ENOENT') return icons; throw error; }
  if (added.length < 12 || added.toString('ascii', 0, 8) !== 'JA1ICN01') return icons;
  const entries = added.readUInt32LE(8);
  let remaining = 8192; // The game's buffer for added tactical icon programs.
  if (entries > 256 - count || 12 + entries * 12 > added.length ||
      added.length >= 12 + 256 * 12 + remaining) return icons;
  for (let i = 0; i < entries; i++) {
    const at = 12 + i * 12;
    const picture = added.readUInt32LE(at), start = added.readUInt32LE(at + 4), length = added.readUInt32LE(at + 8);
    if (picture < count || picture >= 255 || length > remaining || start + length > added.length ||
        !length || added[start + length - 1] !== 0xc3) continue;
    try {
      icons[picture] = sprite(format.decodeTile(added.subarray(start, start + length), picture, { hasDimensions: false }));
      remaining -= length;
    } catch { /* Invalid icon program. Keep the fallback for this picture. */ }
  }
  return icons;
}

function editableMap(roots, map, id, original, title) {
  const atlas = format.readTileset(roots, map.environment);
  return { ...map, sector: id, title, atlas, stride: format.bytesPerCell,
    layers: format.layers, deadlyGamesEditorSprites: deadlyGamesEditorSprites(atlas),
    editorDepthLabels: true,
    crateIdsByTileset: Array.from({ length: 10 }, (_, i) => items.crateIdsForTileset(i)),
    containerIds: items.storyContainerStructureIds,
    gameplay: { sapTrees: { layer: sapLayer, ids: [sapId], sick: sickSapId,
      ...(id == null ? {} : campaignData(roots, id, original)) } } };
}

function sectorItems(roots, id, saved) {
  const mission = placements.placementFiles(id).map(group => ({
    ...group,
    rows: placements.decodePlacements(group, saved?.extras.get(group.name) ?? basePlacement(roots, group)),
  }));
  const roster = gear.readStockEnemyRoster(roots, id);
  return {
    placements: mission,
    enemyGear: gear.decodeEnemyGear(gear.readStockEnemyGear(roots, id), saved?.drops),
    enemyEquipment: gear.decodeEnemyEquipment(gear.readStockEnemyEquipment(roots, id), saved?.equipment),
    enemyProfiles: profiles.decode(roster, saved?.profile),
    itemLocations: saved?.itemData ? items.decodeItemData(saved.itemData, id) : items.readItemLocations(roots, id),
  };
}

function previewEnemyCount(id, positions) {
  return !positions.length ? 0 : [49, 50, 59].includes(id) ? 4 : 6;
}

function loadSector(roots, dataDir, id) {
  overridePath(dataDir, id);
  const original = originalMap(roots, id);
  const saved = savedRecord(dataDir, id);
  const model = editableMap(roots, saved ? format.decodeMap(saved.map) : original, id, original, 'Sector ' + id);
  Object.assign(model, sectorItems(roots, id, saved));
  model.crateStructureIds = placements.crateStructureIds;
  model.doorLocks = decodeLocks(saved?.lockTable ?? stockLocks(roots, id, lockTableOffset, lockBytes));
  model.crateLocks = decodeLocks(saved?.crateLocks ?? stockLocks(roots, id, crateLockOffset, crateLockBytes));
  model.maxCrateDifficulty = maxCrateDifficulty;
  model.doorLockSprites = dgMapArt.doorLocks;
  model.enemies = enemies.decodeEnemyPositions(saved?.enemyPositions ?? enemies.stockEnemyPositions(roots, id));
  if (model.enemies.length) {
    model.enemyRoutes = saved?.routes ?? enemies.decodeRoutes(null);
    model.maxPatrolWaypoints = enemies.maxWaypoints;
  }
  model.enemyCount = saved?.enemyCount ?? null;
  // Preview the stock six-unit garrison with the sector-specific reductions.
  model.enemyPreviewCount = previewEnemyCount(id, model.enemies);
  model.deploymentSprites = deploymentSprites(roots, model.atlas.colors);
  model.tacticalItemSprites = tacticalItemSprites(roots, model.atlas, dataDir);
  model.dropItemRules = dropItemRules(roots, dataDir);
  model.enemyProfileFields = { stats: profiles.stats, armour: profiles.armour,
    armourOptions: profiles.armourOptions(model.dropItemRules) };
  if (saved?.traps) {
    items.encodeTraps(saved.traps, model.itemLocations);
    const traps = new Map(saved.traps.map(trap => [trap.index, trap]));
    for (const item of model.itemLocations) if (traps.has(item.index)) item.trap = traps.get(item.index);
  }
  model.itemCapacity = items.itemCapacity(id);
  model.playerStart = saved?.playerStart ?? stockPlayerStart(roots, id);
  return model;
}

function listItemLocations(roots, dataDir) {
  const rows = [];
  const crateIdsByTileset = Array.from({ length: 10 }, (_, i) => items.crateIdsForTileset(i));
  for (let sector = 1; sector <= format.sectorCount; sector++) {
    const saved = savedRecord(dataDir, sector);
    const map = saved ? format.decodeMap(saved.map) : originalMap(roots, sector);
    const model = { ...map, ...sectorItems(roots, sector, saved), stride: format.bytesPerCell,
      crateIdsByTileset, containerIds: items.storyContainerStructureIds };
    const byItem = new Map();
    const match = itemId => {
      if (!byItem.has(itemId)) byItem.set(itemId, { itemId, sector, enemies: [], placements: [] });
      return byItem.get(itemId);
    };
    for (const placements of mapEntities.itemsByCell(model).values()) {
      for (const { itemId, index, location, source } of placements) match(itemId).placements.push({ index, location, source });
    }
    const positions = saved?.enemyPositions ?? enemies.stockEnemyPositions(roots, sector);
    const count = saved?.enemyCount ?? previewEnemyCount(sector, enemies.decodeEnemyPositions(positions));
    const garrison = count ? model.enemyGear : [];
    for (const { slot, number, drops } of garrison) {
      const byEnemy = new Map();
      const add = (ids, kind) => {
        for (const id of ids) {
          if (!id) continue;
          if (!byEnemy.has(id)) byEnemy.set(id, new Set());
          byEnemy.get(id).add(kind);
        }
      };
      for (const drop of drops) add(drop.overridden ? [drop.itemId] : drop.original.map(row => row.itemId), 'Drop');
      for (const hand of model.enemyEquipment[slot]) add(hand.itemId === null ? hand.original : [hand.itemId], 'Held');
      const profile = model.enemyProfiles[slot];
      for (const { key } of profiles.armour) {
        add(profile.values[key] === null ? profile.original.map(row => row[key]) : [profile.values[key]], 'Worn');
      }
      for (const [id, kinds] of byEnemy) match(id).enemies.push({ number, reserve: slot >= count, kinds: [...kinds] });
    }
    rows.push(...byItem.values());
  }
  return rows;
}

function loadFile(roots, file, sector) {
  const size = fs.statSync(file).size;
  const isArchive = size === format.recordSize * format.sectorCount;
  if (!isArchive && size !== format.recordSize) {
    throw Error('Choose a standalone Jagged Alliance terrain map or a 60-sector TERRAIN.DAT archive.');
  }
  const bytes = fs.readFileSync(file);
  const title = path.basename(file) + (isArchive ? ' · Sector ' + sector : '');
  return editableMap(roots, format.decodeMap(isArchive ? format.readSector(bytes, sector) : bytes), null, null, title);
}

function encodePayload(payload) {
  return format.encodeMap({ width: format.width, height: format.height, cells: payload.cells,
    environment: payload.environment });
}

function atomicWrite(file, bytes) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const staging = file + '.' + randomUUID() + '.tmp';
  try {
    fs.writeFileSync(staging, bytes, { flag: 'wx' });
    fs.renameSync(staging, file);
  } finally {
    try { fs.unlinkSync(staging); }
    catch (error) { if (error.code !== 'ENOENT') throw error; }
  }
}

function saveSector(roots, dataDir, payload) {
  const file = overridePath(dataDir, payload.sector);
  const record = encodePayload(payload);
  const original = originalMap(roots, payload.sector);
  const { originalTotal } = campaignData(roots, payload.sector, original);
  const { diseased } = format.countSapTrees(payload);
  const total = format.adjustSectorTreeCount(originalTotal, original, payload);
  const header = Buffer.alloc(headerLength);
  header.write(magic, 'ascii');
  header[4] = total;
  if (diseased !== format.countSapTrees(original).diseased) throw Error('Tree disease is managed by the campaign. Use live sap trees for map edits.');
  const current = savedRecord(dataDir, payload.sector);
  const groups = placements.placementFiles(payload.sector);
  const requested = payload.placements ?? [];
  if (!Array.isArray(requested) || requested.length > groups.length) throw Error('Invalid map placements.');
  const editsByName = new Map();
  for (const change of requested) {
    if (!groups.some(group => group.name === change?.name) || editsByName.has(change.name)) throw Error('Invalid map placement file.');
    editsByName.set(change.name, change.edits);
  }
  const chunks = [header, record];
  for (const group of groups) {
    const old = current?.extras.get(group.name);
    const edits = editsByName.get(group.name);
    if (edits !== undefined && !Array.isArray(edits)) throw Error('Invalid map placement edits.');
    if (group.kind === 'crate' && edits?.some(edit => edit && Object.hasOwn(edit, 'index'))) {
      throw Error('Mission crates must remain on their native lock coordinates.');
    }
    if (!old && !edits?.length) continue;
    const data = edits?.length ? placements.encodePlacements(group, old ?? basePlacement(roots, group), edits) : old;
    header[group.kind === 'item' ? 5 : 6] = group.diskSlots;
    chunks.push(data);
  }
  const lockEdits = payload.locks ?? [];
  if (!Array.isArray(lockEdits)) throw Error('Invalid door lock changes.');
  const lockTable = current?.lockTable;
  if (lockTable || lockEdits.length) {
    const originalTable = lockTable ?? stockLocks(roots, payload.sector, lockTableOffset, lockBytes);
    chunks.push(lockEdits.length ? publishLocks(originalTable, lockEdits, 200, 'door') : originalTable);
    header[7] |= hasDoorLocks;
  }
  const enemyEdits = payload.enemies ?? [];
  if (!Array.isArray(enemyEdits)) throw Error('Invalid enemy start changes.');
  const enemyPositions = current?.enemyPositions;
  if (enemyPositions || enemyEdits.length) {
    const source = enemyPositions ?? enemies.stockEnemyPositions(roots, payload.sector);
    chunks.push(enemyEdits.length ? enemies.editEnemyPositions(source, enemyEdits) : source);
    header[7] |= hasEnemyPositions;
  }
  const playerStart = payload.playerStart ?? current?.playerStart;
  if (playerStart != null) {
    if (!Number.isInteger(playerStart) || playerStart < 0 || playerStart >= format.width * format.height) {
      throw Error('Invalid player entry anchor.');
    }
    const bytes = Buffer.alloc(2);
    bytes.writeUInt16LE(playerStart);
    chunks.push(bytes);
    header[7] |= hasPlayerStart;
  }
  const dropEdits = payload.drops ?? [];
  if (!Array.isArray(dropEdits) || (payload.sector === 60 && dropEdits.length)) throw Error('Invalid enemy drop changes.');
  const drops = current?.drops;
  if (drops || dropEdits.length) {
    const updated = dropEdits.length ? gear.editEnemyGear(drops, dropEdits, dropItemRules(roots, dataDir)) : drops;
    if (updated.some((value, offset) => offset % 13 === 0 && value === 1)) {
      chunks.push(updated);
      header[7] |= hasEnemyDrops;
    }
  }
  const enemyCount = Object.hasOwn(payload, 'enemyCount') ? payload.enemyCount : current?.enemyCount;
  if (enemyCount != null) {
    if (payload.sector === 60 || !Number.isInteger(enemyCount) || enemyCount < 1 || enemyCount > 8) {
      throw Error('Choose 1 to 8 enemies in a sector with a native enemy roster.');
    }
    chunks.push(Buffer.from([enemyCount]));
    header[7] |= hasEnemyCount;
  }
  const itemEdits = payload.mapItems ?? [];
  if (!Array.isArray(itemEdits) || itemEdits.length > format.width * format.height) throw Error('Invalid map item changes.');
  let revisedItems = current?.itemData;
  if (itemEdits.length || current?.itemData) {
    const base = items.readItemData(roots, payload.sector);
    const revised = itemEdits.length
      ? items.editItemData(current?.itemData ?? base, payload.sector, itemEdits, dropItemRules(roots, dataDir))
      : current.itemData;
    revisedItems = revised;
    if (!revised.equals(base)) {
      chunks.push(revised);
      header[7] |= hasItemData;
    }
  }
  const equipmentEdits = payload.equipment ?? [];
  if (!Array.isArray(equipmentEdits) || (payload.sector === 60 && equipmentEdits.length)) throw Error('Invalid starting equipment changes.');
  const equipment = current?.equipment;
  if (equipment || equipmentEdits.length) {
    const revised = equipmentEdits.length ? gear.editEnemyEquipment(equipment, equipmentEdits, dropItemRules(roots, dataDir)) : equipment;
    if (revised.some((value, index) => index % 2 === 0 && value === 1)) {
      chunks.push(revised);
      header[7] |= hasEnemyEquipment;
    }
  }
  const profileEdits = payload.enemyProfiles ?? [];
  if (!Array.isArray(profileEdits) || (payload.sector === 60 && profileEdits.length)) throw Error('Invalid enemy profile changes.');
  const profile = current?.profile;
  if (profile || profileEdits.length) {
    const revised = profileEdits.length
      ? profiles.edit(profile, profileEdits, profiles.armourOptions(dropItemRules(roots, dataDir))) : profile;
    if (revised.some(value => value !== profiles.stock)) {
      chunks.push(revised);
      header[7] |= hasEnemyProfiles;
    }
  }
  let encodedRoutes = null;
  const routes = payload.enemyRoutes === undefined ? current?.routes : payload.enemyRoutes;
  if (routes !== undefined && routes !== null) {
    if (payload.sector === 60) throw Error('This sector has no editable enemy routes.');
    encodedRoutes = enemies.encodeRoutes(routes);
  }
  const traps = payload.mapTraps === undefined ? current?.traps : payload.mapTraps;
  let encodedTraps = null;
  if (traps != null) {
    if (!Array.isArray(traps) || (payload.sector === 60 && traps.length)) throw Error('This map has no editable sector traps.');
    if (traps.length) encodedTraps = items.encodeTraps(traps,
      items.decodeItemData(revisedItems ?? items.readItemData(roots, payload.sector), payload.sector));
  }
  const crateEdits = payload.crateLocks ?? [];
  if (!Array.isArray(crateEdits)) throw Error('Invalid crate lock changes.');
  const crateLocks = crateEdits.length ? publishLocks(
    current?.crateLocks ?? stockLocks(roots, payload.sector, crateLockOffset, crateLockBytes),
    crateEdits, maxCrateDifficulty, 'crate', 99) : current?.crateLocks;
  if (crateLocks) {
    header.write(crateLockMagic, 'ascii');
    chunks.splice(1, 0, Buffer.from([(encodedRoutes ? extensionRoutes : 0) | (encodedTraps ? extensionTraps : 0)]));
    if (encodedRoutes) chunks.push(encodedRoutes);
    if (encodedTraps) chunks.push(encodedTraps);
    chunks.push(crateLocks);
  } else if (encodedTraps) {
    header.write(trapMagic, 'ascii');
    chunks.push(encodedRoutes ?? Buffer.alloc(enemies.routeBytes), encodedTraps);
  } else if (encodedRoutes) {
    header.write(patrolMagic, 'ascii');
    chunks.push(encodedRoutes);
  }
  atomicWrite(file, Buffer.concat(chunks));
}

function restoreSector(dataDir, id) {
  try { fs.unlinkSync(overridePath(dataDir, id)); }
  catch (error) { if (error.code !== 'ENOENT') throw error; }
}

module.exports = { loadSector, listItemLocations, listSectorTreeCounts, loadFile, saveSector, restoreSector, encodePayload, atomicWrite, deploymentSprites, tacticalItemSprites };
