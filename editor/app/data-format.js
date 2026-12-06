// The editable data files in game\data\ (mercs.json, items.json, recipes.json) and how their
// named fields map to the game's records. Used by the editor page, by tools/extract.mjs and,
// through tools/gen-host-fields.mjs, by the game host (host-mods-data.c), so all three agree.
//
// mercs.json    { "mercs":   [ { "id": 0, "shortName": "...", ..., "equipment": [10 item numbers],
//                                "biography": "...", "unused": { "51": 51, ... } }, ... ] }
// items.json    { "items":   [ { "id": 1, "name": "...", "description": "...", "use": 146, ...,
//                                "weapon": { "class": 1, "ammo": 54, ... }, "behavesLike": 4, "pockets": 3 }, ... ]
//                                an added item taken from Deadly Games has "deadlyGames": <its number
//                                there> instead of "behavesLike" and behaves as it did there }
// recipes.json  { "recipes": [ { "use": 67, "on": 2, "result": 5, "how": 1 }, ... ] }
//
// A merc or item that is missing from its file keeps the game's original values; a field that
// is missing from an entry keeps the original value of that entry (0 for added entries).
// Mercs 67-97 and items 136-254 are added entries; they exist when they have a name.
(function (root) {
  // [key, offset in the 90-byte profile record, kind, length]; kind: u8 (default), u16, str, flag
  const MERC_FIELDS = [
    ['shortName', 0, 'str', 10], ['name', 10, 'str', 30], ['fee', 40, 'u16'],
    ['health', 42], ['agility', 44], ['dexterity', 66], ['wisdom', 46],
    ['marksmanship', 45], ['medical', 64], ['explosives', 67], ['mechanical', 65], ['level', 68],
    ['hireNeeds', 53], ['quitsAtDeaths', 54], ['quitsAtTurnover', 55], ['quitsAtUnpaid', 57], ['badDaysTolerated', 56],
    ['raiseAccepted', 48], ['raiseRetry', 49], ['raiseTries', 50],
    ['quirk', 47], ['skillTrend', 74], ['refusesToJoin', 60], ['comesToHate', 58], ['likes', 79], ['bodyPicture', 73], ['mapColour', 72],
    ['speaksAs', 78],
    ['availability', 75], ['grudge', 59], ['grudge2', 76], ['grudge3', 77], ['refusesToReturn', 61, 'flag'], ['payOwed', 62, 'u16'], ['energyStart', 43],
  ];
  const MERC_EQUIPMENT = { key: 'equipment', offset: 80, count: 10 }; // main hand, other hand, helmet, eyes, ears, chest, vest, 3 pockets
  const MERC_UNUSED = [51, 52, 69, 70, 71];                             // bytes the game does not read
  // [key, offset in the 12-byte item record, kind]
  const ITEM_FIELDS = [
    ['use', 0], ['menu', 1], ['picture', 2], ['unitsWhenNew', 3], ['stackSize', 4], ['range', 9],
    ['hasCondition', 8, 'flag'], ['wears', 5, 'flag'], ['halfWear', 10, 'flag'], ['waterDamage', 6, 'flag'], ['repairable', 7, 'flag'], ['lostInWater', 11, 'flag'],
  ];
  // Values the original game has no table for; [key, place in the editor's extra list]. The game host keeps them in tables of its own.
  const ITEM_EXTRA = [['pockets', 0], ['price', 1], ['shopTier', 2]]; // price and tier: what Micky asks and how he ranks the item; no price = he never sells it
  const ITEM_EXTRA_DEFAULTS = { pockets: { 50: 2, 51: 3, 52: 4, 53: 5 }, price: {}, shopTier: {} }; // what the original game has built in, by item number
  const extraDefaults = (id) => ITEM_EXTRA.map(([key]) => ITEM_EXTRA_DEFAULTS[key][id] || 0);
  // [key, offset in the 6-byte weapon record]
  const WEAPON_FIELDS = [['class', 0], ['ammo', 1], ['damage', 5], ['speed', 3], ['raise', 2], ['move', 4]];
  const RECIPE_FIELDS = [['use', 0], ['on', 1], ['result', 2], ['how', 3]];
  const SIZES = { mercRecord: 90, mercSlots: 256, legacyMercSlots: 99, firstAddedMerc: 67, customMercId: 98, mercFirstExtended: 102, mercLast: 254, bioRecord: 320, itemRecord: 12, weaponRecord: 6, itemSlots: 256, firstAddedItem: 136, itemTextRecord: 270, itemNameBytes: 30, recipeSlots: 128 };
  const mercPackKey = /^[a-z0-9_-](?:[a-z0-9_.-]{0,61}[a-z0-9_-])?$/;
  const mercPackSlot = id => (id >= SIZES.firstAddedMerc && id < SIZES.customMercId) ||
    (id >= SIZES.mercFirstExtended && id <= SIZES.mercLast && (id < 200 || id >= 222));
  const shippedMercIds = ['malice', 'mouse', 'postie', 'nails', 'scope', 'leon', 'dyno', 'buzz', 'spam'];
  const shippedMercSlot = key => {
    const index = shippedMercIds.findIndex(nick => 'dg.' + nick === key);
    return index < 0 ? null : SIZES.firstAddedMerc + index;
  };
  const mercRelationFields = ['comesToHate', 'grudge', 'refusesToJoin', 'grudge2', 'grudge3', 'likes'];

  const get = (raw, [, off, kind, len]) => {
    if (kind === 'str') { let s = ''; for (let i = off; i < off + len && raw[i]; i++) s += String.fromCharCode(raw[i]); return s; }
    if (kind === 'u16') return raw[off] | (raw[off + 1] << 8);
    if (kind === 'flag') return raw[off] !== 0;
    return raw[off];
  };
  const set = (raw, [, off, kind, len], value) => {
    if (kind === 'str') { const s = String(value).slice(0, len - 1); for (let i = 0; i < len; i++) raw[off + i] = i < s.length ? s.charCodeAt(i) & 255 : 0; }
    else if (kind === 'u16') { const v = Math.max(0, Math.min(65535, Number(value) | 0)); raw[off] = v & 255; raw[off + 1] = v >> 8; }
    else if (kind === 'flag') { if (!!value !== (raw[off] !== 0)) raw[off] = value ? 1 : 0; } // keeps an original non-zero value other than 1
    else raw[off] = Math.max(0, Math.min(255, Number(value) | 0));
  };

  // ---- one entry to and from its JSON object ------------------------------------------------
  function mercToJson(id, raw, bio) {
    const equipment = Array.from(raw.slice(MERC_EQUIPMENT.offset, MERC_EQUIPMENT.offset + MERC_EQUIPMENT.count));
    if (id === SIZES.customMercId) return { id, equipment };
    const o = { id };
    for (const f of MERC_FIELDS) if (f[0] !== 'speaksAs' || id >= SIZES.firstAddedMerc) o[f[0]] = get(raw, f);
    o.equipment = equipment;
    if (bio !== undefined && bio !== null) o.biography = bio;
    const unused = {}; for (const off of MERC_UNUSED) if (raw[off]) unused[off] = raw[off];
    if (Object.keys(unused).length) o.unused = unused;
    return o;
  }
  function mercFromJson(o, raw) { // raw: the entry's original record (changed in place); returns the biography or undefined
    if (Array.isArray(o.equipment)) o.equipment.slice(0, MERC_EQUIPMENT.count).forEach((v, i) => { raw[MERC_EQUIPMENT.offset + i] = Number(v) & 255; });
    if (o.id === SIZES.customMercId) return;
    for (const f of MERC_FIELDS) if (o[f[0]] !== undefined) set(raw, f, o[f[0]]);
    if (o.unused) for (const off of MERC_UNUSED) if (o.unused[off] !== undefined) raw[off] = Number(o.unused[off]) & 255;
    return typeof o.biography === 'string' ? o.biography : undefined;
  }
  // dg: the item's number in Deadly Games (0 or undefined = none). Such an item behaves as it did
  // there (host-mods.c), so it is written as "deadlyGames" instead of "behavesLike".
  function itemToJson(id, name, description, raw, weapon, like, extra, dg) {
    const o = { id, name, description };
    if (raw) for (const f of ITEM_FIELDS) o[f[0]] = get(raw, f);
    if (weapon && weapon[0]) { o.weapon = {}; for (const f of WEAPON_FIELDS) o.weapon[f[0]] = get(weapon, f); }
    if (id >= SIZES.firstAddedItem && dg) o.deadlyGames = dg;
    else if (id >= SIZES.firstAddedItem && like !== undefined && like !== null) o.behavesLike = like;
    if (extra) for (const [key, at] of ITEM_EXTRA) if (extra[at] || extraDefaults(id)[at]) o[key] = extra[at]; // written when set or when it differs from the built-in value
    return o;
  }
  function itemFromJson(o, raw, weapon) { // returns { name, description, like, dg, extra }; name, description and like are undefined when absent, dg is 0
    if (raw) for (const f of ITEM_FIELDS) if (o[f[0]] !== undefined) set(raw, f, o[f[0]]);
    if (weapon) {
      if (o.weapon && typeof o.weapon === 'object') { for (const f of WEAPON_FIELDS) if (o.weapon[f[0]] !== undefined) set(weapon, f, o.weapon[f[0]]); }
      else if (o.id >= SIZES.firstAddedItem) weapon.fill(0);
    }
    const extra = extraDefaults(o.id); for (const [key, at] of ITEM_EXTRA) if (o[key] !== undefined) extra[at] = Math.max(0, Math.min(65535, Number(o[key]) | 0));
    return { name: typeof o.name === 'string' ? o.name : undefined, description: typeof o.description === 'string' ? o.description : undefined, like: o.behavesLike,
      dg: Number.isInteger(o.deadlyGames) && o.deadlyGames >= 1 && o.deadlyGames <= 255 ? o.deadlyGames : 0, extra };
  }
  // micky.json: when the arms dealer shows up and what he may offer.
  //   { "enabled": true, "chancePercent": 85, "firstDay": 2, "delaySeconds": [2, 8], "ammoAddOnPercent": 75,
  //     "stock": [ { "item": 1, "group": 0, "quantity": "one" }, { "item": 37, "group": 1, "quantity": "one", "chance": 0 }, ... ] }
  // Each line of an offer picks one of the three groups with equal chance, then a row of that group. "chance" (0-100, default 100) weighs a row
  // against the other rows of its group: 100 = as in Deadly Games, where every row comes up equally often; 0 = never offered.
  // Prices are item values ("price" in items.json). Other keys of the file are kept as they are.
  const MICKY_SETTINGS = [['enabled', 0, 'flag'], ['chancePercent', 1], ['firstDay', 2], ['delayMin', 3], ['delayMax', 4], ['ammoAddOnPercent', 5]];
  const MICKY_DEFAULTS = [1, 85, 2, 2, 8, 75];
  const MICKY_ROW = [['item', 0], ['group', 1], ['quantity', 2], ['chance', 3]];
  const MICKY_QUANTITIES = ['one', 'stack', 'ammo']; // one piece; 1 to a full stack; ammunition, 5 to 25
  const MICKY_ROWS = 96;
  function mickyFromJson(o) {
    o = o && typeof o === 'object' ? o : {};
    const num = (v, fallback) => (Number.isFinite(Number(v)) && v !== null && v !== '' ? Math.max(0, Math.min(255, Number(v) | 0)) : fallback);
    const delay = Array.isArray(o.delaySeconds) ? o.delaySeconds : [];
    const set = [o.enabled === undefined ? MICKY_DEFAULTS[0] : (o.enabled ? 1 : 0), num(o.chancePercent, MICKY_DEFAULTS[1]), num(o.firstDay, MICKY_DEFAULTS[2]), num(delay[0], MICKY_DEFAULTS[3]), num(delay[1], MICKY_DEFAULTS[4]), num(o.ammoAddOnPercent, MICKY_DEFAULTS[5])];
    const rows = Array.from({ length: MICKY_ROWS }, () => [0, 0, 0, 100]);
    (Array.isArray(o.stock) ? o.stock : []).slice(0, MICKY_ROWS).forEach((r, i) => { const q = MICKY_QUANTITIES.indexOf(r.quantity); rows[i] = [num(r.item, 0), Math.min(2, num(r.group, 0)), q < 0 ? 0 : q, Math.min(100, num(r.chance, 100))]; });
    const rest = {}; for (const k of Object.keys(o)) if (!['enabled', 'chancePercent', 'firstDay', 'delaySeconds', 'ammoAddOnPercent', 'stock'].includes(k)) rest[k] = o[k];
    return { set, rows, rest };
  }
  function mickyToText(set, rows, rest) {
    const head = { enabled: !!set[0], chancePercent: set[1], firstDay: set[2], delaySeconds: [set[3], set[4]], ammoAddOnPercent: set[5], ...(rest || {}) };
    const stock = rows.filter(r => r[0]).map(r => ({ item: r[0], group: r[1], quantity: MICKY_QUANTITIES[r[2]] || 'one', ...(r[3] !== undefined && r[3] !== 100 ? { chance: r[3] } : {}) }));
    return '{\n' + Object.entries(head).map(([k, v]) => '  ' + JSON.stringify(k) + ': ' + JSON.stringify(v) + ',\n').join('') + '  "stock": [\n' + stock.map(o => '    ' + JSON.stringify(o)).join(',\n') + '\n  ]\n}\n';
  }
  const recipeToJson = (raw) => Object.fromEntries(RECIPE_FIELDS.map(f => [f[0], raw[f[1]]]));
  const recipeFromJson = (o, raw) => { for (const f of RECIPE_FIELDS) if (o[f[0]] !== undefined) raw[f[1]] = Number(o[f[0]]) & 255; };

  // The text files of the game store every character one higher (spaces unchanged), ended by a zero byte.
  function encodeText(text, bytes, offset, length) {
    const s = String(text).slice(0, length - 1);
    for (let i = 0; i < s.length; i++) { const c = s.charCodeAt(i) & 255; bytes[offset + i] = c === 32 ? 32 : (c + 1) & 255; }
    bytes[offset + s.length] = 0;
  }
  function decodeText(bytes, offset, length) {
    let s = '';
    for (let i = offset; i < offset + length && bytes[i]; i++) s += String.fromCharCode(bytes[i] === 32 ? 32 : bytes[i] - 1);
    return s;
  }
  // One entry per line keeps the files readable and easy to compare.
  const lines = (key, list) => '{\n  "' + key + '": [\n' + list.map(o => '    ' + JSON.stringify(o)).join(',\n') + '\n  ]\n}\n';

  const stringtableKey = /^STR_JAP_[A-Z0-9_]+$/;
  const xmlChars = { amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", '#9': '\t', '#10': '\n', '#13': '\r' };
  const xmlRecords = /<!--[\s\S]*?-->|(<Key\s+ID="([^"]+)">)([\s\S]*?)(<\/Key>)/g;
  const englishEntry = /<English>([\s\S]*?)<\/English>/;
  function stringtableValues(xml) {
    const values = {};
    for (const [, , id, body] of xml.matchAll(xmlRecords)) {
      if (!id) continue;
      const english = englishEntry.exec(body);
      if (english) values[id] = english[1].replace(/&(amp|lt|gt|quot|apos|#9|#10|#13);/g, (_, key) => xmlChars[key]);
    }
    return values;
  }
  function setStringtableValues(xml, values) {
    const escaped = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '\r': '&#13;', '\n': '&#10;', '\t': '&#9;' };
    const remaining = new Set(Object.keys(values));
    const updated = xml.replace(xmlRecords, (record, open, id, body, close) => {
      if (!id || !Object.hasOwn(values, id)) return record;
      remaining.delete(id);
      const english = '<English>' + values[id].replace(/[&<>\r\n\t]/g, character => escaped[character]) + '</English>';
      return open + (englishEntry.test(body) ? body.replace(englishEntry, () => english) : english + body) + close;
    });
    if (remaining.size) throw new Error('Missing stringtable entries: ' + [...remaining].join(', '));
    return updated;
  }

  root.JADATA = { MERC_FIELDS, MERC_EQUIPMENT, MERC_UNUSED, ITEM_FIELDS, ITEM_EXTRA, ITEM_EXTRA_DEFAULTS, extraDefaults, MICKY_SETTINGS, MICKY_DEFAULTS, MICKY_ROW, MICKY_QUANTITIES, MICKY_ROWS, mickyFromJson, mickyToText, WEAPON_FIELDS, RECIPE_FIELDS, SIZES,
    mercToJson, mercFromJson, itemToJson, itemFromJson, recipeToJson, recipeFromJson, encodeText, decodeText, lines,
    stringtableKey, stringtableValues, setStringtableValues, mercPackKey, mercPackSlot, shippedMercSlot, mercRelationFields };
})(typeof window !== 'undefined' ? window : globalThis);
