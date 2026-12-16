(() => {
  const make = (tag, props = {}, ...children) => {
    const node = Object.assign(document.createElement(tag), props);
    node.append(...children);
    return node;
  };
  const button = (textContent, onclick, title = textContent) => make('button', { type: 'button', textContent, onclick, title });
  const option = (value, textContent) => make('option', { value, textContent });
  const api = window.jaDesktop;
  const zoomLevels = [.25, .375, .5, .75, 1, 1.5, 2, 3, 4];
  const tools = {
    Paint: { glyph: 'paint', hint: 'Drag to paint tiles. Alt-drag for a rectangle.' },
    Area: { glyph: 'area', hint: 'Drag to fill a rectangle with the selected tile.' },
    Fill: { glyph: 'fill', hint: 'Click to replace connected matching tiles.' },
    Wall: { glyph: 'structure', hint: 'Drag to draw a straight wall.', divider: true },
    Building: { glyph: 'cover', hint: 'Drag to build a room. Alt-drag to remove floor. Esc cancels the preview.' },
    Door: { glyph: 'door', hint: 'Click to place a door. Right-click to remove it. Shift + right-click to edit its lock.' },
    Window: { glyph: 'window', hint: 'Click to place a window. Right-click to remove it. Shift + right-click for the menu.' },
    Water: { glyph: 'water', hint: 'Drag to paint water. Alt-drag for a rectangle.', divider: true },
    'Water depth': { glyph: 'depth', hint: 'Drag over water to set its depth. Alt-drag for a rectangle.' },
    Pick: { glyph: 'pick', hint: 'Click to sample a tile from the current layer.', divider: true },
    Erase: { glyph: 'erase', hint: 'Drag to clear tiles on the current layer.' },
    'Erase wall': { glyph: 'eraseWall', hint: 'Drag along a wall to remove it.' },
    'Remove room': { glyph: 'removeRoom', hint: 'Drag over the floor to remove. Exposed walls and openings turn outward. Esc cancels.' },
    Pan: { glyph: 'pan', hint: 'Drag to move the view. Middle-drag works with any tool.', divider: true },
    Deployment: { glyph: 'flag', hint: 'Right-click an empty tile to add an enemy, or a soldier to edit it.' },
  };
  const { action, icon, rememberToggle } = window.JAUI;
  const paintsTiles = name => ['Paint', 'Area', 'Fill'].includes(name);
  const paintsStroke = name => ['Paint', 'Erase', 'Water', 'Water depth'].includes(name);
  const paintsArea = name => ['Area', 'Water area', 'Depth area'].includes(name);
  const editsRoom = name => name === 'Building' || name === 'Remove room';
  const DoorKey = 87, PadlockKey = 88, KeyLimit = 100;
  const NativeRadio = 44, NativeCharge = 63;

  function mapToolbar(sprites, choose) {
    const element = make('div', { className: 'map-tools', role: 'toolbar', ariaLabel: 'Map tools', ariaOrientation: 'vertical' });
    const buttons = Object.entries(tools).map(([name, { glyph, hint, divider }]) => {
      const control = action(glyph, name, () => choose(name), hint);
      control.value = name;
      if (sprites?.[name]) control.replaceChildren(make('img', { src: sprites[name], alt: '', draggable: false }));
      if (divider) element.append(make('hr'));
      element.append(control);
      return control;
    });
    function sync(name) {
      for (const control of buttons) {
        const selected = control.value === name;
        control.setAttribute('aria-pressed', String(selected));
        control.tabIndex = selected ? 0 : -1;
      }
    }
    element.onkeydown = event => {
      const index = buttons.indexOf(event.target);
      let next;
      if (event.key === 'ArrowDown') next = (index + 1) % buttons.length;
      else if (event.key === 'ArrowUp') next = (index - 1 + buttons.length) % buttons.length;
      else if (event.key === 'Home') next = 0;
      else if (event.key === 'End') next = buttons.length - 1;
      else return;
      event.preventDefault();
      buttons[next].focus();
    };
    return { element, sync };
  }

  const settingsKey = 'ja-map-editor-settings';
  let settings = {};
  try {
    const saved = JSON.parse(localStorage.getItem(settingsKey));
    if (saved && typeof saved === 'object' && !Array.isArray(saved)) settings = saved;
  } catch { /* storage unavailable */ }
  function remember(key, value) {
    if (settings[key] === value) return;
    settings[key] = value;
    try { localStorage.setItem(settingsKey, JSON.stringify(settings)); } catch { /* storage unavailable */ }
  }
  const setting = (key, choices, fallback) => choices.includes(settings[key]) ? settings[key] : fallback;
  const waterSizes = [1, 3, 5, 7];
  const paletteCanvas = document.createElement('canvas');
  let paletteImage, paletteColors;
  const animatedTiles = new Set();
  let active, loadRequest = 0, tool = setting('tool', Object.keys(tools), 'Paint'), zoom = setting('zoom', zoomLevels, 1);
  let sapTreeCount = 0;
  let selected = 0, layer = null, brush = 0, visible = new Set(), undo = [], redo = [];
  let input, redraw = 0;
  let waterDepth = setting('waterDepth', ['shallow', 'medium', 'deep'], 'shallow');
  let bankStyle = setting('bankStyle', ['plain', 'waves'], 'plain');
  let waterSize = setting('waterSize', waterSizes, 1), shore = settings.smoothBanks !== false;

  let overviewItemId = 0;
  const overviewItemSources = { held: true, dropped: true, placed: true };

  const overviewEnemySlot = enemy => `#${enemy.number}${enemy.reserve ? ' reserve' : ''}`;
  const overviewPlacement = place => `${place.location} · tile ${place.index}${place.source === 'mission' ? ' (mission)' : ''}`;

  function overviewItemLocation(row) {
    return {
      carried: row.enemies.map(enemy => `${overviewEnemySlot(enemy)} (${enemy.kinds.join(', ').toLowerCase()})`).join(', '),
      placed: row.placements.map(overviewPlacement).join(', '),
    };
  }

  function overviewItemSearch(openSector, highlight) {
    const select = make('select', { disabled: true }, option(0, 'Choose an item…'));
    const picker = window.JAMapItemPicker.create(select, 'Find item on Metavira', id => window.JAMAPS.itemSprite?.(id));
    const status = make('p', { className: 'map-overview-detail', role: 'status', textContent: 'Reading sector items…' });
    const results = make('div', { className: 'map-item-results' });
    const controls = make('div', { className: 'map-item-search-controls' }, picker.root);
    for (const [source, label] of [['held', 'Enemy-held'], ['dropped', 'Enemy drops'], ['placed', 'Map placements']]) {
      const checkbox = make('input', { type: 'checkbox', checked: overviewItemSources[source] });
      checkbox.onchange = () => {
        overviewItemSources[source] = checkbox.checked;
        if (!select.disabled) render();
      };
      controls.append(make('label', {}, checkbox, label));
    }
    let rows = [], names;
    const lootBySector = new Map();
    function render() {
      overviewItemId = Number(select.value);
      results.replaceChildren();
      const { held, dropped, placed } = overviewItemSources;
      const matches = rows.filter(row => row.itemId === overviewItemId).map(row => ({
        ...row,
        enemies: row.enemies.map(enemy => ({
          ...enemy, kinds: enemy.kinds.filter(kind => kind === 'Drop' ? dropped : held),
        })).filter(enemy => enemy.kinds.length),
        placements: placed ? row.placements : [],
      })).filter(row => row.enemies.length || row.placements.length);
      highlight(matches, names?.get(overviewItemId), overviewItemId ? null : lootBySector);
      if (!overviewItemId) { status.textContent = ''; return; }
      if (!held && !dropped && !placed) { status.textContent = 'Select at least one item source.'; return; }
      const sectors = matches.length;
      status.textContent = sectors ? `${sectors} matching sector${sectors === 1 ? '' : 's'}` : 'No matching items in the sector maps.';
      if (!matches.length) return;
      const columns = ['Sector'];
      if (held || dropped) columns.push('Enemies');
      if (placed) columns.push('Ground and containers');
      const head = make('tr', {}, ...columns.map(textContent => make('th', { scope: 'col', textContent })));
      const body = make('tbody', {});
      for (const row of matches) {
        const location = overviewItemLocation(row);
        const cells = [make('td', {}, button('Sector ' + row.sector, () => openSector(row.sector)))];
        if (held || dropped) cells.push(make('td', { textContent: location.carried || '—' }));
        if (placed) cells.push(make('td', { textContent: location.placed || '—' }));
        body.append(make('tr', {}, ...cells));
      }
      results.append(make('table', {}, make('thead', {}, head), body));
    }
    select.onchange = render;
    Promise.resolve(api ? api.metaviraItems() : window.JA_DATA.metaviraItems).then(data => {
      if (!data) throw Error('Sector inventory data is unavailable.');
      if (!picker.root.isConnected) return;
      rows = data.toSorted((a, b) => a.sector - b.sector);
      names = new Map(window.JA_DATA.items.filter(item => item?.id > 0 && item.name && !/^unused/i.test(item.name))
        .map(item => [item.id, item.name]));
      for (const row of rows) {
        const { itemId, sector, enemies, placements } = row;
        if (!names.has(itemId)) names.set(itemId, 'Item ' + itemId);
        if (!lootBySector.has(sector)) lootBySector.set(sector, { drops: [], placed: [] });
        const loot = lootBySector.get(sector);
        const item = { id: itemId, name: names.get(itemId) };
        if (enemies.some(enemy => enemy.kinds.includes('Drop'))) loot.drops.push(item);
        if (placements.length) loot.placed.push(item);
      }
      select.append(...[...names].sort((a, b) => a[1].localeCompare(b[1]))
        .map(([id, name]) => option(id, `${name} (${id})`)));
      select.value = String(names.has(overviewItemId) ? overviewItemId : 0);
      select.disabled = false;
      picker.sync();
      render();
    }).catch(error => {
      status.textContent = 'Could not load sector items. ' + error.message;
    });
    return make('section', { className: 'map-item-search' },
      make('h3', { textContent: 'Find items on Metavira' }), controls, status, results);
  }

  async function showOverview(container, openSector) {
    const overview = api ? await api.metavira() : window.JA_DATA.metavira;
    if (!overview) throw Error('The original Metavira artwork could not be loaded.');
    const currentSector = active?.sector;
    const overviewDetail = currentSector == null ? 'Select a sector to open its map.' : 'Sector ' + currentSector + ' is open in the Map tab.';
    const detail = make('p', { className: 'map-overview-detail map-overview-sector-detail', textContent: overviewDetail });
    const image = make('img', {
      src: overview.png.startsWith('data:') ? overview.png : 'data:image/png;base64,' + overview.png,
      alt: 'Metavira campaign map', width: overview.width, height: overview.height,
    });
    const grid = make('div', { className: 'map-overview-grid' }, image);
    const lootPanel = make('div', { className: 'map-overview-loot', hidden: true, ariaHidden: 'true' });
    grid.append(lootPanel);
    const sectors = new Map();
    let inspected, tooltipTimer, tooltipReady = false;
    function showLoot(groups) {
      lootPanel.hidden = !groups.length;
      if (!groups.length) return;
      lootPanel.replaceChildren(...groups.map(([label, items]) =>
        make('section', {}, make('h3', { textContent: label }),
          make('ul', {}, ...items.toSorted((a, b) => a.name.localeCompare(b.name)).map(item => {
            const src = window.JAMAPS.itemSprite?.(item.id);
            const text = make('span', {}, make('span', { textContent: item.name }));
            if (item.location) text.append(make('small', { textContent: item.location }));
            return make('li', {}, make('span', { className: 'map-item-picker-icon' },
              ...(src ? [make('img', { src, alt: '' })] : [])), text);
          })))));
      const { offsetLeft, offsetTop, offsetWidth, offsetHeight } = inspected.target;
      const gap = 8;
      const right = offsetLeft + offsetWidth + gap;
      const left = offsetLeft - lootPanel.offsetWidth - gap;
      const maxLeft = grid.clientWidth - lootPanel.offsetWidth - gap;
      const x = right <= maxLeft ? right : left;
      const y = offsetTop + (offsetHeight - lootPanel.offsetHeight) / 2;
      lootPanel.style.left = Math.max(gap, Math.min(x, maxLeft)) + 'px';
      lootPanel.style.top = Math.max(gap, Math.min(y, grid.clientHeight - lootPanel.offsetHeight - gap)) + 'px';
    }
    function showSectorDetail() {
      detail.textContent = inspected ? inspected.target.title.replaceAll('\n', ' · ') : overviewDetail;
      showLoot(tooltipReady ? inspected.groups : []);
    }
    function highlight(matches, itemName, lootBySector) {
      const bySector = new Map(matches.map(row => [row.sector, row]));
      for (const [id, sector] of sectors) {
        const { target, label } = sector;
        const match = bySector.get(id);
        sector.groups = [];
        if (match) {
          const item = { id: match.itemId, name: itemName };
          const held = match.enemies.filter(enemy => enemy.kinds.some(kind => kind !== 'Drop'));
          const drops = match.enemies.filter(enemy => enemy.kinds.includes('Drop'));
          if (held.length) sector.groups.push(['Enemy-held', [{ ...item, location: held.map(overviewEnemySlot).join(', ') }]]);
          if (drops.length) sector.groups.push(['Enemy drops', [{ ...item, location: drops.map(overviewEnemySlot).join(', ') }]]);
          if (match.placements.length) sector.groups.push(['Map placements', [{ ...item, location: match.placements.map(overviewPlacement).join(', ') }]]);
        }
        const loot = lootBySector?.get(id);
        if (loot) {
          if (overviewItemSources.dropped && loot.drops.length) sector.groups.push(['Enemy drops', loot.drops]);
          if (overviewItemSources.placed && loot.placed.length) sector.groups.push(['Map placements', loot.placed]);
        }
        target.classList.toggle('item-match', Boolean(match));
        const descriptions = sector.groups.map(([heading, items]) =>
          heading + ' · ' + items.map(({ name, location }) => location ? name + ' · ' + location : name).join(', '));
        target.setAttribute('aria-label', [label, ...descriptions].join(' · '));
      }
      showSectorDetail();
    }
    function at(node, x, y) {
      node.style.left = 100 * x / overview.width + '%';
      node.style.top = 100 * y / overview.height + '%';
      return node;
    }
    function icon(sprite, x, y, kind) {
      const marker = make('img', { className: 'map-overview-icon ' + kind, src: sprite.url, alt: '', ariaHidden: 'true', draggable: false });
      marker.style.width = 100 * sprite.width / overview.width + '%';
      grid.append(at(marker, x, y));
    }
    for (const region of overview.regions) {
      const label = `Sector ${region.id} · ${region.trees ?? 0} sap tree${region.trees === 1 ? '' : 's'}${region.plant ? ' · Processing plant' : ''}`;
      if (overview.icons) {
        const symbols = region.trees > 8 ? 1 : region.trees;
        // The native map places trees four pixels in and five down, and the plant nine in and nine down.
        for (let i = 0; i < symbols; i++) icon(overview.icons.tree, region.x + 4 + 3 * i, region.y + 5, 'tree');
        if (region.trees > 8) grid.append(at(make('span', { className: 'map-overview-tree-count', textContent: '×' + region.trees, ariaHidden: 'true' }), region.x + 8, region.y + 2));
        if (region.plant) icon(overview.icons.plant, region.x + 9, region.y + 9, 'plant');
      }
      const target = button('', () => openSector(region.id), label);
      target.setAttribute('aria-label', label);
      const current = region.id === currentSector;
      if (current) target.setAttribute('aria-current', 'true');
      const sector = { target, label, groups: [] };
      sectors.set(region.id, sector);
      const update = () => {
        if (inspected === sector) return;
        clearTimeout(tooltipTimer);
        inspected = sector;
        tooltipReady = false;
        showSectorDetail();
        tooltipTimer = setTimeout(() => {
          if (!grid.isConnected) return;
          tooltipReady = true;
          showSectorDetail();
        }, 350);
      };
      target.onmouseenter = target.onfocus = update;
      target.onmouseleave = target.onblur = () => {
        if (inspected !== sector) return;
        clearTimeout(tooltipTimer);
        inspected = undefined;
        tooltipReady = false;
        showSectorDetail();
      };
      Object.assign(target.style, {
        left: 100 * region.x / overview.width + '%', top: 100 * region.y / overview.height + '%',
        width: 100 * region.width / overview.width + '%', height: 100 * region.height / overview.height + '%',
      });
      grid.append(target);
    }
    if (!container.isConnected) return;
    container.replaceChildren(make('article', { className: 'map-overview' },
      make('h2', { textContent: 'Metavira' }), detail, grid, overviewItemSearch(openSector, highlight)));
  }

  async function load(read, container) {
    if (active?.dirty && !confirm('Discard changes to this map?')) {
      if (!container.querySelector('.map-workspace')) render(container);
      return;
    }
    const request = ++loadRequest;
    const data = await read();
    if (!data || request !== loadRequest || !container.isConnected) return;
    active = data;
    active.cells = Uint8Array.from(active.cells);
    sapTreeCount = countSapTrees();
    for (const group of active.placements ?? []) group.stockRows = group.rows.map(row => ({ ...row }));
    active.baseDoorLocks = { ...active.doorLocks };
    active.baseCrateLocks = { ...active.crateLocks };
    active.baseEnemyStarts = active.enemies?.map(row => row.starts.slice()) ?? [];
    active.savedEnemyCount = active.enemyCount;
    active.savedPlayerStart = active.playerStart;
    active.baseDrops = snapshotDrops();
    active.baseEquipment = snapshotEquipment();
    active.baseProfiles = snapshotProfiles();
    active.savedRouteState = routeState();
    active.baseMapItems = snapshotMapItems();
    active.savedTrapState = trapState();
    active.dirty = false;
    const hidden = Array.isArray(settings.hiddenLayers) ? settings.hiddenLayers : [];
    visible = new Set(active.layers.filter(l => !hidden.includes(l.key)).map(l => l.id));
    layer = active.layers.find(l => l.key === settings.brushLayer) || active.layers.find(l => l.offset != null) || active.layers[0];
    brush = acceptsValue(layer, settings.brush) ? settings.brush : layer.min;
    if (active.sector != null) remember('sector', active.sector);
    selected = 0;
    undo = [];
    redo = [];
    render(container);
  }

  function loadAtlas(atlas) {
    paletteCanvas.width = atlas.width;
    paletteCanvas.height = atlas.height;
    paletteColors = atlas.colors;
    paletteImage = new ImageData(new Uint8ClampedArray(atlas.rgba), atlas.width, atlas.height);
    paletteCanvas.getContext('2d').putImageData(paletteImage, 0, 0);
    animatedTiles.clear();
    for (let i = 0; i < atlas.indices.length; i++) {
      if (!window.JAMapPreview.cycling(atlas.indices[i])) continue;
      const row = Math.floor(i / (atlas.width * atlas.tileHeight));
      animatedTiles.add(row * atlas.columns + Math.floor(i % atlas.width / atlas.tileWidth));
    }
  }

  const placementState = () => JSON.stringify(active.placements?.map(group => group.rows) ?? []);
  const lockState = () => JSON.stringify(active.doorLocks ?? {});
  const crateLockState = () => JSON.stringify(Object.fromEntries(
    Object.entries(active.crateLocks ?? {}).filter(([, code]) => code)));
  function lockEdits(baseline, current = {}) {
    return [...new Set([...Object.keys(baseline), ...Object.keys(current)])].flatMap(key => {
      const code = current[key] || 0;
      return code === (baseline[key] || 0) ? [] : [{ index: Number(key), code }];
    });
  }
  const enemyState = () => JSON.stringify(active.enemies?.map(row => row.starts) ?? []);
  const snapshotDrops = () => active.enemyGear?.map(row =>
    row.drops.map(({ itemId, quantity, condition }) => ({ itemId, quantity, condition }))) ?? [];
  const dropState = () => JSON.stringify(snapshotDrops());
  const snapshotEquipment = () => active.enemyEquipment?.map(hands => hands.map(hand => hand.itemId)) ?? [];
  const equipmentState = () => JSON.stringify(snapshotEquipment());
  const snapshotProfiles = () => active.enemyProfiles?.map(profile => ({ ...profile.values })) ?? [];
  const profileState = () => JSON.stringify(snapshotProfiles());
  const routeState = () => JSON.stringify(active.enemyRoutes);
  const snapshotMapItems = () => new Map((active.itemLocations ?? []).map(row => [row.index, row]));
  const trapState = () => JSON.stringify((active.itemLocations ?? []).flatMap(row => row.trap ? [row.trap] : [])
    .sort((a, b) => a.index - b.index));
  function mapItemEdits() {
    const current = snapshotMapItems();
    const baseline = active.baseMapItems;
    return [...new Set([...baseline.keys(), ...current.keys()])].flatMap(index => {
      const before = baseline.get(index), after = current.get(index);
      if (!after) return [{ index, itemId: 0, quantity: 0, condition: 0 }];
      const { itemId, quantity, condition, revealState } = after;
      const visibility = after.source === 'xra' && before?.revealState !== revealState ? { revealState } : {};
      return before?.itemId === itemId && before.quantity === quantity && before.condition === condition &&
        before.revealState === revealState ? [] : [{ index, itemId, quantity, condition, ...visibility }];
    });
  }
  function setMapItem(index, row) {
    const slots = active.itemLocations;
    const position = slots.findIndex(item => item.index === index);
    if (position < 0) {
      if (row) slots.push(row);
    } else if (row) slots[position] = row;
    else slots.splice(position, 1);
  }
  function updateLock(index, code) {
    if (code) active.doorLocks[index] = code;
    else delete active.doorLocks[index];
  }
  function writeDoorLock(index, code, transaction) {
    transaction.locks ??= new Map();
    if (!transaction.locks.has(index)) transaction.locks.set(index, active.doorLocks[index] || 0);
    updateLock(index, code);
  }
  function updateDirty() {
    active.dirty = active.environment !== active.savedEnvironment ||
      !active.savedCells.every((value, index) => value === active.cells[index]) ||
      placementState() !== active.savedPlacementState || lockState() !== active.savedLockState ||
      crateLockState() !== active.savedCrateLockState ||
      enemyState() !== active.savedEnemyState || active.enemyCount !== active.savedEnemyCount ||
      active.playerStart !== active.savedPlayerStart ||
      dropState() !== active.savedDropState || equipmentState() !== active.savedEquipmentState ||
      profileState() !== active.savedProfileState || routeState() !== active.savedRouteState ||
      trapState() !== active.savedTrapState || mapItemEdits().length > 0;
  }

  const cellIndex =(x, y) => y * active.width + x;
  const get = (i, field, cells = active.cells) => cells[i * active.stride + field.id];
  const acceptsValue = (field, value) => Number.isInteger(value) && (field.values
    ? field.values.includes(value) : value === field.empty || (value >= field.min && value <= field.max));
  const cellValue =  (i, field) => field.key === 'flags' ? get(i, field) & 127 : get(i, field);
  const isPlant = value => value >= 39 && value <= 54;
  function drawAtlas(ctx, id, dx, dy) {
    const { tileWidth: w, tileHeight: h, columns, count } = active.atlas;
    if (id < 0 || id >= count) return;
    ctx.drawImage(paletteCanvas, id % columns * w, Math.floor(id / columns) * h, w, h, dx, dy, w, h);
  }
  function drawTile(ctx, field, value, dx, dy) {
    if (field.offset == null || value === field.empty) return;
    if (field.key === 'cover' && (value <= 80 || value === 115)) return;
    drawAtlas(ctx, field.offset + value, dx, dy);
  }

  function drawSwatch(canvas, field, value) {
    const { tileWidth: w, tileHeight: h } = active.atlas;
    const plant = field.key === 'structure' && isPlant(value);
    canvas.width = plant ? 2 * w : w;
    canvas.height = plant ? 2 * h : h;
    const ctx = canvas.getContext('2d');
    drawTile(ctx, field, value, plant ? w : 0, plant ? h : 0);
    if (plant) {
      const canopy = 429 + 3 * (value - 39);
      drawAtlas(ctx, canopy, 0, 0);
      drawAtlas(ctx, canopy + 1, w, 0);
      drawAtlas(ctx, canopy + 2, 0, h);
    }
  }

  function buildingStyles() {
    const { roofFamilies } = window.JAMapGenerator;
    const structure = active.layers.find(field => field.key === 'structure').offset;
    const object = active.layers.find(field => field.key === 'object').offset;
    const element = make('section', { className: 'map-building-styles' });
    const wall = make('div', { className: 'map-style-options map-wall-faces',
      title: 'The tileset supplies both wall faces. The surrounding floor determines which face is visible.' });
    const roof = make('div', { className: 'map-style-options', role: 'group', ariaLabel: 'Roof style' });
    element.append(make('h3', { textContent: 'Wall faces' }), wall, make('h3', { textContent: 'Roof style' }), roof);
    const selection = {};
    function sample(tiles) {
      const { tileWidth: w, tileHeight: h } = active.atlas;
      const canvas = make('canvas', { width: 2 * w, height: 2 * h });
      const ctx = canvas.getContext('2d');
      tiles.forEach((id, i) => drawAtlas(ctx, id, i % 2 * w, Math.floor(i / 2) * h));
      return canvas;
    }
    function refresh() {
      function face(label, trim, tile) {
        return make('span', { className: 'map-fixed-style' },
          sample([object + trim, object + trim + 1, structure + tile, structure + tile + 1]), label);
      }
      wall.replaceChildren(face('Inside', 73, 86), face('Outside', 64, 55));
      // The other two families are placeholder crosses in tileset 0 and blank in 8.
      const families = [0, 8].includes(active.environment) ? [18] : roofFamilies;
      function roofSample(family) {
        const base = object + (family - 18) * 11;
        return sample([base + 82, base + 83, base + 86, base + 87]);
      }
      if (families.length === 1) {
        selection.roofStyle = families[0];
        roof.replaceChildren(make('span', { className: 'map-fixed-style' }, roofSample(families[0]), 'Only roof in tileset ' + active.environment));
        return;
      }
      selection.roofStyle = setting('roofStyle', families, 0);
      function sync() {
        for (const control of roof.children)
          control.setAttribute('aria-pressed', String(Number(control.value) === selection.roofStyle));
      }
      roof.replaceChildren(...[0, ...families].map((family, index) => {
        const label = roof.ariaLabel + (family ? ' ' + index : ' · Auto');
        const control = button(family ? '' : 'Auto', () => {
          selection.roofStyle = family;
          remember('roofStyle', family);
          sync();
        }, family ? label : 'Match the existing roof on extensions. Use the first style for new buildings.');
        control.value = family;
        control.setAttribute('aria-label', label);
        if (family) control.append(roofSample(family));
        return control;
      }));
      sync();
    }
    refresh();
    return { element, selection, refresh };
  }

  function drawAll() {
    const model = input.buildingPreview ?? active;
    input.recolorMap = window.JAMapPreview.render({ canvas: input.context.canvas, model, visible, colors: paletteColors });
  }
  function requestDraw() {
    if (redraw) return;
    redraw = requestAnimationFrame(() => {
      redraw = 0;
      if (input?.context.canvas.isConnected) drawAll();
    });
  }

  function updateCursor() {
    const x = selected % active.width, y = Math.floor(selected / active.width);
    input.cursor.textContent = 'X ' + x + ' · Y ' + y;
    Object.assign(input.marker.style, { left: x / active.width * 100 + '%', top: y / active.height * 100 + '%' });
  }

  function updateDetails() {
    updateCursor();
    for (const [field, value] of input.values) value.value = cellValue(selected, field);
    const sap = active.gameplay?.sapTrees;
    if (sap) {
      const count = sapTreeCount;
      const total = sap.originalTotal == null ? null : sap.originalTotal + count - sap.originalMapTotal;
      input.gameplay.textContent = count + ' live on-map ' + (count === 1 ? 'sap tree' : 'sap trees') +
        (total == null ? '' : ' · Campaign total ' + total + ' · 3 sappers per safe tree');
    }
    input.dirty.textContent = active.dirty ? 'Unsaved map changes' : '';
    input.save.disabled = active.sector != null && !active.dirty;
    input.undo.disabled = !undo.length;
    input.redo.disabled = !redo.length;
    input.entities.refresh();
  }

  function countSapTrees() {
    const sap = active.gameplay?.sapTrees;
    if (!sap) return 0;
    let count = 0;
    for (let at = sap.layer; at < active.cells.length; at += active.stride) {
      if (sap.ids.includes(active.cells[at])) count++;
    }
    return count;
  }

  function setCell(at, value) {
    const sap = active.gameplay?.sapTrees;
    if (sap && at % active.stride === sap.layer) {
      sapTreeCount += Number(sap.ids.includes(value)) - Number(sap.ids.includes(active.cells[at]));
    }
    active.cells[at] = value;
  }

  function write(i, field, value, transaction, cells = active.cells) {
    const at = i * active.stride + field.id, old = cells[at];
    if (!acceptsValue(field, value)) return;
    if (field.key === 'structure' && value === active.gameplay?.sapTrees?.sick && value !== old) return;
    if (field.key === 'flags') value |= old & 128;
    if (value === old) return;
    if (!transaction.has(at)) transaction.set(at, old);
    if (cells === active.cells) {
      setCell(at, value);
      requestDraw();
    } else cells[at] = value;
    if (field.key === 'structure' && i + active.width < active.width * active.height) {
      const flags = active.layers.find(candidate => candidate.key === 'flags');
      const south = i + active.width;
      const shade = get(south, flags, cells) & 127;
      if (isPlant(value)) write(south, flags, 3 + 4 * (value - 39), transaction, cells);
      else if (isPlant(old) && shade === 3 + 4 * (old - 39)) write(south, flags, 99, transaction, cells);
    }
  }

  function commit(transaction) {
    const changes = [...transaction].flatMap(([at, old]) => old === active.cells[at] ? [] : [[at, old, active.cells[at]]]);
    changes.locks = [...(transaction.locks || [])].flatMap(([index, old]) => {
      const next = active.doorLocks[index] || 0;
      return old === next ? [] : [[index, old, next]];
    });
    if (changes.length || changes.locks.length) {
      undo.push(changes);
      if (undo.length > 80) undo.shift();
      redo = [];
      updateDirty();
    }
    updateDetails();
  }

  function step(from, to, column) {
    const change = from.pop();
    if (!change) return;
    if (change.placement) {
      const { group, slot, before, after } = change.placement;
      group.rows[slot] = column === 1 ? before : after;
      if (group.kind === 'crate') requestDraw();
      input.placement.refresh();
    } else if (change.enemy) {
      const { slot, choice, before, after } = change.enemy;
      active.enemies[slot].starts[choice] = column === 1 ? before : after;
    } else if (change.addEnemy) {
      const { before, after, rows } = change.addEnemy;
      active.enemyCount = column === 1 ? before : after;
      for (const row of rows) active.enemies[row.slot].starts = (column === 1 ? row.before : row.after).slice();
    } else if (change.player) {
      active.playerStart = change.player[column - 1];
    } else if (change.drop) {
      const { slot, dropSlot, before, after } = change.drop;
      active.enemyGear[slot].drops[dropSlot] = column === 1 ? before : after;
    } else if (change.equipment) {
      const { slot, hand, before, after } = change.equipment;
      active.enemyEquipment[slot][hand].itemId = column === 1 ? before : after;
    } else if (change.enemyProfile) {
      const { slot, key, before, after } = change.enemyProfile;
      active.enemyProfiles[slot].values[key] = column === 1 ? before : after;
    } else if (change.enemyRoute) {
      const { slot, before, after } = change.enemyRoute;
      active.enemyRoutes[slot] = column === 1 ? before : after;
    } else if (change.mapItem) {
      const { index, before, after } = change.mapItem;
      setMapItem(index, column === 1 ? before : after);
    } else if (change.crateLock) {
      const { index, before, after } = change.crateLock;
      active.crateLocks[index] = column === 1 ? before : after;
    } else {
      for (const delta of change) setCell(delta[0], delta[column]);
      for (const [index, before, after] of change.locks || []) updateLock(index, column === 1 ? before : after);
      requestDraw();
    }
    to.push(change);
    updateDirty();
    updateDetails();
    input.updatePreview();
  }

  function fillExact(start, tx) {
    const previous = cellValue(start, layer);
    if (previous === brush || (layer.key === 'structure' && brush === active.gameplay?.sapTrees?.sick)) return;
    const pending = [start];
    while (pending.length) {
      const i = pending.pop();
      if (cellValue(i, layer) !== previous) continue;
      write(i, layer, brush, tx);
      const x = i % active.width, y = Math.floor(i / active.width);
      if (x > 0) pending.push(i - 1);
      if (x + 1 < active.width) pending.push(i + 1);
      if (y > 0) pending.push(i - active.width);
      if (y + 1 < active.height) pending.push(i + active.width);
    }
  }

  function showPalette() {
    const fragment = document.createDocumentFragment();
    input.animatedSwatches = [];
    for (const id of layer.values ?? Array.from({ length: layer.max - layer.min + 1 }, (_, i) => layer.min + i)) {
      if ((id === layer.empty && layer.offset != null) || (layer.key === 'structure' && id === active.gameplay?.sapTrees?.sick)) continue;
      const swatch = button('', () => input.selectTile(id), layer.label + ' ' + id);
      swatch.className = 'map-swatch' + (id === brush ? ' on' : '');
      swatch.dataset.value = id;
      swatch.setAttribute('aria-label', swatch.title);
      if (layer.offset != null) {
        const tile = make('canvas');
        drawSwatch(tile, layer, id);
        if (animatedTiles.has(layer.offset + id)) input.animatedSwatches.push({ tile, id });
        swatch.append(tile);
      }
      swatch.append(make('span', { textContent: id }));
      fragment.append(swatch);
    }
    input.palette.replaceChildren(fragment);
  }
  function pick(value) {
    brush = value;
    remember('brushLayer', layer.key);
    remember('brush', value);
    input.brush.value = value;
    input.previewValue = value;
    input.recolorBrush = window.JAMapPreview.renderBrush(input.preview, active, layer, value, paletteColors);
    const palette = input.palette;
    palette.querySelector('.on')?.classList.remove('on');
    const swatch = palette.querySelector(`[data-value="${value}"]`);
    if (swatch) {
      swatch.classList.add('on');
      // Scroll only the tile grid, leaving the map and the rest of the sidebar in place.
      if (swatch.offsetTop < palette.scrollTop || swatch.offsetTop + swatch.offsetHeight > palette.scrollTop + palette.clientHeight)
        palette.scrollTop = swatch.offsetTop + (swatch.offsetHeight - palette.clientHeight) / 2;
    }
    input.updateMaterialSelection();
    input.updatePreview();
  }

  function payload(sector = active.sector) {
    const placementEdits = (active.placements ?? []).map(group => ({
      name: group.name,
      edits: group.rows.flatMap((row, slot) => {
        const old = group.stockRows[slot];
        const keys = ['index', 'itemId', 'quantity', 'condition', 'structureId'];
        const fields = keys.filter(key => row[key] !== old[key]);
        return fields.length ? [{ slot, ...Object.fromEntries(fields.map(key => [key, row[key]])) }] : [];
      }),
    }));
    const locks = lockEdits(active.baseDoorLocks, active.doorLocks);
    const crateLocks = lockEdits(active.baseCrateLocks, active.crateLocks);
    const enemies = active.enemies?.flatMap(row => row.starts.flatMap((index, choice) =>
      index === active.baseEnemyStarts[row.slot][choice] ? [] : [{ slot: row.slot, choice, index }])) ?? [];
    const playerStart = active.playerStart === active.savedPlayerStart ? undefined : active.playerStart;
    const drops = snapshotDrops().flatMap((rows, slot) => rows.flatMap((row, dropSlot) => {
      const old = active.baseDrops[slot][dropSlot];
      return row.itemId === old.itemId && row.quantity === old.quantity && row.condition === old.condition
        ? [] : [{ slot, dropSlot, ...row }];
    }));
    const equipment = snapshotEquipment().flatMap((hands, slot) => hands.flatMap((itemId, hand) =>
      itemId === active.baseEquipment[slot][hand] ? [] : [{ slot, hand, itemId }]));
    const enemyProfiles = snapshotProfiles().flatMap((profile, slot) => {
      const values = Object.fromEntries(Object.entries(profile).filter(([key, value]) => active.baseProfiles[slot][key] !== value));
      return Object.keys(values).length ? [{ slot, values }] : [];
    });
    const routes = routeState(), traps = trapState();
    return { sector, environment: active.environment, cells: active.cells.slice(), placements: placementEdits, locks, crateLocks, enemies, playerStart, drops, equipment, enemyProfiles, mapItems: mapItemEdits(),
      ...(routes === active.savedRouteState ? {} : { enemyRoutes: JSON.parse(routes) }),
      ...(traps === active.savedTrapState ? {} : { mapTraps: JSON.parse(traps) }),
      ...(active.enemyCount === active.savedEnemyCount ? {} : { enemyCount: active.enemyCount }) };
  }

  function placementEditor(stage) {
    const groups = active.placements || [];
    if (!groups.length) return { element: document.createDocumentFragment(), refresh() {} };
    const selector = make('select', { title: 'Map placement type' },
      ...groups.map((group, i) => option(i, group.kind === 'item' ? 'Mission items' : 'Mission crates')));
    const slotList = make('select', { title: 'Placement slot' });
    const controls = make('div', { className: 'map-placement-controls' });
    const element = rememberToggle('map.placements', make('details', { className: 'map-placements' },
      make('summary', { textContent: 'Mission placements' }), selector, slotList, controls));
    function refresh() {
      const group = groups[Number(selector.value)] || groups[0];
      const chosen = Number(slotList.value) || 0;
      slotList.replaceChildren(...group.rows.map(row => {
        const description = group.kind === 'item'
          ? (window.JA_DATA.items[row.itemId]?.name || 'Item ' + row.itemId)
          : 'Crate ' + row.structureId;
        return option(row.slot, (row.slot + 1) + '. ' + (row.index == null ? 'Unused' : description));
      }));
      slotList.value = Math.min(chosen, group.rows.length - 1);
      const slot = Number(slotList.value), row = group.rows[slot];
      const index = row.index;
      function change(fields) {
        const after = { ...row, ...fields };
        if (Object.keys(fields).every(key => row[key] === fields[key])) return;
        group.rows[slot] = after;
        if (group.kind === 'crate') requestDraw();
        undo.push({ placement: { group, slot, before: row, after } });
        if (undo.length > 80) undo.shift();
        redo = [];
        updateDirty();
        refresh();
        updateDetails();
      }
      function numeric(label, key, min, max) {
        const field = make('input', { type: 'number', min, max, value: row[key], step: 1 });
        field.onchange = () => {
          const value = Number(field.value);
          if (Number.isInteger(value) && value >= min && value <= max) change({ [key]: value });
          else field.value = row[key];
        };
        return make('label', {}, label, field);
      }
      const location = make('p', {
        textContent: index == null ? 'Placement unused' : 'X ' + (index % active.width) + ' · Y ' + Math.floor(index / active.width),
      });
      const center = button('Show on map', () => {
        if (index == null) return;
        selected = index;
        updateDetails();
        const viewport = stage.parentElement, width = stage.clientWidth, height = stage.clientHeight;
        viewport.scrollLeft = (index % active.width + .5) * width / active.width - viewport.clientWidth / 2;
        viewport.scrollTop = (Math.floor(index / active.width) + .5) * height / active.height - viewport.clientHeight / 2;
      });
      center.disabled = index == null;
      if (group.kind === 'item') {
        const place = button('Place at selected cell', () => {
          if (!selected || !row.itemId || !row.quantity) {
            input.status.textContent = 'Choose a cell, an item and a positive quantity.';
            return;
          }
          change({ index: selected });
        });
        const disable = button('Remove placement', () => change({ index: null }));
        disable.disabled = index == null;
        controls.replaceChildren(location, center, numeric('Item ID', 'itemId', index == null ? 0 : 1, 255),
          numeric('Quantity', 'quantity', index == null ? 0 : 1, 127), numeric('Condition', 'condition', 0, 255), place, disable);
      } else {
        const types = make('select', { title: 'Crate type' }, ...active.crateStructureIds.map(id => option(id, 'Crate ' + id)));
        types.value = row.structureId;
        types.disabled = index == null;
        types.onchange = () => change({ structureId: Number(types.value) });
        controls.replaceChildren(location, center, types, make('p', { textContent: 'Right-click the crate to edit its opening difficulty.' }));
      }
    }
    selector.onchange = () => { slotList.value = 0; refresh(); };
    slotList.onchange = refresh;
    refresh();
    return { element, refresh };
  }

  function entityEditor(stage, status, at) {
    const rows = active.enemies ?? [];
    const startsEnabled = make('input', { type: 'checkbox', checked: active.playerStart != null && settings.playerStart !== false,
      disabled: active.playerStart == null });
    function setPlayerStart() {
      if (selected === active.playerStart) return;
      const previous = active.playerStart;
      active.playerStart = selected;
      undo.push({ player: [previous, selected] });
      if (undo.length > 80) undo.shift();
      redo = [];
      startsEnabled.checked = true;
      remember('playerStart', true);
      updateDirty();
      updateDetails();
    }
    const enemiesEnabled = make('input', { type: 'checkbox', checked: Boolean(rows.length) && settings.enemyStarts !== false, disabled: !rows.length });
    const enemyVariant = make('select', { title: 'Native enemy placement variant' }, option(1, 'Roster A'), option(2, 'Roster B'));
    const enemyChoice = make('select', { title: 'Possible starting position' },
      option(0, 'Start 1'), option(1, 'Start 2'), option(2, 'Start 3'));
    enemyVariant.value = setting('enemyRoster', ['1', '2'], '1');
    enemyChoice.value = setting('enemyChoice', ['0', '1', '2'], '0');
    let enemyNumber = 0, move = null, menuAnchor, menuDrag;
    let patrolSlot = null;
    const patrolControls = make('section', { className: 'map-patrol-controls', ariaLabel: 'Patrol route' });
    const layer = make('div', { className: 'map-entity-pins' });
    const menu = make('div', { className: 'map-entity-menu', popover: 'auto' });
    menu.setAttribute('aria-label', 'Map entity actions');
    menu.onpointerdown = event => {
      const handle = event.target.closest('.map-menu-handle');
      if (!handle || event.button !== 0) return;
      const box = menu.getBoundingClientRect();
      menuDrag = { pointer: event.pointerId, x: event.clientX - box.left, y: event.clientY - box.top };
      menu.setPointerCapture(event.pointerId);
      menu.classList.add('dragging');
      event.preventDefault();
    };
    menu.onpointermove = event => {
      if (menuDrag?.pointer !== event.pointerId) return;
      menuAnchor = { x: event.clientX - menuDrag.x, y: event.clientY - menuDrag.y };
      placeMenu();
    };
    menu.onlostpointercapture = () => {
      menuDrag = null;
      menu.classList.remove('dragging');
    };
    const count = () => active.enemyCount ?? active.enemyPreviewCount;
    const gear = active.enemyGear ?? [];
    const itemName = id => window.JA_DATA.items[id]?.name || 'Item ' + id;
    const itemChoices = (active.dropItemRules ?? []).filter(rule => rule?.id > 0);
    const firstAdded = window.JA_DATA.firstAddedItem ?? 136;
    function itemSelect(choices, ...options) {
      const added = make('optgroup', { label: 'Added items' });
      added.dataset.pickerHeading = 'true';
      for (const { id } of choices) {
        const entry = option(id, itemName(id));
        if (id >= firstAdded) added.append(entry);
        else options.push(entry);
      }
      if (added.children.length) options.push(added);
      return make('select', {}, ...options);
    }
    const itemPicker = (field, label) => window.JAMapItemPicker.create(field, label, id => window.JAMAPS.itemSprite?.(id));
    const equipment = active.enemyEquipment ?? [];
    const profiles = active.enemyProfiles ?? [];
    const profileFields = active.enemyProfileFields;
    const dgArt = active.deadlyGamesEditorSprites ?? {};
    function dgArrow(direction, label, action) {
      const control = button(direction === 'previous' ? '←' : '→', action, label);
      control.setAttribute('aria-label', label);
      if (dgArt[direction]) {
        control.classList.add('map-dg-arrow');
        control.replaceChildren(make('img', { src: dgArt[direction], alt: '', draggable: false }));
      }
      return control;
    }
    function enemyProfileControls(slot) {
      const profile = profiles[slot];
      const original = profile.original[Number(enemyVariant.value) - 1];
      const details = make('section', { className: 'map-enemy-profile', ariaLabel: 'Facing, tactics, stats and armour' });
      function change(key, value) {
        const before = profile.values[key];
        if (before === value) return true;
        const next = { ...profile.values, [key]: value };
        if (next.health != null && next.maxHealth != null && next.health > next.maxHealth) {
          status.textContent = 'Current health cannot exceed maximum health.';
          return false;
        }
        profile.values[key] = value;
        undo.push({ enemyProfile: { slot, key, before, after: value } });
        if (undo.length > 80) undo.shift();
        redo = [];
        status.textContent = '';
        updateDirty();
        updateDetails();
        return true;
      }
      const behaviour = make('div', { className: 'map-profile-behaviour' });
      const stats = make('div', { className: 'map-profile-stats' });
      for (const field of profileFields.stats) {
        const value = profile.values[field.key];
        if (field.key === 'facing') {
          const arrows = ['↑', '↗', '→', '↘', '↓', '↙', '←', '↖'];
          const facing = make('div', { className: 'map-facing-grid', role: 'group', ariaLabel: 'Initial facing' });
          const directions = [8, 1, 2, 7, 0, 3, 6, 5, 4].map(direction => {
            const name = direction ? field.options[direction - 1] : 'Use default facing';
            const control = button(direction ? arrows[direction - 1] : '·', () => {
              change(field.key, direction || null);
              updateFacing();
            }, name);
            control.setAttribute('aria-label', name);
            if (direction && dgArt.facing?.[direction - 1]) {
              control.replaceChildren(make('img', { src: dgArt.facing[direction - 1], alt: '', draggable: false }));
            }
            return { direction, control };
          });
          function updateFacing() {
            const chosen = profile.values.facing;
            const sprite = active.deploymentSprites?.enemyFacing?.[(chosen ?? original.facing) - 1] ?? active.deploymentSprites?.enemy;
            for (const { direction, control } of directions) {
              control.setAttribute('aria-pressed', String(direction === (chosen ?? 0)));
              if (!direction && sprite) control.replaceChildren(make('img', { src: sprite, alt: '', draggable: false }));
            }
          }
          facing.append(...directions.map(({ control }) => control));
          updateFacing();
          behaviour.append(make('div', { className: 'map-facing-controls' }, make('span', { textContent: 'Initial facing' }), facing));
          continue;
        }
        if (field.options) {
          const initial = field.options[original[field.key] - field.min];
          const choices = field.order ?? field.options.map((_, i) => i + field.min);
          const select = make('select', { ariaLabel: field.label },
            option('', initial ? 'Game default · ' + initial : 'Game default'),
            ...choices.map(value => option(value, field.options[value - field.min])));
          select.value = value ?? '';
          select.onchange = () => change(field.key, select.value === '' ? null : Number(select.value));
          behaviour.append(make('label', {}, field.label, select));
        } else {
          const number = make('input', { type: 'number', min: field.min, max: field.max, step: 1,
            value: value ?? '', placeholder: String(original[field.key]), title: 'Blank keeps the game default' });
          number.onchange = () => {
            const next = number.value === '' ? null : number.valueAsNumber;
            if (!number.validity.valid || !change(field.key, next)) number.value = profile.values[field.key] ?? '';
          };
          stats.append(make('label', {}, field.label, number));
        }
      }
      const armour = make('div', { className: 'map-profile-behaviour' });
      for (const field of profileFields.armour) {
        const id = original[field.key];
        const stock = option('stock', id ? 'Game default · ' + itemName(id) : 'Game default');
        stock.dataset.itemId = id;
        const select = itemSelect(itemChoices.filter(item => profileFields.armourOptions[field.key].includes(item.id)),
          stock, option(0, 'None'));
        select.value = profile.values[field.key] ?? 'stock';
        select.onchange = () => change(field.key, select.value === 'stock' ? null : Number(select.value));
        armour.append(make('div', { className: 'map-enemy-hand' },
          make('span', { textContent: field.label }), itemPicker(select, field.label).root));
      }
      details.append(behaviour, stats, armour);
      return details;
    }
    const handControls = ['Main Hand', 'Secondary Hand'].map((label, hand) => {
      const stock = option('stock', 'Game default');
      const field = itemSelect(itemChoices.filter(rule => rule.stackSize > 0), stock, option(0, 'Empty hand'));
      const picker = itemPicker(field, label);
      field.onchange = () => {
        const slot = enemyNumber, entry = equipment[slot][hand];
        const itemId = field.value === 'stock' ? null : Number(field.value);
        if (itemId === entry.itemId) return;
        undo.push({ equipment: { slot, hand, before: entry.itemId, after: itemId } });
        if (undo.length > 80) undo.shift();
        redo = [];
        entry.itemId = itemId;
        status.textContent = '';
        updateDirty();
        updateDetails();
      };
      return { stock, field, picker, row: make('div', { className: 'map-enemy-hand' }, make('span', { textContent: label }), picker.root) };
    });
    const equipmentControls = make('fieldset', { className: 'map-enemy-equipment' },
      make('legend', { textContent: 'Starting equipment' }), ...handControls.map(control => control.row));
    const dropHint = make('p', { className: 'map-item-source', textContent: 'Compatible rounds in any slot are used as ammunition. Unused rounds can drop.' });
    const dropRows = (gear[0]?.drops ?? []).map((_, slot) => {
      const stock = option('stock', 'Empty');
      const item = itemSelect(itemChoices, make('optgroup', { label: 'Roster default' }, stock), option(0, 'No drop'));
      const picker = itemPicker(item, 'Drop ' + (slot + 1) + ' item');
      const units = make('input', { type: 'number' });
      const condition = make('input', { type: 'number', min: -100, max: 100 });
      for (const [name, control] of [['item', item], ['units', units], ['condition', condition]]) {
        control.setAttribute('aria-label', 'Drop ' + (slot + 1) + ' ' + name);
        control.onchange = () => editDrop(slot, control);
      }
      const row = make('tr', {}, make('th', { scope: 'row', textContent: slot + 1 }),
        ...[picker.root, units, condition].map(control => make('td', {}, control)));
      return { row, stock, item, picker, units, condition };
    });
    const dropControls = make('table', { className: 'map-enemy-drops' },
      make('caption', { textContent: 'Enemy drops' }),
      make('thead', {}, make('tr', {}, ...['Slot', 'Item', 'Qty', 'Condition'].map(textContent =>
        make('th', { scope: 'col', textContent })))),
      make('tbody', {}, ...dropRows.map(({ row }) => row)));
    const stackLimit = itemId => Math.max(1, Math.min(5, active.dropItemRules[itemId]?.stackSize ?? 1));
    function dropAmmo(itemId) {
      if (itemId !== 57 || !active.dropItemRules[142]?.stackSize) return itemId;
      const variant = Number(enemyVariant.value) - 1;
      return equipment[enemyNumber]?.some(hand => [136, 137].includes(hand.itemId ?? hand.original[variant])) ? 142 : itemId;
    }
    function editDrop(dropSlot, source) {
      const slot = enemyNumber;
      const { item, units, condition: conditionField } = dropRows[dropSlot];
      const old = gear[slot]?.drops[dropSlot];
      if (!old) return;
      const itemId = item.value === 'stock' ? null : dropAmmo(Number(item.value));
      if (source === item && itemId === old.itemId) {
        refreshDrops();
        return;
      }
      let quantity = itemId === null ? null : 0;
      let condition = itemId === null ? null : 0;
      if (itemId) {
        const limit = stackLimit(itemId);
        quantity = source === item ? (limit > 1 ? 1 : active.dropItemRules[itemId].unitsWhenNew)
          : limit > 1 ? Number(units.value) : old.quantity;
        condition = source === item ? 100 : Number(conditionField.value);
        if (!Number.isInteger(quantity) || (limit > 1 && (quantity < 1 || quantity > limit)) ||
            !Number.isInteger(condition) || condition < -100 || condition > 100) {
          status.textContent = 'Use the item’s valid units and condition range.';
          refreshDrops();
          return;
        }
      }
      if (itemId === old.itemId && quantity === old.quantity && condition === old.condition) return;
      const next = { ...old, itemId, quantity, condition, overridden: itemId !== null };
      gear[slot].drops[dropSlot] = next;
      undo.push({ drop: { slot, dropSlot, before: old, after: next } });
      if (undo.length > 80) undo.shift();
      redo = [];
      status.textContent = '';
      updateDirty();
      updateDetails();
    }
    function validEnemyCell() {
      const ground = active.cells[selected * active.stride];
      const structure = active.cells[selected * active.stride + 1];
      if (ground >= 108 && structure !== 28 && structure !== 31) {
        status.textContent = 'Choose a land tile or bridge for an enemy start.';
        return false;
      }
      if (structure && [6, 7, 8].includes(active.atlas.classes.structure[structure])) {
        status.textContent = 'Choose a clear cell for the enemy start.';
        return false;
      }
      return true;
    }
    function changeStart(row, choice) {
      const previous = row.starts[choice];
      if (previous === selected || !validEnemyCell()) return;
      if (rows.some(other => other !== row && other.variant === row.variant && other.number <= count() &&
          other.starts.includes(selected))) {
        status.textContent = 'This tile already has an enemy start in this roster.';
        return;
      }
      row.starts[choice] = selected;
      undo.push({ enemy: { slot: row.slot, choice, before: previous, after: selected } });
      if (undo.length > 80) undo.shift();
      redo = [];
      status.textContent = '';
      enemiesEnabled.checked = true;
      remember('enemyStarts', true);
      updateDirty();
      updateDetails();
    }
    function addEnemy(index) {
      const before = active.enemyCount, after = count() + 1;
      if (!rows.length || after > 8) return;
      selected = index;
      if (!validEnemyCell()) return;
      if (rows.some(row => row.number < after && row.starts.includes(index))) {
        status.textContent = 'This tile already has an enemy start.';
        return;
      }
      const changes = rows.filter(row => row.number === after).map(row => {
        const old = row.starts.slice();
        row.starts = [index, index, index];
        return { slot: row.slot, before: old, after: row.starts.slice() };
      });
      active.enemyCount = after;
      undo.push({ addEnemy: { before, after, rows: changes } });
      if (undo.length > 80) undo.shift();
      redo = [];
      enemiesEnabled.checked = true;
      remember('enemyStarts', true);
      status.textContent = 'Enemy ' + after + ' added. The campaign will start with ' + after + ' enemies in this sector.';
      updateDirty();
      updateDetails();
    }
    const panel = make('details', { className: 'map-entities', open: settings.deploymentPanel === true,
      hidden: !rows.length && startsEnabled.disabled },
      make('summary', { textContent: 'Map markers' }),
      make('label', { hidden: !rows.length }, enemiesEnabled, ' Enemy starts'),
      make('label', { hidden: startsEnabled.disabled }, startsEnabled, ' Player entry anchor'));
    panel.ontoggle = () => remember('deploymentPanel', panel.open);
    enemyVariant.setAttribute('aria-label', 'Enemy roster variant');
    const rosterButtons = equipment.map((_, slot) => button('', () => openRosterEnemy(slot), 'Edit enemy inventory'));
    const rosterCount = make('span', { className: 'map-roster-count' });
    const roster = make('details', { className: 'map-enemy-roster', hidden: !rows.length },
      make('summary', {}, 'Enemy roster', rosterCount),
      make('div', { className: 'map-entity-options' }, enemyVariant, enemyChoice),
      make('div', { className: 'map-roster-list' }, ...rosterButtons));
    let rosterKey;
    function setRosterMode(painting) {
      if (roster.hidden) return;
      rosterKey = painting ? 'paintRosterOpen' : 'rosterOpen';
      roster.open = settings[rosterKey] ?? !painting;
    }
    roster.ontoggle = () => {
      remember(rosterKey, roster.open);
      if (roster.open) refreshRoster();
    };
    stage.append(layer, menu);
    const maxCells = active.width * active.height;
    const isCell = id => Number.isInteger(id) && id >= 0 && id < maxCells;
    const locText = index => 'X ' + (index % active.width) + ' · Y ' + Math.floor(index / active.width);
    let pins = [], itemLocations = new Map();
    function pin(index, type, title, data, label, itemSprite, tactical) {
      const x = index % active.width, y = Math.floor(index / active.width);
      const facing = type === 'enemy' && profiles[data.number - 1]?.values.facing;
      const sprite = itemSprite ?? active.deploymentSprites?.enemyFacing?.[facing - 1] ?? active.deploymentSprites?.[type];
      const node = make('span', { className: 'map-entity-pin map-entity-' + type, title });
      if (sprite) {
        node.style.width = (type === 'item' ? (tactical ? 1 : 0.65) / active.width : 20 / (active.width * active.atlas.tileWidth)) * 100 + '%';
        node.append(make('img', { src: sprite, alt: title, draggable: false }));
      } else {
        node.textContent = label ?? title;
        if (type === 'item') node.classList.add('map-entity-item-fallback');
      }
      if (type === 'enemy' && data.number > count()) node.classList.add('map-entity-reserve');
      node.style.left = (x + .5) / active.width * 100 + '%';
      node.style.top = (y + .5) / active.height * 100 + '%';
      pins.push({ index, node, type, title, data });
    }
    function doorLockMarker({ index, code, type, dx, dy }) {
      const { tileWidth, tileHeight } = active.atlas;
      const title = 'Locked door · ' + (type === 'padlock' ? 'Padlock key ' : 'Door key ') +
        (type === 'padlock' ? code - 100 : code) + ' · ' + locText(index);
      const sprite = active.doorLockSprites?.[type];
      const marker = sprite
        ? make('img', { className: 'map-lock-marker', src: sprite, alt: title, draggable: false })
        : make('span', { className: 'map-lock-marker map-lock-fallback', role: 'img', ariaLabel: title, textContent: '🔒' });
      marker.dataset.cell = index;
      marker.style.left = (index % active.width * tileWidth + dx) / (active.width * tileWidth) * 100 + '%';
      marker.style.top = (Math.floor(index / active.width) * tileHeight + dy) / (active.height * tileHeight) * 100 + '%';
      marker.style.width = 14 / (active.width * tileWidth) * 100 + '%';
      return marker;
    }
    function beginMove(action, label) {
      menu.hidePopover();
      move = action;
      status.textContent = 'Click the destination for ' + label + '. Press Esc to cancel.';
      stage.querySelector('canvas').focus({ preventScroll: true });
    }
    function changePatrol(slot, after) {
      const before = active.enemyRoutes[slot];
      if (JSON.stringify(before) === JSON.stringify(after)) return;
      active.enemyRoutes[slot] = after;
      undo.push({ enemyRoute: { slot, before, after } });
      if (undo.length > 80) undo.shift();
      redo = [];
      updateDirty();
      updateDetails();
    }
    function placeWaypoint(slot, position, tile) {
      const points = active.enemyRoutes[slot];
      if (points.some((point, i) => point === tile && i !== position)) {
        status.textContent = 'That tile already has a patrol point.';
        return;
      }
      const next = points.slice();
      next[position] = tile;
      status.textContent = '';
      changePatrol(slot, next);
    }
    function refreshPatrolControls() {
      const slot = patrolSlot;
      const points = active.enemyRoutes[slot];
      const place = position => beginMove(() => {
        placeWaypoint(slot, position, selected);
        menu.showPopover();
        placeMenu();
      }, 'waypoint ' + (position + 1));
      const add = button('Add waypoint', () => place(points.length));
      add.disabled = points.length >= active.maxPatrolWaypoints;
      const reorder = (from, to) => {
        const next = points.slice();
        [next[from], next[to]] = [next[to], next[from]];
        changePatrol(slot, next);
      };
      patrolControls.replaceChildren(make('strong', { textContent: 'Patrol route' }), add,
        ...points.map((index, i) => {
          const up = dgArrow('previous', 'Move waypoint earlier', () => reorder(i, i - 1));
          const down = dgArrow('next', 'Move waypoint later', () => reorder(i, i + 1));
          up.disabled = i === 0;
          down.disabled = i === points.length - 1;
          up.setAttribute('aria-label', 'Move waypoint ' + (i + 1) + ' earlier');
          down.setAttribute('aria-label', 'Move waypoint ' + (i + 1) + ' later');
          return make('div', { className: 'map-patrol-row' },
            button((i + 1) + ' · ' + locText(index), () => place(i)), up, down,
            action('remove', 'Remove waypoint ' + (i + 1), () => changePatrol(slot, points.filter((_, position) => position !== i))));
        }));
    }
    function patrolOverlay() {
      const variant = Number(enemyVariant.value);
      const slot = rows[patrolSlot]?.variant === variant ? patrolSlot
        : rows.find(row => row.variant === variant && active.enemyRoutes?.[row.slot]?.length)?.slot;
      const points = active.enemyRoutes?.[slot];
      if (!points?.length) return [];
      const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
      svg.setAttribute('class', 'map-patrol-line');
      svg.setAttribute('viewBox', `0 0 ${active.width} ${active.height}`);
      svg.setAttribute('preserveAspectRatio', 'none');
      svg.setAttribute('aria-hidden', 'true');
      const line = document.createElementNS(svg.namespaceURI, 'polyline');
      const center = index => [index % active.width + .5, Math.floor(index / active.width) + .5];
      function drawRoute(route) {
        line.setAttribute('points', [...route, route[0]].map(index => center(index).join(',')).join(' '));
      }
      drawRoute(points);
      svg.append(line);
      return [svg, ...points.map((index, i) => {
        const marker = make('span', { className: 'map-entity-pin map-patrol-point', textContent: String(i + 1),
          title: 'Drag waypoint ' + (i + 1) });
        if (dgArt.waypoint) {
          marker.classList.add('map-patrol-original');
          marker.style.backgroundImage = `url(${dgArt.waypoint})`;
        }
        function position(tile) {
          const [x, y] = center(tile);
          marker.style.left = x / active.width * 100 + '%';
          marker.style.top = y / active.height * 100 + '%';
        }
        function destination(event) {
          const hit = document.elementFromPoint(event.clientX, event.clientY);
          return hit === stage.firstElementChild || (layer.contains(hit) && hit.matches('.map-patrol-point')) ? at(event) : null;
        }
        position(index);
        marker.onpointerdown = event => {
          if (event.button !== 0 || !event.isPrimary || move) return;
          event.stopPropagation();
          event.preventDefault();
          marker.setPointerCapture(event.pointerId);
          marker.classList.add('dragging');
          stage.querySelector('canvas').focus({ preventScroll: true });
        };
        marker.onpointermove = event => {
          if (!marker.hasPointerCapture(event.pointerId)) return;
          const tile = destination(event) ?? index;
          const preview = points.slice();
          preview[i] = tile;
          position(tile);
          drawRoute(preview);
        };
        marker.onpointerup = event => {
          if (!marker.hasPointerCapture(event.pointerId)) return;
          const tile = destination(event);
          marker.releasePointerCapture(event.pointerId);
          if (tile != null && tile !== index) placeWaypoint(slot, i, tile);
        };
        marker.onlostpointercapture = () => {
          marker.classList.remove('dragging');
          position(index);
          drawRoute(points);
        };
        return marker;
      })];
    }
    function applyItemEdit(index, entry, fields) {
      let change;
      if (entry?.source === 'mission') {
        const group = active.placements.find(group => group.name === entry.group);
        const { slot } = entry, before = group.rows[slot];
        const after = { ...before, ...fields, condition: fields.condition & 255, index: fields.itemId ? index : null };
        group.rows[slot] = after;
        change = { placement: { group, slot, before, after } };
      } else {
        const before = active.itemLocations.find(item => item.index === index);
        const source = active.sector === 60 ? 'starting-supplies' : 'xra';
        const after = fields.itemId ? { revealState: source === 'xra' ? -1 : 0, ...before, ...fields, index, source } : null;
        if (after?.trap && after.trap.itemId !== after.itemId) delete after.trap;
        setMapItem(index, after);
        change = { mapItem: { index, before, after } };
      }
      undo.push(change);
      if (undo.length > 80) undo.shift();
      redo = [];
      status.textContent = '';
      updateDirty();
      updateDetails();
      if (change.placement) input.placement.refresh();
    }
    function itemFields(entity, entry) {
      const mission = entry?.source === 'mission';
      const placed = Boolean(entry?.itemId);
      const item = itemSelect(itemChoices, option(0, placed ? 'No item' : 'Choose item…'));
      item.setAttribute('aria-label', 'Map item');
      if (placed && ![...item.options].some(choice => Number(choice.value) === entry.itemId)) {
        item.append(option(entry.itemId, itemName(entry.itemId)));
      }
      item.value = entry?.itemId ?? 0;
      const capacityReached = !entry && active.itemLocations.length >= active.itemCapacity;
      item.disabled = capacityReached;
      item.onchange = () => {
        const itemId = Number(item.value);
        if (itemId === (entry?.itemId ?? 0)) return;
        const rule = active.dropItemRules[itemId];
        const minimum = mission || rule?.stackSize > 1 ? 1 : 0;
        const maximum = rule?.stackSize > 1 ? Math.min(5, rule.stackSize) : 127;
        const quantity = itemId ? Math.max(minimum, Math.min(maximum, rule?.unitsWhenNew ?? 1)) : 0;
        const key = itemId === DoorKey || itemId === PadlockKey;
        const hazard = !mission && active.sector !== 60 && (itemId === NativeRadio || itemId === NativeCharge);
        applyItemEdit(entity.index, entry, {
          itemId, quantity: key ? 1 : hazard ? 2 : quantity, condition: key ? 1 : hazard ? -90 : itemId ? 100 : 0,
          ...(hazard ? { revealState: -1 } : {}),
        });
        showActions(entity);
        menu.querySelector('.map-item-fields .map-item-picker-trigger')?.focus();
      };
      const native = entry?.source === 'xra';
      const mine = native && entry.itemId === 19;
      const row = make('div', { className: 'map-item-fields' }, itemPicker(item, 'Map item').root);
      if (!placed) {
        if (capacityReached) return make('p', { textContent: 'All native item slots in this sector are in use.' });
        if (!mission && active.sector >= 1 && active.sector <= 59) {
          const place = (itemId, kind) => {
            const index = entity.index;
            applyItemEdit(index, null, { itemId, quantity: 1, condition: 100, revealState: kind === 3 ? 0 : -1,
              trap: { index, itemId, kind, level: kind === 2 ? 25 : 0, channel: 1 } });
            showActions(entity);
          };
          row.append(make('div', { className: 'map-item-traps' },
            button('Place linked charge', () => place(33, 2)), button('Place linked switch', () => place(64, 3)),
            button('Place linked step trigger', () => place(64, 4))));
          const nativeHazard = itemId => {
            applyItemEdit(entity.index, null, { itemId, quantity: 2, condition: -90, revealState: -1 });
            showActions(entity);
          };
          row.append(make('div', { className: 'map-item-traps' },
            button('Place radio trigger', () => nativeHazard(NativeRadio)),
            button('Place radio-linked charge', () => nativeHazard(NativeCharge))));
        }
        return row;
      }
      const condition = (entry.condition << 24) >> 24;
      const stack = active.dropItemRules[entry.itemId]?.stackSize;
      const key = entry.itemId === DoorKey || entry.itemId === PadlockKey;
      const hazard = native && (entry.itemId === NativeRadio || entry.itemId === NativeCharge);
      const radio = native && entry.itemId === NativeRadio;
      const charge = native && entry.itemId === NativeCharge;
      const detection = mine || radio;
      // JA1 checks both negative ranges. Values below -100 use a second
      // trigger mode; keep that mode when the displayed level is edited.
      const canSetTrap = native && !key && !detection && !charge;
      const nativeTrap = canSetTrap && condition < 0;
      const trapOffset = condition < -100 ? 100 : 0;
      const displayQuality = raw => nativeTrap ? -raw - trapOffset : detection ? Math.abs(raw) : raw;
      const qty = make('input', { type: 'number', min: mission || stack > 1 || charge ? 1 : 0,
        max: charge ? 8 : stack > 1 ? Math.min(5, stack) : 127, value: entry.quantity, step: 1 });
      const health = make('input', { type: 'number', min: key ? 1 : canSetTrap || detection ? 0 : -128,
        max: nativeTrap ? (trapOffset ? 28 : 100) : key ? KeyLimit : detection && condition < 0 ? 128 : 127,
        value: displayQuality(condition), step: 1 });
      let quantity = entry.quantity, quality = condition;
      const conditionLabel = key ? (entry.quantity > 1 ? 'First key number' : 'Key number')
        : nativeTrap ? 'Booby trap level' : detection ? 'Detection' : hazard ? 'Trap condition' : 'Condition';
      for (const [field, label, isQuantity] of [[qty, charge ? 'Blast type' : 'Units', true], [health, conditionLabel, false]]) {
        field.onchange = () => {
          const value = field.valueAsNumber;
          const before = isQuantity ? quantity : displayQuality(quality);
          if (!Number.isInteger(value) || !field.validity.valid) { field.value = before; return; }
          if (value === before) return;
          if (!isQuantity && nativeTrap && value === 0) {
            applyItemEdit(entity.index, entry, { quantity, condition: 100, itemId: entry.itemId });
            showActions(entity);
            return;
          }
          if (isQuantity) quantity = value;
          else quality = nativeTrap ? -trapOffset - value : detection && condition < 0 ? -value : value;
          applyItemEdit(entity.index, entry, { itemId: entry.itemId, quantity, condition: quality });
        };
        row.append(make('label', { title: !isQuantity && mine ? 'Minimum mine detection score' : '' }, label, field));
      }
      if (canSetTrap && !nativeTrap) {
        const crate = window.JAMapEntities.closedCrateAt(active, entity.index);
        const level = make('input', { type: 'number', min: 0, max: crate ? 28 : 100, step: 1, value: 0 });
        level.onchange = () => {
          const value = level.valueAsNumber;
          if (!level.validity.valid || !Number.isInteger(value)) { level.value = 0; return; }
          if (!value) return;
          applyItemEdit(entity.index, entry, { itemId: entry.itemId, quantity, condition: -(crate ? 100 : 0) - value });
          showActions(entity);
        };
        row.append(make('label', { title: 'Zero leaves the item untrapped' }, 'Booby trap level', level));
      }
      if (native) {
        const visibility = make('select', { ariaLabel: 'Visibility' },
          option(-1, 'Hidden'), option(0, 'Revealed on sight'), option(1, 'Visible'));
        if (![-1, 0, 1].includes(entry.revealState)) visibility.append(option(entry.revealState, 'Game default'));
        visibility.value = entry.revealState;
        visibility.onchange = () => applyItemEdit(entity.index, entry,
          { itemId: entry.itemId, quantity, condition: quality, revealState: Number(visibility.value) });
        row.append(make('label', { className: 'map-item-visibility' }, 'Visibility', visibility));
        if (hazard) row.append(make('p', { className: 'map-item-visibility', textContent: entry.itemId === NativeRadio
          ? 'Radio trigger. Stepping on it sets off the radio-linked charges in this sector.'
          : 'Radio-linked charge. A sector radio can set it off. A trapped charge can also detonate when picked up.' }));
        if (entry.trap || (!hazard && ![17, 18, 19].includes(entry.itemId))) row.append(trapFields(entity, entry, nativeTrap));
      }
      return row;
    }
    function trapFields(entity, entry, nativeTrap) {
      const trap = entry.trap;
      const role = make('select', { ariaLabel: 'Trap role' }, option(0, 'None'), option(1, 'Booby-trapped item'));
      if (entry.itemId === 33) role.append(option(2, 'Linked charge'));
      if (entry.itemId === 64) role.append(option(3, 'Linked switch'), option(4, 'Linked step trigger'));
      role.value = trap?.kind ?? 0;
      const level = make('input', { type: 'number', min: 1, max: 100, step: 1, value: trap?.level || 25 });
      const channel = make('select', { ariaLabel: 'Link' }, option(1, '1'), option(2, '2'), option(3, 'Panic'));
      channel.value = trap?.channel || 1;
      const difficulty = make('label', { hidden: !trap || trap.kind >= 3 }, 'Trap difficulty', level);
      const link = make('label', { hidden: !trap || trap.kind === 1 }, 'Link', channel);
      const update = () => {
        const kind = Number(role.value);
        if (!level.validity.valid || !Number.isInteger(level.valueAsNumber)) { level.value = trap?.level || 25; return; }
        const next = kind ? { index: entity.index, itemId: entry.itemId, kind,
          level: kind >= 3 ? 0 : level.valueAsNumber, channel: kind === 1 ? 0 : Number(channel.value) } : null;
        const current = active.itemLocations.find(item => item.index === entity.index);
        applyItemEdit(entity.index, current, { ...current, trap: next,
          ...(kind === 3 && current.trap?.kind !== 3 && current.revealState === -1 ? { revealState: 0 }
            : kind === 4 && current.trap?.kind !== 4 ? { revealState: -1 } : {}) });
        difficulty.hidden = !kind || kind >= 3;
        link.hidden = kind < 2;
      };
      role.onchange = level.onchange = channel.onchange = update;
      return make('div', { className: 'map-item-traps' }, make('label', {}, nativeTrap ? 'Additional trap role' : 'Trap role', role), difficulty, link);
    }
    const menuTitle = textContent => make('strong', {
      className: 'map-menu-handle', textContent, title: 'Drag to move this panel',
    });
    function crateDifficulty(index) {
      const current = () => active.crateLocks[index] ?? 0;
      const level = make('input', { type: 'number', min: 0, max: active.maxCrateDifficulty, step: 1,
        value: current(), title: '0 means unlocked' });
      level.onchange = () => {
        const before = current(), after = level.valueAsNumber;
        if (!level.validity.valid || !Number.isInteger(after)) { level.value = before; return; }
        if (after === before) return;
        active.crateLocks[index] = after;
        undo.push({ crateLock: { index, before, after } });
        if (undo.length > 80) undo.shift();
        redo = [];
        updateDirty();
        updateDetails();
      };
      return make('label', { className: 'map-crate-difficulty' }, 'Opening difficulty (0 = unlocked)', level);
    }
    function doorLockControls(index) {
      const current = () => active.doorLocks[index] ?? 0;
      const type = make('select', { ariaLabel: 'Door lock' }, option('none', 'Unlocked'),
        option('key', 'Door key'), option('padlock', 'Padlock key'));
      const keyNumber = () => current() > KeyLimit ? current() - KeyLimit : current() || 1;
      const number = make('input', { type: 'number', min: 1, max: KeyLimit, step: 1, value: keyNumber() });
      const keyField = make('label', {}, 'Key number', number);
      const placeKey = button('Place matching key', () => {
        const code = current(), padlock = code > KeyLimit;
        beginMove(() => {
          const location = window.JAMapEntities.locationAt(active, selected);
          if (itemLocations.has(selected) || active.itemLocations.length >= active.itemCapacity ||
              !['Ground', 'Crate', 'Container'].includes(location)) {
            status.textContent = 'Choose an empty ground tile or container with a free sector item slot.';
            return;
          }
          applyItemEdit(selected, null, { itemId: padlock ? PadlockKey : DoorKey, quantity: 1,
            condition: padlock ? code - KeyLimit : code, revealState: active.sector === 60 ? 0 : -1 });
        }, 'the key');
      });
      const refreshFields = () => { keyField.hidden = placeKey.hidden = type.value === 'none'; };
      type.value = current() > KeyLimit ? 'padlock' : current() ? 'key' : 'none';
      type.onchange = number.onchange = () => {
        if (!number.validity.valid || !Number.isInteger(number.valueAsNumber)) {
          number.value = keyNumber();
        }
        const code = type.value === 'none' ? 0 : number.valueAsNumber + (type.value === 'padlock' ? KeyLimit : 0);
        if (code !== current()) {
          const transaction = new Map();
          writeDoorLock(index, code, transaction);
          commit(transaction);
        }
        refreshFields();
        placeMenu();
      };
      refreshFields();
      return make('div', { className: 'map-door-lock-fields' }, make('label', {}, 'Door lock', type), keyField, placeKey);
    }
    function showActions(entity) {
      menu.classList.toggle('map-enemy-menu', entity.type === 'enemy');
      const controls = [menuTitle(entity.title)];
      if (entity.type === 'enemy') {
        const row = entity.data, choice = Number(enemyChoice.value);
        enemyNumber = row.number - 1;
        patrolSlot = row.slot;
        refreshEquipment();
        refreshDrops();
        if (row.number > count()) controls.push(make('p', { textContent: 'Reserve start for a larger garrison.' }));
        controls.push(button('Move enemy start', () => beginMove(() => changeStart(row, choice), 'enemy ' + row.number)));
        const inventory = make('div', { className: 'map-enemy-inventory' });
        if (equipment.length) inventory.append(equipmentControls);
        if (dropRows.length) inventory.append(dropHint, dropControls);
        const body = make('div', { className: 'map-enemy-actions' }, inventory);
        if (profiles.length) body.append(enemyProfileControls(enemyNumber));
        controls.push(body);
        if (active.enemyRoutes) {
          refreshPatrolControls();
          controls.push(patrolControls);
        }
      } else if (entity.type === 'player') {
        controls.push(button('Move player entry', () => beginMove(setPlayerStart, 'the player entry')));
      } else if (entity.type === 'door') {
        controls.push(doorLockControls(entity.index));
      } else {
        if (active.crateLocks && window.JAMapEntities.closedCrateAt(active, entity.index)) {
          controls.push(crateDifficulty(entity.index));
        }
        const entries = itemLocations.get(entity.index) ?? [];
        for (const entry of entries) {
          const label = entry.source === 'mission' ? 'Mission item' : 'Sector item';
          controls.push(make('strong', { className: 'map-item-source', textContent: label }), itemFields(entity, entry));
        }
        if (!entries.length) {
          const crate = active.placements?.find(group => group.kind === 'crate')?.rows.find(row => row.index === entity.index);
          const mission = active.placements?.find(group => group.kind === 'item');
          const vacant = crate && mission?.rows[crate.slot];
          const template = vacant?.index === null ? { source: 'mission', group: mission.name, slot: vacant.slot } : null;
          controls.push(itemFields(entity, template));
        }
      }
      menu.replaceChildren(...controls);
      if (entity.type === 'enemy') refresh();
      if (menu.matches(':popover-open')) placeMenu();
    }
    function placeMenu() {
      const left = menuAnchor.before ? menuAnchor.x - menu.offsetWidth - 6 : menuAnchor.x;
      menu.style.left = Math.max(4, Math.min(left, window.innerWidth - menu.offsetWidth - 4)) + 'px';
      menu.style.top = Math.max(4, Math.min(menuAnchor.y, window.innerHeight - menu.offsetHeight - 4)) + 'px';
    }
    function openRosterEnemy(slot) {
      const row = rows.find(row => row.variant === Number(enemyVariant.value) && row.number === slot + 1);
      if (!row) return;
      const index = row.starts[Number(enemyChoice.value)];
      if (isCell(index)) {
        selected = index;
        updateDetails();
      }
      const source = rosterButtons[slot];
      const anchor = source.getBoundingClientRect();
      menuAnchor = { x: anchor.left, y: anchor.top, before: true };
      const title = 'Enemy ' + row.number + (isCell(index) ? ' · ' + locText(index) : '');
      showActions({ index, title, type: 'enemy', data: row });
      if (!menu.matches(':popover-open')) menu.showPopover({ source });
      placeMenu();
      handControls[0]?.picker.root.querySelector('button')?.focus();
    }
    function refreshRoster() {
      const variant = Number(enemyVariant.value) - 1;
      rosterButtons.forEach((entry, slot) => {
        const facing = profiles[slot]?.values.facing;
        const sprite = active.deploymentSprites?.enemyFacing?.[facing - 1] ?? active.deploymentSprites?.enemy;
        const label = 'Enemy ' + (slot + 1);
        const reserve = slot >= count();
        entry.setAttribute('aria-label', 'Edit ' + label + ' inventory' + (reserve ? ', reserve' : ''));
        entry.replaceChildren(
          sprite ? make('img', { className: 'map-roster-soldier', src: sprite, alt: '', draggable: false }) : '',
          make('span', { className: 'map-roster-label' }, make('strong', { textContent: label }),
            reserve ? make('small', { textContent: 'Reserve' }) : ''),
          ...equipment[slot].map(hand => {
            const id = hand.itemId ?? hand.original[variant];
            const name = id ? itemName(id) : 'Empty hand';
            const icon = id && window.JAMAPS.itemSprite?.(id);
            return make('span', { className: 'map-roster-hand', title: name }, icon
              ? make('img', { src: icon, alt: name, draggable: false }) : '–');
          }));
      });
    }
    function hitsAt(event, index, keyboard = false) {
      const hits = pins.filter(pin => {
        if (pin.index === index) return true;
        if (keyboard) return false;
        const box = pin.node.getBoundingClientRect();
        return event.clientX >= box.left && event.clientX < box.right && event.clientY >= box.top && event.clientY < box.bottom;
      }).reverse();
      if (active.itemLocations && !hits.some(hit => hit.type === 'item' && hit.index === index)) {
        const location = window.JAMapEntities.locationAt(active, index);
        if (location === 'Crate' || location === 'Container' || itemLocations.has(index)) {
          hits.push({ index, type: 'item', title: location + ' contents · ' + locText(index) });
        }
      }
      if (active.doorLocks) {
        const door = window.JAMapOpenings.findFeature(index % active.width, Math.floor(index / active.width),
          (x, y) => active.cells[(y * active.width + x) * active.stride + 1], active.width, active.height);
        if (door?.kind === 'door' && door.state === 'closed') {
          const hinge = door.y * active.width + door.x;
          hits.unshift({ index: hinge, type: 'door', title: 'Door lock · ' + locText(hinge) });
        }
      }
      return hits;
    }
    function selectPatrol(event, index) {
      const enemy = hitsAt(event, index).find(hit => hit.type === 'enemy');
      if (enemy) patrolSlot = enemy.data.slot;
    }
    function contextAt(event, index, terrainActions) {
      const keyboard = event.button !== 2;
      const hits = hitsAt(event, index, keyboard);
      menu.classList.remove('map-enemy-menu');
      selected = hits[0]?.index ?? index;
      updateDetails();
      const anchor = keyboard ? input.marker.getBoundingClientRect() : null;
      menuAnchor = { x: anchor ? anchor.right : event.clientX, y: anchor ? anchor.bottom : event.clientY };
      if (hits.length === 1) showActions(hits[0]);
      else if (hits.length) menu.replaceChildren(menuTitle('Choose a map entity'),
        ...hits.map(hit => button(hit.title, () => showActions(hit))));
      else {
        const actions = [];
        if (active.itemLocations) {
          actions.push(button('Place item', () => showActions({ index, type: 'item', title: 'Place item · ' + locText(index) })));
        }
        if (tool === 'Deployment') {
          const add = button('Add enemy', () => { menu.hidePopover(); addEnemy(index); });
          add.disabled = !rows.length || count() >= 8;
          actions.push(add);
          if (add.disabled) actions.push(make('p', { textContent: rows.length ? 'All eight native enemy slots are in use.' : 'This map has no native enemy roster.' }));
          else if (active.enemyCount == null) actions.push(make('p', { textContent: 'Sets the starting garrison to ' + (count() + 1) + ' enemies.' }));
        }
        menu.replaceChildren(menuTitle(locText(index)), ...actions, ...terrainActions.map(([label, action]) =>
          button(label, () => { menu.hidePopover(); action(); })));
      }
      if (!menu.matches(':popover-open')) menu.showPopover();
      placeMenu();
      if (keyboard) menu.querySelector('button:not(:disabled)')?.focus();
    }
    function finishMove(index) {
      const action = move;
      if (!action) return false;
      move = null;
      selected = index;
      status.textContent = '';
      action();
      updateDetails();
      return true;
    }
    function cancelMove() {
      if (!move) return;
      move = null;
      status.textContent = '';
    }
    function refresh() {
      pins = [];
      itemLocations = window.JAMapEntities.itemsByCell(active);
      for (const [index, items] of itemLocations) {
        if (!isCell(index)) continue;
        const item = items.at(-1);
        const picture = window.JAMAPS.tacticalPicture?.(item.itemId, active.tacticalItemSprites);
        const tactical = active.tacticalItemSprites?.[picture];
        const trapKind = item.trap?.kind;
        const original = trapKind === 2 ? dgArt.charge : trapKind >= 3 ? dgArt.switch : null;
        const sprite = original ?? tactical ?? window.JAMAPS.itemSprite?.(item.itemId);
        pin(index, 'item', item.location + ' contents · ' + locText(index), null, '•', sprite, Boolean(original ?? tactical));
        if (item.trap) {
          const badge = make('span', { className: 'map-trap-badge', textContent: item.trap.kind === 1 ? '!' :
            (trapKind === 2 ? 'B' : trapKind === 4 ? 'T' : 'S') + (item.trap.channel === 3 ? 'P' : item.trap.channel) });
          if (item.trap.kind === 1 && dgArt.hidden) badge.replaceChildren(make('img', { src: dgArt.hidden, alt: 'Trap' }));
          pins.at(-1).node.append(badge);
        }
      }
      const choice = Number(enemyChoice.value);
      if (enemiesEnabled.checked) {
        for (const row of rows) {
          const index = row.starts[choice];
          if (row.variant !== Number(enemyVariant.value) || !isCell(index)) continue;
          pin(index, 'enemy', 'Enemy ' + row.number + ' · ' + locText(index), row, row.number);
        }
      }
      if (startsEnabled.checked && isCell(active.playerStart)) {
        pin(active.playerStart, 'player', 'Player entry anchor · ' + locText(active.playerStart), null, 'P');
      }
      const doorLocks = window.JAMapOpenings.lockedDoors(active).map(doorLockMarker);
      layer.replaceChildren(...doorLocks, ...pins.map(pin => pin.node), ...patrolOverlay());
      if (menu.contains(patrolControls)) refreshPatrolControls();
      if (menu.contains(equipmentControls)) refreshEquipment();
      if (menu.contains(dropControls)) refreshDrops();
      if (!roster.hidden) {
        rosterCount.textContent = count() + ' active';
        if (roster.open) refreshRoster();
      }
    }
    function refreshEquipment() {
      const variant = Number(enemyVariant.value) - 1;
      dropHint.hidden = !equipment[enemyNumber]?.some(entry => [140, 141].includes(entry.itemId ?? entry.original[variant]));
      equipment[enemyNumber]?.forEach((entry, index) => {
        const { stock, field, picker } = handControls[index];
        const original = entry.original[variant];
        stock.textContent = original ? 'Game default · ' + itemName(original) : 'Game default';
        stock.dataset.itemId = original ?? 0;
        stock.title = 'Roster template. The game may change this item at deployment.';
        field.value = entry.itemId ?? 'stock';
        picker.sync();
      });
    }
    function refreshDrops() {
      gear[enemyNumber]?.drops.forEach((drop, slot) => {
        const { stock, item, picker, units, condition } = dropRows[slot];
        const original = drop.original[Number(enemyVariant.value) - 1];
        const originalId = dropAmmo(original?.itemId);
        stock.textContent = originalId ? itemName(originalId) : 'Empty';
        stock.dataset.itemId = originalId ?? 0;
        stock.title = 'Roster default. The game drops what the enemy is carrying when it dies.';
        item.value = drop.itemId == null ? 'stock' : dropAmmo(drop.itemId);
        item.title = drop.itemId == null ? stock.title : item.selectedOptions[0]?.textContent ?? '';
        picker.sync();
        const displayed = drop.itemId == null ? original : drop;
        const limit = stackLimit(dropAmmo(displayed?.itemId));
        units.value = displayed?.itemId ? limit === 1 ? 1 : displayed.quantity : '';
        condition.value = displayed?.itemId ? displayed.condition : '';
        units.disabled = !drop.itemId || limit === 1;
        condition.disabled = !drop.itemId;
        units.min = 1;
        units.max = limit;
      });
    }
    for (const [control, key] of [[enemiesEnabled, 'enemyStarts'], [enemyVariant, 'enemyRoster'],
      [enemyChoice, 'enemyChoice'], [startsEnabled, 'playerStart']]) control.onchange = () => {
      cancelMove();
      remember(key, control.type === 'checkbox' ? control.checked : control.value);
      if (menu.matches(':popover-open')) menu.hidePopover();
      refresh();
    };
    return { element: panel, roster, setRosterMode, get moving() { return !!move; },
      refresh, contextAt, finishMove, cancelMove, selectPatrol };
  }

  function render(container) {
    loadAtlas(active.atlas);
    const { tileWidth: w, tileHeight: h } = active.atlas;
    const canvas = make('canvas', { width: active.width * w, height: active.height * h, tabIndex: 0 });
    canvas.setAttribute('aria-label', 'Tactical map canvas');
    const marker = make('div', { className: 'map-cell-marker' });
    Object.assign(marker.style, { width: 100 / active.width + '%', height: 100 / active.height + '%' });
    const outline = make('div', { className: 'map-drag-outline', hidden: true });
    const preview = make('canvas');
    const target = make('div', { className: 'map-brush-target' }, preview);
    const ghost = make('div', { className: 'map-brush-preview', hidden: true, ariaHidden: 'true' }, target);
    const stage = make('div', { className: 'map-stage' }, canvas, marker, outline, ghost);
    let drag, previous, hover, previewVariant = Math.random();
    const placement = placementEditor(stage);
    const viewport = make('div', { className: 'map-viewport' }, stage);
    const size = () => { stage.style.width = (canvas.width * zoom) + 'px'; };
    size();
    const run = (action) => async () => {
      try { await action(); } catch (error) { input.status.textContent = error.message; }
    };
    const contents = make('section', { className: 'map-workspace' });
    const sectorList = make('select', { title: 'Metavira sector' }, ...Array.from({ length: 60 }, (_, i) => option(i + 1, 'Sector ' + (i + 1))));
    sectorList.value = active.sector ?? 60;
    const status = make('p', { className: 'map-status', ariaLive: 'polite' });
    const entities = entityEditor(stage, status, at);
    const tilesets = make('select', { title: 'Tileset' },
      ...Array.from({ length: 10 }, (_, i) => option(i, 'Tileset ' + i)));
    tilesets.value = active.environment;
    let atlasRequest = 0;
    tilesets.onchange = run(async () => {
      const model = active, request = ++atlasRequest;
      try {
        const atlas = await api.loadTileset(Number(tilesets.value));
        if (model !== active || request !== atlasRequest || !contents.isConnected) return;
        active.atlas = atlas;
        if (active.deploymentSprites) active.deploymentSprites = atlas.deploymentSprites;
        if (active.tacticalItemSprites) active.tacticalItemSprites = atlas.tacticalItemSprites;
        active.environment = atlas.number;
        loadAtlas(atlas);
        building.refresh();
        updateDirty();
        drawAll();
        drawMaterialPreviews();
        showPalette();
        pick(brush);
        updateDetails();
      } catch (error) {
        tilesets.value = model.environment;
        throw error;
      }
    });
    const save = action('save', active.sector == null ? 'Apply to sector' : 'Save to game', run(async () => {
      const model = active;
      const sector = model.sector ?? Number(sectorList.value);
      if (model.sector == null && !confirm('Replace Metavira sector ' + sector + ' with this map?')) return;
      const data = payload(sector), savedPlacements = placementState(), savedLocks = lockState(), savedEnemies = enemyState(), savedDrops = dropState();
      const savedCrateLocks = crateLockState();
      const savedPlayerStart = model.playerStart, savedEnemyCount = model.enemyCount, savedMapItems = snapshotMapItems();
      const savedEquipment = equipmentState();
      const savedProfile = profileState();
      const savedRoutes = routeState();
      const savedTraps = trapState();
      const savedRows = model.placements?.map(group => group.rows.slice());
      await api.saveMap(data);
      if (active !== model) return;
      active.savedCells = data.cells;
      active.savedEnvironment = data.environment;
      active.savedPlacementState = savedPlacements;
      model.placements?.forEach((group, i) => { group.stockRows = savedRows[i]; });
      model.savedLockState = savedLocks;
      model.baseDoorLocks = JSON.parse(savedLocks);
      model.savedCrateLockState = savedCrateLocks;
      model.baseCrateLocks = JSON.parse(savedCrateLocks);
      model.savedEnemyState = savedEnemies;
      model.baseEnemyStarts = JSON.parse(savedEnemies);
      model.savedPlayerStart = savedPlayerStart;
      model.savedEnemyCount = savedEnemyCount;
      model.savedDropState = savedDrops;
      model.baseDrops = JSON.parse(savedDrops);
      model.savedEquipmentState = savedEquipment;
      model.baseEquipment = JSON.parse(savedEquipment);
      model.savedProfileState = savedProfile;
      model.savedRouteState = savedRoutes;
      model.savedTrapState = savedTraps;
      model.baseProfiles = JSON.parse(savedProfile);
      model.baseMapItems = savedMapItems;
      updateDirty();
      status.textContent = 'Sector ' + sector + ' override saved. Start a new campaign to see all changes.';
      updateDetails();
    }));
    save.classList.add('primary');
    const inspector = make('div', { className: 'map-values' });
    const cursor = make('span', { className: 'map-position' });
    const dirty = make('span', { className: 'map-dirty' });
    const gameplay = make('p', { className: 'map-gameplay' });
    const fields = active.layers.map(field => {
      const value = make('input', { type: 'number', min: Math.min(field.min, field.empty ?? field.min),
        max: Math.max(field.max, field.empty ?? field.max), step: 1 });
      value.onchange = () => {
        const tx = new Map();
        write(selected, field, Number(value.value), tx);
        commit(tx);
      };
      inspector.append(make('label', {}, field.label, value));
      return [field, value];
    });
    const layers = make('select', { title: 'Editing layer' }, ...active.layers.map(field => option(field.id, field.label)));
    layers.value = layer.id;
    function selectTile(value) {
      setTool('Paint');
      pick(value);
    }
    const brushInput = make('input', { type: 'number', title: 'Tile or field value', step: 1 });
    brushInput.onchange = () => {
      const value = Number(brushInput.value);
      if (acceptsValue(layer, value)) selectTile(value);
      else brushInput.value = brush;
    };
    const palette = make('div', { className: 'map-palette' });
    const smartPaint = make('input', { type: 'checkbox', checked: settings.smartPaint !== false });
    const smartLabel = make('label', {
      title: 'Join roads, grass and shorelines automatically. Turn off to place exact ground tiles.',
    }, smartPaint, 'Smart paint');
    const smartGround = () => smartPaint.checked && layer.key === 'ground' && active.atlas.classes.ground[brush] !== 3;
    smartPaint.onchange = () => {
      remember('smartPaint', smartPaint.checked);
      updateMaterialSelection();
      updatePreview();
    };
    const materialEntries = window.JAMapBrush.presets.map(material => {
      const preview = make('canvas');
      const control = button('', () => {
        if (String(material.layer) !== layers.value) {
          layers.value = material.layer;
          layers.onchange();
        }
        selectTile(material.value);
      }, material.label);
      control.setAttribute('aria-label', material.label);
      if (material.badge) control.dataset.badge = material.badge;
      control.append(preview);
      return { ...material, preview, control };
    });
    const materials = make('div', { className: 'map-material-grid' }, ...materialEntries.map(entry => entry.control));
    function drawMaterialPreviews(cycleOnly = false) {
      for (const { layer: id, value, preview } of materialEntries) {
        const field = active.layers.find(field => field.id === id);
        if (cycleOnly && !animatedTiles.has(field.offset + value)) continue;
        drawSwatch(preview, field, value);
      }
    }
    function updateMaterialSelection() {
      smartLabel.hidden = layer.key !== 'ground';
      const smart = paintsTiles(tool) && smartGround();
      const family = value => value >= 128 && value <= 130 ? 'shallow' : window.JAMapWater.editorGroundType(value);
      for (const entry of materialEntries) {
        const on = paintsTiles(tool) && layer.id === entry.layer &&
          (smart ? family(brush) === family(entry.value) : brush === entry.value);
        entry.control.setAttribute('aria-pressed', String(on));
      }
      status.dataset.hint = smart ? {
        Paint: 'Drag to join terrain. Alt-drag for a rectangle. Turn off Smart paint for exact tiles.',
        Area: 'Drag a rectangle to join terrain along its edges.',
        Fill: 'Click to replace connected terrain, including edge tiles and variants.',
      }[tool] : tools[tool].hint;
    }
    layers.onchange = () => {
      layer = active.layers.find(field => String(field.id) === layers.value);
      brush = layer.min;
      showPalette();
      pick(brush);
    };
    const historyUndo = action('undo', 'Undo', () => step(undo, redo, 1), 'Ctrl+Z on the map');
    const historyRedo = action('redo', 'Redo', () => step(redo, undo, 2), 'Ctrl+Y on the map');
    const toolName = make('span', { className: 'map-tool-name' });
    const toolbar = mapToolbar(active.deadlyGamesEditorSprites?.tools, setTool);
    const building = buildingStyles();
    const doorState = make('select', { title: 'Door state' }, option('closed', 'Closed door'), option('open', 'Open door'));
    const doorLock = make('select', { title: 'Door lock' }, option('keep', 'Keep current lock'),
      option('none', 'Unlocked'), option('key', 'Door key'), option('padlock', 'Padlock key'));
    const keyNumber = make('input', { type: 'number', value: 1, min: 1, max: 100, title: 'Key number' });
    keyNumber.hidden = true;
    doorLock.disabled = active.sector == null;
    doorLock.onchange = () => { keyNumber.hidden = doorLock.value !== 'key' && doorLock.value !== 'padlock'; };
    const openingInputs = make('section', { className: 'map-opening-controls' },
      make('h3', { textContent: 'Door settings' }), doorState, doorLock, keyNumber);
    function setTool(name) {
      if (editsRoom(drag?.tool)) cancelBuilding();
      if (name !== tool) entities.cancelMove();
      const painting = paintsTiles(name);
      materialSection.hidden = !painting;
      tileSection.hidden = !painting && name !== 'Pick' && name !== 'Erase';
      tileHeading.textContent = painting ? 'Tile palette' : 'Editing layer';
      brushInput.hidden = palette.hidden = !painting;
      tileInspector.hidden = gameplay.hidden = !painting;
      building.element.hidden = name !== 'Building';
      openingInputs.hidden = name !== 'Door';
      waterSettings.hidden = name !== 'Water' && name !== 'Water depth';
      bankRow.hidden = smoothRow.hidden = name !== 'Water';
      depthRow.hidden = name !== 'Water depth';
      entities.setRosterMode(painting);
      if (name !== tool) sidebar.scrollTop = 0;
      tool = name;
      remember('tool', name);
      toolbar.sync(name);
      toolName.textContent = name;
      viewport.classList.toggle('map-pan', tool === 'Pan');
      updatePreview();
      updateMaterialSelection();
    }
    const banks = make('select', { title: 'Water banks' }, option('plain', 'Plain banks'), option('waves', 'Lapping waves'));
    banks.value = bankStyle;
    banks.onchange = () => { bankStyle = banks.value; remember('bankStyle', bankStyle); };
    const depth = make('select', { title: 'Water depth' }, option('shallow', 'Shallow'), option('medium', 'Medium (M)'), option('deep', 'Deep (D)'));
    depth.value = waterDepth;
    depth.onchange = () => { waterDepth = depth.value; remember('waterDepth', waterDepth); };
    const diameter = make('select', { title: 'Water brush size' }, ...waterSizes.map(n => option(n, n + ' × ' + n)));
    diameter.value = waterSize;
    diameter.onchange = () => { waterSize = Number(diameter.value); remember('waterSize', waterSize); };
    const shoreline = make('input', { type: 'checkbox', checked: shore });
    shoreline.onchange = () => { shore = shoreline.checked; remember('smoothBanks', shore); };
    const bankRow = make('label', {}, 'Banks', banks);
    const depthRow = make('label', {}, 'Paint depth', depth);
    const smoothRow = make('label', {}, 'Smooth banks', shoreline);
    const waterSettings = make('details', { className: 'map-water-settings', open: settings.waterPanel !== false },
      make('summary', { textContent: 'Water settings' }),
      bankRow, depthRow, make('label', {}, 'Brush size', diameter), smoothRow);
    waterSettings.ontoggle = () => remember('waterPanel', waterSettings.open);
    stage.style.setProperty('--columns', active.width);
    stage.style.setProperty('--rows', active.height);
    const scale = make('select', { title: 'Zoom' }, ...zoomLevels.map(n => option(n, Math.round(n * 100) + '%')));
    scale.value = zoom;
    function setZoom(next, pointer) {
      if (zoom === next) return;
      // Measure against the canvas, since the centered map can have a gutter on either axis.
      const frame = viewport.getBoundingClientRect(), map = canvas.getBoundingClientRect();
      const left = frame.left + viewport.clientLeft, top = frame.top + viewport.clientTop;
      const x = pointer && pointer.clientX >= map.left && pointer.clientX <= map.right ? pointer.clientX - left : null;
      const y = pointer && pointer.clientY >= map.top && pointer.clientY <= map.bottom ? pointer.clientY - top : null;
      const u = (left + (x ?? viewport.clientWidth / 2) - map.left) / map.width;
      const v = (top + (y ?? viewport.clientHeight / 2) - map.top) / map.height;
      zoom = next;
      remember('zoom', zoom);
      scale.value = zoom;
      size();
      viewport.scrollLeft = u * stage.clientWidth - (x ?? viewport.clientWidth / 2);
      viewport.scrollTop = v * stage.clientHeight - (y ?? viewport.clientHeight / 2);
      measureView();
      trackCenter();
      updatePreview();
    }
    scale.onchange = () => setZoom(Number(scale.value));
    viewport.addEventListener('wheel', event => {
      if (!event.deltaY || event.target.closest('.map-entity-menu')) return;
      event.preventDefault();
      const index = zoomLevels.indexOf(zoom) - Math.sign(event.deltaY);
      const next = zoomLevels[Math.max(0, Math.min(zoomLevels.length - 1, index))];
      setZoom(next, event);
    }, { passive: false });
    function displayToggle(label, glyph, pressed, change) {
      const toggle = button('', () => {
        const next = toggle.getAttribute('aria-pressed') !== 'true';
        toggle.setAttribute('aria-pressed', String(next));
        change(next);
      }, label);
      toggle.setAttribute('aria-label', label);
      toggle.setAttribute('aria-pressed', String(pressed));
      toggle.append(icon(glyph));
      return toggle;
    }
    const showGrid = settings.grid === true;
    stage.classList.toggle('map-grid', showGrid);
    const grid = displayToggle('Grid', 'map', showGrid, shown => {
      stage.classList.toggle('map-grid', shown);
      remember('grid', shown);
    });
    const displayToggles = make('div', { className: 'map-display-toggles', role: 'group', ariaLabel: 'Map display' }, grid,
      ...active.layers.map(field => displayToggle(field.label, field.key, visible.has(field.id), shown => {
        if (shown) visible.add(field.id);
        else visible.delete(field.id);
        remember('hiddenLayers', active.layers.filter(l => !visible.has(l.id)).map(l => l.key));
        drawAll();
      })));
    const restoreOriginal = async () => {
      if (active.sector == null || !confirm('Restore this sector’s original map?')) return;
      const sector = active.sector;
      await api.restoreMap(sector);
      active.dirty = false;
      await load(() => api.loadSector(sector), container);
    };
    const exportMap = async () => {
      const model = active, data = payload();
      if (await api.exportMap(data) && active === model && model.sector == null) {
        model.savedCells = data.cells;
        model.savedEnvironment = data.environment;
        updateDirty();
        updateDetails();
      }
    };
    const changeSector = async () => {
      try { await load(() => api.loadSector(Number(sectorList.value)), container); }
      finally { sectorList.value = active.sector ?? 60; }
    };
    sectorList.onchange = run(changeSector);
    const fileMenu = make('select', { title: 'Map files' }, option('', 'File'),
      option('open', 'Open map…'), option('export', 'Export map…'),
      make('option', { value: 'restore', textContent: 'Restore original', disabled: active.sector == null }));
    fileMenu.onchange = run(async () => {
      const action = fileMenu.value;
      fileMenu.value = '';
      if (action === 'open') await load(() => api.openMap(Number(sectorList.value)), container);
      if (action === 'export') await exportMap();
      if (action === 'restore') await restoreOriginal();
    });
    const materialSection = make('section', {}, make('div', { className: 'map-material-heading' },
      make('h3', { textContent: 'Materials' }), smartLabel), materials);
    const tileHeading = make('h3');
    const tileSection = make('section', {}, tileHeading, make('div', { className: 'map-brush' }, layers, brushInput), palette);
    const tileInspector = rememberToggle('map.tileIds', make('details', { className: 'map-tile-inspector' },
      make('summary', { textContent: 'Tile IDs' }), inspector));
    const sidebar = make('section', { className: 'map-sidepanel', ariaLabel: 'Map controls' },
      materialSection, tileSection, building.element, openingInputs, waterSettings,
      entities.roster, entities.element, placement.element,
      make('section', { className: 'map-selection' }, make('h3', { textContent: 'Selected cell' }), cursor, gameplay),
      tileInspector);
    setTool(tool);
    contents.append(make('div', { className: 'map-topbar' },
      make('h2', { textContent: active.title, title: active.title, hidden: active.title === sectorList.selectedOptions[0]?.textContent }),
      sectorList, fileMenu, save, historyUndo, historyRedo, scale, tilesets, displayToggles),
      make('div', { className: 'map-layout' }, toolbar.element, viewport, sidebar),
      make('div', { className: 'map-bottom' }, toolName, status, dirty));
    container.replaceChildren(contents);
    active.savedCells ??= active.cells.slice();
    active.savedEnvironment ??= active.environment;
    active.savedPlacementState ??= placementState();
    active.savedLockState ??= lockState();
    active.savedCrateLockState ??= crateLockState();
    active.savedEnemyState ??= enemyState();
    active.savedDropState ??= dropState();
    active.savedEquipmentState ??= equipmentState();
    active.savedProfileState ??= profileState();
    input = { context: canvas.getContext('2d'), cursor, marker, values: fields, gameplay, dirty, save, undo: historyUndo,
      redo: historyRedo, palette, brush: brushInput, preview, status, placement, entities, updateMaterialSelection, updatePreview, selectTile };
    drawAll();
    drawMaterialPreviews();
    showPalette();
    pick(brush);
    updateDetails();

    let tick = 0;
    const timer = setInterval(() => {
      if (!canvas.isConnected) { clearInterval(timer); return; }
      if (document.hidden) return;
      const atlas = active.atlas;
      paletteColors = window.JAMapPreview.cycleColors(atlas.colors, ++tick);
      input.recolorMap?.(paletteColors);
      input.recolorBrush?.(paletteColors);
      if (animatedTiles.size) {
        window.JAMapPreview.paintPixels(paletteCanvas.getContext('2d'), paletteImage, atlas.indices, paletteColors, true);
        drawMaterialPreviews(true);
        for (const { tile, id } of input.animatedSwatches) drawSwatch(tile, layer, id);
      }
    }, window.JAMapPreview.cycleMs);

    // Keep the same point in view as the window changes size, including when
    // a centered map starts needing scrollbars. Ignore subpixel scroll rounding.
    let centerX = stage.clientWidth / 2, centerY = stage.clientHeight / 2, viewWidth, viewHeight;
    function measureView() {
      viewWidth = Math.min(stage.clientWidth, viewport.clientWidth);
      viewHeight = Math.min(stage.clientHeight, viewport.clientHeight);
    }
    function trackCenter() {
      // Scroll events can arrive before the resize notification, so use the last measured size.
      const x = viewport.scrollLeft + viewWidth / 2;
      const y = viewport.scrollTop + viewHeight / 2;
      if (Math.abs(x - centerX) > .5) centerX = x;
      if (Math.abs(y - centerY) > .5) centerY = y;
    }
    function centerView() {
      measureView();
      viewport.scrollLeft = centerX - viewWidth / 2;
      viewport.scrollTop = centerY - viewHeight / 2;
      updatePreview();
    }
    centerView();
    viewport.addEventListener('scroll', trackCenter);
    viewport.addEventListener('scroll', updatePreview);
    new ResizeObserver(centerView).observe(viewport);

    function at(event) {
      const box = canvas.getBoundingClientRect();
      const x = Math.max(0, Math.min(active.width - 1, Math.floor((event.clientX - box.left) / box.width * active.width)));
      const y = Math.max(0, Math.min(active.height - 1, Math.floor((event.clientY - box.top) / box.height * active.height)));
      return cellIndex(x, y);
    }
    // Only the overlay moves. Hovering never writes to the map or the undo stack.
    function updatePreview() {
      if (!hover || drag || tool !== 'Paint' || entities.moving ||
          document.elementFromPoint(hover.clientX, hover.clientY) !== canvas) {
        ghost.hidden = true;
        return;
      }
      const index = at(hover);
      let value = brush;
      if (smartGround()) {
        const [x, y] = point(index);
        value = readGround(x, y);
        window.JAMapWater.paintTerrain({
          width: active.width, height: active.height, tile: brush, points: [{ x, y }],
          read: readGround, random: () => previewVariant,
          write: (px, py, tile) => { if (px === x && py === y) value = tile; },
        });
      }
      if (value !== input.previewValue) {
        input.previewValue = value;
        input.recolorBrush = window.JAMapPreview.renderBrush(preview, active, layer, value, paletteColors);
      }
      target.style.left = index % active.width / active.width * 100 + '%';
      target.style.top = Math.floor(index / active.width) / active.height * 100 + '%';
      ghost.hidden = false;
    }
    function trackPointer(event) {
      hover = { clientX: event.clientX, clientY: event.clientY };
      updatePreview();
    }
    canvas.onpointerenter = trackPointer;
    canvas.onpointerleave = () => { hover = null; ghost.hidden = true; };
    function stroke(a, b) {
      const [ax, ay] = point(a), [bx, by] = point(b);
      const dx = bx - ax, dy = by - ay, length = Math.max(Math.abs(dx), Math.abs(dy));
      const water = drag.tool === 'Water', depth = drag.tool === 'Water depth';
      const radius = water || depth ? (waterSize - 1) / 2 : 0;
      const connect = (water && shore) || (drag.tool === 'Paint' && smartGround());
      const points = [];
      function add(x, y) {
        const index = cellIndex(x, y);
        if (!within(x, y) || drag.painted.has(index)) return;
        drag.painted.add(index);
        points.push({ x, y });
      }
      let lastX = ax, lastY = ay;
      for (let t = 0; t <= length; t++) {
        const x = ax + Math.round(dx * t / (length || 1)), y = ay + Math.round(dy * t / (length || 1));
        // A diagonal by itself shares no edge in DG's terrain table.
        if (connect && !radius && x !== lastX && y !== lastY) add(x, lastY);
        for (let sy = y - radius; sy <= y + radius; sy++) {
          for (let sx = x - radius; sx <= x + radius; sx++) add(sx, sy);
        }
        lastX = x;
        lastY = y;
      }
      if (points.length) paintPoints(points);
    }
    const ground = active.layers.find(field => field.key === 'ground');
    const structure = active.layers.find(field => field.key === 'structure');
    const point = i => [i % active.width, Math.floor(i / active.width)];
    const within = (x, y) => x >= 0 && y >= 0 && x < active.width && y < active.height;
    function bounds(a, b, line = false) {
      const [x, y] = point(a);
      let [endX, endY] = point(b);
      if (line) {
        if (Math.abs(endX - x) >= Math.abs(endY - y)) endY = y;
        else endX = x;
      }
      return [Math.min(x, endX), Math.min(y, endY), Math.max(x, endX), Math.max(y, endY)];
    }
    function outlineRegion(x0, y0, x1, y1) {
      outline.hidden = false;
      Object.assign(outline.style, {
        left: x0 / active.width * 100 + '%', top: y0 / active.height * 100 + '%',
        width: (x1 - x0 + 1) / active.width * 100 + '%', height: (y1 - y0 + 1) / active.height * 100 + '%',
      });
    }
    function waterAt(x, y) {
      return within(x, y) && get(cellIndex(x, y), ground) >= 108;
    }
    const readGround = (x, y) => get(cellIndex(x, y), ground);
    function terrainInput(tx) {
      return {
        width: active.width, height: active.height, tile: brush, read: readGround,
        write: (x, y, value) => write(cellIndex(x, y), ground, value, tx),
      };
    }
    function paintPoints(points) {
      const action = drag.tool, terrain = window.JAMapWater;
      if (action === 'Water' || action === 'Water area') {
        terrain.paintWater({ ...terrainInput(drag.tx), points, shore: bankStyle, smooth: shore });
      } else if (action === 'Water depth' || action === 'Depth area') {
        terrain.paintDepth({ ...terrainInput(drag.tx), points, depth: waterDepth });
      } else if (action !== 'Erase' && smartGround()) {
        // Use the same texture as the cursor for the initial stamp.
        terrain.paintTerrain({ ...terrainInput(drag.tx), points, random: drag.firstStamp ? () => previewVariant : Math.random });
        drag.firstStamp = false;
      } else {
        const value = action === 'Erase' ? layer.empty ?? layer.min : brush;
        for (const { x, y } of points) write(cellIndex(x, y), layer, value, drag.tx);
      }
    }
    function fill(start, tx) {
      const [x, y] = point(start);
      if (tool !== 'Water') {
        if (smartGround()) window.JAMapWater.floodTerrain({ ...terrainInput(tx), x, y });
        else fillExact(start, tx);
        return;
      }
      window.JAMapWater.floodWater({
        ...terrainInput(tx), x, y, shore: bankStyle, smooth: shore,
        hasStructure: (x, y) => get(cellIndex(x, y), structure) !== 0,
        clearFloorRoof: (x, y) => {
          const i = cellIndex(x, y), id = get(i, cover);
          if (id >= 82 && id <= 114) write(i, cover, 0, tx);
        },
      });
    }
    function wallAt(x, y) {
      if (!within(x, y)) return false;
      const category = active.atlas.classes.structure[get(cellIndex(x, y), structure)];
      return category === 7 || category === 8;
    }
    const object = active.layers.find(field => field.key === 'object');
    const cover = active.layers.find(field => field.key === 'cover');
    const flags = active.layers.find(field => field.key === 'flags');
    const read = field => (x, y) => within(x, y) ? get(cellIndex(x, y), field) : 0;
    const shapeInput = {
      width: active.width, height: active.height,
      floor: (x, y) => active.atlas.classes.ground[read(ground)(x, y)] === 3,
      wall: wallAt,
      blocked: (x, y) => {
        const b1 = read(structure)(x, y);
        return waterAt(x, y) || b1 >= 117 && !wallAt(x, y);
      },
      occupied: (x, y) => (read(flags)(x, y) & 128) !== 0,
      structure: read(structure), object: read(object), cover: read(cover), shade: (x, y) => read(flags)(x, y) & 127,
    };
    function applyPlan(plan, tx = drag.tx, cells = active.cells) {
      if (plan.error) {
        status.textContent = plan.error;
        return;
      }
      for (const [name, field] of [['ground', ground], ['walls', structure], ['objects', object], ['cover', cover], ['shade', flags]]) {
        for (const { x, y, value } of plan[name] ?? []) {
          if (within(x, y)) write(cellIndex(x, y), field, value, tx, cells);
        }
      }
      status.textContent = '';
    }
    function finishWall(x0, y0, x1, y1, erase) {
      applyPlan(window.JAMapGenerator.planWall({ ...shapeInput, x0, y0, x1, y1, erase }));
    }

    function editOpening(kind, i, transaction, remove = false) {
      if (!window.JAMapOpenings) return;
      const [x, y] = point(i);
      const plan = window.JAMapOpenings.plan({ x, y, width: active.width, height: active.height, kind, remove,
        open: doorState.value === 'open',
        read: (x, y) => ({ structure: get(cellIndex(x, y), structure), object: get(cellIndex(x, y), object) }),
      });
      if (plan.error) {
        status.textContent = plan.error;
        return;
      }
      if (!plan.cells.length) return false;
      if (remove && plan.hinge) {
        const index = cellIndex(plan.hinge.x, plan.hinge.y);
        if (active.doorLocks?.[index]) writeDoorLock(index, 0, transaction);
      } else if (plan.hinge && active.doorLocks && doorLock.value !== 'keep') {
        const key = Number(keyNumber.value), type = doorLock.value;
        if (type !== 'none' && (!Number.isInteger(key) || key < 1 || key > 100)) {
          status.textContent = 'Choose a key number from 1 to 100.';
          return;
        }
        const lock = type === 'none' ? 0 : key + (type === 'padlock' ? 100 : 0);
        const index = cellIndex(plan.hinge.x, plan.hinge.y);
        writeDoorLock(index, lock, transaction);
      }
      for (const cell of plan.cells) {
        const target = cellIndex(cell.x, cell.y);
        write(target, structure, cell.structure, transaction);
        if (cell.object != null) write(target, object, cell.object, transaction);
      }
      status.textContent = '';
      return true;
    }

    function previewBuilding() {
      updateCursor();
      const [x0, y0, x1, y1] = bounds(drag.start, selected);
      const removing = drag.tool === 'Remove room';
      const generate = removing ? window.JAMapGenerator.planRoomRemoval : window.JAMapGenerator.planBuilding;
      const plan = generate({
        ...shapeInput, ...building.selection, x0, y0, x1, y1, variants: drag.variants,
      });
      // Always start from the real map, including when shrinking an attached room.
      drag.tx.clear();
      if (removing) {
        drag.removedDoors = plan.removedDoors ?? [];
        for (const marker of stage.querySelectorAll('.map-lock-marker')) {
          marker.hidden = drag.removedDoors.includes(Number(marker.dataset.cell));
        }
      }
      outline.classList.toggle('invalid', !!plan.error);
      if (plan.error) {
        outlineRegion(x0, y0, x1, y1);
        status.textContent = plan.error;
        if (input.buildingPreview) requestDraw();
        input.buildingPreview = null;
        return;
      }
      outline.hidden = true;
      const cells = active.cells.slice();
      applyPlan(plan, drag.tx, cells);
      input.buildingPreview = { ...active, cells };
      status.textContent = removing
        ? 'Release to remove ' + plan.ground.length + (plan.ground.length === 1 ? ' floor tile' : ' floor tiles') + ' · Esc to cancel'
        : (x1 - x0 + 1) + ' × ' + (y1 - y0 + 1) + ' floor · Release to build · Esc to cancel';
      requestDraw();
    }

    function cancelBuilding() {
      if (!editsRoom(drag?.tool)) return;
      const { pointerId, originalSelection } = drag;
      drag = null;
      if (canvas.hasPointerCapture(pointerId)) canvas.releasePointerCapture(pointerId);
      if (!canvas.isConnected) return;
      input.buildingPreview = null;
      for (const marker of stage.querySelectorAll('.map-lock-marker')) marker.hidden = false;
      selected = originalSelection;
      outline.hidden = true;
      outline.classList.remove('invalid');
      status.textContent = '';
      requestDraw();
      updateCursor();
    }
    function terrainActions(index) {
      const actions = [['Pick tile', () => selectTile(cellValue(index, layer))]];
      const terrainFill = layer.key === 'ground' && paintsTiles(tool);
      if (tool === 'Water' || terrainFill) {
        const water = tool === 'Water';
        actions.push([water ? 'Fill connected water area' : 'Fill connected terrain', () => {
          if (!confirm(water ? 'Fill this connected area with water?' : 'Replace this connected ground area with the selected tile?')) return;
          const tx = new Map();
          fill(index, tx);
          commit(tx);
        }]);
      }
      if (tool === 'Wall' || tool === 'Erase wall') {
        actions.push(['Erase wall here', () => {
          const [x, y] = point(index);
          const tx = new Map();
          applyPlan(window.JAMapGenerator.planWall({ ...shapeInput, x0: x, y0: y, x1: x, y1: y, erase: true }), tx);
          commit(tx);
        }]);
      }
      return actions;
    }
    stage.onpointerdown = (event) => {
      if (editsRoom(drag?.tool)) return;
      if (event.target !== canvas && !event.target.matches('.map-patrol-point')) return;
      ghost.hidden = true;
      if (event.button !== 0 && event.button !== 1) return;
      event.preventDefault();
      if (event.button === 0 && entities.finishMove(at(event))) return;
      if (event.button === 0 && tool === 'Deployment') {
        selected = at(event);
        entities.selectPatrol(event, selected);
        canvas.focus({ preventScroll: true });
        updateDetails();
        return;
      }
      const action = event.button === 1 ? 'Pan' : event.altKey && tool === 'Water' ? 'Water area' : event.altKey && tool === 'Water depth' ? 'Depth area' :
        event.altKey && tool === 'Paint' ? 'Area' : event.altKey && tool === 'Building' ? 'Remove room' : tool;
      canvas.focus({ preventScroll: true });
      canvas.setPointerCapture(event.pointerId);
      const originalSelection = selected;
      selected = previous = at(event);
      drag = { start: selected, tx: new Map(), tool: action, painted: new Set(), firstStamp: action === 'Paint', pointerId: event.pointerId,
        x: event.clientX, y: event.clientY, left: viewport.scrollLeft, top: viewport.scrollTop };
      if (editsRoom(action)) {
        drag.originalSelection = originalSelection;
        drag.variants = new Map();
        return previewBuilding();
      }
      if (action === 'Pick') selectTile(cellValue(selected, layer));
      if (action === 'Fill') fill(selected, drag.tx);
      if (paintsStroke(action)) stroke(selected, selected);
      if (['Area', 'Wall', 'Erase wall', 'Water area', 'Depth area'].includes(action)) outlineRegion(...bounds(selected, selected));
      updateDetails();
    };
    canvas.onpointermove = (event) => {
      if (!drag) { trackPointer(event); return; }
      if (event.pointerId !== drag.pointerId) return;
      if (drag.tool === 'Pan') {
        viewport.scrollLeft = drag.left - event.clientX + drag.x;
        viewport.scrollTop = drag.top - event.clientY + drag.y;
        return;
      }
      selected = at(event);
      if (editsRoom(drag.tool)) {
        if (selected === previous) return;
        previous = selected;
        return previewBuilding();
      }
      if (paintsStroke(drag.tool) && selected !== previous) stroke(previous, selected);
      if (['Area', 'Wall', 'Erase wall', 'Water area', 'Depth area'].includes(drag.tool)) {
        outlineRegion(...bounds(drag.start, selected, drag.tool === 'Wall' || drag.tool === 'Erase wall'));
      }
      previous = selected;
      updateDetails();
    };
    const finish = event => {
      if (!drag || event.pointerId !== drag.pointerId) return;
      const action = drag.tool;
      if (editsRoom(action)) {
        if (event.type === 'pointercancel') return cancelBuilding();
        selected = at(event);
        if (selected !== previous) previewBuilding();
        outline.classList.remove('invalid');
        if (input.buildingPreview) {
          // Commit the exact preview, including its randomized tiles and derived shadows.
          for (const index of drag.tx.keys()) setCell(index, input.buildingPreview.cells[index]);
          for (const index of drag.removedDoors ?? []) {
            if (active.doorLocks?.[index]) writeDoorLock(index, 0, drag.tx);
          }
          input.buildingPreview = null;
          status.textContent = '';
        }
      }
      if (event.type === 'pointerup' && (paintsStroke(action) || paintsArea(action))) {
        selected = at(event);
        if (selected !== previous && paintsStroke(action)) stroke(previous, selected);
      }
      const [x0, y0, x1, y1] = bounds(drag.start, selected, action === 'Wall' || action === 'Erase wall');
      if (action === 'Door' || action === 'Window') editOpening(action.toLowerCase(), drag.start, drag.tx);
      if (action === 'Wall' || action === 'Erase wall') finishWall(x0, y0, x1, y1, action === 'Erase wall');
      if (paintsArea(action)) {
        const points = [];
        for (let y = y0; y <= y1; y++) {
          for (let x = x0; x <= x1; x++) points.push({ x, y });
        }
        paintPoints(points);
      }
      outline.hidden = true;
      commit(drag.tx);
      drag = null;
      previewVariant = Math.random();
      if (event.type === 'pointerup') trackPointer(event);
    };
    canvas.onpointerup = canvas.onpointercancel = finish;
    canvas.onlostpointercapture = event => {
      if (event.pointerId === drag?.pointerId) cancelBuilding();
    };
    canvas.onblur = cancelBuilding;
    stage.oncontextmenu = event => {
      if (event.target !== canvas && !event.target.matches('.map-patrol-point')) return;
      ghost.hidden = true;
      event.preventDefault();
      if (editsRoom(drag?.tool)) return cancelBuilding();
      const index = event.button === 2 ? at(event) : selected;
      // Keep the entity menu (including door keys) available with any brush.
      if (event.button === 2 && !event.shiftKey && event.target === canvas && !drag && !entities.moving &&
          (tool === 'Door' || tool === 'Window')) {
        const tx = new Map();
        if (editOpening(tool.toLowerCase(), index, tx, true)) {
          selected = index;
          canvas.focus({ preventScroll: true });
          commit(tx);
          return;
        }
      }
      entities.contextAt(event, index, terrainActions(index));
    };
    canvas.onkeydown = event => {
      if (editsRoom(drag?.tool)) {
        if (event.key === 'Escape') {
          event.preventDefault();
          cancelBuilding();
        }
        return;
      }
      if (event.key === 'Escape') entities.cancelMove();
      if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) {
        event.preventDefault();
        entities.contextAt({ type: 'contextmenu' }, selected, terrainActions(selected));
      }
      if (['F7', 'F8', 'F9'].includes(event.key)) {
        event.preventDefault();
        if (event.key === 'F7') {
          scale.value = zoom >= 1 ? .5 : 1;
          scale.onchange();
        } else {
          tilesets.value = (Number(tilesets.value) + (event.key === 'F8' ? 9 : 1)) % 10;
          tilesets.onchange();
        }
      }
      if ((event.ctrlKey || event.metaKey) && ['z', 'y'].includes(event.key.toLowerCase())) {
        event.preventDefault();
        if (event.key.toLowerCase() === 'z' && !event.shiftKey) step(undo, redo, 1);
        else step(redo, undo, 2);
      }
    };
  }

  async function showMap(container, sector) {
    if (!api) {
      container.replaceChildren(make('p', { textContent: 'Open Start Editor.cmd in desktop mode to load and save maps.' }));
      return;
    }
    if (active && (sector == null || sector === active.sector)) render(container);
    else {
      const last = Number.isInteger(settings.sector) && settings.sector >= 1 && settings.sector <= 60 ? settings.sector : 60;
      await load(() => api.loadSector(sector ?? last), container);
    }
  }

  window.JAMAPS = { showOverview, showMap, hasUnsaved: () => !!active?.dirty };
})();
