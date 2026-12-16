// Jagged Alliance editor page. Works from data/game-data.js (written by tools/extract.mjs); no server.
// Edits live in this page (and the browser's storage) until "Save to game" writes the editable
// data files in game\data, which our game build reads at start. The installed game is never written.
(() => {
  const D = window.JA_DATA;
  const $ = (id) => document.getElementById(id);
  // The desktop title bar already shows the editor name and icon.
  if (!window.jaDesktop) document.querySelector('header h1').hidden = false;
  if (!D) { $('missing').hidden = false; document.querySelector('main').hidden = true; return; }
  const L = D.layout, STORE = 'ja-editor-edits', SAVED = 'ja-editor-saved';
  const NAMES = { prof: 'EDT/NEWPROF.EDT', bio: 'EDT/BIOQUOTE.EDT', inv: 'EDT/INVQUOTE.EDT', tables: 'ja-tables.json' };
  const fromB64 = (t) => Uint8Array.from(atob(t), c => c.charCodeAt(0));
  const toB64 = (u) => { let t = ''; for (const c of u) t += String.fromCharCode(c); return btoa(t); };
  const decode = (u) => { let t = ''; for (const c of u) { if (!c) break; t += String.fromCharCode(c === 32 ? 32 : c - 1); } return t; };

  // The data the game currently loads: the three text files and the list of changed table bytes
  // ([offset in JA.EXE, value]). Entries are rebuilt from it at start, after a save and after a restore.
  const NO_ADDED = { items: [], weapons: [], like: [] };
  const J0 = window.JADATA, NO_MICKY = J0.mickyFromJson(null);
  let current = { files: D.files, patches: D.tablePatches || [], added: D.addedItems || NO_ADDED, micky: D.micky || NO_MICKY };
  try { const kept = JSON.parse(localStorage.getItem(SAVED) || 'null'); if (kept && kept.generated === D.generated) current = { files: kept.files, patches: kept.patches, added: kept.added || NO_ADDED, micky: kept.micky || D.micky || NO_MICKY }; } catch { /* storage unavailable */ }
  // Added items (136 and up) have no place in JA.EXE: their records start empty and come from the saved "added" lists.
  const FIRST_ITEM = D.firstAddedItem || 136;
  for (const it of D.items) { const extra = it.id >= FIRST_ITEM && D.exeKnown; it.raw0 = extra ? new Array(12).fill(0) : it.raw; it.weapon0 = extra ? new Array(6).fill(0) : it.weapon; it.like0 = extra ? [67, 0] : null; it.extra0 = window.JADATA.extraDefaults(it.id); }
  for (const r of D.recipes) r.raw0 = r.raw;
  // Micky: entry 0 holds the settings, entries 1 and up are the rows of his stock.
  const MICKY = [{ id: 0, set: [...NO_MICKY.set] }, ...Array.from({ length: J0.MICKY_ROWS }, (_, i) => ({ id: i + 1, row: [0, 0, 0, 100] }))];
  function rebase(next) {
    current = next;
    const prof = next.files[NAMES.prof] && fromB64(next.files[NAMES.prof]), bio = next.files[NAMES.bio] && fromB64(next.files[NAMES.bio]), inv = next.files[NAMES.inv] && fromB64(next.files[NAMES.inv]);
    for (const m of D.mercs) {
      if (prof) m.raw = Array.from(prof.subarray(m.id * L.mercRecord, (m.id + 1) * L.mercRecord));
      if (bio && (m.id + 1) * 320 <= bio.length) m.bio = decode(bio.subarray(m.id * 320, (m.id + 1) * 320));
    }
    for (const it of D.items) {
      if (inv) { const rec = inv.subarray(it.id * L.itemTextRecord, (it.id + 1) * L.itemTextRecord); it.name = decode(rec.subarray(0, L.itemNameBytes)); it.description = decode(rec.subarray(L.itemNameBytes)).trim(); }
      it.raw = it.raw0 && [...it.raw0]; it.weapon = it.weapon0 && [...it.weapon0]; it.like = it.like0 && [...it.like0]; it.extra = [...it.extra0];
    }
    for (const [src, list] of [['raw', next.added.items], ['weapon', next.added.weapons], ['like', next.added.like]]) for (const [id, ...bytes] of list || []) if (id >= FIRST_ITEM && D.items[id] && D.items[id][src]) D.items[id][src] = bytes.slice(0, D.items[id][src].length);
    for (const [id, ...values] of next.added.extra || []) if (D.items[id]) D.items[id].extra = values.slice(0, D.items[id].extra.length);
    for (const r of D.recipes) r.raw = [...r.raw0];
    { const m = next.micky || NO_MICKY; MICKY[0].set = [...m.set]; MICKY[0].rest = m.rest || {}; MICKY.slice(1).forEach((r, i) => { const x = m.rows[i] || []; r.row = [x[0] || 0, x[1] || 0, x[2] || 0, x[3] === undefined ? 100 : x[3]]; }); }
    for (const [offset, value] of next.patches) {
      if (offset >= L.exe.comboTable && offset < L.exe.comboTable + D.recipes.length * 4) { D.recipes[(offset - L.exe.comboTable) >> 2].raw[(offset - L.exe.comboTable) & 3] = value; continue; }
      let i = Math.floor((offset - L.exe.itemTable) / L.exe.itemRecord);
      if (offset >= L.exe.itemTable && D.items[i] && D.items[i].raw) { D.items[i].raw[(offset - L.exe.itemTable) % L.exe.itemRecord] = value; continue; }
      i = Math.floor((offset - L.exe.weaponTable) / L.exe.weaponRecord) + 1;
      if (offset >= L.exe.weaponTable && D.items[i] && D.items[i].weapon) D.items[i].weapon[(offset - L.exe.weaponTable) % L.exe.weaponRecord] = value;
    }
  }
  rebase(current);

  // ---- field descriptions -------------------------------------------------------------------
  // src: which byte block / text of the entry the field lives in.  off: offset inside it.
  const stat = (key, label, off) => ({ key, label, src: 'raw', off, type: 'u8', bar: true });
  const raw = (key, label, off, type = 'u8', tip) => ({ key, label, src: 'raw', off, type, tip });
  // Own recordings of an added merc (data\voices\<merc>, portraits\<merc>-talk.png; extract.mjs).
  const ownVoice = m => (D.ownVoices || {})[m.id] || null;
  const ownVoiceText = m => {
    const v = ownVoice(m), parts = [];
    if (v.aim) parts.push(`${v.aim} of 14 A.I.M. lines`);
    if (v.day) parts.push(`${v.day} of 33 field lines`);
    if (v.pst) parts.push(`${v.pst} of 15 end-of-day lines`);
    if (v.battle) parts.push(`${v.battle} battle sounds`);
    if (v.names) parts.push(`${v.names} names`);
    if (v.face) parts.push('a talking face');
    return `He speaks with his own voice: ${parts.join(', ')} in data\\voices\\${m.id}. A line he has no recording of is spoken by the merc chosen here; most such lines are ones the game never asks of him (for example the informer reports of PST 7-11).`;
  };
  const MERC_GROUPS = [
    { title: 'Identity', render: 'identity', fields: [
      { key: 'nick', label: 'Short name', src: 'raw', off: 0, len: 10, type: 'str' },
      { key: 'name', label: 'Full name', src: 'raw', off: 10, len: 30, type: 'str' },
      raw('fee', 'Daily fee ($)', 40, 'u16'),
      raw('level', 'Level', 68),
    ] },
    { title: 'Attributes and skills', cols: 4, fields: [stat('health', 'Health', 42), stat('agility', 'Agility', 44), stat('dexterity', 'Dexterity', 66), stat('wisdom', 'Wisdom', 46),
      stat('marksmanship', 'Marksmanship', 45), stat('medical', 'Medical', 64), stat('explosives', 'Explosives', 67), stat('mechanical', 'Mechanical', 65)] },
    { title: 'Starting equipment', render: 'equipment', fields: ['Main hand', 'Other hand', 'Helmet', 'Eyes', 'Ears', 'Chest', 'Vest', 'Pocket 1', 'Pocket 2', 'Pocket 3']
      .map((label, i) => ({ key: 'slot' + i, label, src: 'raw', off: J0.MERC_EQUIPMENT.offset + i, type: 'item' })) },
    { title: 'Voice', cols: 2, only: m => m.id >= D.firstAdded && !ownVoice(m), hint: 'This merc has no recordings of his own. He speaks, and his spoken lines read, as the merc chosen here.', fields: [
      { key: 'voice', label: 'Speaks as', src: 'raw', off: 78, type: 'merc', noNone: true },
    ] },
    { title: 'Voice', cols: 2, only: m => m.id >= D.firstAdded && !!ownVoice(m), hint: m => ownVoiceText(m), fields: [
      { key: 'voice', label: 'Missing lines from', src: 'raw', off: 78, type: 'merc', noNone: true },
    ] },
    { title: 'Hiring and contract', cols: 4, fields: [
      raw('prereq', 'Hire needs', 53, 'u8', 'What you must have achieved before he signs: 1-100 = days completed, 101 and up = success points + 100, 0 = nothing'),
      raw('maxfatal', 'Quits at deaths %', 54, 'u8', 'Fatality rate at which he refuses or leaves (101 = never)'),
      raw('maxturn', 'Quits at turnover %', 55, 'u8', 'Turnover rate (firings and resignations) at which he refuses or leaves (101 = never)'),
      raw('maxnopay', 'Quits at unpaid %', 57, 'u8', 'Non-payment rate at which he refuses or leaves (101 = never)'),
      raw('maxbad', 'Bad days tolerated', 56, 'u8', 'Unsuccessful days in a row he puts up with'),
      raw('raiseok', 'Raise % accepted', 48, 'u8', 'Raise that settles a complaint (0 = off)'),
      raw('raiseclose', 'Raise % retry', 49, 'u8', 'A raise of at least this much earns another try'),
      raw('tries', 'Raise tries', 50, 'u8', 'Negotiation attempts allowed (250 = unlimited)'),
    ] },
    { title: 'Personality and looks', cols: 3, fields: [
      { key: 'quirk', label: 'Quirk', src: 'raw', off: 47, type: 'choice', choices: { 0: 'None', 1: 'Undemanding (?)', 2: 'Has fits (?)', 3: 'Psycho (kills a hated teammate)', 4: 'Nervous talker (?)', 5: 'Poor swimmer', 6: 'Careful (?)', 7: 'Jungle native', 8: 'Pacifist', 9: 'Quiet mover', 10: 'Keeps his vest on' } },
      { key: 'trend', label: 'Skill trend', src: 'raw', off: 74, type: 'choice', choices: { 0: 'Stays the same', 1: 'Improves', 2: 'Deteriorates' } },
      { key: 'hates', label: 'Refuses to join', src: 'raw', off: 60, type: 'merc', tip: 'Will not join a team that has this merc' },
      { key: 'latent', label: 'Comes to hate', src: 'raw', off: 58, type: 'merc', tip: 'Starts to hate this merc once both are on the team' },
      { key: 'likes', label: 'Likes', src: 'raw', off: 79, type: 'merc', natives: true, tip: 'Deadly Games: the merc this one likes to work with. Stored in a profile byte the original game does not read.' },
      raw('body', 'Body picture', 73, 'u8', 'Inventory body picture (BODYn.PCC)'),
      raw('colour', 'Map colour', 72, 'u8', 'Colour of the figure on the map'),
    ] },
    { title: 'Biography', fields: [{ key: 'bio', label: 'Text', src: 'bio', len: 320, type: 'text' }] },
    { title: 'Set by the game while playing', panel: 'campaign', cols: 4, hint: 'The game overwrites these during a campaign; the file holds their starting values.', fields: [
      raw('avail', 'Availability', 75, 'u8', '0 = free, 1-49 = days away, 50 = on the team'),
      { key: 'grudge1', label: 'Grudge', src: 'raw', off: 59, type: 'merc' },
      { key: 'grudge2', label: 'Grudge 2', src: 'raw', off: 76, type: 'merc' },
      { key: 'grudge3', label: 'Grudge 3', src: 'raw', off: 77, type: 'merc' },
      { key: 'noreturn', label: 'Refuses to return', src: 'raw', off: 61, type: 'flag' },
      raw('owed', 'Pay owed $', 62, 'u16'),
      raw('pool', 'Energy start', 43, 'u8', 'The game resets it to 100 when hiring'),
    ] },
  ];
  // Use codes: 146, 149 and 150 are tested by the game's code; the other names follow from the items that carry them.
  const USES = { 144: 'Powered tool', 146: 'Fire', 147: 'Heal', 149: 'Throw', 150: 'Stab', 151: 'Pick lock', 152: 'Unlock', 154: 'Photograph', 155: 'Lay mine', 157: 'Throw or place (157)', 158: 'Probe wall', 159: 'Pry', 160: 'Detect metal', 161: 'None', 163: 'Use 163' };
  const ITEM_USE = { key: 'use', label: 'Use', src: 'raw', off: 0, type: 'choice', choices: USES };
  const ITEM_UNITS = { key: 'units', label: 'Default quantity (99 = single)', src: 'raw', off: 3, type: 'u8' };
  const itemUnitsLabel = use => use === 146 ? 'Ammo capacity (rounds)' : ITEM_UNITS.label;
  const ITEM_GROUPS = [
    { title: 'Text', fields: [
      { key: 'name', label: 'Name', src: 'name', len: L.itemNameBytes, type: 'str', wide: true },
      { key: 'description', label: 'Description', src: 'description', len: L.itemTextRecord - L.itemNameBytes, type: 'text' },
    ] },
    { title: 'Weapon', need: 'weapon', fields: [
      { key: 'wclass', label: 'Class', src: 'weapon', off: 0, type: 'choice', choices: { 0: 'Not a weapon', 1: 'Pistol', 2: 'Shotgun', 3: 'Rifle', 4: 'Blade' } },
      { key: 'wammo', label: 'Ammunition', src: 'weapon', off: 1, type: 'item' },
      { key: 'wdamage', label: 'Damage', src: 'weapon', off: 5, type: 'u8' },
      { key: 'wspeed', label: 'Speed', tip: 'Higher speed means fewer action points per attack.', src: 'weapon', off: 3, type: 'u8' },
      { key: 'wraise', label: 'Action points to raise', src: 'weapon', off: 2, type: 'u8' },
      { key: 'wmove', label: 'Tiles before aim penalty', tip: 'Aim drops by 5 for each extra tile moved.', src: 'weapon', off: 4, type: 'u8' },
    ] },
    { title: 'General', need: 'raw', fields: [
      ITEM_USE,
      { key: 'menu', label: 'Menu type', src: 'raw', off: 1, type: 'choice', choices: { 0: 'None', 1: 'Plain', 2: 'Equipment', 3: 'Gun', 4: 'Kit', 5: 'Drinkable', 6: 'Money' } },
      { key: 'range', label: 'Range (1 = touch)', src: 'raw', off: 9, type: 'u8' },
      ITEM_UNITS,
      { key: 'stack', label: 'Stack size', src: 'raw', off: 4, type: 'u8' },
      { key: 'picture', label: 'Picture number', src: 'raw', off: 2, type: 'u8' },
      { key: 'pockets', label: 'Pockets it gives when worn', src: 'extra', off: 0, type: 'u8' },
    ] },
    { title: 'Condition', need: 'raw', fields: [
      { key: 'hascond', label: 'Has a condition value', src: 'raw', off: 8, type: 'flag' },
      { key: 'wears', label: 'Wears out and can break', src: 'raw', off: 5, type: 'flag' },
      { key: 'halfwear', label: 'Takes half wear', src: 'raw', off: 10, type: 'flag' },
      { key: 'water', label: 'Damaged by water', src: 'raw', off: 6, type: 'flag' },
      { key: 'repair', label: 'Can be repaired', src: 'raw', off: 7, type: 'flag' },
      { key: 'sinks', label: 'Lost when dropped in water', src: 'raw', off: 11, type: 'flag' },
    ] },
  ];
  ITEM_GROUPS.push({ title: 'Micky', need: 'extra', hint: 'What the arms dealer asks for one piece. An item without a price is never offered. In a premium offer he fills all but one line with items of tier 4 or 5.', fields: [
    { key: 'price', label: 'Price ($, 0 = not sold)', src: 'extra', off: 1, type: 'num' },
    { key: 'tier', label: 'Tier (1 to 5)', src: 'extra', off: 2, type: 'num', max: 5 },
  ] });
  const PRICE = ITEM_GROUPS.at(-1).fields[0], TIER = ITEM_GROUPS.at(-1).fields[1];
  // An added item either behaves like an original item ("behavesLike") or is a Deadly Games item
  // ("deadlyGames": its number there), which behaves as it did in Deadly Games (host-mods.c).
  const dgOf = (i) => (i.id >= FIRST_ITEM && i.like && i.like.length > 1 ? val('items', i, DG_FIELD) : 0);
  ITEM_GROUPS.push({ title: 'Added item', need: 'like', only: (i) => !dgOf(i), hint: 'Sounds, armour values and other behaviour that the game ties to fixed item numbers are taken from this original item.', fields: [
    { key: 'like', label: 'Behaves like', src: 'like', off: 0, type: 'item', originalOnly: true },
  ] });
  ITEM_GROUPS.push({ title: 'Deadly Games item', need: 'like', only: (i) => !!dgOf(i), hint: 'This item behaves as it did in Deadly Games, not like an original item. The game sorts it by its own weapon class, use and armour; its sounds, loudness, armour, enemy threat and blade wear are Deadly Games values in weapons.json. What was checked is in docs/deadly-games-item-behaviour.md.', fields: [
    { key: 'dg', label: 'Number in Deadly Games', src: 'like', off: 1, type: 'u8', max: 125 },
  ] });
  const LIKE = ITEM_GROUPS.at(-2).fields[0], DG_FIELD = ITEM_GROUPS.at(-1).fields[0], POCKETS_FIELD = ITEM_GROUPS.flatMap(g => g.fields).find(f => f.key === 'pockets');
  const itemExists = (i) => i.id < FIRST_ITEM || !!val('items', i, ITEM_GROUPS[0].fields[0]);
  // Filter group of an item. Added items without an original to go by are sorted by what they are: launchers and mortars are weapons, their shells are ammo.
  // Deadly Games items go by Deadly Games' own order (weapons 1-22, ammunition 23-32, explosives 33-48, wear 49-62).
  const dgGroup = (n) => (n <= 22 ? 'Weapons' : n <= 32 ? 'Ammo' : n <= 48 ? 'Explosives' : n <= 62 ? 'Wear' : n >= 122 && n <= 125 ? 'Weapons' : 'Other');
  const itemGroup = (i) => { const dg = dgOf(i); if (dg) return dgGroup(dg); if (i.id >= FIRST_ITEM) { if (/shell|ammo/i.test(i.name)) return 'Ammo'; if (i.weapon || /launcher|mortar/i.test(i.name)) return 'Weapons'; } const k = itemKind(i); return k >= 1 && k <= 16 ? 'Weapons' : k >= 17 && k <= 34 ? 'Explosives' : k >= 35 && k <= 53 ? 'Wear' : k >= 54 && k <= 63 ? 'Ammo' : 'Other'; };
  // The original number that decides its category. For a Deadly Games item the same group the
  // game works out (host-mods.c, settle_deadly_games): gun class 1/2/3 -> 1/8/9, blade -> 15,
  // thrown (use 149) -> 28, body armour -> 45 or with pockets 49, a gun's ammunition -> 54, else 67.
  const ITEM_FIELD = (key) => ITEM_GROUPS.flatMap(g => g.fields).find(f => f.key === key);
  const WEAPON_CLASS = ITEM_FIELD('wclass'), WEAPON_AMMO = ITEM_FIELD('wammo'), USE_FIELD = ITEM_FIELD('use');
  const dgKind = (i, dg) => {
    const cls = i.weapon ? val('items', i, WEAPON_CLASS) : 0;
    if (cls >= 1 && cls <= 4) return [0, 1, 8, 9, 15][cls];
    if (i.raw && val('items', i, USE_FIELD) === 149) return 28;
    if (dg >= 53 && dg <= 58) return val('items', i, POCKETS_FIELD) ? 49 : 45;
    return D.items.some(g => g.weapon && itemExists(g) && val('items', g, WEAPON_CLASS) >= 1 && val('items', g, WEAPON_CLASS) <= 3 && val('items', g, WEAPON_AMMO) === i.id) ? 54 : 67;
  };
  const itemKind = (i) => { if (i.id < FIRST_ITEM || !i.like) return i.id; const dg = dgOf(i); return dg ? dgKind(i, dg) : val('items', i, LIKE); };
  const PICTURE = ITEM_GROUPS.flatMap(g => g.fields).find(f => f.key === 'picture');
  // Pictures 118 and up belong to added items: { w, icon, px } with px as base64 rows in the
  // game's item colours and icon = an original picture whose small map icon stands in.
  const FIRST_PIC = D.firstAddedPicture || 118, ITEMPICS = 'ja-editor-item-pics';
  let itemPics = { ...(D.addedPics || {}) }, itemPicsDirty = false;
  try { const kept = JSON.parse(localStorage.getItem(ITEMPICS) || 'null'); if (kept && kept.install === D.install) { itemPics = kept.pics; itemPicsDirty = !!kept.dirty; } } catch { /* ignore */ }
  const persistItemPics = () => { try { localStorage.setItem(ITEMPICS, JSON.stringify({ install: D.install, pics: itemPics, dirty: itemPicsDirty })); } catch { /* ignore */ } };
  const itemPicUrls = new Map();
  const addedPicUrl = (n) => { const pic = itemPics[n]; if (!pic || !D.itemPalette) return null; if (!itemPicUrls.has(pic.px)) itemPicUrls.set(pic.px, window.JAPIC.toUrl(window.JAPIC.fromB64(pic.px), pic.w, 16, window.JAPIC.fromB64(D.itemPalette), 0, 0, pic.w, 16, 0, 23)); return itemPicUrls.get(pic.px); };
  const sprite = (item) => { const n = item && item.raw ? val('items', item, PICTURE) : 0; return n >= FIRST_PIC ? addedPicUrl(n) : n > 0 && D.sprites[n] ? D.sprites[n].url : null; };
  window.JAMAPS.itemSprite = id => sprite(D.items[id]);
  const pictureOf = item => item?.raw ? val('items', item, PICTURE) : 0;
  window.JAMAPS.tacticalPicture = (id, icons) => {
    const picture = pictureOf(D.items[id]);
    if (picture < FIRST_PIC || picture === 255 || icons?.[picture]) return picture;
    const firstItem = D.items.find(item => pictureOf(item) === picture);
    const borrowed = firstItem && pictureOf(D.items[itemKind(firstItem)]);
    return borrowed < FIRST_PIC ? borrowed : 0;
  };
  const known = (groups, src) => new Set(groups.flatMap(g => g.fields).filter(f => f.src === src).flatMap(f => Array.from({ length: f.len || (f.type === 'u16' ? 2 : 1) }, (_, i) => f.off + i)));
  const unknownFields = (groups, src, from, to) => {
    const k = known(groups, src), out = [];
    for (let off = from; off < to; off++) if (!k.has(off)) out.push({ key: `${src}${off}`, label: '+' + off, src, off, type: 'u8' });
    return out;
  };
  const MERC_UNKNOWN = unknownFields(MERC_GROUPS, 'raw', 40, L.mercRecord);
  const isCustomTemplate = (m) => m.id === J0.SIZES.customMercId;
  const mercExists = (m) => !isCustomTemplate(m) && !!val('mercs', m, MERC_GROUPS[0].fields[1]);
  const mercListed = (m) => isCustomTemplate(m) || mercExists(m);
  const ITEM_UNKNOWN = unknownFields(ITEM_GROUPS, 'raw', 0, L.exe.itemRecord);

  // Crafting recipes (item used on item gives a result): 82 from the game plus free places up to 128.
  const RECIPE_FIELDS = [
    { key: 'a', label: 'Use this item', src: 'raw', off: 0, type: 'item' },
    { key: 'b', label: 'On this item', src: 'raw', off: 1, type: 'item' },
    { key: 'result', label: 'Result', tip: 'Choose — for an attachment. This creates no new item.', src: 'raw', off: 2, type: 'item' },
    { key: 'how', label: 'Method', src: 'raw', off: 3, type: 'choice', choices: { 0: 'Always works', 1: 'Skill check; failure damages both parts', 2: 'Skill check', 3: 'Skill check (explosives)', 4: 'Merge two of a kind (adds their condition)' } },
  ];
  const RECIPE_GROUPS = [{ title: 'Recipe', cols: 2, hint: 'Choose a result to make an item. Leave it at — to attach the first item to the second. There are 128 recipe slots.', fields: RECIPE_FIELDS }];
  const recipeText = (r) => {
    const [a, b, res] = RECIPE_FIELDS.slice(0, 3).map(f => val('recipes', r, f));
    if (!a && !b) return '(free place)';
    if (!a || !b) return `${a ? itemName(a) : '?'} + ${b ? itemName(b) : '?'} (incomplete)`;
    return res ? `${itemName(a)} + ${itemName(b)} → ${itemName(res)}` : `${itemName(a)} fits on ${itemName(b)}`;
  };
  const KINDS = {
    mercs: {
      label: 'Mercs', list: D.mercs, groups: MERC_GROUPS, unknown: MERC_UNKNOWN,
      filters: { All: mercListed, 'A.I.M.': m => m.id < 60 && mercExists(m), Added: m => m.id >= D.firstAdded && mercListed(m), Natives: m => m.id >= 60 && m.id < 64 },
      title: m => isCustomTemplate(m) ? 'Custom 1' : val('mercs', m, MERC_GROUPS[0].fields[1]) || '(unnamed)',
      listName: m => isCustomTemplate(m) ? 'Custom 1' : val('mercs', m, MERC_GROUPS[0].fields[0]) || '(unnamed)',
      sub: m => isCustomTemplate(m) ? 'Starting equipment' : `$${val('mercs', m, MERC_GROUPS[0].fields[2])} · level ${val('mercs', m, MERC_GROUPS[0].fields[3])}`,
      art: m => portraitUrl(m), artClass: 'merc',
    },
    recipes: {
      label: 'Recipes', list: D.recipes, groups: RECIPE_GROUPS, unknown: [],
      filters: { All: () => true, Attach: r => (r.raw[0] || r.raw[1]) && !val('recipes', r, RECIPE_FIELDS[2]), Make: r => val('recipes', r, RECIPE_FIELDS[2]) > 0, Free: r => !val('recipes', r, RECIPE_FIELDS[0]) && !val('recipes', r, RECIPE_FIELDS[1]) },
      title: r => recipeText(r), listName: r => recipeText(r), sub: () => '',
      art: r => sprite(D.items[val('recipes', r, RECIPE_FIELDS[2]) || val('recipes', r, RECIPE_FIELDS[0])]), artClass: 'item',
    },
    items: {
      label: 'Items', list: D.items, groups: ITEM_GROUPS, unknown: ITEM_UNKNOWN,
      filters: { All: itemExists, ...Object.fromEntries(['Weapons', 'Explosives', 'Wear', 'Ammo', 'Other'].map(g => [g, i => itemExists(i) && itemGroup(i) === g])) },
      title: i => val('items', i, ITEM_GROUPS[0].fields[0]) || '(unnamed)',
      listName: i => val('items', i, ITEM_GROUPS[0].fields[0]) || '(unnamed)',
      sub: () => '',
      art: i => sprite(i), artClass: 'item',
    },
  };

  // Micky the arms dealer: settings and the rows of his stock (micky.json); prices are item values.
  const MICKY_SET = [
    { key: 'on', label: 'Micky visits', src: 'set', off: 0, type: 'flag' },
    { key: 'chance', label: 'Daily visit chance (%)', src: 'set', off: 1, type: 'u8', max: 100 },
    { key: 'firstday', label: 'Earliest visit day', src: 'set', off: 2, type: 'u8' },
    { key: 'delaymin', label: 'Minimum delay (s)', tip: 'Minimum time on the map before Micky appears.', src: 'set', off: 3, type: 'u8' },
    { key: 'delaymax', label: 'Maximum delay (s)', tip: 'Maximum time on the map before Micky appears.', src: 'set', off: 4, type: 'u8' },
    { key: 'ammo', label: 'Ammo included (%)', tip: 'Chance that a gun comes with its ammunition.', src: 'set', off: 5, type: 'u8', max: 100 },
  ];
  const MICKY_STOCK = [
    { key: 'item', label: 'Item', src: 'row', off: 0, type: 'item' },
    { key: 'group', label: 'Group', src: 'row', off: 1, type: 'choice', choices: { 0: 'Group 1: basic gear', 1: 'Group 2: better gear', 2: 'Group 3: top gear' } },
    { key: 'quantity', label: 'How many', src: 'row', off: 2, type: 'choice', choices: { 0: 'One', 1: '1 up to a full stack', 2: 'Ammunition: 5, 10, 15, 20 or 25' } },
    { key: 'weight', label: 'Chance against the rest of its group (%)', src: 'row', off: 3, type: 'u8', max: 100 },
  ];
  const MICKY_GROUPS = [
    { title: 'Visits', need: 'set', cols: 3, hint: 'The game checks once a day when you open the map. Delays start when the map opens.', fields: MICKY_SET },
    { title: 'Stock row', need: 'row', hint: 'An offer has 2 to 5 lines. Each line picks one of the three groups with equal chance, then a row of that group. At 100% every row of a group comes up equally often, as in Deadly Games; 50% makes a row half as likely as the others, 0% keeps it in the list but never offers it (also not as the ammunition thrown in with a gun). The list shows the resulting chance per offer line. Items without a price are never offered.', fields: MICKY_STOCK },
  ];
  const mickyItem = (r) => (r.row ? val('micky', r, MICKY_STOCK[0]) : 0);
  const mickyPrice = (r) => { const it = D.items[mickyItem(r)]; return it && it.extra ? val('items', it, PRICE) : 0; };
  // Chance that one line of an offer is this row: a third for its group, then its share of the group's priced rows by their chance.
  const mickyWeight = (r) => val('micky', r, MICKY_STOCK[3]);
  const mickyChance = (r) => {
    if (!mickyItem(r) || !mickyPrice(r) || !mickyWeight(r)) return 0;
    const g = val('micky', r, MICKY_STOCK[1]);
    const total = MICKY.slice(1).filter(x => mickyItem(x) && mickyPrice(x) && val('micky', x, MICKY_STOCK[1]) === g).reduce((sum, x) => sum + mickyWeight(x), 0);
    return total ? 100 * mickyWeight(r) / total / 3 : 0;
  };
  const mickyGroupFilter = (g) => (r) => !!mickyItem(r) && val('micky', r, MICKY_STOCK[1]) === g;
  KINDS.micky = {
    label: 'Micky', list: MICKY, groups: MICKY_GROUPS, unknown: [],
    filters: { All: r => !!r.set || !!mickyItem(r), 'Group 1': mickyGroupFilter(0), 'Group 2': mickyGroupFilter(1), 'Group 3': mickyGroupFilter(2), 'No price': r => !!mickyItem(r) && !mickyPrice(r), 'Never offered': r => !!mickyItem(r) && !!mickyPrice(r) && !mickyWeight(r), Free: r => !r.set && !mickyItem(r) },
    title: r => (r.set ? 'Micky the arms dealer' : mickyItem(r) ? itemName(mickyItem(r)) : '(free row)'),
    listName: r => (r.set ? 'Settings' : mickyItem(r) ? itemName(mickyItem(r)) : '(free row)'),
    sub: r => (r.set ? `shows up ${val('micky', r, MICKY_SET[0]) ? val('micky', r, MICKY_SET[1]) + '% of days' : 'never'}` : !mickyItem(r) ? '' : !mickyPrice(r) ? 'no price: never offered' : !mickyWeight(r) ? `${mickyPrice(r)} · chance 0%: never offered` : `${mickyPrice(r)} · ${mickyChance(r).toFixed(1)}% per line`),
    art: r => (r.set ? null : sprite(D.items[mickyItem(r)])), artClass: 'item',
  };

  // Deadly Games is a second, read-only source: browse it and copy an entry into a slot of this game.
  const norm = (t) => t.toLowerCase().replace(/[^a-z0-9]/g, '');
  const ALIAS = { locksmithkit: 'locksmithskit', chunkofsteel: 'steel', treatedhelmet: 'trthelmet', plasticexplosives: 'plasticexplosive', landmine: 'mine', clothrag: 'rag', '35mmcamera': 'camera', gascanister: 'gascan' };
  const DG = D.dg;
  if (DG) {
    const jaItems = new Map(D.items.map(it => [norm(it.name), it.id])), jaMercs = new Set(D.mercs.map(m => { const end = m.raw.indexOf(0); return norm(String.fromCharCode(...m.raw.slice(0, end < 0 || end > 10 ? 10 : end))); }));
    for (const it of DG.items) { const k = norm(it.name); it.twin = jaItems.get(ALIAS[k] || k); it.isNew = it.twin === undefined && !/^unused/i.test(it.name); }
    for (const m of DG.mercs) m.isNew = !jaMercs.has(norm(m.nick));
    KINDS.dgmercs = { label: 'DG mercs', readOnly: true, list: DG.mercs, filters: { New: m => m.isNew, All: () => true },
      title: m => m.name, listName: m => m.nick, sub: m => `$${m.fee} · level ${m.level}`, art: m => m.portrait, artClass: 'merc' };
// Same record layout as the base game in the first 12 item bytes and 6 weapon bytes, so the
    // same fields apply; Deadly Games adds a price, two more item bytes and a weapon rating.
    const DG_ITEM_GROUPS = [...ITEM_GROUPS, { title: 'Deadly Games extras', need: 'raw', fields: [
      { key: 'price', label: 'Price $ (65535 = not sold)', src: 'raw', off: 12, type: 'u16' },
      { key: 'tier', label: 'Shop quality tier (0-5)', src: 'raw', off: 15, type: 'u8' },
      { key: 'goal', label: 'Can be a mission goal', src: 'raw', off: 14, type: 'flag' },
      { key: 'threat', label: 'Weapon rating (used by the enemy AI)', src: 'weapon', off: 6, type: 'u16' },
    ] }];
    KINDS.dgitems = { label: 'DG items', list: DG.items, groups: DG_ITEM_GROUPS, unknown: [],
      filters: { New: i => i.isNew, All: () => true, Weapons: i => (i.id >= 1 && i.id <= 22) || i.id >= 122, Explosives: i => (i.id >= 32 && i.id <= 48) || (i.id >= 115 && i.id <= 121), Wear: i => (i.id >= 49 && i.id <= 62) || (i.id >= 73 && i.id <= 76), Ammo: i => i.id >= 23 && i.id <= 31,
        Other: i => i.id === 0 || (i.id >= 63 && i.id <= 72) || (i.id >= 77 && i.id <= 114) },
      title: i => val('dgitems', i, ITEM_GROUPS[0].fields[0]) || '(unnamed)', listName: i => val('dgitems', i, ITEM_GROUPS[0].fields[0]) || '(unnamed)', sub: () => '', art: i => i.picture, artClass: 'item' };
  }

  // Pictures of added mercs (67 and up): the 148x69 portrait PCX and the 28x29 small face, base64.
  // savedPics is what the game has; picEdits holds changes not saved yet (null = picture removed).
  const P = window.JAPIC, PICS = 'ja-editor-pics';
  let savedPics = { ...(D.added || {}) }, picEdits = {};
  try { const kept = JSON.parse(localStorage.getItem(SAVED) || 'null'); if (kept && kept.generated === D.generated && kept.pics) savedPics = kept.pics; } catch { /* ignore */ }
  try { const kept = JSON.parse(localStorage.getItem(PICS) || 'null'); if (kept && kept.install === D.install) picEdits = kept.edits || {}; } catch { /* ignore */ }
  const persistPics = () => { try { localStorage.setItem(PICS, JSON.stringify({ install: D.install, edits: picEdits })); } catch { /* ignore */ } };
  const picOf = (id) => (id in picEdits ? picEdits[id] : savedPics[id]) || null;
  const urlCache = new Map();
  function portraitUrl(m) {
    const pic = m.id >= D.firstAdded ? picOf(m.id) : null;
    if (!pic) return m.id >= D.firstAdded ? null : m.portrait;
    if (!urlCache.has(pic.pcx)) { const img = P.pcxDecode(P.fromB64(pic.pcx)); urlCache.set(pic.pcx, P.toUrl(img.px, img.w, img.h, img.pal, 0, 0, 56, 50)); }
    return urlCache.get(pic.pcx);
  }
  // The whole 148x69 portrait sheet (face, eye and mouth frames) for the living portrait: an added
  // merc's own picture, or the game's MAIN.DAT entry.
  let mainDat = null;
  function portraitSheet(m) {
    const pic = m.id >= D.firstAdded ? picOf(m.id) : null;
    if (pic) return P.pcxDecode(P.fromB64(pic.pcx));
    if (m.id >= D.firstAdded || !D.mainDat) return null;
    if (!mainDat) {
      const d = P.fromB64(D.mainDat), v = new DataView(d.buffer), n = v.getUint32(20, true) - 1;
      mainDat = new Map();
      for (let i = 0; i < n; i++) { const e = 32 + i * 32; let name = ''; for (let k = 0; k < 16 && d[e + k]; k++) name += String.fromCharCode(d[e + k]); mainDat.set(name.toUpperCase(), d.subarray(v.getUint32(e + 16, true), v.getUint32(e + 16, true) + v.getUint32(e + 20, true))); }
    }
    const art = mainDat.get(String(m.id));
    if (!art) return null;
    const img = P.pcxDecode(art);
    return img.w === 148 && img.h === 69 ? img : null;
  }
  const setPic = (id, pic) => { if (pic === null && !(id in savedPics)) delete picEdits[id]; else picEdits[id] = pic; status = ''; persistPics(); };
  async function importPicture(id, file) {
    const image = await P.fileToPortrait(file);
    const palette = P.fromB64(D.portraitPalette);
    const pixels = P.quantize(image.portrait, image.sheet ? 148 * 69 : 56 * 50, palette, D.portraitColours);
    const small = P.quantize(image.small, 28 * 29, P.fromB64(D.facePalette), D.faceColours);
    const sheet = image.sheet ? pixels : P.portraitFromFace(pixels);
    setPic(id, { pcx: P.toB64(P.pcxEncode(sheet, 148, 69, P.fromB64(D.portraitHeader), palette)), small: P.toB64(small) });
  }

  // Deadly Games item edits have no place in the game's files yet (its item list cannot grow
  // until the engine work is done), so they are kept in ja-deadly-games-items.json.
  let dgSaved = D.dgSaved || {};
  try { const kept = JSON.parse(localStorage.getItem(SAVED) || 'null'); if (kept && kept.generated === D.generated && kept.dgSaved) dgSaved = kept.dgSaved; } catch { /* ignore */ }
  function applyDgSaved(map) {
    if (!DG) return;
    const F = Object.fromEntries(KINDS.dgitems.groups.flatMap(g => g.fields).map(f => [f.key, f]));
    for (const [key, value] of Object.entries(map)) {
      const [, id, name] = key.split('.'), entry = DG.items[id], f = F[name];
      if (!entry || !f || !entry[f.src] && f.type !== 'str' && f.type !== 'text') continue;
      if (f.type === 'str' || f.type === 'text') entry[f.src] = value;
      else if (f.type === 'u16') { entry[f.src][f.off] = value & 255; entry[f.src][f.off + 1] = value >> 8; }
      else entry[f.src][f.off] = value;
    }
  }
  applyDgSaved(dgSaved);

  // ---- values and edits ---------------------------------------------------------------------
  let edits = {}, status = '';
  try { const saved = JSON.parse(localStorage.getItem(STORE) || 'null'); if (saved && saved.install === D.install) edits = saved.edits || {}; } catch { /* storage unavailable */ }
  const persist = () => { try { localStorage.setItem(STORE, JSON.stringify({ install: D.install, edits })); } catch { /* ignore */ } };
  const editKey = (kind, entry, f) => `${kind}.${entry.id}.${f.key}`;
  function original(entry, f) {
    const block = entry[f.src];
    if (f.type === 'str' && Array.isArray(block)) { let s = ''; for (let i = f.off; i < f.off + f.len && block[i]; i++) s += String.fromCharCode(block[i]); return s; }
    if (f.type === 'str' || f.type === 'text') return block || '';
    if (f.type === 'u16') return block[f.off] | (block[f.off + 1] << 8);
    return block[f.off];
  }
  function val(kind, entry, f) { const k = editKey(kind, entry, f); return k in edits ? edits[k] : original(entry, f); }
  function setVal(kind, entry, f, value) {
    const k = editKey(kind, entry, f);
    if (value === original(entry, f)) delete edits[k]; else edits[k] = value;
    status = '';
    persist();
  }
  const allFields = (kind) => [...KINDS[kind].groups.flatMap(g => g.fields), ...KINDS[kind].unknown];
  function entryChanged(kind, entry) {
    if (KINDS[kind].readOnly) return false;
    if (kind === 'mercs' && (entry.id in picEdits || entry.pack?.changed)) return true;
    const prefix = `${kind}.${entry.id}.`;
    return Object.keys(edits).some(k => k.startsWith(prefix));
  }

  function revertMercDraft(merc) {
    delete picEdits[merc.id];
    const pack = merc.pack;
    if (pack?.draft) delete merc.pack;
    else if (pack?.changed) {
      if (pack.originalVoice) pack.record.voiceSet = pack.originalVoice;
      else delete pack.record.voiceSet;
      pack.changed = false;
    }
  }

  // Where a field sits in the game's files, for the exported change list.
  function fileSpot(kind, entry, f) {
    if (kind === 'micky') return { file: 'ADDED', offset: 0 };
    if (kind === 'recipes') return { file: 'JA.EXE', offset: L.exe.comboTable + entry.id * 4 + f.off };
    if (kind === 'mercs') return f.src === 'bio' ? { file: 'EDT/BIOQUOTE.EDT', offset: entry.id * 320, coded: true } : { file: 'EDT/NEWPROF.EDT', offset: entry.id * L.mercRecord + f.off };
    if (f.src === 'name') return { file: 'EDT/INVQUOTE.EDT', offset: entry.id * L.itemTextRecord, coded: true };
    if (f.src === 'description') return { file: 'EDT/INVQUOTE.EDT', offset: entry.id * L.itemTextRecord + L.itemNameBytes, coded: true };
    if (kind === 'items' && (entry.id >= FIRST_ITEM || f.src === 'extra')) return { file: 'ADDED', offset: 0 };
    if (f.src === 'weapon') return { file: 'JA.EXE', offset: L.exe.weaponTable + (entry.id - 1) * L.exe.weaponRecord + f.off };
    return { file: 'JA.EXE', offset: L.exe.itemTable + entry.id * L.exe.itemRecord + f.off };
  }
  function toBytes(f, value, coded) {
    if (f.type === 'u16') return [value & 255, value >> 8];
    if (f.type !== 'str' && f.type !== 'text') return [value & 255];
    const out = [...value].slice(0, f.len - 1).map(ch => { const c = ch.charCodeAt(0) & 255; return coded && c !== 32 ? (c + 1) & 255 : c; });
    return [...out, 0];
  }
  function changeList() {
    const changes = [];
    for (const kind of ['mercs', 'items', 'recipes', 'micky']) for (const entry of KINDS[kind].list) for (const f of allFields(kind)) {
      const k = editKey(kind, entry, f);
      if (!(k in edits)) continue;
      const at = fileSpot(kind, entry, f);
      changes.push({ kind, id: entry.id, field: f.key, what: `${KINDS[kind].label} ${entry.id} (${KINDS[kind].title(entry)}): ${f.label}`, file: at.file, offset: at.offset, was: original(entry, f), now: edits[k], bytes: toBytes(f, edits[k], at.coded) });
    }
    return changes;
  }
  function download(name, text) {
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([text], { type: 'application/json' })); a.download = name; a.click();
    URL.revokeObjectURL(a.href);
  }

  // ---- saving -------------------------------------------------------------------------------
  // The browser remembers the chosen overlay folder (IndexedDB) and asks for write permission.
  const idb = (mode, run) => new Promise((done, fail) => {
    const open = indexedDB.open('ja-editor', 1);
    open.onupgradeneeded = () => open.result.createObjectStore('handles');
    open.onerror = () => fail(open.error);
    open.onsuccess = () => { const tx = open.result.transaction('handles', mode), req = run(tx.objectStore('handles')); tx.oncomplete = () => done(req.result); tx.onerror = () => fail(tx.error); };
  });
  // Saving writes the game's editable data files (game\data): mercs.json, items.json,
  // recipes.json, portraits\<merc>.png and <merc>-face.png, pictures\<number>.png. The game reads them at start.
  async function dataFolder() {
    const want = D.dataDir.split(/[\\/]/).filter(Boolean).pop();
    let dirHandle = await Promise.race([idb('readonly', st => st.get('data')).catch(() => null), new Promise(r => setTimeout(() => r(null), 3000))]);
    if (dirHandle && (await dirHandle.requestPermission({ mode: 'readwrite' })) !== 'granted') dirHandle = null;
    if (!dirHandle) {
      alert('Choose the game\'s data folder:\n\n' + D.dataDir + '\n\nCreate it first if it does not exist. The editor remembers it afterwards.');
      dirHandle = await window.showDirectoryPicker({ id: 'ja-data', mode: 'readwrite' });
      if (dirHandle.name.toLowerCase() !== want.toLowerCase() && !confirm('The chosen folder is "' + dirHandle.name + '", not "' + want + '". Save there anyway?')) return null;
      idb('readwrite', st => st.put(dirHandle, 'data')).catch(() => null);
    }
    return dirHandle;
  }
  // Browsers without folder access (Firefox): the files are collected and handed over as one download,
  // which "Apply saved changes.cmd" (tools/apply-save.mjs) writes into the data folder.
  // In the desktop window (desktop/main.cjs) the page writes the data folder directly.
  const desktop = window.jaDesktop || null;
  const canWriteFolders = !!window.showDirectoryPicker;
  const saveTarget = async () => (desktop ? { desktop: true } : canWriteFolders ? await dataFolder() : newBundle());
  const newBundle = () => ({ bundle: true, files: {}, remove: [] });
  function downloadBundle(root) {
    const blob = new Blob([JSON.stringify({ kind: 'ja-editor-save', saved: new Date().toISOString(), dataDir: D.dataDir, files: root.files, remove: root.remove })], { type: 'application/json' });
    const link = Object.assign(document.createElement('a'), { href: URL.createObjectURL(blob), download: 'ja-editor-save.json' });
    document.body.append(link); link.click(); link.remove(); setTimeout(() => URL.revokeObjectURL(link.href), 10000);
  }
  async function writeFile(root, name, content) {
    if (root.desktop) return desktop.write(name, content);
    if (root.bundle) { root.files[name] = toB64(typeof content === 'string' ? new TextEncoder().encode(content) : content); return; }
    const parts = name.split('/');
    let folder = root;
    for (const p of parts.slice(0, -1)) folder = await folder.getDirectoryHandle(p, { create: true });
    const out = await (await folder.getFileHandle(parts.at(-1), { create: true })).createWritable();
    await out.write(content); await out.close();
  }
  async function removeFile(root, name) {
    if (root.desktop) return desktop.remove(name);
    if (root.bundle) { root.remove.push(name); return; }
    const parts = name.split('/');
    try { let folder = root; for (const p of parts.slice(0, -1)) folder = await folder.getDirectoryHandle(p); await folder.removeEntry(parts.at(-1)); } catch { /* was not there */ }
  }
  const say = (text) => { status = text; renderHeader(); };
  const WRITTEN = 'ja-editor-written'; // asset files written so far, so removed ones can be deleted
  const writtenAssets = () => { try { return JSON.parse(localStorage.getItem(WRITTEN) || 'null') || { portraits: Object.keys(D.added || {}), pictures: Object.keys(D.addedPics || {}) }; } catch { return { portraits: [], pictures: [] }; } };
  const mercPackPath = pack => `mercs/${pack.folder}/`;
  const mercPicturePath = (id, small) => {
    const pack = D.mercs.find(m => m.id === Number(id))?.pack;
    return pack ? mercPackPath(pack) + (small ? 'portrait-face.png' : 'portrait.png')
      : 'portraits/' + id + (small ? '-face.png' : '.png');
  };
  async function writeMercPack(root, merc, changes) {
    const pack = merc.pack, prefix = mercPackPath(pack);
    if (!mercExists(merc)) {
      await removeFile(root, prefix + 'merc.json');
      return;
    }
    const profile = { ...pack.record, ...J0.mercToJson(merc.id, merc.raw, merc.bio), id: pack.record.id };
    for (const field of J0.mercRelationFields) {
      const offset = J0.MERC_FIELDS.find(f => f[0] === field)[1];
      const edited = changes.some(c => c.file === NAMES.prof && c.offset === merc.id * L.mercRecord + offset);
      if (typeof pack.record[field] === 'string' && !edited) profile[field] = pack.record[field];
      else {
        const target = D.mercs.find(m => m.id === profile[field]);
        if (target?.pack) profile[field] = target.pack.record.id;
      }
    }
    const xmlPath = prefix + 'stringtable.xml';
    const updates = {};
    for (const [field, editorField, suffix] of [['shortName', 'nick', 'SHORT_NAME'], ['name', 'name', 'NAME'], ['biography', 'bio', 'BIO']]) {
      const previous = pack.record[field];
      profile[field] = J0.stringtableKey.test(previous) ? previous : 'STR_JAP_MERC_' + suffix;
      if (!J0.stringtableKey.test(previous) || changes.some(c => c.field === editorField))
        updates[profile[field]] = field === 'biography' ? merc.bio : J0.mercToJson(merc.id, merc.raw)[field];
    }
    if (Object.keys(updates).length) {
      let xml = pack.xml;
      if (xml && !root.bundle) {
        xml = root.desktop ? await desktop.readStringtable(xmlPath)
          : await (await (await (await (await root.getDirectoryHandle('mercs')).getDirectoryHandle(pack.folder)).getFileHandle('stringtable.xml')).getFile()).text();
      }
      if (!xml) xml = '<?xml version="1.0" encoding="utf-8"?>\n<Project name="Merc">\n</Project>\n';
      const values = J0.stringtableValues(xml);
      for (const key of Object.keys(updates)) {
        if (Object.hasOwn(values, key)) continue;
        if (!xml.includes(`ID="${key}"`))
          xml = xml.replace('</Project>', `  <Key ID="${key}"><English></English></Key>\n</Project>`);
      }
      pack.xml = J0.setStringtableValues(xml, updates);
      await writeFile(root, xmlPath, pack.xml);
    }
    await writeFile(root, prefix + 'merc.json', JSON.stringify(profile, null, 2) + '\n');
    pack.record = profile;
    delete pack.draft;
  }
  async function saveToGame() {
    const changes = changeList();
    const picsChanged = Object.keys(picEdits).length > 0;
    if (!changes.length && !picsChanged && !itemPicsDirty && !D.mercs.some(m => m.pack?.changed)) return;
    try {
      const root = await saveTarget();
      if (!root) return;
      // 1. Fold the edits into the current state.
      const files = {}, patches = new Map(current.patches);
      for (const c of changes) {
        if (c.file === 'ADDED') continue;
        if (c.file === 'JA.EXE') { c.bytes.forEach((v, i) => patches.set(c.offset + i, v)); continue; }
        files[c.file] = files[c.file] || fromB64(current.files[c.file]);
        files[c.file].set(c.bytes, c.offset);
      }
      const addedChanged = Object.keys(edits).some(k => k.startsWith('items.') && Number(k.split('.')[1]) >= FIRST_ITEM);
      let added = current.added;
      const now = (it, src) => { const out = [...it[src]]; for (const f of allFields('items')) if (f.src === src) { const v = val('items', it, f); if (f.type === 'num') { out[f.off] = v; continue; } out[f.off] = v & 255; if (f.type === 'u16') out[f.off + 1] = v >> 8; } return out; };
      if (addedChanged) {
        added = { items: [], weapons: [], like: [] };
        for (const it of D.items) if (it.id >= FIRST_ITEM && it.raw && itemExists(it)) { added.items.push([it.id, ...now(it, 'raw')]); added.like.push([it.id, ...now(it, 'like')]); const w = now(it, 'weapon'); if (w[0]) added.weapons.push([it.id, ...w]); }
      }
      added = { ...added, extra: D.items.filter(itemExists).map(it => [it.id, ...now(it, 'extra')]).filter(([id, ...v]) => v.some((x, k) => x !== D.items[id].extra0[k])) };
      const mickyNow = (entry, src, fields) => { const out = [...entry[src]]; for (const f of fields) out[f.off] = val('micky', entry, f); return out; };
      const mickyChanged = Object.keys(edits).some(k => k.startsWith('micky.'));
      const micky = { set: mickyNow(MICKY[0], 'set', MICKY_SET), rows: MICKY.slice(1).map(r => mickyNow(r, 'row', MICKY_STOCK)), rest: MICKY[0].rest || {} };
      const next = { files: { ...current.files }, patches: [...patches].sort((p, q) => p[0] - q[0]), added, micky };
      for (const [name, bytes] of Object.entries(files)) next.files[name] = toB64(bytes);
      const pics = { ...savedPics };
      for (const [id, pic] of Object.entries(picEdits)) { if (pic) pics[id] = pic; else delete pics[id]; }
      edits = {}; persist(); rebase(next);
      // 2. Write the data files from the new state.
      const J = window.JADATA, P2 = window.JAPIC;
      const lastRecipe = D.recipes.reduce((n, r, i) => (r.raw[0] || r.raw[1] ? i : n), -1);
      const mercRecords = D.mercs.filter(m => !m.pack && m.id < J0.SIZES.legacyMercSlots && mercListed(m)).map(m => J.mercToJson(m.id, m.raw, m.bio));
      const itemRecords = D.items.filter(itemExists).map(it => J.itemToJson(it.id, it.name, it.description, it.raw, it.weapon, it.like ? it.like[0] : undefined, it.extra, it.like ? it.like[1] : 0));
      if (D.stringtableRefs) {
        const updates = {};
        const changesByField = new Map(changes.map(change => [`${change.kind}.${change.id}.${change.field}`, change.now]));
        for (const [kind, records] of [['mercs', mercRecords], ['items', itemRecords]]) {
          for (const record of records) {
            for (const [field, key] of Object.entries(D.stringtableRefs[kind][record.id] ?? {})) {
              const editorField = field === 'shortName' ? 'nick' : field === 'biography' ? 'bio' : field;
              const location = `${kind}.${record.id}.${editorField}`;
              if (changesByField.has(location)) updates[key] = changesByField.get(location);
              record[field] = key;
            }
          }
        }
        if (Object.keys(updates).length) {
          const xml = root.desktop ? await desktop.readStringtable()
            : root.bundle ? D.stringtable : await (await (await root.getFileHandle('stringtable.xml')).getFile()).text();
          const updated = J.setStringtableValues(xml, updates);
          await writeFile(root, 'stringtable.xml', updated);
          D.stringtable = updated;
        }
      }
      await writeFile(root, 'mercs.json', J.lines('mercs', mercRecords));
      for (const merc of D.mercs.filter(m => m.pack)) {
        const updates = changes.filter(c => c.kind === 'mercs' && c.id === merc.id);
        if (updates.length || merc.pack.changed) await writeMercPack(root, merc, updates);
        merc.pack.changed = false;
      }
      await writeFile(root, 'items.json', J.lines('items', itemRecords));
      await writeFile(root, 'recipes.json', J.lines('recipes', D.recipes.slice(0, lastRecipe + 1).map(r => J.recipeToJson(r.raw))));
      if (mickyChanged) await writeFile(root, 'micky.json', J.mickyToText(micky.set, micky.rows, micky.rest));
      const before = writtenAssets(), usedPics = new Set(D.items.filter(i => i.raw && itemExists(i)).map(i => i.raw[2]).filter(n => n >= FIRST_PIC && itemPics[n]));
      // Pictures are ordinary PNG files: the portrait sheet (148x69), the small face (28x29), item pictures (16 high).
      const facePal = P2.fromB64(D.facePalette), itemPal = P2.fromB64(D.itemPalette);
      for (const [id, pic] of Object.entries(pics)) {
        const merc = D.mercs.find(m => m.id === Number(id));
        if (merc?.pack && !Object.hasOwn(picEdits, id)) continue;
        const sheet = P2.pcxDecode(P2.fromB64(pic.pcx));
        await writeFile(root, mercPicturePath(id, false), await P2.toPng(sheet.px, sheet.w, sheet.h, sheet.pal));
        await writeFile(root, mercPicturePath(id, true), await P2.toPng(P2.fromB64(pic.small), 28, 29, facePal));
      }
      for (const id of before.portraits) if (!pics[id] && !D.mercs.find(m => m.id === Number(id))?.pack) {
        await removeFile(root, mercPicturePath(id, false)); await removeFile(root, mercPicturePath(id, true));
      }
      for (const n of usedPics) { const pic = itemPics[n]; await writeFile(root, 'pictures/' + n + '.png', await P2.toPng(P2.fromB64(pic.px), pic.w, 16, itemPal, 0, 23)); }
      for (const n of before.pictures) if (!usedPics.has(Number(n))) await removeFile(root, 'pictures/' + n + '.png');
      try { localStorage.setItem(WRITTEN, JSON.stringify({ portraits: Object.keys(pics), pictures: [...usedPics].map(String) })); } catch { /* ignore */ }
      savedPics = pics; picEdits = {}; persistPics();
      itemPicsDirty = false; persistItemPics();
      try { localStorage.setItem(SAVED, JSON.stringify({ generated: D.generated, ...next, pics: savedPics, dgSaved })); } catch { /* ignore */ }
      renderAll();
      if (root.bundle) { downloadBundle(root); say('Saved as download ja-editor-save.json. Run "Apply saved changes.cmd" in the editor folder to put it into the game.'); }
      else say('Saved ' + new Date().toLocaleTimeString() + ' to ' + D.dataDir);
    } catch (err) { if (err.name !== 'AbortError') { console.error(err); say('Save failed: ' + err.message); } }
  }
  async function restoreOriginals() {
    if (!confirm('Restore the original base data and discard unsaved edits?\nDrop-in merc packs are kept.')) return;
    let bundled = false;
    try {
      {
        const root = await saveTarget();
        if (!root) return;
        const before = writtenAssets();
        for (const name of ['mercs.json', 'items.json', 'recipes.json']) await removeFile(root, name);
        for (const id of new Set([...before.portraits, ...Object.keys(savedPics)])) {
          if (D.mercs.find(m => m.id === Number(id))?.pack) continue;
          await removeFile(root, 'portraits/' + id + '.png');
          await removeFile(root, 'portraits/' + id + '-face.png');
        }
        for (const n of new Set([...before.pictures, ...Object.keys(itemPics)])) await removeFile(root, 'pictures/' + n + '.png');
        if (root.bundle) { downloadBundle(root); bundled = true; }
      }
      const next = { files: { ...D.originalFiles }, patches: [], added: NO_ADDED, micky: current.micky }; // Micky's settings are not part of the original data and stay
      const packSlots = new Set(D.mercs.filter(m => m.pack && m.raw[42]).map(m => m.id));
      for (const [file, width] of [[NAMES.prof, L.mercRecord], [NAMES.bio, J0.SIZES.bioRecord]]) {
        const base = fromB64(next.files[file]), active = fromB64(current.files[file]);
        for (const id of packSlots) base.set(active.subarray(id * width, (id + 1) * width), id * width);
        next.files[file] = toB64(base);
      }
      for (const merc of D.mercs) {
        revertMercDraft(merc);
        if (merc.pack && !packSlots.has(merc.id)) delete merc.pack;
      }
      savedPics = Object.fromEntries(Object.entries(savedPics).filter(([id]) => packSlots.has(Number(id))));
      picEdits = {}; persistPics();
      itemPics = {}; itemPicsDirty = false; persistItemPics();
      edits = {}; persist(); rebase(next);
      try { localStorage.setItem(WRITTEN, JSON.stringify({ portraits: Object.keys(savedPics), pictures: [] })); localStorage.setItem(SAVED, JSON.stringify({ generated: D.generated, ...next, pics: savedPics, dgSaved: {} })); } catch { /* ignore */ }
      renderAll();
      say(bundled ? 'Downloaded ja-editor-save.json. Run "Apply saved changes.cmd" in the editor folder to remove the data files.' : 'Original data restored');
    } catch (err) { if (err.name !== 'AbortError') say('Restore failed: ' + err.message); }
  }

  // ---- page ---------------------------------------------------------------------------------
  const state = { kind: 'mercs', id: { mercs: 0, items: 1, recipes: 4, micky: 0, dgmercs: 60, dgitems: 5 }, filter: { mercs: 'All', items: 'All', recipes: 'All', micky: 'All', dgmercs: 'New', dgitems: 'New' }, search: '' };
  const isWorkspaceTab = () => ['metavira', 'map', 'saves', 'scripts'].includes(state.kind);
  const el = (tag, props = {}, ...kids) => { const n = Object.assign(document.createElement(tag), props); n.append(...kids.filter(k => k != null)); return n; };
  const itemName = (id) => { const it = D.items[id]; return it ? KINDS.items.listName(it) : `Item ${id}`; };
  const { action, icon, rememberToggle } = window.JAUI;
  const tabs = {
    mercs: 'Mercs', items: 'Items', recipes: 'Recipes', micky: 'Micky',
    metavira: 'Metavira', map: 'Map', scripts: 'Scripts', saves: 'Savegames',
  };
  for (const [kind, label] of Object.entries(tabs)) {
    const tab = el('button', { type: 'button', id: 'tab-' + kind, onclick: () => {
      state.kind = kind;
      state.search = $('search').value = '';
      renderAll();
      $('list').querySelector('.on')?.scrollIntoView({ block: 'nearest' });
    } }, icon(kind), label);
    if (KINDS[kind]) tab.append(el('span', { className: 'count' }));
    $('tabs').append(tab);
  }
  $('actions').append(
    Object.assign(action('save', 'Save to game', saveToGame, 'Write changes to game\\data for the next game start. The installed game stays untouched.'), { id: 'save' }),
    Object.assign(action('discard', 'Discard changes', () => {
      if (!confirm('Discard the changes that are not saved yet?')) return;
      D.mercs.forEach(revertMercDraft);
      picEdits = {};
      persistPics();
      itemPicsDirty = false;
      persistItemPics();
      edits = {};
      persist();
      status = '';
      renderAll();
    }, 'Discard unsaved changes across all data tabs.'), { id: 'revert' }),
    Object.assign(action('restore', 'Restore originals', restoreOriginals, 'Remove the saved data files so the game uses its original data.'), { id: 'restore' }));
  $('save').classList.add('primary');
  $('query').prepend(icon('search'));

  function renderHeader() {
    const explore = isWorkspaceTab();
    for (const [kind, label] of Object.entries(tabs)) {
      const tab = $('tab-' + kind);
      tab.classList.toggle('on', kind === state.kind);
      tab.setAttribute('aria-pressed', String(kind === state.kind));
      const K = KINDS[kind];
      if (!K) continue;
      const count = kind === 'mercs' ? K.list.filter(mercListed).length
        : kind === 'items' ? K.list.filter(itemExists).length
        : kind === 'recipes' ? K.list.filter(r => val(kind, r, RECIPE_FIELDS[0]) || val(kind, r, RECIPE_FIELDS[1])).length
        : K.list.filter(r => mickyItem(r)).length;
      tab.querySelector('.count').textContent = ' ' + count;
      tab.title = label + ' (' + count + ')';
    }
    for (const id of ['changes', 'actions', 'notes']) $(id).hidden = explore;
    const n = Object.keys(edits).length + Object.keys(picEdits).length + (itemPicsDirty && !Object.keys(edits).length ? 1 : 0) +
      D.mercs.filter(m => m.pack?.changed).length;
    $('changes').textContent = n ? `${n} unsaved` : '';
    $('changes').className = n ? 'pending' : '';
    $('message').hidden = explore || !status;
    $('message').textContent = status;
    $('save').disabled = $('revert').disabled = !n;
    const saved = current.patches.length || current.added.items.length || Object.keys(savedPics).length || Object.keys(dgSaved).length || Object.keys(D.originalFiles).some(k => current.files[k] !== D.originalFiles[k]);
    $('restore').disabled = !saved;
  }
  function renderList() {
    const K = KINDS[state.kind], q = state.search.trim().toLowerCase();
    const label = state.kind === 'micky' ? 'stock' : K.label.toLowerCase();
    $('search').placeholder = 'Search ' + label + ' or ID';
    $('search').setAttribute('aria-label', $('search').placeholder);
    $('search').title = $('search').placeholder + ' (Ctrl+F)';
    $('create').replaceChildren();
    if (state.kind === 'items' && D.exeKnown) $('create').append(action('add', 'New item', newItem, 'Create an item alongside the existing ones.'));
    if (state.kind === 'mercs') $('create').append(action('add', 'New merc', newMerc, 'Create a merc alongside the existing ones.'));
    $('filters').replaceChildren(...Object.keys(K.filters).map(name => {
      const active = name === state.filter[state.kind];
      return el('button', { className: active ? 'on' : '', ariaPressed: String(active), textContent: name, onclick: () => {
        state.filter[state.kind] = name;
        renderList();
        $('list').scrollTop = 0;
        $('filters').querySelector('.on').focus();
      } });
    }));
    const rows = K.list.filter(K.filters[state.filter[state.kind]]).filter(e => !q || `${K.listName(e)} ${K.title(e)} ${e.id}`.toLowerCase().includes(q));
    $('list').setAttribute('aria-label', K.label);
    $('no-results').hidden = rows.length > 0;
    $('list').replaceChildren(...rows.map(e => {
      const art = K.art(e);
      const selected = e.id === state.id[state.kind];
      const li = el('li', { id: 'entry-' + e.id, role: 'option', ariaSelected: String(selected), title: K.title(e),
        className: (selected ? 'on ' : '') + (entryChanged(state.kind, e) ? 'changed' : ''), onclick: () => select(state.kind, e.id) },
        el('span', { className: 'icon ' + K.artClass }, art ? el('img', { src: art, alt: '' }) : null),
        el('span', {}, el('div', { className: 'name', textContent: K.listName(e) }), K.sub(e) ? el('div', { className: 'sub', textContent: K.sub(e) }) : null),
        el('span', { className: 'id', textContent: e.id }));
      li.dataset.id = e.id;
      return li;
    }));
    const active = $('list').querySelector('.on');
    if (active) $('list').setAttribute('aria-activedescendant', active.id);
    else $('list').removeAttribute('aria-activedescendant');
  }
  function select(kind, id) {
    if (kind !== state.kind || !$('list').querySelector(`li[data-id="${id}"]`)) {
      state.search = $('search').value = '';
      const K = KINDS[kind], target = K.list.find(e => e.id === id);
      if (target && !K.filters[state.filter[kind]](target)) state.filter[kind] = 'All';
    }
    state.kind = kind; state.id[kind] = id;
    renderAll();
    const row = $('list').querySelector(`li[data-id="${id}"]`);
    if (row) row.scrollIntoView({ block: 'nearest' });
  }

  function fieldRow(kind, entry, f) {
    const row = el('div', { className: 'field' + (f.type === 'text' || f.wide ? ' wide' : '') });
    const mark = () => row.classList.toggle('changed', editKey(kind, entry, f) in edits);
    const commit = (value) => { setVal(kind, entry, f, value); mark(); renderHeader(); refreshListRow(kind, entry); };
    let input, bar;
    const cur = val(kind, entry, f);
    if (f.type === 'u8' || f.type === 'u16' || f.type === 'num') {
      const max = f.max || (f.type === 'u8' ? 255 : 65535);
      input = el('input', { type: 'number', min: 0, max, value: cur });
      input.oninput = () => { const v = Math.max(0, Math.min(max, Math.round(Number(input.value) || 0))); commit(v); if (bar) bar.style.width = Math.min(100, v) + '%'; };
      input.onblur = () => { input.value = val(kind, entry, f); if (f === PICTURE) renderAll(); };
    } else if (f.type === 'flag') {
      input = el('input', { type: 'checkbox', checked: cur !== 0 });
      input.onchange = () => commit(input.checked ? (original(entry, f) || 1) : 0);
    } else if (f.type === 'item' || f.type === 'choice' || f.type === 'merc') {
      const options = f.type === 'item' && f.originalOnly ? D.items.filter(it => it.id > 0 && it.id < FIRST_ITEM).map(it => [it.id, `${itemName(it.id)}  (${it.id})`]) : f.type === 'item' ? (kind === 'dgitems' ? DG.items.map(it => [it.id, it.id === 0 ? '—' : `${KINDS.dgitems.listName(it)}  (${it.id})`]) : D.items.filter(it => itemExists(it)).map(it => [it.id, it.id === 0 ? '—' : `${itemName(it.id)}  (${it.id})`]))
        : f.type === 'merc' ? [...(f.noNone ? [] : [[99, '—']]), ...D.mercs.filter(m => m.id < 60 || (f.natives && m.id < 64) || (!f.noNone && m.id >= D.firstAdded && mercExists(m))).map(m => [m.id, `${KINDS.mercs.listName(m)}  (${m.id})`])]
        : Object.entries(f.choices).map(([v, name]) => [Number(v), name]);
      if (!options.some(o => o[0] === cur)) options.push([cur, `Unknown (${cur})`]);
      input = el('select', {}, ...options.map(([v, name]) => el('option', { value: v, textContent: name, selected: v === cur })));
      input.onchange = () => { commit(Number(input.value)); if (kind === 'recipes') { refreshTitle(kind, entry); } if (kind === 'micky') renderAll(); if (f === ITEM_USE) renderDetail(); };
    } else {
      input = el(f.type === 'text' ? 'textarea' : 'input', { value: cur, maxLength: f.len - 1, spellcheck: false });
      if (f.type === 'str') input.type = 'text';
      input.oninput = () => { commit(input.value); if (f.key === 'name' || f.key === 'nick') refreshTitle(kind, entry); };
    }
    if (f.tip) row.title = f.tip;
    const label = f === ITEM_UNITS ? itemUnitsLabel(val(kind, entry, ITEM_USE)) : f.label;
    const control = 'field-' + editKey(kind, entry, f);
    row.append(el('label', { textContent: label, htmlFor: control }));
    if (f.bar) { bar = el('i'); bar.style.width = Math.min(100, cur) + '%'; row.append(el('span', { className: 'bar' }, bar)); }
    if (f.type === 'item' && kind !== 'dgitems') {
      const picker = window.JAMapItemPicker.create(input, label, id => sprite(D.items[id]));
      picker.trigger.id = control;
      row.append(picker.root);
    } else {
      input.id = control;
      row.append(input);
    }
    mark();
    return row;
  }
  // Starting equipment: one card per slot with the item's picture and name; pick another item or remove it.
  // Pockets come from what is worn on the chest and as vest (the item's "pockets" value); the profile holds at most three pocket items.
  // Item numbers that fit the worn slots (helmet, eyes, ears, chest, vest); hands and pockets take anything.
  const FITS = { 2: [35, 38], 3: [39, 41], 4: [42, 44], 5: [45, 49], 6: [50, 53] };
  function equipmentGroup(kind, entry, g) {
    const chest = g.fields[5], vest = g.fields[6], pockets = g.fields.slice(7);
    const gives = (f) => { const it = D.items[val(kind, entry, f)]; return it && it.extra ? val('items', it, POCKETS_FIELD) : 0; };
    const grid = el('div', { className: 'slots' }), note = el('p', { className: 'hint' });
    const room = () => Math.min(pockets.length, Math.max(gives(chest), gives(vest)));
    const set = (f, id) => {
      setVal(kind, entry, f, id);
      if (f === vest || f === chest) pockets.forEach((p, i) => { if (i >= room() && val(kind, entry, p)) setVal(kind, entry, p, 0); });
      draw(); renderHeader(); refreshListRow(kind, entry);
    };
    const card = (f) => {
      const id = val(kind, entry, f), item = D.items[id], pic = id ? sprite(item) : null;
      const locked = pockets.includes(f) && pockets.indexOf(f) >= room(), fits = FITS[g.fields.indexOf(f)];
      const pick = el('select', { disabled: locked }, ...D.items.filter(it => it.id === 0 || it.id === id || (itemExists(it) && !/^unused/i.test(it.name) && (!fits || (itemKind(it) >= fits[0] && itemKind(it) <= fits[1])))).map(it => el('option', { value: it.id, textContent: it.id === 0 ? (id ? '— nothing —' : (locked ? 'No pocket' : 'Add item…')) : `${itemName(it.id)}  (${it.id})`, selected: it.id === id })));
      const picker = window.JAMapItemPicker.create(pick, f.label, id => sprite(D.items[id]));
      pick.onchange = () => {
        set(f, Number(pick.value));
        grid.children[g.fields.indexOf(f)].querySelector('.map-item-picker-trigger').focus({ preventScroll: true });
      };
      return el('div', { className: 'slot' + (id ? '' : ' empty') + (locked ? ' locked' : '') + (editKey(kind, entry, f) in edits ? ' changed' : '') },
        el('div', { className: 'slotname' }, f.label,
          id ? action('open', 'Open ' + itemName(id), () => select('items', id), 'View this item in the Items tab.') : null,
          id ? action('close', 'Remove ' + itemName(id) + ' from ' + f.label, () => set(f, 0)) : null),
        el('div', { className: 'pic' }, pic ? el('img', { src: pic, alt: '' }) : null),
        picker.root);
    };
    const draw = () => {
      grid.replaceChildren(...g.fields.map(card));
      const n = Math.max(gives(chest), gives(vest));
      note.textContent = n ? `${n} pockets available · ${pockets.length} starting slots maximum` : 'Equip clothing with pockets to unlock the pocket slots.';
    };
    draw();
    return el('div', { className: 'group' }, el('h3', { textContent: g.title }), note, grid);
  }
  function refreshListRow(kind, entry) {
    if (kind !== state.kind) return;
    const reset = $('detail').querySelector('.entry-reset');
    if (reset) reset.disabled = !entryChanged(kind, entry);
    const row = $('list').querySelector(`li[data-id="${entry.id}"]`);
    if (!row) return;
    row.title = KINDS[kind].title(entry);
    row.classList.toggle('changed', entryChanged(kind, entry));
    row.querySelector('.name').textContent = KINDS[kind].listName(entry);
    const sub = row.querySelector('.sub'); if (sub) sub.textContent = KINDS[kind].sub(entry);
  }
  function refreshTitle(kind, entry) { const h = $('detail').querySelector('h2'); if (h) h.textContent = KINDS[kind].title(entry); }

  // ---- added items --------------------------------------------------------------------------
  const freeItemSlot = () => D.items.find(i => i.id >= FIRST_ITEM && i.raw && !itemExists(i));
  function writeItem(target, data) { // data: { name, description, raw[12], weapon[6], like, dg (Deadly Games number, 0 = none) }
    const F = fieldsOf('items');
    setVal('items', target, F.name, data.name.slice(0, L.itemNameBytes - 1)); setVal('items', target, F.description, (data.description || '').slice(0, L.itemTextRecord - L.itemNameBytes - 1));
    for (const f of Object.values(F)) {
      if (f.src === 'raw') setVal('items', target, f, f.type === 'u16' ? data.raw[f.off] | data.raw[f.off + 1] << 8 : data.raw[f.off]);
      if (f.src === 'weapon') setVal('items', target, f, data.weapon ? data.weapon[f.off] : 0);
    }
    setVal('items', target, LIKE, data.like);
    setVal('items', target, DG_FIELD, data.dg || 0);
  }
  function newItem() {
    const target = freeItemSlot();
    if (!target) { alert('All added item places (136 to 255) are in use.'); return; }
    const model = D.items[67];
    writeItem(target, { name: 'New item', description: 'A new item.', raw: [...model.raw], weapon: null, like: 67 });
    state.filter.items = 'All'; select('items', target.id);
  }
  function removeItem(it) {
    if (!confirm('Remove ' + KINDS.items.title(it) + ' from the game?')) return;
    for (const f of allFields('items')) setVal('items', it, f, f.type === 'str' || f.type === 'text' ? '' : f === LIKE ? 67 : 0);
    select('items', 1);
  }
  // Deadly Games items the first game does not have, with an original item whose picture (and
  // so its small map icon) stands in until the Deadly Games pictures are given. They behave as in
  // Deadly Games ("deadlyGames"), not like that item.
  // Left out: jar and gas-can mixtures (the first game has them under other names), bombs and
  // triggers (placed by Deadly Games' maps), unused entries.
  const DG_ICON = { 5: 4, 9: 7, 11: 11, 15: 14, 19: 9, 20: 28, 27: 57, 32: 28, 53: 45, 68: 75, 80: 70, 114: 67, 122: 15, 123: 16, 124: 16, 125: 16 };
  for (let id = 99; id <= 113; id++) DG_ICON[id] = 67;
  const DG_CHANGED = { 58: 49 }; // same name as an original item but different in Deadly Games (Ultra Shield Vest: three pockets); added after the others so their numbers stay
  function giveDgPictures() {
    const F = fieldsOf('items'), byName = new Map(DG.items.filter(i => i.sprite).map(i => [norm(i.name), i]));
    for (const it of D.items) {
      if (it.id < FIRST_ITEM || !it.raw || !itemExists(it) || val('items', it, PICTURE) >= FIRST_PIC) continue;
      const src = byName.get(norm(val('items', it, F.name)));
      if (!src) continue;
      let n = FIRST_PIC; while (itemPics[n] && n < 255) n++;
      if (n >= 255) break;
      itemPics[n] = { w: src.sprite.w, icon: val('items', it, PICTURE), px: src.sprite.px };
      setVal('items', it, PICTURE, n);
      itemPicsDirty = true;
    }
    persistItemPics();
  }
  function importDgItems() {
    const map = new Map(DG.items.filter(i => i.twin !== undefined).map(i => [i.id, i.twin]));
    const fresh = [...Object.keys(DG_ICON).map(Number).sort((a, b) => a - b), ...Object.keys(DG_CHANGED).map(Number)].filter(id => DG.items[id] && DG.items[id].raw);
    const targets = D.items.filter(i => i.id >= FIRST_ITEM && i.raw && !itemExists(i));
    fresh.forEach((id, k) => { if (targets[k]) map.set(id, targets[k].id); });
    fresh.forEach((id, k) => {
      const src = DG.items[id], target = targets[k], icon = DG_ICON[id] ?? DG_CHANGED[id];
      if (!target) return;
      const raw = src.raw.slice(0, 12), weapon = src.weapon ? src.weapon.slice(0, 6) : null;
      raw[2] = D.items[icon].raw0[2];                     // a stand-in picture until the Deadly Games pictures are given (below)
      if (weapon) weapon[1] = map.get(weapon[1]) || 0;    // ammunition as an item number of this game
      writeItem(target, { name: src.name, description: src.description, raw, weapon, like: 67, dg: id });
    });
    giveDgPictures();
    // Recipes of Deadly Games that involve the new items (attachments and steel modifications).
    const free = D.recipes.filter(r => !val('recipes', r, RECIPE_FIELDS[0]) && !val('recipes', r, RECIPE_FIELDS[1]));
    for (const [a, b, result, how] of DG.recipes || []) {
      if (how > 4 || ![a, b, result].some(x => fresh.includes(x))) continue;
      const ids = [a, b, result].map(x => (x ? map.get(x) : 0));
      if (ids[0] === undefined || ids[1] === undefined || ids[2] === undefined || !free.length) continue;
      const row = free.shift();
      [ids[0], ids[1], ids[2], how].forEach((v, i) => setVal('recipes', row, RECIPE_FIELDS[i], v));
    }
    // Added Deadly Games mercs get the equipment that had no counterpart before.
    for (const m of DG.mercs) { const twin = addedTwin(m); if (!twin) continue; const F = fieldsOf('mercs');
      m.kits[0].slice(0, 10).forEach((id, i) => { if (fresh.includes(id) && map.has(id) && !val('mercs', twin, F['slot' + i])) setVal('mercs', twin, F['slot' + i], map.get(id)); }); }
  }

  // ---- added mercs --------------------------------------------------------------------------
  const freeMercSlot = () => D.mercs.find(m => J0.mercPackSlot(m.id) && m.id >= D.firstAdded + 9 && !m.pack && !mercExists(m));
  // A new merc starts as a copy of the template's settings (everything but names, picture and equipment).
  function fillNewMerc(target, template, names) {
    for (const f of allFields('mercs')) if (f.src === 'raw') setVal('mercs', target, f, val('mercs', template, f));
    const F = fieldsOf('mercs');
    setVal('mercs', target, F.nick, names.nick); setVal('mercs', target, F.name, names.name);
    setVal('mercs', target, F.voice, names.voice === undefined ? template.id : names.voice);
    for (const key of ['avail', 'noreturn', 'owed']) setVal('mercs', target, F[key], 0);
    for (const key of ['grudge1', 'grudge2', 'grudge3', 'hates', 'latent']) setVal('mercs', target, F[key], 99);
    if (F.bio && target.bio !== undefined) setVal('mercs', target, F.bio, names.bio || '');
  }
  function newMerc() {
    const target = freeMercSlot();
    if (!target) { alert('The A.I.M. roster is full.'); return; }
    const dialog = el('dialog', { className: 'merc-pack-dialog' });
    dialog.setAttribute('aria-labelledby', 'merc-pack-title');
    const id = el('input', { id: 'merc-pack-id', type: 'text', required: true, maxLength: 63, placeholder: 'team.callsign' });
    const form = el('form', {},
      el('h2', { id: 'merc-pack-title', textContent: 'New merc' }),
      el('div', { className: 'field' }, el('label', { htmlFor: id.id, textContent: 'Permanent pack ID' }), id),
      el('div', { className: 'dialog-actions' },
        el('button', { type: 'button', textContent: 'Cancel', onclick: () => dialog.close() }),
        el('button', { type: 'submit', className: 'primary', textContent: 'Create' })));
    id.oninput = () => id.setCustomValidity('');
    form.onsubmit = event => {
      event.preventDefault();
      const key = id.value.trim();
      if (!J0.mercPackKey.test(key)) {
        id.setCustomValidity('Use lowercase letters, digits, periods, underscores or hyphens.');
        id.reportValidity();
        return;
      }
      if (J0.shippedMercSlot(key) !== null || D.mercs.some(m => m.pack?.record.id === key || m.pack?.folder === key)) {
        id.setCustomValidity('That pack ID is already in use.');
        id.reportValidity();
        return;
      }
      target.pack = { folder: key, record: { id: key }, xml: '', draft: true };
      fillNewMerc(target, D.mercs[1], { nick: 'New', name: 'New Merc', bio: 'A new face at A.I.M.' });
      dialog.close();
      state.filter.mercs = 'Added'; select('mercs', target.id);
    };
    dialog.append(form);
    dialog.addEventListener('close', () => dialog.remove(), { once: true });
    document.body.append(dialog);
    dialog.showModal();
    id.focus();
  }
  function removeMerc(m) {
    if (!confirm('Remove ' + KINDS.mercs.title(m) + ' from the game?')) return;
    for (const f of allFields('mercs')) setVal('mercs', m, f, f.type === 'str' || f.type === 'text' ? '' : 0);
    setPic(m.id, null);
    const next = D.mercs.find(mercExists) || D.mercs[0];
    select('mercs', next.id);
  }
  const FEMALE_VOICES = [11, 29, 8, 41, 53], MALE_VOICES = [18, 9, 33, 22, 47, 30, 2, 55, 27, 44];
  function addDgMerc(m, quiet) {
    const slug = m.nick.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'profile-' + m.id;
    const key = 'dg.' + slug, shipped = J0.shippedMercSlot(key);
    const target = shipped === null ? freeMercSlot() : D.mercs.find(merc => merc.id === shipped && !merc.pack && !mercExists(merc));
    if (!target) { if (!quiet) alert('No roster slot is available for this merc.'); return null; }
    const folder = D.mercs.some(merc => merc.pack?.folder === slug) ? key : slug;
    target.pack = { folder, record: { id: key }, xml: '', draft: true };
    const voices = m.sex ? FEMALE_VOICES : MALE_VOICES;
    fillNewMerc(target, D.mercs[1], { nick: m.nick.slice(0, 9), name: m.name.slice(0, 29), bio: m.bio.slice(0, 319), voice: voices[m.id % voices.length] });
    copyMercStats(m, target);
    if (m.pcx) setPic(target.id, { pcx: m.pcx, small: m.small || P.toB64(new Uint8Array(28 * 29)) });
    return target;
  }

  // ---- Deadly Games pages -------------------------------------------------------------------
  const fieldsOf = (kind) => Object.fromEntries(allFields(kind).map(f => [f.key, f]));
  const dgItemName = (id) => (DG.items[id] ? DG.items[id].name : `Item ${id}`);
  const toJaItem = (id) => (DG.items[id] && DG.items[id].twin) || 0;
  const ro = (label, value, bar) => el('div', { className: 'field' }, el('label', { textContent: label }),
    bar ? el('span', { className: 'bar' }, Object.assign(el('i'), { style: `width:${Math.min(100, value)}%` })) : null, el('span', { className: 'value', textContent: value }));
  function copyMercStats(m, t) {
    const F = fieldsOf('mercs'), put = (key, v) => setVal('mercs', t, F[key], v);
    put('nick', m.nick.slice(0, 9)); put('name', m.name.slice(0, 29)); put('fee', Math.min(65535, m.fee)); put('level', m.level);
    ['health', 'agility', 'dexterity', 'wisdom', 'marksmanship', 'medical', 'mechanical', 'explosives'].forEach((key, i) => put(key, m.stats[i]));
    if (t.bio !== undefined && m.bio) put('bio', m.bio.slice(0, 319));
    if (m.traits) {
      const ours = (dgId) => { const src = DG.mercs.find(x => x.id === dgId); const twin = src && D.mercs.find(x => x.raw && (x.id < 60 || x.id >= D.firstAdded) && KINDS.mercs.listName(x) === src.nick.slice(0, 9)); return dgId >= 99 ? dgId : twin ? twin.id : 99; };
      put('trend', m.traits[0]); put('quirk', m.traits[1]); put('deaths', m.traits[2]); put('turnover', m.traits[3]);
      put('likes', ours(m.traits[4])); put('latent', ours(m.traits[5])); put('hates', ours(m.traits[6]));
    }
    const kit = m.kits[0].map(toJaItem), pocketsOf = (id) => (D.items[id] && D.items[id].extra ? val('items', D.items[id], POCKETS_FIELD) : 0), room = Math.min(3, Math.max(pocketsOf(kit[5]), pocketsOf(kit[6])));
    for (let i = 0; i < 10; i++) put('slot' + i, i >= 7 && i - 7 >= room ? 0 : kit[i]);
  }
  function copyMerc(m, targetId) { copyMercStats(m, D.mercs.find(x => x.id === targetId)); select('mercs', targetId); }
  function copyItem(it, targetId) {
    const t = D.items[targetId], F = fieldsOf('items'), G = Object.fromEntries(KINDS.dgitems.groups.flatMap(g => g.fields).map(f => [f.key, f])), put = (f, v) => setVal('items', t, f, v);
    put(F.name, val('dgitems', it, G.name).slice(0, L.itemNameBytes - 1)); put(F.description, val('dgitems', it, G.description).slice(0, L.itemTextRecord - L.itemNameBytes - 1));
    if (t.raw && it.raw) for (const f of Object.values(F)) if (f.src === 'raw' && f !== PICTURE) put(f, val('dgitems', it, G[f.key]));
    if (t.weapon && it.weapon) for (const f of Object.values(F)) if (f.src === 'weapon') put(f, f.key === 'wammo' ? toJaItem(val('dgitems', it, G.wammo)) : val('dgitems', it, G[f.key]));
    select('items', targetId);
  }
  const addedTwin = (m) => D.mercs.find(x => x.id >= D.firstAdded && mercExists(x) && norm(KINDS.mercs.listName(x)) === norm(m.nick));
  function dgDetail(kind, e) {
    if (kind === 'dgmercs' && addedTwin(e)) { const twin = addedTwin(e); setTimeout(() => { state.filter.mercs = 'Added'; select('mercs', twin.id); }); return [el('p', { className: 'hint', textContent: 'Opening this merc in the Mercs list…' })]; }
    const K = KINDS[kind], isMerc = kind === 'dgmercs', art = K.art(e);
    const targets = isMerc ? D.mercs.filter(m => !isCustomTemplate(m)).map(m => [m.id, `${KINDS.mercs.listName(m)}  (${m.id})`]) : D.items.filter(i => i.id).map(i => [i.id, `${itemName(i.id)}  (${i.id})`]);
    const pick = el('select', {}, el('option', { value: '', textContent: isMerc ? 'Replace which merc…' : 'Replace which item…' }), ...targets.map(([v, t]) => el('option', { value: v, textContent: t })));
    const go = Object.assign(action('copy', 'Copy into this slot', () => (isMerc ? copyMerc : copyItem)(e, Number(pick.value))), { disabled: true });
    pick.onchange = () => { go.disabled = pick.value === ''; };
    const twin = !isMerc && e.twin !== undefined ? el('a', { textContent: `same as ${itemName(e.twin)} (${e.twin})`, onclick: () => select('items', e.twin) }) : null;
    const parts = [el('div', { className: 'head' },
      el('div', { className: `art ${K.artClass}` + (art ? '' : ' none') }, art ? el('img', { src: art, alt: '' }) : 'no picture'),
      el('div', {}, el('h2', { textContent: K.title(e) }),
        el('div', { className: 'meta' }, `Deadly Games ${isMerc ? 'merc' : 'item'} ${e.id} · ${e.isNew ? 'not in Jagged Alliance' : 'also in Jagged Alliance'} `, twin),
        el('div', { className: 'tools' },
          isMerc ? el('button', { className: 'primary', textContent: 'Add to the game', title: 'Adds this merc as a new merc, next to the existing ones', onclick: () => { const t = addDgMerc(e); if (t) { state.filter.mercs = 'Added'; select('mercs', t.id); } } }) : null,
          isMerc ? el('button', { textContent: 'Add all new mercs', title: 'Adds every Deadly Games merc that the game does not have yet', onclick: () => { let last = null; for (const m of DG.mercs) if (m.isNew && m.id < 70 && !addedTwin(m)) last = addDgMerc(m, true) || last; if (last) { state.filter.mercs = 'Added'; select('mercs', last.id); } } }) : null,
          pick, go)))];
    const group = (title, ...rows) => parts.push(el('div', { className: 'group' }, el('h3', { textContent: title }), ...rows));
    const grid = (...rows) => el('div', { className: 'grid' }, ...rows.filter(Boolean));
    parts.push(el('p', { className: 'hint', textContent: isMerc
      ? '"Add to the game" makes this a new merc with its own portrait; it speaks with a borrowed voice that you can change afterwards. "Copy into this slot" instead overwrites an existing merc, whose portrait and voice stay.'
      : 'Copying replaces the chosen item\'s name, description and statistics. Its picture stays.' }));
    if (isMerc) {
      group('Profile', grid(ro('Short name', e.nick), ro('Daily fee ($)', e.fee), ro('Experience level', e.level), ro('Sex', e.sex ? 'Female' : 'Male')));
      const names = ['Health', 'Agility', 'Dexterity', 'Wisdom', 'Marksmanship', 'Medical', 'Mechanical', 'Explosives'];
      group('Attributes and skills', grid(...names.map((n, i) => ro(n, e.stats[i], true))));
      const labels = MERC_GROUPS.find(g => g.render === 'equipment').fields.map(f => f.label), kit = e.kits[0];
      group('Starting equipment', el('div', { className: 'slots' }, ...labels.map((label, i) => { const id = kit[i], it = DG.items[id];
        return el('div', { className: 'slot readonly' + (id ? '' : ' empty') }, el('div', { className: 'slotname', textContent: label }),
          el('div', { className: 'pic' }, id && it && it.picture ? el('img', { src: it.picture, alt: '' }) : null),
          el('div', { className: 'slottext', textContent: id ? dgItemName(id) : '—' }),
          id ? Object.assign(action('open', 'Open item', () => select('dgitems', id)), { className: 'action go' }) : null); })));
      if (e.bio) group('Biography', el('p', { className: 'prose', textContent: e.bio }));
    } else {
      group('Description', el('p', { className: 'prose', textContent: e.description || '—' }));
      if (e.weapon) group('Weapon', grid(ro('Class', ({ 1: 'Pistol', 2: 'Shotgun', 3: 'Rifle', 4: 'Blade' })[e.weapon[0]] || e.weapon[0]), ro('Ammunition', e.weapon[1] ? dgItemName(e.weapon[1]) : '—'), ro('Damage', e.weapon[5]),
        ro('Speed', e.weapon[3]), ro('Action points to raise', e.weapon[2]), ro('Tiles moved before aim suffers', e.weapon[4]), ro('Extra value (+6)', e.weapon[6])));
      if (e.raw) {
        const price = e.raw[12] | e.raw[13] << 8;
        group('General', grid(ro('Use', USES[e.raw[0]] || e.raw[0]), ro('Range (1 = touch)', e.raw[9]), ro(itemUnitsLabel(e.raw[0]), e.raw[3]), ro('Stack size', e.raw[4]),
          ro('Price ($)', price === 65535 ? 'not sold' : price), ro('Extra values (+14, +15)', `${e.raw[14]}, ${e.raw[15]}`)));
        const flags = [[8, 'has a condition value'], [5, 'wears out'], [10, 'takes half wear'], [6, 'damaged by water'], [7, 'can be repaired'], [11, 'lost when dropped in water']].filter(([o]) => e.raw[o]).map(([, t]) => t);
        group('Condition', el('p', { className: 'prose', textContent: flags.length ? flags.join(', ') : 'none of the condition flags' }));
      }
    }
    return parts;
  }

  function renderDetail() {
    const kind = state.kind, K = KINDS[kind], entry = K.list.find(e => e.id === state.id[kind]) || K.list[0];
    if (!entry) { $('detail').replaceChildren(el('p', { textContent: 'Nothing to show.' })); return; }
    if (K.readOnly) { $('detail').replaceChildren(...dgDetail(kind, entry)); $('detail').scrollTop = 0; return; }
    const reset = action('undo', 'Revert this entry', () => {
      const p = `${kind}.${entry.id}.`;
      for (const k of Object.keys(edits)) if (k.startsWith(p)) delete edits[k];
      if (kind === 'mercs') {
        revertMercDraft(entry);
        persistPics();
      }
      persist();
      renderAll();
    }, 'Undo unsaved changes for this entry only.');
    reset.classList.add('entry-reset');
    reset.disabled = !entryChanged(kind, entry);
    if (kind === 'mercs' && isCustomTemplate(entry)) {
      $('detail').replaceChildren(
        el('div', { className: 'head' }, el('div', {}, el('h2', { textContent: K.title(entry) }),
          el('p', { className: 'hint', textContent: 'Set the equipment a newly created mercenary starts with. The player chooses their identity, stats and appearance in-game.' }),
          el('div', { className: 'tools' }, reset))),
        equipmentGroup(kind, entry, MERC_GROUPS.find(g => g.render === 'equipment')));
      $('detail').scrollTop = 0;
      return;
    }
    const art = K.art(entry);
    const firstFree = () => D.recipes.find(r => !val('recipes', r, RECIPE_FIELDS[0]) && !val('recipes', r, RECIPE_FIELDS[1]));
    const addNew = kind === 'recipes' ? action('add', 'New recipe', () => select('recipes', firstFree().id)) : null;
    if (addNew) addNew.disabled = !firstFree();
    const clear = kind === 'recipes' ? action('remove', 'Clear recipe', () => { for (const f of RECIPE_FIELDS) setVal(kind, entry, f, 0); renderAll(); }) : null;
    const mickyFree = () => MICKY.slice(1).find(r => !mickyItem(r));
    const mickyAdd = kind === 'micky' ? action('add', 'Add an item to stock', () => { state.filter.micky = 'Free'; select('micky', mickyFree().id); }) : null;
    if (mickyAdd) mickyAdd.disabled = !mickyFree();
    const mickyRemove = kind === 'micky' && entry.row && mickyItem(entry) ? action('remove', 'Remove from stock', () => { setVal('micky', entry, MICKY_STOCK[0], 0); state.filter.micky = 'All'; select('micky', 0); }) : null;
    const added = kind === 'mercs' && entry.id >= D.firstAdded;
    const chooser = Object.assign(el('input', { type: 'file', accept: 'image/*', hidden: true }), { onchange: async () => { if (!chooser.files[0]) return; try { await importPicture(entry.id, chooser.files[0]); renderAll(); } catch (err) { alert(err.message); } } });
    const picture = added ? action('picture', art ? 'Change picture…' : 'Choose picture…', () => chooser.click(), 'Import an image or a 148×69 portrait sheet.') : null;
    const addedItem = kind === 'items' && entry.id >= FIRST_ITEM;
    const remove = added ? action('remove', 'Remove merc', () => removeMerc(entry)) : addedItem ? action('remove', 'Remove item', () => removeItem(entry)) : null;
    const meta = kind === 'micky' ? (entry.set ? 'Settings' : `Stock row ${entry.id}` + (mickyItem(entry) ? ` · ${mickyChance(entry).toFixed(1)}% chance per offer line` : ''))
      : `${K.label.slice(0, -1)} ${entry.id}` + (added || addedItem ? ' · added' : '');
    const heading = el('div', { className: 'heading' },
      el('div', { className: 'headline' }, el('h2', { textContent: K.title(entry) }), el('span', { className: 'meta', textContent: meta }),
        el('div', { className: 'tools' }, addNew, mickyAdd, picture, reset, clear, remove, mickyRemove, added ? chooser : null)));
    const head = el('div', { className: 'head' },
      art || added ? el('div', { className: `art ${K.artClass}` + (art ? '' : ' none') }, art ? el('img', { src: art, alt: '' }) : 'No portrait') : null, heading);
    if (kind === 'mercs' && art && window.JAFACES) {
      const sheet = portraitSheet(entry), voice = MERC_GROUPS.flatMap(g => g.fields || []).find(f => f.key === 'voice');
      if (sheet) window.JAFACES.attach(head.querySelector('.art'), sheet, [entry.id, ...(entry.id >= D.firstAdded && voice ? [val('mercs', entry, voice)] : [])]);
    }
    const parts = [head];
    if (kind === 'mercs' && entry.pack) {
      const pack = entry.pack;
      const input = el('input', { type: 'text', value: pack.record.voiceSet || '', placeholder: 'Use voices/ in this pack',
        onchange: () => {
          const value = input.value.trim();
          if (value && !J0.mercPackKey.test(value)) {
            alert('Enter the folder name of a shared voice set.');
            input.value = pack.record.voiceSet || '';
            return;
          }
          if (!pack.changed) pack.originalVoice = pack.record.voiceSet || '';
          if (value) pack.record.voiceSet = value;
          else delete pack.record.voiceSet;
          pack.changed = value !== pack.originalVoice;
          input.classList.toggle('changed', pack.changed);
          renderHeader();
          refreshListRow(kind, entry);
        } });
      input.classList.toggle('changed', !!pack.changed);
      parts.push(el('div', { className: 'group' }, el('h3', { textContent: entry.pack.record.id }),
        el('label', {}, 'Shared voice set ', input)));
    }
    for (const g of K.groups) {
      if (g.need && !entry[g.need]) continue;
      if (g.only && !g.only(entry)) continue;
      if (g.render === 'identity') {
        heading.append(el('div', { className: 'identity', role: 'group', ariaLabel: g.title }, ...g.fields.map(f => fieldRow(kind, entry, f))));
        continue;
      }
      if (g.render === 'equipment') { parts.push(equipmentGroup(kind, entry, g)); continue; }
      const grid = el('div', { className: 'grid' + (g.cols ? ' cols' + g.cols : (g.fields.some(f => f.label.length > 22) ? ' roomy' : '')) }, ...g.fields.map(f => fieldRow(kind, entry, f)));
      const hint = g.hint ? el('p', { className: 'hint', textContent: typeof g.hint === 'function' ? g.hint(entry) : g.hint }) : null;
      const panel = kind === 'items' && g.need === 'weapon' && !val(kind, entry, WEAPON_CLASS) ? 'weapon' : g.panel;
      parts.push(panel
        ? rememberToggle(kind + '.' + panel, el('details', { className: 'group' }, el('summary', { textContent: g.title }), hint, grid))
        : el('div', { className: 'group' }, el('h3', { textContent: g.title }), hint, grid));
    }
    if (kind === 'dgitems') {
      const pick = el('select', {}, el('option', { value: '', textContent: 'Replace which item…' }), ...D.items.filter(i => i.id).map(i => el('option', { value: i.id, textContent: `${itemName(i.id)}  (${i.id})` })));
      const go = Object.assign(action('copy', 'Copy into this slot', () => copyItem(entry, Number(pick.value))), { disabled: true });
      pick.onchange = () => { go.disabled = pick.value === ''; };
      head.querySelector('.tools').append(pick, go);
      head.querySelector('.meta').textContent = `Deadly Games item ${entry.id} · ${entry.isNew ? 'not in the game yet' : 'also in Jagged Alliance'}`;
      parts.splice(1, 0, el('p', { className: 'hint', textContent: 'The game\'s item list cannot take new items yet. Edits made here are saved and kept for when it can; "Copy into this slot" overwrites an existing item now (its picture stays).' }));
    }
    if (kind === 'micky' && entry.row && mickyItem(entry)) {
      const it = D.items[mickyItem(entry)];
      parts.push(el('div', { className: 'group' }, el('h3', { textContent: 'Price of the item' }),
        el('p', { className: 'hint' }, 'These are values of the item itself, shown here for convenience. ', el('a', { className: 'edit', textContent: 'open the item', onclick: () => select('items', it.id) })),
        el('div', { className: 'grid' }, fieldRow('items', it, PRICE), fieldRow('items', it, TIER))));
    }
    if (kind === 'items') {
      const mine = entry.id ? D.recipes.filter(r => RECIPE_FIELDS.slice(0, 3).some(f => val('recipes', r, f) === entry.id)) : [];
      const link = (id) => el('a', { textContent: `${itemName(id)} (${id})`, onclick: () => select('items', id) });
      const free = D.recipes.find(r => !val('recipes', r, RECIPE_FIELDS[0]) && !val('recipes', r, RECIPE_FIELDS[1]));
      if (entry.id) parts.push(el('div', { className: 'group' }, el('h3', { textContent: 'Recipes' }), el('ul', { className: 'plain' },
        ...mine.map(r => { const [a, b, result] = RECIPE_FIELDS.slice(0, 3).map(f => val('recipes', r, f));
          return el('li', {}, ...(result ? [link(a), ' + ', link(b), ' → ', link(result)] : [link(a), ' fits on ', link(b)]), ' ', el('a', { className: 'edit', textContent: 'edit', onclick: () => select('recipes', r.id) })); }),
        el('li', {}, free ? el('a', { className: 'edit', textContent: 'add a recipe with this item', onclick: () => { setVal('recipes', free, RECIPE_FIELDS[0], entry.id); select('recipes', free.id); } })
          : el('span', { className: 'hint', textContent: 'All 128 recipe places are in use; clear one on the Recipes tab to add another.' })))));
    }
    const unknown = K.unknown.filter(f => entry[f.src]);
    if (unknown.length) parts.push(rememberToggle(kind + '.unknown', el('details', { className: 'group' }, el('summary', { textContent: 'Not read by the game' }),
      el('p', { className: 'hint', textContent: 'No code in the game was found that reads these bytes. The label is the position inside the record.' }),
      el('div', { className: 'grid narrow' }, ...unknown.map(f => fieldRow(kind, entry, f))))));

    // Keep an expanded section in view even if the next profile has extra fields above it.
    const detail = $('detail');
    const bounds = detail.getBoundingClientRect();
    const visible = detail.scrollTop && [...detail.querySelectorAll(':scope > details[open]')].find(section => {
      const box = section.getBoundingClientRect();
      return box.bottom > bounds.top && box.top < bounds.bottom;
    });
    const next = visible && parts.find(part => part.dataset.panel === visible.dataset.panel);
    const top = next && visible.getBoundingClientRect().top;
    detail.replaceChildren(...parts);
    if (next) detail.scrollTop += next.getBoundingClientRect().top - top;
    else detail.scrollTop = 0;
  }
  function renderAll() {
    // Discarding a newly created record can leave its slot empty.
    for (const kind of ['mercs', 'items']) {
      const K = KINDS[kind], selected = K.list.find(e => e.id === state.id[kind]);
      if (selected && !K.filters.All(selected)) {
        const next = K.list.find(K.filters[state.filter[kind]]) || K.list.find(K.filters.All);
        if (next) state.id[kind] = next.id;
      }
    }
    renderHeader();
    const explore = isWorkspaceTab();
    const workspace = document.querySelector('main');
    workspace.classList.toggle('map-category', explore);
    if (explore) {
      const region = el('div', { className: 'map-page' }, el('p', { role: 'status', textContent: 'Loading…' }));
      $('detail').replaceChildren(region);
      if (state.kind === 'scripts') {
        window.JASCRIPTS.show(region, dataFolder);
      } else if (state.kind === 'saves') {
        window.JASAVES.show(region, openSectorMap);
      } else if (state.kind === 'metavira') {
        window.JAMAPS.showOverview(region, openSectorMap).catch(error => { region.textContent = error.message; });
      } else {
        const sector = state.id.map;
        delete state.id.map;
        window.JAMAPS.showMap(region, sector).catch(error => { region.textContent = error.message; });
      }
      $('detail').scrollTop = 0;
    } else {
      renderList();
      renderDetail();
    }
    try { history.replaceState(null, '', explore ? '#' + state.kind : '#' + state.kind + '/' + state.id[state.kind]); } catch { /* ignore */ }
  }
  function openSectorMap(sector) {
    state.kind = 'map';
    state.id.map = sector;
    renderAll();
  }
  const start = /^#(mercs|items|recipes|micky)\/(\d+)$/.exec(location.hash);
  if (start) { state.kind = start[1]; state.id[start[1]] = Number(start[2]); }
  if (['#metavira', '#map', '#saves', '#scripts'].includes(location.hash)) state.kind = location.hash.slice(1);
  window.addEventListener('beforeunload', event => {
    if (window.JAMAPS.hasUnsaved() || window.JASCRIPTS.hasUnsaved()) { event.preventDefault(); event.returnValue = false; }
  });
  // Edits kept from an earlier session that now equal the saved data are no longer changes.
  for (const key of Object.keys(edits)) { const [kind, id, name] = key.split('.'); const K = KINDS[kind]; const entry = K && K.list.find(e => String(e.id) === id); const f = entry && allFields(kind).find(x => x.key === name); if (!f || !entry[f.src] && f.type !== 'str' && f.type !== 'text' || edits[key] === original(entry, f)) delete edits[key]; }
  persist();
  $('search').oninput = (e) => { state.search = e.target.value; renderList(); $('list').scrollTop = 0; };
  document.addEventListener('keydown', event => {
    if (isWorkspaceTab() || document.querySelector('dialog[open], :popover-open')) return;
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'f') {
      event.preventDefault();
      $('search').focus();
      $('search').select();
    }
  });
  $('search').onkeydown = event => {
    if (event.key !== 'ArrowDown' && event.key !== 'Enter') return;
    const first = $('list').firstElementChild;
    if (!first) return;
    event.preventDefault();
    first.click();
    $('list').focus();
  };
  $('list').onkeydown = event => {
    const current = $('list').querySelector('.on');
    const next = { ArrowDown: current?.nextElementSibling || (!current && $('list').firstElementChild),
      ArrowUp: current?.previousElementSibling || (!current && $('list').lastElementChild),
      Home: $('list').firstElementChild, End: $('list').lastElementChild };
    if (Object.hasOwn(next, event.key)) {
      event.preventDefault();
      if (next[event.key]) next[event.key].click();
    }
  };
  try {
    if (DG && !localStorage.getItem('ja-dg-mercs-added') && !D.mercs.some(m => m.id >= D.firstAdded && mercExists(m))) {
      for (const m of DG.mercs) if (m.isNew && m.id < 70) addDgMerc(m, true);
      localStorage.setItem('ja-dg-mercs-added', '1');
      status = 'The new Deadly Games mercs are ready as drop-in packs. Save to game to keep them.';
    }
  } catch { /* storage unavailable */ }
  try {
    if (DG && D.exeKnown && !localStorage.getItem('ja-dg-items-added') && !D.items.some(i => i.id >= FIRST_ITEM && itemExists(i))) {
      importDgItems();
      localStorage.setItem('ja-dg-items-added', '1');
      status = 'The new Deadly Games mercs, items and recipes were added. Save to game to keep them.';
    }
  } catch (err) { console.error(err); }
  try { if (DG && D.exeKnown && !localStorage.getItem('ja-dg-pictures-added')) { giveDgPictures(); localStorage.setItem('ja-dg-pictures-added', '1'); } } catch (err) { console.error(err); }
  // Deadly Games lets two Locksmith's Kits be combined; here that is one more "merge two of a kind" recipe.
  try {
    const RF = RECIPE_FIELDS, has = D.recipes.some(r => val('recipes', r, RF[0]) === 76 && val('recipes', r, RF[1]) === 76);
    if (!has && !localStorage.getItem('ja-locksmith-recipe')) {
      const row = D.recipes.find(r => !val('recipes', r, RF[0]) && !val('recipes', r, RF[1]));
      if (row) { [76, 76, 76, 4].forEach((v, k) => setVal('recipes', row, RF[k], v)); localStorage.setItem('ja-locksmith-recipe', '1'); if (!status) status = "Added a recipe: two Locksmith's Kits can be combined. Save to game to keep it."; }
    }
  } catch (err) { console.error(err); }
  $('notes').replaceChildren(...D.warnings.map(w => el('p', { textContent: w })));
  renderAll();
})();
