// Checks the save game reader and writer of the editor (app/savegame-format.js) on real saves.
//   node tools/test-savegame.mjs [saves folder] [--out folder]
// For every save file found: reading it and writing it unchanged gives the same bytes; a set of
// edits (money, day, clock, a stat, an inventory item, a sector value, the base stock) reads back
// as written, and every byte outside the edited places stays as it was. The source folder is
// only read. With --out the edited files are written there (same names) for a test run of the game.
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const S = require('../app/savegame-format.js');

const args = process.argv.slice(2);
const outAt = args.indexOf('--out');
const out = outAt >= 0 ? args.splice(outAt, 2)[1] : null;
const dir = path.resolve(args[0] || path.join(path.dirname(new URL(import.meta.url).pathname.replace(/^\/(\w:)/, '$1')), '../../game/saves'));
const files = [];
(function find(d) { for (const e of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, e.name); if (e.isDirectory()) find(p); else if (S.kindFromName(e.name)) files.push(p); } })(dir);

let failed = 0;
const check = (ok, what) => { if (!ok) { failed++; console.log('  FAIL ' + what); } };
for (const file of files) {
  const orig = new Uint8Array(fs.readFileSync(file));
  const rel = path.relative(dir, file);
  let save;
  try { save = S.parse(orig, file); } catch (e) { failed++; console.log(rel + ': ' + e.message); continue; }
  check(Buffer.compare(Buffer.from(save.bytes), Buffer.from(orig)) === 0, 'unchanged write differs');
  const st = S.stateAt(save), F = Object.fromEntries(S.STATE_FIELDS.map(f => [f.key, f]));
  const cash = S.get(save, st, F.cash), day = S.get(save, st, F.day);
  console.log(`${rel}: ${save.kind}, ${orig.length} bytes, day ${day}, $${cash}, sector ${S.get(save, st, F.sector)}, ${save.stock.length} pieces in stock, ${save.tail.copies.length} sector maps, Micky block ${save.tail.micky != null ? 'yes' : 'no'}`);

  // Edits at fixed places.
  const touched = new Set();
  const mark = (o, n) => { for (let i = 0; i < n; i++) touched.add(o + i); };
  const projection = S.get(save, st, F.balance);
  const openingField = { off: save.layout.openingCash, type: 'i32' };
  const opening = openingField.off == null ? null : S.get(save, 0, openingField);
  S.setCash(save, cash + 12345);
  mark(st + F.cash.off, 4); mark(st + F.balance.off, 4);
  if (opening != null) mark(openingField.off, 4);
  S.set(save, st, F.treePrice, 600); mark(st + F.treePrice.off, 4);
  S.set(save, st, F.workerPay, 55); mark(st + F.workerPay.off, 4);
  S.setDay(save, day + 1); mark(st + F.day.off, 4); mark(0, 2);
  S.set(save, st, F.minute, 30); mark(st + F.minute.off, 1);
  const SF = Object.fromEntries(S.SOLDIER_FIELDS.map(f => [f.key, f]));
  const s0 = S.soldierAt(save, 0);
  S.setContractSalary(save, 0, 900); mark(s0 + SF.salary.off, 4);
  S.set(save, s0, SF.marksmanship, 99); mark(s0 + SF.marksmanship.off, 1);
  S.set(save, s0, SF.life, S.get(save, s0, SF.maxlife)); mark(s0 + SF.life.off, 1);
  const pocket = s0 + 11 * S.ITEM; // Pocket 5: a radio (item 42), condition 77
  S.setItemRecord(save, pocket, [42, 99, 77, 0, 0, 0, 0, 0, 0, 0, 0, 0]); mark(pocket, 12);
  const row = S.sectorRowAt(save, 1);
  S.set(save, row, S.SECTOR_ROW_FIELDS[4], 3); mark(row + 4, 1);
  const PF = Object.fromEntries(S.PROFILE_FIELDS.map(f => [f.key, f]));
  const p5 = S.profileAt(save, 5);
  S.set(save, p5, PF.fee, 1234); mark(p5 + PF.fee.off, 2);
  const fixed = new Uint8Array(save.bytes);
  // Base stock: two more pieces of item 43.
  const oldStock = save.stock.length, stockAt = save.tail.stockAt, oldEnd = save.tail.stockEnd;
  S.setStock(save, [...save.stock, [43, 99, 100], [43, 99, 90]]);
  const bytes = save.bytes;

  const back = S.parse(bytes, file), bst = S.stateAt(back);
  check(S.get(back, bst, F.cash) === cash + 12345, 'money');
  check(S.get(back, bst, F.balance) === projection + 12345, 'projected balance');
  check(opening == null || S.get(back, 0, openingField) === opening + 12345, 'tactical opening balance');
  check(S.get(back, bst, F.treePrice) === 600 && S.get(back, bst, F.workerPay) === 55, 'tree price and worker wage');
  check(S.get(back, S.soldierAt(back, 0), SF.salary) === 900, 'contract salary');
  check(S.get(back, bst, F.day) === day + 1 && (back.bytes[0] | back.bytes[1] << 8) === day + 1, 'day');
  check(S.get(back, bst, F.minute) === 30, 'minute');
  check(S.get(back, S.soldierAt(back, 0), SF.marksmanship) === 99, 'marksmanship');
  check(S.itemRecord(back, S.soldierAt(back, 0) + 11 * S.ITEM).join() === '42,99,77,0,0,0,0,0,0,0,0,0', 'item');
  check(S.get(back, S.profileAt(back, 5), PF.fee) === 1234, 'fee');
  check(back.stock.length === oldStock + 2 && back.stockCounts[43] === save.stockCounts[43], 'stock');
  check(back.tail.micky == null || String.fromCharCode(...back.bytes.subarray(back.tail.micky, back.tail.micky + 5)) === 'MICKY', 'Micky block after the stock');
  // Every byte outside the edits is unchanged: before the stock in place, after it shifted by 6.
  let diff = 0;
  for (let i = 0; i < stockAt; i++) if (!touched.has(i) && bytes[i] !== orig[i]) diff++;
  for (let i = oldEnd; i < orig.length; i++) if (bytes[i + 6] !== orig[i]) diff++;
  check(diff === 0, diff + ' bytes changed outside the edits');
  check(bytes.length === orig.length + 6, 'length');
  // Writing the stock back as it was gives the fixed-edit file again.
  const again = S.parse(bytes, file);
  S.setStock(again, again.stock.filter((r, i) => i !== again.stock.findIndex(x => x[0] === 43 && x[2] === 90)).filter((r, i, a) => !(r[0] === 43 && r[2] === 100 && i === a.findLastIndex(x => x[0] === 43 && x[2] === 100))));
  check(Buffer.compare(Buffer.from(again.bytes), Buffer.from(fixed)) === 0, 'removing the added stock again restores the file');
  if (out) {
    const target = path.join(out, rel);
    fs.mkdirSync(path.dirname(target), { recursive: true });
    fs.writeFileSync(target, bytes);
  }
}
console.log(failed ? failed + ' check(s) failed' : `all checks passed (${files.length} files)`);
process.exit(failed ? 1 : 0);
