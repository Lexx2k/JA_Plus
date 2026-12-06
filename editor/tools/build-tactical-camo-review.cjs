'use strict';

// Usage: node editor/tools/build-tactical-camo-review.cjs <base-game disc root> [mask guide JSON]
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const { createHash } = require('node:crypto');
const { deflateSync } = require('node:zlib');

const disc = process.argv[2];
const guidePath = process.argv[3];
if (!disc) throw new Error('Provide the base-game disc root.');
const root = path.resolve(__dirname, '../..');
const stock = fs.readFileSync(path.join(disc, 'DAT/SH.DAT'));
const count = stock.readUInt32LE(0);
const tableEnd = 4 + count * 4;
assert.equal(count, 182 * 8);

function animation(filename, magic, first, count) {
  const file = fs.readFileSync(path.join(root, 'game/data', filename));
  assert.equal(file.toString('ascii', 0, 8), magic);
  assert.equal(file.readUInt32LE(8), first);
  assert.equal(file.readUInt32LE(12), count);
  assert.equal(file.readUInt32LE(16), 8);
  assert.equal(file.readUInt32LE(20), 32 * 28);
  const start = 32 + file.readUInt32LE(24) * file.readUInt32LE(28);
  const frames = file.subarray(start);
  assert.equal(frames.length, 32 * 28 * count * 8);
  return frames;
}

const crouch = animation('crouch-fire.bin', 'JA1CRF01', 182, 14);
const weapons = animation('weapon-anim.bin', 'JA1WPN01', 196, 32);
const palettes = Array.from({ length: 10 }, (_, set) => {
  const vga = fs.readFileSync(path.join(disc, 'MISC', 'TILE' + set + '.PAL'));
  assert.equal(vga.length, 768);
  assert(vga.every(channel => channel <= 63));
  return [...vga].map(channel => Math.floor(channel * 255 / 63));
});
const campaign = fs.readFileSync(path.join(disc, 'DAT/JAGGED.DAT'));
const remaps = [1, 2, 7, 9, 17, 6].map(id => [...campaign.subarray(0x3470 + 256 * id, 0x3470 + 256 * (id + 1))]);
assert(remaps.every(map => map.length === 256));

const frames = [];
for (let direction = 0; direction < 8; direction++) {
  for (let frame = 0; frame < 182; frame++) {
    const index = direction * 182 + frame;
    const start = tableEnd + stock.readUInt32LE(4 + index * 4);
    const end = index === count - 1 ? stock.length : tableEnd + stock.readUInt32LE(8 + index * 4);
    assert.equal(end - start, frame < 67 ? 20 * 20 : 32 * 28);
    frames.push(stock.subarray(start, end));
  }
  for (const [bank, size] of [[crouch, 14], [weapons, 32]]) {
    frames.push(bank.subarray(direction * size * 896, (direction + 1) * size * 896));
  }
}
const bank = Buffer.concat(frames);
const version = createHash('sha256').update(bank).digest('hex');
if (guidePath) {
  const guide = JSON.parse(fs.readFileSync(guidePath, 'utf8'));
  assert.equal(guide.format, 'ja-tactical-camo-mask-v1');
  assert.equal(guide.seed, 'skin-ranges-v1');
  assert.equal(guide.source, version, 'Guide belongs to a different sprite bank.');
  assert(Array.isArray(guide.frames));
  const edits = new Map();
  for (const { facing, frame, mask } of guide.frames) {
    assert(Number.isInteger(facing) && facing >= 0 && facing < 8);
    assert(Number.isInteger(frame) && frame >= 0 && frame < 228);
    const id = facing * 228 + frame;
    assert(!edits.has(id), 'Guide has a duplicate frame.');
    edits.set(id, Buffer.from(mask, 'base64'));
  }
  const recordSize = 4 + 896 / 8;
  const packed = Buffer.alloc(8 + 8 * 228 * recordSize);
  packed.write('JACAMO01', 'ascii');
  let start = 0;
  for (let id = 0; id < 8 * 228; id++) {
    const size = id % 228 < 67 ? 400 : 896;
    const pixels = bank.subarray(start, start + size);
    const edited = edits.get(id);
    if (edited) assert.equal(edited.length, size, 'Guide mask has the wrong size.');
    const filler = pixels.every(value => value === pixels[0]);
    const record = 8 + id * recordSize;
    let hash = 0x811c9dc5;
    for (let i = 0; i < size; i++) {
      const index = pixels[i];
      hash = Math.imul(hash ^ index, 0x01000193);
      const allowed = !filler && index !== 24 && index !== 28 && !(index >= 1 && index <= 10) && index < 245;
      const estimate = (index >= 60 && index <= 77) || (index >= 87 && index <= 97) || (index >= 99 && index <= 101);
      if (edited) assert(edited[i] === 0 || (edited[i] === 255 && allowed), 'Guide marks a protected pixel.');
      if (allowed && (edited ? edited[i] : estimate)) packed[record + 4 + (i >> 3)] |= 1 << (i & 7);
    }
    packed.writeUInt32LE(hash >>> 0, record);
    start += size;
  }
  const target = path.join(root, 'game/data/tactical-camo-masks.bin');
  fs.writeFileSync(target + '.tmp', packed);
  fs.renameSync(target + '.tmp', target);
  console.log('Packed ' + edits.size + ' edited frames and ' + (8 * 228 - edits.size) + ' draft frames.');
  return;
}
const payload = {
  version,
  bytes: deflateSync(bank).toString('base64'),
  palettes,
  remaps,
};
const template = fs.readFileSync(path.join(__dirname, 'tactical-camo-review.template.html'), 'utf8');
const marker = '/* REVIEW_DATA */ null';
assert.equal(template.split(marker).length, 2);
const target = path.join(root, 'source/resources/character-sprites/tactical-camo-mask-editor.html');
fs.writeFileSync(target, template.replace(marker, JSON.stringify(payload)));
console.log('Wrote ' + target + ' with ' + (8 * 228) + ' frames.');
