// Savegames category: open a save of the game (quick.sav, DAY.SAV, OFFICE.SAV, game0.sav), edit the
// campaign state, the mercs (stats, inventory), the campaign copy of the profiles, the base stock and
// the sector table, and write it back. The file layout lives in savegame-format.js; edits change only
// the bytes of the edited values (the base stock is the one part whose length can change).
// Opening and saving: the desktop window reads and writes game\saves directly; Chrome and Edge
// ask for the saves folder (or a single file) once; other browsers open a file and hand the
// edited save over as a download with the same name.
(() => {
  const S = window.JASAVE, D = window.JA_DATA || { items: [], mercs: [] };
  const desktop = window.jaDesktop && window.jaDesktop.saves ? window.jaDesktop : null;
  const make = (tag, props = {}, ...kids) => { const n = Object.assign(document.createElement(tag), props); n.append(...kids.filter(k => k != null)); return n; };
  const button = (textContent, onclick, title) => make('button', { type: 'button', textContent, onclick, title: title || '' });
  const { action, rememberToggle } = window.JAUI;

  // ---- state -----------------------------------------------------------------------------------
  let folder = null;      // { kind: 'desktop' | 'handle', handle, files: [{ path, handle, dir, slot }], current }
  let open = null;        // { path, save, original (Uint8Array), originalSave, inFolder | fileHandle }
  let view = 'overview', pick = 0, status = '', container = null, browsing = true, fieldId = 0, openMap;
  const backedUp = new Set();

  const itemName = (id) => (id === 0 ? '—' : D.items[id] && D.items[id].name ? D.items[id].name : 'Item ' + id);
  const itemSprite = (id) => (id && window.JAMAPS && window.JAMAPS.itemSprite ? window.JAMAPS.itemSprite(id) : null);
  const profileName = (id) => {
    const offset = open && S.profileAt(open.save, id);
    if (offset != null && open) { const n = S.get(open.save, offset, S.PROFILE_FIELDS[0]); if (n) return n; }
    const m = D.mercs[id]; if (!m || !m.raw) return 'Merc ' + id;
    let t = ''; for (let i = 0; i < 10 && m.raw[i]; i++) t += String.fromCharCode(m.raw[i]); return t || 'Merc ' + id;
  };
  const portrait = (id) => (D.mercs[id] && D.mercs[id].portrait) || null;
  const itemOptions = (() => { let list = null; return () => list || (list = [[0, '— nothing —'], ...D.items.filter(it => it.id > 0 && it.name && !/^unused/i.test(it.name)).map(it => [it.id, `${it.name}  (${it.id})`])]); })();
  const changedBytes = () => {
    if (!open) return 0;
    const a = open.save.bytes, b = open.original;
    // A resized base stock moves the bytes after it: count the fixed part plus one per added or removed stock byte.
    if (a.length !== b.length) return diffCount(a.subarray(0, open.save.tail.stockAt), b.subarray(0, open.save.tail.stockAt)) + Math.abs(a.length - b.length);
    return diffCount(a, b);
  };
  const diffCount = (a, b) => { let n = 0; for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) n++; return n; };
  window.addEventListener('beforeunload', (e) => { if (changedBytes()) { e.preventDefault(); e.returnValue = ''; } });

  // ---- files -----------------------------------------------------------------------------------
  const paths = window.JASavePaths;
  const KIND = { 'quick.sav': 'Tactical save', 'day.sav': 'Restart Day snapshot', 'office.sav': 'Office snapshot' };
  const leafOf = (path) => path.split('/').pop();
  const kindOf = (path) => KIND[leafOf(path).toLowerCase()] || 'Campaign start';
  const slotOf = paths.folderOf;
  const groupOf = (slot) => slot.split('/').slice(-2)[0].toLowerCase();
  const fileOf = (path) => folder && folder.files.find(f => f.path.toLowerCase() === path.toLowerCase());
  const fileLabel = (path) => {
    const slot = slotOf(path);
    if (slot && folder) return paths.slotLabel(slot, slotInfo(fileOf(path)?.slot).name) + ' · ' + kindOf(path);
    return open?.inFolder ? 'Working file · ' + kindOf(path) : path;
  };
  // "Day 2 · Sector 39 · saved 29.11. 09:23" from a slot's slot.txt.
  const slotInfo = (record) => {
    const [header, displayName] = (record || '').split(/\r?\n/, 2);
    const m = /^(?:JA_SLOT_1 |JA_SLOT_2 ([TO]) (\d+) )(\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)/.exec(header);
    if (!m) return { order: 0, date: '', label: '', name: '' };
    const [, kind, seq, day, sector, year, month, date, hour, minute] = m;
    // The game accepts a printable ASCII name of up to 31 characters on the second line.
    const name = /^NAME ([\x20-\x7e]{1,31})$/.exec(displayName || '')?.[1] || '';
    return { name, order: Number(seq || 0), date: [year, month, date, hour, minute].map(v => v.padStart(2, '0')).join(''),
      label: 'Day ' + day + (kind === 'O' ? ' · Office' : ' · Sector ' + (Number(sector) + 1)) + (Number(year) ? ' · ' + date + '.' + month + '.' + year + ' ' + hour.padStart(2, '0') + ':' + minute.padStart(2, '0') : '') };
  };
  // The file that holds the same save: write folder <-> current slot.
  const twinOf = (path) => {
    if (!folder || !folder.current) return null;
    const working = (folder.direct ? 'working/' : '') + leafOf(path);
    const twin = slotOf(path) ? (slotOf(path) === folder.current ? working : null) : folder.current + '/' + leafOf(path);
    return twin && fileOf(twin) ? fileOf(twin).path : null;
  };
  async function chooseFolder() {
    try {
      if (desktop) {
        const list = await desktop.saves.list();
        folder = { kind: 'desktop', root: await desktop.saves.dir(), ...list };
        browsing = true; return render();
      }
      if (!window.showDirectoryPicker) { status = 'This browser cannot open folders; use "Open file…".'; return render(); }
      const handle = await window.showDirectoryPicker({ id: 'ja-saves', mode: 'readwrite' });
      const files = [];
      const campaignRecords = {};
      let nestedCurrent = '', directCurrent = '', migrated = false, direct = false;
      const scan = async (dir, parent) => {
        for await (const [name, h] of dir.entries()) {
          const path = parent ? parent + '/' + name : name;
          if (h.kind === 'file' && /(?:^|\/)game[1-9]\d*\/campaign\.txt$/i.test(path)) {
            try { campaignRecords[parent] = await (await h.getFile()).text(); }
            catch (err) { if (err.name !== 'NotFoundError') throw err; }
          } else if (h.kind === 'file' && paths.validFile(path)) files.push({ path, handle: h, dir });
          else if (h.kind === 'file' && path.toLowerCase() === 'saves/current.txt') nestedCurrent = paths.currentFolder(await (await h.getFile()).text());
          else if (h.kind === 'file' && path.toLowerCase() === 'current.txt') directCurrent = paths.currentFolder(await (await h.getFile()).text(), '');
          else if (h.kind === 'file' && path.toLowerCase() === 'campaigns-merged.txt') direct = true;
          else if (h.kind === 'file' && path.toLowerCase() === 'saves/campaigns-merged.txt') migrated = true;
          else if (h.kind === 'directory' && paths.isChild(parent, name)) await scan(h, path);
        }
      };
      await scan(handle, '');
      for (const f of files) if (slotOf(f.path)) try { f.slot = await (await (await f.dir.getFileHandle('slot.txt')).getFile()).text(); } catch { /* no slot.txt */ }
      const listed = paths.listed(files, direct, migrated);
      folder = { kind: 'handle', handle, name: handle.name, files: listed, dates: paths.campaignDates(listed, campaignRecords), current: direct ? directCurrent : nestedCurrent, direct };
      browsing = true; render();
    } catch (err) { if (err.name !== 'AbortError') { status = 'Could not open the folder: ' + err.message; render(); } }
  }
  async function readPath(path) {
    if (folder.kind === 'desktop') return new Uint8Array(await desktop.saves.read(path));
    return new Uint8Array(await (await fileOf(path).handle.getFile()).arrayBuffer());
  }
  // Writes a file of the saves folder; the first write of a file in this session keeps it as it was as <name>.bak.
  async function writePath(path, bytes, before) {
    if (folder.kind === 'desktop') {
      if (!backedUp.has(path)) { await desktop.saves.backup(path); backedUp.add(path); }
      return desktop.saves.write(path, bytes);
    }
    const f = fileOf(path);
    if ((await f.handle.requestPermission?.({ mode: 'readwrite' })) === 'denied') throw new Error('no permission to write');
    if (!backedUp.has(path)) {
      let exists = true; try { await f.dir.getFileHandle(leafOf(path) + '.bak'); } catch { exists = false; }
      if (!exists) { const w = await (await f.dir.getFileHandle(leafOf(path) + '.bak', { create: true })).createWritable(); await w.write(before); await w.close(); }
      backedUp.add(path);
    }
    const w = await f.handle.createWritable(); await w.write(bytes); await w.close();
  }
  const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
  async function openFromFolder(f) {
    if (!(await leaveChanges())) return;
    try { browsing = false; load(f.path, await readPath(f.path), { inFolder: true }); } catch (err) { status = 'Could not read ' + f.path + ': ' + err.message; render(); }
  }
  async function openFile() {
    if (!(await leaveChanges())) return;
    try {
      if (window.showOpenFilePicker) {
        const [h] = await window.showOpenFilePicker({ id: 'ja-save-file', types: [{ description: 'Jagged Alliance save', accept: { 'application/octet-stream': ['.sav'] } }] });
        browsing = false;
        return load(h.name, new Uint8Array(await (await h.getFile()).arrayBuffer()), { fileHandle: h });
      }
      const input = make('input', { type: 'file', accept: '.sav,.SAV' });
      input.onchange = async () => { const file = input.files[0]; if (file) { browsing = false; load(file.name, new Uint8Array(await file.arrayBuffer()), {}); } };
      input.click();
    } catch (err) { if (err.name !== 'AbortError') { status = 'Could not open the file: ' + err.message; render(); } }
  }
  function load(path, bytes, where) {
    try {
      const save = S.parse(bytes, path);
      open = { path, save, original: new Uint8Array(bytes), originalSave: S.parse(bytes, path), ...where };
      view = 'overview'; pick = 0; status = 'Opened ' + fileLabel(path);
    } catch (err) { status = path + ': ' + err.message; }
    render();
  }
  async function leaveChanges() { return !changedBytes() || confirm('Discard the changes to ' + fileLabel(open.path) + '?'); }
  async function save() {
    if (!open) return;
    const bytes = open.save.bytes, name = open.path;
    try {
      if (open.inFolder) {
        const onDisk = await readPath(name);
        if (!same(onDisk, open.original)) throw new Error('The game or another editor updated this file. Reopen the save before editing it again.');
        await writePath(name, bytes, open.original);
        // Keep the write folder and the current slot in step, so the edit is there whichever of the two the game loads.
        const twin = twinOf(name);
        let also = '';
        if (twin) {
          const was = await readPath(twin);
          if (same(was, open.original)) { await writePath(twin, bytes, was); also = ' and ' + fileLabel(twin); }
          else also = ' (' + fileLabel(twin) + ' holds a different state and was left alone)';
        }
        status = 'Saved ' + fileLabel(name) + also + ' ' + new Date().toLocaleTimeString();
      } else if (open.fileHandle && open.fileHandle.createWritable) {
        if ((await open.fileHandle.requestPermission?.({ mode: 'readwrite' })) === 'denied') throw new Error('no permission to write');
        const w = await open.fileHandle.createWritable(); await w.write(bytes); await w.close();
        status = 'Saved ' + name + ' ' + new Date().toLocaleTimeString();
      } else {
        const a = make('a', { href: URL.createObjectURL(new Blob([bytes], { type: 'application/octet-stream' })), download: leafOf(name) });
        document.body.append(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 10000);
        status = 'Downloaded ' + a.download + '. Put it in place of the original (keep a copy of that first).';
      }
      open.original = new Uint8Array(bytes); open.originalSave = S.parse(bytes, name);
    } catch (err) { status = 'Save failed: ' + err.message; }
    render();
  }
  function discard() { if (!open || !confirm('Drop all changes to ' + fileLabel(open.path) + '?')) return; open.save = S.parse(open.original, open.path); status = 'Changes dropped'; render(); }

  // ---- fields ----------------------------------------------------------------------------------
  // A field row bound to a record of the open save. base: file offset of the record.
  function field(base, f, opts = {}) {
    const sv = open.save, cur = S.get(sv, base, f);
    const was = open.originalSave && (opts.originalBase != null || base + f.off < open.originalSave.tail.stockAt) ?
      S.get(open.originalSave, opts.originalBase ?? base, f) : cur;
    const row = make('div', { className: 'field' + (cur !== was ? ' changed' : '') });
    const commit = (v) => { if (opts.set) opts.set(v); else S.set(sv, base, f, v); row.classList.toggle('changed', S.get(sv, base, f) !== was); header(); if (opts.after) opts.after(); };
    let input, bar;
    if (f.readOnly) input = make('span', { className: 'value', textContent: f.item ? itemName(cur) : String(cur) });
    else if (f.type === 'str') { input = make('input', { type: 'text', value: cur, maxLength: f.len - 1 }); input.oninput = () => commit(input.value); }
    else if (f.choices || f.merc || f.item) {
      const list = f.choices ? Object.entries(f.choices).map(([v, t]) => [Number(v), t]) : f.item ? itemOptions() : [[255, '—'], ...Array.from({ length: 100 }, (_, i) => [i, `${profileName(i)} (${i})`])];
      if (!list.some(([v]) => v === cur)) list.push([cur, String(cur)]);
      input = make('select', {}, ...list.map(([v, t]) => make('option', { value: v, textContent: t, selected: v === cur })));
      input.onchange = () => commit(Number(input.value));
      if (f.item) input = picked(input, f.label);
    } else {
      const min = f.min ?? (f.type === 'i32' ? -2147483648 : f.type === 'i8' ? -128 : 0), max = f.max ?? (f.type === 'u16' ? 65535 : f.type === 'i32' ? 2147483647 : f.type === 'i8' ? 127 : 255);
      input = make('input', { type: 'number', min, max, value: cur, className: f.type === 'i32' || f.type === 'u16' ? 'save-wide' : '' });
      if (f.hex) input.title = '0x' + cur.toString(16);
      input.oninput = () => {
        if (!Number.isFinite(input.valueAsNumber)) return;
        const v = Math.max(min, Math.min(max, Math.round(input.valueAsNumber)));
        commit(v);
        if (bar) bar.firstChild.style.width = Math.min(100, v) + '%';
      };
      input.onblur = () => { input.value = S.get(sv, base, f); };
      if (f.bar) bar = make('span', { className: 'bar' }, make('i', { style: `width:${Math.min(100, cur)}%` }));
    }
    input.id = 'save-field-' + ++fieldId;
    row.append(make('label', { textContent: f.label, htmlFor: input.id }), ...(bar ? [bar] : []), input);
    return row;
  }
  // An item choice as in the map editor: a button with the item's picture that opens a list with pictures and a search box.
  const picked = (sel, label) => (window.JAMapItemPicker ? window.JAMapItemPicker.create(sel, label, itemSprite).root : sel);
  const group = (title, hint, ...kids) => make('div', { className: 'group' }, make('h3', { textContent: title }), hint ? make('p', { className: 'hint', textContent: hint }) : null, ...kids);
  const grid = (cls, ...rows) => make('div', { className: 'grid ' + cls }, ...rows);

  // Pockets a worn vest gives (items.json "pockets"; 2-5 Pocket Vest give 2-5). As in the game
  // (host-mods-sector-stash.c), pockets 1 to that number can be used and the others stay empty.
  const POCKETS_DEFAULT = { 50: 2, 51: 3, 52: 4, 53: 5 };
  const pocketsOf = (id) => { const it = D.items[id]; return !id ? 0 : it && it.extra ? it.extra[0] || 0 : POCKETS_DEFAULT[id] || 0; };
  const VEST = 6, FIRST_POCKET = 7;

  // Inventory: 12 records of 12 bytes at the start of a soldier record.
  function inventory(base) {
    const sv = open.save;
    const vestPockets = pocketsOf(sv.bytes[base + VEST * S.ITEM]);
    const table = make('table', { className: 'save-inv' }, make('thead', {}, make('tr', {}, ...['Slot', 'Item', 'Units', 'Condition', 'More', 'Bytes'].map(t => make('th', { textContent: t })))));
    const body = make('tbody');
    for (let k = 0; k < S.SLOTS; k++) {
      const at = base + k * S.ITEM, rec = S.itemRecord(sv, at), orig = open.originalSave ? S.itemRecord(open.originalSave, at) : rec;
      const noPocket = k >= FIRST_POCKET && k - FIRST_POCKET >= vestPockets;
      const tr = make('tr', { className: [rec.join() !== orig.join() ? 'changed' : '', noPocket ? (rec[0] ? 'save-warn' : 'save-locked') : ''].join(' ').trim() });
      if (noPocket) tr.title = rec[0] ? 'The vest has no pocket ' + (k - FIRST_POCKET + 1) + ': the game will not let him use this item. Remove it or wear a vest with more pockets.' : 'The vest has ' + (vestPockets || 'no') + ' pocket' + (vestPockets === 1 ? '' : 's') + '; wear a vest with more pockets to use this one.';
      const sel = make('select', { disabled: noPocket && !rec[0] }, ...itemOptions().map(([v, t]) => make('option', { value: v, textContent: v === 0 && noPocket ? '— no pocket —' : t, selected: v === rec[0] })));
      if (!itemOptions().some(([v]) => v === rec[0])) sel.append(make('option', { value: rec[0], textContent: 'Item ' + rec[0], selected: true }));
      const it = D.items[rec[0]], stack = it && it.raw ? it.raw[4] : 1, unitsNew = it && it.raw ? it.raw[3] : 99;
      const num = (v, min, max, title) => make('input', { type: 'number', min, max, value: v, title });
      const units = num(rec[1], 0, 255, '99 = a single item; rounds in a gun; pieces in a stack (up to 5)');
      const cond = num((rec[2] << 24) >> 24, -128, 127, 'Condition in % (negative = the native "hidden/flagged" sign, e.g. a flagged mine)');
      const extra = make('span', { className: 'save-more' });
      const extras = [];
      if (stack > 1 && rec[1] !== 99) for (let u = 1; u < Math.min(5, rec[1]); u++) { const i = num(rec[7 + u], 0, 255, 'Condition of piece ' + (u + 1)); i.dataset.off = 7 + u; extras.push(i); extra.append(make('span', { className: 'hint', textContent: ' ' + (u + 1) + ':' }), i); }
      if (rec[3] || it && it.weapon && it.weapon[0] === 0 && /launcher|mortar/i.test(it.name || '')) { const a = make('select', {}, ...itemOptions().map(([v, t]) => make('option', { value: v, textContent: t, selected: v === rec[3] }))); a.dataset.off = 3; a.title = 'Attached item (a launcher\'s round)'; extras.push(a); extra.append(make('span', { className: 'hint', textContent: ' attached ' }), picked(a, 'Attached item')); }
      const hex = make('input', { type: 'text', className: 'save-hex', disabled: noPocket && !rec[0], value: rec.map(v => v.toString(16).padStart(2, '0')).join(' '), title: 'All 12 bytes of the record (hex)' });
      const write = (next) => { S.setItemRecord(sv, at, next); renderDetail(); header(); };
      sel.onchange = () => {
        const id = Number(sel.value), nit = D.items[id];
        if (k === VEST) {
          // Like the game: a vest with fewer pockets cannot be put on while those pockets hold something.
          const full = Array.from({ length: 5 }, (_, i) => i).filter(i => i >= pocketsOf(id) && sv.bytes[base + (FIRST_POCKET + i) * S.ITEM]);
          if (full.length) { alert('Empty pocket' + (full.length > 1 ? 's ' : ' ') + full.map(i => i + 1).join(', ') + ' first: ' + (id ? itemName(id) + ' has ' + (pocketsOf(id) || 'no') + ' pocket' + (pocketsOf(id) === 1 ? '' : 's') : 'without a vest there are no pockets') + '.'); sel.value = rec[0]; renderDetail(); return; }
        }
        if (!id) return write(new Array(12).fill(0));
        const n = nit && nit.raw ? nit.raw[3] : 99;
        write([id, n, 100, 0, 0, 0, rec[6] || 0, 0, 0, 0, 0, 0]);
      };
      units.onchange = () => { const r = [...rec]; r[1] = Number(units.value) & 255; write(r); };
      cond.onchange = () => { const r = [...rec]; r[2] = Number(cond.value) & 255; write(r); };
      for (const x of extras) x.onchange = () => { const r = [...rec]; r[Number(x.dataset.off)] = Number(x.value) & 255; write(r); };
      hex.onchange = () => { const v = hex.value.trim().split(/\s+/).map(t => parseInt(t, 16)); if (v.length === 12 && v.every(n => n >= 0 && n < 256)) write(v); else hex.value = rec.map(n => n.toString(16).padStart(2, '0')).join(' '); };
      tr.append(make('td', { textContent: S.SLOT_NAMES[k] + (noPocket && rec[0] ? ' ⚠' : '') }), make('td', { className: 'save-item' }, picked(sel, S.SLOT_NAMES[k])),
        make('td', {}, rec[0] ? units : null, rec[0] && unitsNew !== 99 && stack <= 1 ? make('span', { className: 'hint', textContent: ' / ' + unitsNew }) : null), make('td', {}, rec[0] ? cond : null), make('td', {}, extra), make('td', {}, hex));
      body.append(tr);
    }
    table.append(body);
    const toggle = rememberToggle('saves.inventoryBytes', make('input', { type: 'checkbox' }));
    return make('div', { className: 'save-inventory' },
      make('label', { className: 'show-bytes' }, toggle, 'Show raw bytes'),
      make('div', { className: 'save-scroll' }, table));
  }

  // ---- views -----------------------------------------------------------------------------------
  const STATE = Object.fromEntries(S.STATE_FIELDS.map(f => [f.key, f]));
  const SOLD = Object.fromEntries(S.SOLDIER_FIELDS.map(f => [f.key, f]));
  const PROFILE = Object.fromEntries(S.PROFILE_FIELDS.map(f => [f.key, f]));
  const soldierUsed = (s) => { const b = S.soldierAt(open.save, s); return s < 8 ? open.save.bytes[b + 0x182] || open.save.bytes[b] || S.get(open.save, b, SOLD.name) : open.save.bytes[b + 0x182]; };
  const soldierTitle = (s) => { const b = S.soldierAt(open.save, s), n = S.get(open.save, b, SOLD.name); return n || profileName(S.get(open.save, b, SOLD.profile)); };
  const roleOf = (s) => (s < 8 ? 'Team' : s < 16 ? 'Guard' : s < 40 ? 'Other' : 'Enemy');
  const STAT_KEYS = ['agility', 'dexterity', 'wisdom', 'medical', 'explosives', 'mechanical', 'marksmanship'];
  const team = () => Array.from({ length: Math.min(8, open.save.layout.soldierCount) }, (_, s) => s).filter(s => open.save.bytes[S.soldierAt(open.save, s) + 0x182]);

  function entries() {
    const list = [{ id: 'overview', label: 'Campaign', sub: 'Balance, economy and clock' }];
    for (let s = 0; s < open.save.layout.soldierCount; s++) if (soldierUsed(s)) list.push({ id: 's' + s, label: soldierTitle(s), sub: `${roleOf(s)} · slot ${s} · health ${open.save.bytes[S.soldierAt(open.save, s) + 0x183]}`, art: s < 8 ? portrait(S.get(open.save, S.soldierAt(open.save, s), SOLD.profile)) : null });
    list.push({ id: 'profiles', label: 'Profiles', sub: 'Merc profiles stored in this save' }, { id: 'stock', label: 'Base stock', sub: open.save.stock.length + ' pieces' }, { id: 'sectors', label: 'Sectors', sub: '60 sectors' }, { id: 'raw', label: 'Raw bytes', sub: open.save.bytes.length + ' bytes' });
    if (D.quotes?.length) list.splice(-1, 0, { id: 'quotes', label: 'Dialogue' });
    return list;
  }

  function overview() {
    const sv = open.save, st = S.stateAt(sv);
    const dayField = field(st, STATE.day, { set: (v) => S.setDay(sv, v) });
    const T = (fn, text) => () => { fn(); status = text; render(); };
    const quick = [
      action('heal', 'Heal the team', T(() => { for (const s of team()) S.healSoldier(sv, s); }, 'Living team members healed'), 'Restore health and stop bleeding'),
      action('rest', 'Rest the team', T(() => { for (const s of team()) sv.bytes[S.soldierAt(sv, s) + 0x18a] = 100; }, 'Energy set to 100'), 'Set team energy to 100.'),
      action('repair', 'Repair all gear', T(() => { for (const s of team()) for (let k = 0; k < S.SLOTS; k++) { const b = S.soldierAt(sv, s) + k * S.ITEM; if (sv.bytes[b] && D.items[sv.bytes[b]]?.raw?.[8]) sv.bytes[b + 2] = 100; } }, 'Condition of the team\'s items set to 100'), 'Items that have a condition value'),
      action('stats', 'Stats to 100', T(() => { for (const s of team()) for (const k of STAT_KEYS) S.set(sv, S.soldierAt(sv, s), SOLD[k], 100); }, 'The team\'s skills set to 100'), 'Agility, dexterity, wisdom and the skills of the team (not health)'),
    ];
    const projected = field(st, { ...STATE.balance, label: 'Projected company balance ($)' });
    const cash = field(st, { ...STATE.cash, label: 'Company cash ($)', ...S.cashLimits(sv) }, {
      set: v => S.setCash(sv, v),
      after: () => {
        projected.querySelector('.value').textContent = String(S.get(sv, st, STATE.balance));
        projected.classList.toggle('changed', S.get(sv, st, STATE.balance) !== S.get(open.originalSave, st, STATE.balance));
      },
    });
    const t = sv.tail, L = sv.layout;
    const slot = open.inFolder ? slotOf(open.path) : '';
    const savedAt = slotInfo(fileOf(open.path)?.slot).label;
    const campaign = slot ? paths.campaignLabel(groupOf(slot), folder.dates) : '';
    return [
      make('h2', { textContent: fileLabel(open.path) }),
      make('div', { className: 'meta', textContent: [campaign, savedAt, slot && slot === folder.current ? 'Last loaded slot' : '', open.path].filter(Boolean).join(' · ') }),
      group('Finances', 'Changing company cash shifts the projected company balance by the same amount. On the end-of-day report, New Bal. is the resulting company balance. Income is the day’s revenue minus expenses.',
        grid('save-grid', cash, projected, field(st, STATE.treePrice), field(st, STATE.workerPay)),
        make('div', { className: 'save-actions' },
          button('+ $10,000', T(() => S.setCash(sv, S.get(sv, st, STATE.cash) + 10000), 'Cash balance updated')))),
      group('Campaign', 'The clock is a 12-hour clock. Hours and minutes into the day drive the day\'s end.',
        grid('save-grid', dayField, ...['sector', 'hour', 'minute', 'hours', 'minutes'].map(k => field(st, STATE[k])))),
      group('Quick changes', 'Apply to the mercs of the team (soldier slots 0-7 that are on the map).', make('div', { className: 'save-actions' }, ...quick)),
      group('Team', null, make('ul', { className: 'plain' }, ...team().map(s => make('li', {}, make('a', { className: 'edit', textContent: soldierTitle(s), onclick: () => { view = 's' + s; render(); } }), ` — health ${sv.bytes[S.soldierAt(sv, s) + 0x183]}/${sv.bytes[S.soldierAt(sv, s) + 0x184]}, level ${sv.bytes[S.soldierAt(sv, s) + 0x192]}`)))),
      group('File details', `${L.label} · ${sv.bytes.length} bytes · ${t.copies.length} sector maps (${t.copies.map(c => c.sector).join(', ') || 'none'}) · ${t.replay} replay records · Micky block ${t.micky != null ? 'yes' : 'no'}`),
    ];
  }
  function soldier(s) {
    const sv = open.save, b = S.soldierAt(sv, s), id = S.get(sv, b, SOLD.profile);
    const art = s < 8 ? portrait(id) : null;
    const parts = [make('div', { className: 'head' }, make('div', { className: 'art merc' + (art ? '' : ' none') }, art ? make('img', { src: art, alt: '' }) : 'no picture'),
      make('div', {}, make('h2', { textContent: soldierTitle(s) }), make('div', { className: 'meta', textContent: `${roleOf(s)} · soldier slot ${s} · record at file offset 0x${b.toString(16)}` })))];
    const life = S.get(sv, b, SOLD.life), savedProfile = S.profileAt(sv, id);
    const heal = action('heal', 'Heal', () => { S.healSoldier(sv, s); render(); }, 'Restore health and stop bleeding.');
    heal.disabled = !life || !!sv.bytes[b + 0x188];
    const revive = !life && sv.kind === 'day' && s < 8 && sv.bytes[b + 0x182] ? button('Revive for deployment', () => {
      const max = savedProfile != null ? S.get(sv, savedProfile, PROFILE.health) : D.mercs[id]?.raw?.[42];
      try { S.reviveSoldier(sv, s, max); status = soldierTitle(s) + ' revived for deployment'; }
      catch (err) { status = err.message; }
      render();
    }) : null;
    parts.push(group('Condition', null, grid('save-grid', ...['life', 'maxlife', 'breath', 'active', 'level', 'quirk'].map(k => field(b, SOLD[k]))),
      make('div', { className: 'save-actions' }, heal, revive)));
    if (s < 8) parts.push(group('Contract', null,
      grid('save-grid', field(b, SOLD.salary, { set: v => S.setContractSalary(sv, s, v) }))));
    parts.push(group('Attributes and skills', null, grid('save-grid', ...STAT_KEYS.map(k => field(b, SOLD[k])))));
    parts.push(group('Inventory', 'Units count rounds or pieces in a stack. A single item uses 99. Changing an item resets its units and condition. The vest determines which pockets are available.', inventory(b)));
    const position = S.canMoveSoldier(sv, s) ? moveMerc(s, b) : null;
    parts.push(group('Identity and position', null, grid('save-grid', ...['name', 'profile', 'body', 'slot', 'tile', 'sight'].map(k => field(b, SOLD[k]))), position));
    if (savedProfile != null) parts.push(rememberToggle('saves.profile', make('details', { className: 'group' }, make('summary', { textContent: 'Profile of ' + profileName(id) + ' (campaign copy: fee, base stats)' }),
      make('p', { className: 'hint', textContent: 'The profile is the merc\'s record at A.I.M.; the soldier record above is what he has on the map. The fee is the daily salary.' }),
      grid('save-grid', ...S.PROFILE_FIELDS.map(f => field(savedProfile, f, { originalBase: S.profileAt(open.originalSave, id) }))))));
    return parts;
  }
  function moveMerc(slot, base) {
    const tile = make('input', { type: 'number', min: 0, max: 3135, value: S.get(open.save, base, SOLD.tile), ariaLabel: 'Destination tile' });
    const move = action('locate', 'Move to tile', () => {
      try { S.moveSoldier(open.save, slot, tile.valueAsNumber); status = soldierTitle(slot) + ' moved to tile ' + tile.valueAsNumber; }
      catch (err) { status = err.message; header(); return; }
      renderDetail(); header();
    });
    return make('div', { className: 'save-actions' }, tile, move,
      make('span', { className: 'hint', textContent: 'Choose an empty tile on matching open ground.' }));
  }
  function profiles() {
    const sv = open.save;
    const profiles = S.savedProfiles(sv);
    if (!profiles.has(pick)) pick = 0;
    const ids = [...profiles.keys()].sort((a, b) => a - b);
    const sel = make('select', {}, ...ids.map(i => make('option', { value: i, textContent: `${profileName(i)} (${i})`, selected: i === pick })));
    sel.onchange = () => { pick = Number(sel.value); renderDetail(); };
    const art = portrait(pick);
    return [make('h2', { textContent: 'Profiles' }),
      make('p', { className: 'hint', textContent: 'These profiles hold the fees, availability, starting equipment and base stats stored in this campaign.' }),
      make('div', { className: 'head' }, make('div', { className: 'art merc' + (art ? '' : ' none') }, art ? make('img', { src: art, alt: '' }) : 'no picture'), make('div', {}, sel)),
      group('Profile ' + pick, null, grid('save-grid', ...S.PROFILE_FIELDS.map(f => field(profiles.get(pick), f, { originalBase: S.profileAt(open.originalSave, pick) }))))];
  }
  function stock() {
    const sv = open.save;
    const rows = sv.stock.map((r, i) => {
      const sel = make('select', {}, ...itemOptions().filter(([v]) => v < S.STOCK_KINDS).map(([v, t]) => make('option', { value: v, textContent: t, selected: v === r[0] })));
      const units = make('input', { type: 'number', min: 0, max: 255, value: r[1] }), cond = make('input', { type: 'number', min: 0, max: 255, value: r[2] });
      const change = (k, v) => { const list = sv.stock.map(x => [...x]); list[i][k] = v; S.setStock(sv, list); renderDetail(); header(); };
      sel.onchange = () => change(0, Number(sel.value)); units.onchange = () => change(1, Number(units.value)); cond.onchange = () => change(2, Number(cond.value));
      const del = action('remove', 'Remove from stock', () => { S.setStock(sv, sv.stock.filter((_, k) => k !== i)); renderDetail(); header(); });
      return make('tr', {}, make('td', { className: 'save-item' }, picked(sel, 'Stock item')), make('td', {}, units), make('td', {}, cond), make('td', {}, del));
    });
    const addSel = make('select', {}, ...itemOptions().filter(([v]) => v > 0 && v < S.STOCK_KINDS).map(([v, t]) => make('option', { value: v, textContent: t })));
    const add = action('add', 'Add to stock', () => { const id = Number(addSel.value), it = D.items[id]; S.setStock(sv, [...sv.stock, [id, it && it.raw ? it.raw[3] : 99, 100]]); renderDetail(); header(); });
    return [make('h2', { textContent: 'Base stock' }),
      make('p', { className: 'hint', textContent: 'Gear waiting at the base (what the office equipment screen offers). One line per piece: item, units, condition. Items 136 and up are kept in the Micky block of our build and are not shown here. Changing this part moves the rest of the file; the bytes after it are kept as they are.' }),
      make('div', { className: 'save-actions' }, make('span', { className: 'save-item' }, picked(addSel, 'Item to add')), add),
      make('table', { className: 'save-inv' }, make('thead', {}, make('tr', {}, ...['Item', 'Units', 'Condition', ''].map(t => make('th', { textContent: t })))), make('tbody', {}, ...rows))];
  }
  function sectors() {
    const sv = open.save;
    const head = make('tr', {}, make('th', { textContent: 'Sector' }), ...S.SECTOR_ROW_FIELDS.map(f => make('th', { textContent: f.label.replace(/ \(.*\)/, ''), title: f.label })), ...S.SECTOR_RECORD_FIELDS.slice(0, 8).map((f, i) => make('th', { textContent: 'E' + (i + 1), title: 'Enemy ' + (i + 1) + ' of the sector garrison: 1 alive, 254 dead, 255 none' })), make('th', { textContent: 'Map', title: 'Sector map stored in the save (visited today)' }));
    const cell = (base, f) => {
      const cur = S.get(sv, base, f), was = S.get(open.originalSave, base, f);
      const inp = make('input', { type: 'number', min: 0, max: 255, value: cur, className: cur !== was ? 'changed' : '' });
      inp.onchange = () => { S.set(sv, base, f, Math.max(0, Math.min(255, Number(inp.value) || 0))); inp.classList.toggle('changed', S.get(sv, base, f) !== was); header(); };
      return make('td', {}, inp);
    };
    const rows = Array.from({ length: S.SECTORS }, (_, s) => {
      const row = S.sectorRowAt(sv, s), rec = S.sectorAt(sv, s), here = S.get(sv, S.stateAt(sv), STATE.sector) === s;
      const number = String(s + 1) + (here ? ' ◀' : '');
      const sector = openMap ? button(number, () => openMap(s + 1), 'Open sector ' + (s + 1) + ' in the map editor') : number;
      return make('tr', { className: here ? 'here' : '' }, make('td', {}, sector), ...S.SECTOR_ROW_FIELDS.map(f => cell(row, f)), ...S.SECTOR_RECORD_FIELDS.slice(0, 8).map(f => cell(rec, f)), make('td', { textContent: sv.bytes[rec + 169] ? 'yes' : '' }));
    });
    return [make('h2', { textContent: 'Sectors' }),
      make('p', { className: 'hint', textContent: 'Sector numbers match the Metavira map. E1–E8 show individual garrison slots. The Map column shows whether the save contains a copy of that sector.' }),
      make('div', { className: 'save-scroll' }, make('table', { className: 'save-sectors' }, make('thead', {}, head), make('tbody', {}, ...rows)))];
  }
  function quotes() {
    const category = make('select', { ariaLabel: 'Dialogue category' }, ...D.quotes.map((q, i) => make('option', { value: i, textContent: q.label })));
    const merc = make('select', { ariaLabel: 'Speaker' });
    const search = make('input', { type: 'search', placeholder: 'Filter dialogue', ariaLabel: 'Filter dialogue' });
    const list = make('ol', { className: 'plain' });
    const refresh = () => {
      const { lines, perMerc } = D.quotes[Number(category.value)];
      const start = perMerc ? Number(merc.value) * perMerc : 0;
      const end = perMerc ? start + perMerc : lines.length;
      const filter = search.value.trim().toLowerCase();
      const matches = [];
      for (let i = start; i < end; i++) {
        if (lines[i] && lines[i].toLowerCase().includes(filter)) matches.push(make('li', { textContent: `${i - start} · ${lines[i]}` }));
      }
      list.replaceChildren(...(matches.length ? matches : [make('li', { textContent: 'No matching lines.' })]));
    };
    category.onchange = () => {
      const { lines, perMerc } = D.quotes[Number(category.value)];
      const prior = Number(merc.value);
      merc.hidden = !perMerc;
      merc.replaceChildren(...(perMerc ? Array.from({ length: lines.length / perMerc }, (_, i) =>
        make('option', { value: i, textContent: profileName(i), selected: i === prior })) : []));
      refresh();
    };
    merc.onchange = search.oninput = refresh;
    category.onchange();
    return [make('h2', { textContent: 'Dialogue' }),
      make('p', { className: 'hint', textContent: 'Text from the installed JA1 dialogue files.' }),
      make('div', { className: 'save-actions' }, category, merc, search), list];
  }
  let rawAt = 0;
  function raw() {
    const sv = open.save, b = sv.bytes, L = sv.layout, t = sv.tail;
    const blocks = [['File start (day)', 0], ['Soldiers', L.soldiers], ['Profiles', L.profiles], ['Sector rows (9 bytes)', L.sectorTable], ['Sector records (177 bytes)', L.sectors], ['Campaign state', L.state], ['End of fixed part', L.fixedEnd], ...t.copies.map(c => ['Sector ' + c.sector + ' map', c.off]), ['Base stock', t.stockAt], ['Replay', t.replayAt], ...(t.micky != null ? [['Micky block', t.micky]] : [])];
    const jump = make('select', {}, make('option', { value: '', textContent: 'Go to a block…' }), ...blocks.map(([n, o]) => make('option', { value: o, textContent: `${n} — 0x${o.toString(16)}` })));
    const at = make('input', { type: 'text', value: '0x' + rawAt.toString(16), style: 'width:90px' });
    const go = (o) => { rawAt = Math.max(0, Math.min(b.length - 1, o)) & ~15; renderDetail(); };
    jump.onchange = () => jump.value !== '' && go(Number(jump.value));
    at.onchange = () => go(parseInt(at.value, at.value.startsWith('0x') ? 16 : 10) || 0);
    const rows = [];
    for (let r = rawAt; r < Math.min(b.length, rawAt + 512); r += 16) {
      const tr = make('tr', {}, make('th', { textContent: r.toString(16).padStart(6, '0') }));
      for (let i = r; i < Math.min(b.length, r + 16); i++) {
        const inp = make('input', { type: 'text', value: b[i].toString(16).padStart(2, '0'), maxLength: 2, className: (open.original.length === b.length && open.original[i] !== b[i]) ? 'changed' : '', title: `0x${i.toString(16)} = ${b[i]}` });
        inp.onchange = () => { const v = parseInt(inp.value, 16); if (v >= 0 && v < 256) { b[i] = v; inp.classList.add('changed'); header(); } else inp.value = b[i].toString(16).padStart(2, '0'); };
        tr.append(make('td', {}, inp));
      }
      tr.append(make('td', { className: 'save-ascii', textContent: Array.from(b.subarray(r, r + 16), c => (c >= 32 && c < 127 ? String.fromCharCode(c) : '.')).join('') }));
      rows.push(tr);
    }
    return [make('h2', { textContent: 'Raw bytes' }),
      make('p', { className: 'hint', textContent: 'Hex view of the file, 512 bytes at a time. docs\\savegame-format.md lists the blocks.' }),
      make('div', { className: 'save-actions' }, jump, make('span', { textContent: 'Offset' }), at, action('previous', 'Previous 512 bytes', () => go(rawAt - 512)), action('next', 'Next 512 bytes', () => go(rawAt + 512))),
      make('table', { className: 'save-hexview' }, make('tbody', {}, ...rows))];
  }

  // ---- page ------------------------------------------------------------------------------------
  let detailEl, listEl, headEl;
  function header() {
    if (!headEl) return;
    const n = changedBytes();
    const download = open && !open.inFolder && !open.fileHandle;
    const write = download ? action('download', 'Download save', save) :
      action('save', 'Save changes', save, 'Write the selected file and keep a backup beside it.');
    write.classList.add('primary');
    const revert = action('discard', 'Discard changes', discard, 'Discard edits to the selected save.');
    write.disabled = revert.disabled = !open || !n;
    headEl.replaceChildren(
      action(desktop ? 'refresh' : 'folder', desktop ? 'Read saves again' : 'Open saves folder…', chooseFolder, desktop ? 'Refresh the list in game\\saves.' : 'Choose the game’s saves folder (game\\saves).'),
      action('file', 'Open file…', openFile, 'Open a single save file from anywhere.'),
      make('span', { className: 'spacer' }),
      make('span', { role: 'status', className: n ? 'pending' : '', textContent: [n ? `${n} byte${n === 1 ? '' : 's'} changed` : '', status].filter(Boolean).join(' · ') }),
      write, revert);
  }
  function row(cls, name, sub, onclick, art) {
    const label = make('span', {}, make('span', { className: 'name', textContent: name }),
      sub ? make('span', { className: 'sub', textContent: sub }) : null);
    return make('li', { className: cls }, onclick ? make('button', { type: 'button', className: 'save-entry', onclick },
      art ? make('span', { className: 'icon merc' }, make('img', { src: art, alt: '' })) : null, label) : label);
  }
  const ORDER = ['quick.sav', 'day.sav', 'office.sav'];
  const byKind = (a, b) => ((ORDER.indexOf(leafOf(a.path).toLowerCase()) + 9) % 9) - ((ORDER.indexOf(leafOf(b.path).toLowerCase()) + 9) % 9) || a.path.localeCompare(b.path);
  const partsRow = (key, label, files) => make('li', { className: 'save-parts' },
    rememberToggle('saves.files.' + key, make('details', {}, make('summary', { textContent: label }),
      ...files.map(f => button(kindOf(f.path), () => openFromFolder(f), f.path)))));
  function renderList() {
    const items = [];
    if (open && !browsing) {
      // Editing: where the file is, then its parts.
      if (folder) items.push(row('save-back', '◀ All saves', null, () => { browsing = true; render(); }));
      items.push(make('li', { className: 'save-folder', textContent: fileLabel(open.path) }));
      for (const e of entries()) items.push(row(e.id === view ? 'on' : '', e.label, e.sub, () => { view = e.id; render(); }, e.art || null));
    } else if (folder) {
      // The named row opens the playable save. Supporting files are grouped beneath it.
      if (open) items.push(row('save-back', 'Back to ' + fileLabel(open.path) + ' ▶', changedBytes() ? 'not saved yet' : null, () => { browsing = false; render(); }));
      const slots = new Map(), groups = new Map();
      for (const f of folder.files) {
        const key = slotOf(f.path);
        if (!key) continue;
        if (!slots.has(key)) {
          const entry = { key, files: [], info: slotInfo(f.slot) };
          slots.set(key, entry);
          const group = groupOf(key);
          if (!groups.has(group)) groups.set(group, []);
          groups.get(group).push(entry);
        }
        slots.get(key).files.push(f);
      }
      const recent = (a, b) => b.info.order - a.info.order || b.info.date.localeCompare(a.info.date) || a.key.localeCompare(b.key, undefined, { numeric: true });
      for (const entries of groups.values()) entries.sort(recent);
      for (const [group, entries] of [...groups].sort((a, b) => recent(a[1][0], b[1][0]))) {
        items.push(make('li', { className: 'save-folder', textContent: paths.campaignLabel(group, folder.dates) }));
        for (const { key, files, info } of entries) {
          const main = files.sort(byKind)[0];
          const number = paths.slotLabel(key), name = paths.slotLabel(key, info.name);
          const summary = [name === number ? '' : number, info.label || kindOf(main.path), key === folder.current ? 'Last loaded slot' : ''].filter(Boolean).join(' · ');
          items.push(make('li', { className: 'save-slot' + (open?.inFolder && open.path === main.path ? ' on' : '') },
            make('button', { type: 'button', className: 'save-open', title: main.path, onclick: () => openFromFolder(main) },
              make('span', { className: 'name', textContent: name }), make('span', { className: 'sub', textContent: summary }))));
          if (files.length > 1) items.push(partsRow(key, 'Supporting snapshots', files.slice(1)));
        }
      }
      if (!slots.size) items.push(row('save-hint', 'No slot saves yet', 'Save in the game with F11 to create one.'));
      const top = folder.files.filter(f => !slotOf(f.path)).sort(byKind);
      if (top.length) items.push(partsRow('working', 'Game working files', top));
    } else if (open) {
      items.push(make('li', { className: 'save-folder', textContent: open.path }));
      for (const e of entries()) items.push(row(e.id === view ? 'on' : '', e.label, e.sub, () => { view = e.id; render(); }, e.art || null));
    } else items.push(row('save-hint', 'No saves folder open', desktop ? 'Use "Read saves again".' : 'Use "Open saves folder…" and choose game\\saves.'));
    listEl.replaceChildren(...items);
  }
  function renderDetail() {
    if (!detailEl) return;
    if (!open || browsing) {
      detailEl.replaceChildren(make('h2', { textContent: 'Savegames' }),
        make('p', { textContent: 'Select the same save name you use in Load Game. After saving your changes here, load that named save in the game again.' }),
        make('p', { className: 'hint', textContent: 'Supporting snapshots are used by Restart Day and by returning to the office after aborting a day. Loading a named save replaces the game’s working files.' }));
      return;
    }
    const scroll = detailEl.scrollTop;
    const parts = view === 'overview' ? overview() : view === 'profiles' ? profiles() : view === 'stock' ? stock() : view === 'sectors' ? sectors() : view === 'quotes' && D.quotes?.length ? quotes() : view === 'raw' ? raw() : /^s\d+$/.test(view) ? soldier(Number(view.slice(1))) : overview();
    detailEl.replaceChildren(...parts);
    detailEl.scrollTop = scroll;
  }
  function render() { if (!container || !container.isConnected) return; header(); renderList(); renderDetail(); }

  function show(region, showMap) {
    container = region;
    openMap = desktop ? showMap : null;
    headEl = make('div', { className: 'save-toolbar' });
    listEl = make('ul', { id: 'save-list', className: 'save-list' });
    detailEl = make('section', { className: 'save-detail' });
    region.replaceChildren(make('div', { className: 'save-page' }, headEl, make('div', { className: 'save-body' }, make('aside', { className: 'save-aside' }, listEl), detailEl)));
    render();
    if (desktop && !folder) chooseFolder(); // the desktop window knows game\saves: list it straight away
  }

  window.JASAVES = { show, load, current: () => open, select: (v) => { view = v; browsing = false; render(); }, save, browse: () => { browsing = true; render(); } };
})();
