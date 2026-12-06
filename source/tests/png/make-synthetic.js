// Writes PNG files of every pixel format the standard allows into the folder given as argument,
// for png-compare (source\tests\png\run-png-compare.cmd): grey 1/2/4/8/16 bit, RGB 8/16, palette
// 1/2/4/8, grey + alpha 8/16, RGBA 8/16; each plain and Adam7-interlaced, with transparency
// (tRNS) where the format has it, with gAMA and sRGB chunks, all five filter types, several
// IDAT chunks and stored, fast and best deflate. Pixels come from a fixed seed, so every run
// writes the same files.
//   node source\tests\png\make-synthetic.js <folder>
'use strict';
const fs = require('fs'), path = require('path'), zlib = require('zlib');
const out = process.argv[2];
if (!out) { console.error('usage: node make-synthetic.js <folder>'); process.exit(2); }
fs.mkdirSync(out, { recursive: true });

let seed = 12345;
const random = () => (seed = (seed * 1103515245 + 12345) >>> 0) >>> 8;

const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
const crc = (buf) => { let c = 0xFFFFFFFF; for (const b of buf) c = crcTable[(c ^ b) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
const chunk = (type, data) => {
  const head = Buffer.alloc(8); head.writeUInt32BE(data.length, 0); head.write(type, 4, 'latin1');
  const tail = Buffer.alloc(4); tail.writeUInt32BE(crc(Buffer.concat([head.subarray(4), data])), 0);
  return Buffer.concat([head, data, tail]);
};
const channels = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 };
const adam7 = [[0, 0, 8, 8], [4, 0, 8, 8], [0, 4, 4, 8], [2, 0, 4, 4], [0, 2, 2, 4], [1, 0, 2, 2], [0, 1, 1, 2]];

function paeth(a, b, c) { const p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c); return pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }

// samples[y][x][c]: full sample values
function encodeRows(samples, x0, y0, dx, dy, w, h, depth, ct, filterMode) {
  const ch = channels[ct], pw = Math.ceil((w - x0) / dx), ph = Math.ceil((h - y0) / dy);
  if (pw <= 0 || ph <= 0) return Buffer.alloc(0);
  const rowBytes = Math.ceil(pw * ch * depth / 8), bpp = Math.max(1, ch * depth / 8 | 0);
  const parts = [];
  let prev = Buffer.alloc(rowBytes);
  for (let py = 0; py < ph; ++py) {
    const line = Buffer.alloc(rowBytes);
    let bit = 0;
    for (let px = 0; px < pw; ++px) {
      const s = samples[y0 + py * dy][x0 + px * dx];
      for (let c = 0; c < ch; ++c) {
        const v = s[c];
        if (depth === 16) { line[bit / 8] = v >> 8; line[bit / 8 + 1] = v & 255; }
        else if (depth === 8) line[bit / 8] = v;
        else line[bit >> 3] |= v << (8 - depth - (bit & 7));
        bit += depth;
      }
    }
    const type = filterMode === 'mixed' ? (py % 5) : filterMode;
    const f = Buffer.alloc(rowBytes + 1); f[0] = type;
    for (let i = 0; i < rowBytes; ++i) {
      const a = i >= bpp ? line[i - bpp] : 0, b = prev[i], c = i >= bpp ? prev[i - bpp] : 0;
      const pred = type === 0 ? 0 : type === 1 ? a : type === 2 ? b : type === 3 ? (a + b) >> 1 : paeth(a, b, c);
      f[i + 1] = (line[i] - pred) & 255;
    }
    parts.push(f);
    prev = line;
  }
  return Buffer.concat(parts);
}

function writePng(name, w, h, depth, ct, opts = {}) {
  const ch = channels[ct], max = (1 << depth) - 1;
  const paletteSize = ct === 3 ? Math.min(opts.paletteSize || (1 << depth), 256) : 0;
  const samples = [];
  for (let y = 0; y < h; ++y) {
    const row = [];
    for (let x = 0; x < w; ++x) {
      const s = [];
      if (opts.allValues) { s.push(y * w + x); row.push(s); continue; }   // every 16-bit grey once
      for (let c = 0; c < ch; ++c) s.push(ct === 3 ? random() % paletteSize : (opts.extremes && (x + y + c) % 3 === 0 ? ((x + c) % 2 ? max : 0) : random() % (max + 1)));
      row.push(s);
    }
    samples.push(row);
  }
  let key = null;
  if (opts.trns && (ct === 0 || ct === 2)) { key = samples[0][0].slice(); for (let i = 1; i < Math.min(w, 4); ++i) samples[h - 1][i] = key.slice(); }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = depth; ihdr[9] = ct; ihdr[12] = opts.interlace ? 1 : 0;
  const chunks = [chunk('IHDR', ihdr)];
  if (opts.gama) chunks.push(chunk('gAMA', Buffer.from([0, 0, 0x7a, 0x12])));   // 1/3.2, far from sRGB
  if (opts.srgb) chunks.push(chunk('sRGB', Buffer.from([0])));
  if (ct === 3) {
    const plte = Buffer.alloc(paletteSize * 3);
    for (let i = 0; i < plte.length; ++i) plte[i] = random() & 255;
    chunks.push(chunk('PLTE', plte));
    if (opts.trns) { const t = Buffer.alloc(Math.max(1, paletteSize >> 1)); for (let i = 0; i < t.length; ++i) t[i] = random() & 255; chunks.push(chunk('tRNS', t)); }
  } else if (key) {
    const t = Buffer.alloc(ch * 2); key.forEach((v, i) => t.writeUInt16BE(v, i * 2)); chunks.push(chunk('tRNS', t));
  }
  if (opts.text) chunks.push(chunk('tEXt', Buffer.from('Comment\0synthetic test picture', 'latin1')));
  const raw = opts.interlace
    ? Buffer.concat(adam7.map(([x0, y0, dx, dy]) => encodeRows(samples, x0, y0, dx, dy, w, h, depth, ct, opts.filter ?? 'mixed')))
    : encodeRows(samples, 0, 0, 1, 1, w, h, depth, ct, opts.filter ?? 'mixed');
  const z = zlib.deflateSync(raw, { level: opts.level ?? 6 });
  const pieces = opts.split ? Math.max(1, Math.min(opts.split, z.length)) : 1;
  const size = Math.ceil(z.length / pieces);
  for (let at = 0; at < z.length; at += size) chunks.push(chunk('IDAT', z.subarray(at, at + size)));
  chunks.push(chunk('IEND', Buffer.alloc(0)));
  fs.writeFileSync(path.join(out, name + '.png'), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ...chunks]));
}

const formats = [[0, 1], [0, 2], [0, 4], [0, 8], [0, 16], [2, 8], [2, 16], [3, 1], [3, 2], [3, 4], [3, 8], [4, 8], [4, 16], [6, 8], [6, 16]];
const sizes = [[1, 1], [3, 5], [37, 23], [64, 9]];
let count = 0;
for (const [ct, depth] of formats) {
  for (const [w, h] of sizes) {
    for (const interlace of [false, true]) {
      writePng(`ct${ct}-d${depth}-${w}x${h}${interlace ? '-i' : ''}`, w, h, depth, ct, { interlace }); ++count;
    }
  }
  const tag = `ct${ct}-d${depth}`;
  if (ct === 0 || ct === 2 || ct === 3) { writePng(`${tag}-trns`, 29, 17, depth, ct, { trns: true }); writePng(`${tag}-trns-i`, 29, 17, depth, ct, { trns: true, interlace: true }); count += 2; }
  writePng(`${tag}-gama`, 20, 20, depth, ct, { gama: true }); ++count;
  writePng(`${tag}-srgb-text`, 20, 20, depth, ct, { srgb: true, text: true }); ++count;
  writePng(`${tag}-extremes`, 33, 7, depth, ct, { extremes: true }); ++count;
  for (const filter of [0, 1, 2, 3, 4]) { writePng(`${tag}-filter${filter}`, 19, 11, depth, ct, { filter }); ++count; }
  writePng(`${tag}-stored-split`, 40, 30, depth, ct, { level: 0, split: 7 }); ++count;
  writePng(`${tag}-best-split`, 40, 30, depth, ct, { level: 9, split: 3, interlace: true }); ++count;
}
writePng('ct3-d8-palette5', 30, 10, 8, 3, { paletteSize: 5 }); ++count;
writePng('ct3-d8-palette5-trns', 30, 10, 8, 3, { paletteSize: 5, trns: true }); ++count;
writePng('ct3-d4-palette3', 30, 10, 4, 3, { paletteSize: 3 }); ++count;
writePng('big-ct6-d8', 640, 480, 8, 6, {}); ++count;
writePng('ct0-d16-all-greys', 256, 256, 16, 0, { allValues: true }); ++count;
writePng('ct0-d16-all-greys-i', 256, 256, 16, 0, { allValues: true, interlace: true }); ++count;
writePng('big-ct3-d8-i', 320, 200, 8, 3, { interlace: true }); ++count;
// Not PNGs, or damaged ones: both decoders must refuse them alike.
fs.writeFileSync(path.join(out, 'bad-empty.png'), Buffer.alloc(0));
fs.writeFileSync(path.join(out, 'bad-text.png'), 'this is not a picture');
const good = fs.readFileSync(path.join(out, 'ct6-d8-37x23.png'));
fs.writeFileSync(path.join(out, 'bad-truncated.png'), good.subarray(0, good.length >> 1));
count += 3;
console.log(`${count} files in ${out}`);
