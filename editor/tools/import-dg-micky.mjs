// Takes Micky's stock table and the item prices from Deadly Games and writes them as the
// defaults of our game: game\data\micky.json (stock rows) and "price" / "shopTier" in
// game\data\items.json. Existing settings in micky.json are kept; stock and prices are replaced.
//   node tools/import-dg-micky.mjs [--dg <Deadly Games folder>] [--data <data folder>] [--list]
// Run tools/extract.mjs first: the item lists of both games are read from app/data/game-data.js.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const opt = (name, fallback) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : fallback; };
const dgDir = opt('--dg', process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG');
const dataDir = path.resolve(opt('--data', process.env.JA_DATA_DIR || path.join(here, '../../game/data')));
const listOnly = args.includes('--list');

globalThis.window = globalThis;
new Function(fs.readFileSync(path.join(here, '../app/data-format.js'), 'utf8'))();
new Function(fs.readFileSync(path.join(here, '../app/data/game-data.js'), 'utf8'))();
const J = globalThis.JADATA, D = globalThis.JA_DATA;
if (!D.dg) throw new Error('Deadly Games was not found when the game files were read.');

// Deadly Games' tables in DG.EXE 1.13 (see docs/deadly-games-micky.md): 64 rows of (item, quantity rule),
// groups are rows 0-18, 19-43 and 44-63; the price is at +12 of the 16-byte item record, the tier at +15.
const SHOP_TABLE = 0x16CC6D, SHOP_ROWS = 64, GROUP_STARTS = [0, 19, 44];
const exe = fs.readFileSync(path.join(dgDir, 'DG.EXE'));
const INERT = new Set([19, 20, 32]); // grenade launcher, mortar, mortar shell: no behaviour in our game yet

// Deadly Games item number -> ours: by name, and the Ultra Shield Vest with pockets is our added one.
const norm = (t) => t.toLowerCase().replace(/[^a-z0-9]/g, '');
const ALIAS = { locksmithkit: 'locksmithskit', chunkofsteel: 'steel', treatedhelmet: 'trthelmet', plasticexplosives: 'plasticexplosive', landmine: 'mine', clothrag: 'rag', '35mmcamera': 'camera', gascanister: 'gascan', mod12grifle: 'mod12grifle' };
const items = JSON.parse(fs.readFileSync(path.join(dataDir, 'items.json'), 'utf8'));
const byName = new Map();
for (const it of items.items) { const k = norm(it.name); if (!byName.has(k) || it.id >= J.SIZES.firstAddedItem) byName.set(k, it.id); } // an added twin (Ultra Shield Vest) wins
const ours = (dg) => { const src = D.dg.items[dg]; if (!src || !src.name) return undefined; const k = norm(src.name); return byName.get(ALIAS[k] || k); };

const prices = new Map(), unmatched = [];
for (const src of D.dg.items) {
  if (!src.raw || src.raw.length < 16) continue;
  const price = src.raw[12] | (src.raw[13] << 8), tier = src.raw[15];
  if (!price || price === 0xFFFF) continue;
  const id = ours(src.id);
  if (id === undefined) { unmatched.push(`${src.id} ${src.name} $${price}`); continue; }
  prices.set(id, { price, tier });
}
const stock = [];
for (let row = 0; row < SHOP_ROWS; row++) {
  const dg = exe[SHOP_TABLE + row * 2], rule = exe[SHOP_TABLE + row * 2 + 1];
  const group = GROUP_STARTS.filter(s => row >= s).length - 1, id = ours(dg);
  if (id === undefined || !prices.has(id)) continue; // rows without a price are never picked in Deadly Games
  if (INERT.has(dg) && !args.includes('--with-inert')) continue;
  stock.push({ item: id, group, quantity: J.MICKY_QUANTITIES[rule] || 'one' });
}
if (listOnly || unmatched.length) {
  for (const r of stock) console.log(`group ${r.group + 1}  ${String(r.item).padStart(3)} ${items.items.find(i => i.id === r.item).name}  $${prices.get(r.item).price}  ${r.quantity}`);
  console.log(`${stock.length} stock rows, ${prices.size} priced items` + (unmatched.length ? `; without a counterpart: ${unmatched.join(', ')}` : ''));
  if (listOnly) process.exit(0);
}

for (const it of items.items) { delete it.price; delete it.shopTier; const p = prices.get(it.id); if (p) { it.price = p.price; it.shopTier = p.tier; } }
fs.writeFileSync(path.join(dataDir, 'items.json'), J.lines('items', items.items));
let old = null; try { old = JSON.parse(fs.readFileSync(path.join(dataDir, 'micky.json'), 'utf8')); } catch { /* first time */ }
const m = J.mickyFromJson({ ...(old || {}), stock });
fs.writeFileSync(path.join(dataDir, 'micky.json'), J.mickyToText(m.set, m.rows, m.rest));
console.log(`Wrote ${stock.length} stock rows to micky.json and ${prices.size} prices to items.json in ${dataDir}`);
