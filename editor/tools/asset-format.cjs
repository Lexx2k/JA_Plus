'use strict';

const zlib = require('node:zlib');

function archive(data) { // Sir-tech archive: 32-byte header, then 32-byte entries (name[16], offset, size)
  const out = new Map();
  const count = data.readUInt32LE(20) - 1; // the count field includes the header slot
  for (let i = 0; i < count; i++) {
    const e = 32 + i * 32;
    const name = data.toString('latin1', e, e + 16).split('\0')[0];
    const offset = data.readUInt32LE(e + 16), size = data.readUInt32LE(e + 20);
    if (name && offset + size <= data.length) out.set(name.toUpperCase(), data.subarray(offset, offset + size));
  }
  return out;
}
function pcx(d) {
  const w = d.readUInt16LE(8) - d.readUInt16LE(4) + 1, h = d.readUInt16LE(10) - d.readUInt16LE(6) + 1;
  const pitch = d.readUInt16LE(66), pal = d.subarray(d.length - 768), px = Buffer.alloc(w * h);
  let r = 128;
  for (let i = 0; i < pitch * h && r < d.length - 769;) {
    let v = d[r++], n = 1;
    if ((v & 192) === 192) { n = v & 63; v = d[r++]; }
    while (n--) { const x = i % pitch, y = (i / pitch) | 0; i++; if (x < w && y < h) px[y * w + x] = v; }
  }
  return { w, h, px, pal };
}
const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
function crc(buf) { let c = ~0; for (const x of buf) c = crcTable[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; }
function chunk(type, data) {
  const b = Buffer.alloc(12 + data.length);
  b.writeUInt32BE(data.length, 0); b.write(type, 4, 'latin1'); data.copy(b, 8);
  b.writeUInt32BE(crc(b.subarray(4, 8 + data.length)), 8 + data.length);
  return b;
}
// Paletted pixels -> PNG data URL. transparent: palette index drawn as see-through (or -1).
// shadow: palette index drawn as a soft dark shadow (or -1).
function pngUrl(px, w, h, pal, transparent = -1, shadow = -1, coverage) {
  const raw = Buffer.alloc((w * 4 + 1) * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const c = px[y * w + x], a = y * (w * 4 + 1) + 1 + x * 4;
    raw[a] = pal[c * 3]; raw[a + 1] = pal[c * 3 + 1]; raw[a + 2] = pal[c * 3 + 2]; raw[a + 3] = coverage ? coverage[y * w + x] : c === transparent ? 0 : 255;
    if (c === shadow) { raw[a] = raw[a + 1] = raw[a + 2] = 0; raw[a + 3] = 110; }
  }
  return 'data:image/png;base64,' + png(raw, w, h, 6).toString('base64');
}

const pngSignature = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]);

function png(raw, width, height, colorType, palette) {
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header[8] = 8;
  header[9] = colorType;
  const chunks = [pngSignature, chunk('IHDR', header)];
  if (palette) chunks.push(chunk('PLTE', palette));
  chunks.push(chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0)));
  return Buffer.concat(chunks);
}

function indexedPng({ w, h, px, pal }) {
  const raw = Buffer.alloc((w + 1) * h);
  for (let y = 0; y < h; y++) px.copy(raw, y * (w + 1) + 1, y * w, (y + 1) * w);
  return png(raw, w, h, 3, pal);
}

function rgbPng({ w, h, rgb }) {
  const stride = w * 3;
  const raw = Buffer.alloc((stride + 1) * h);
  for (let y = 0; y < h; y++) rgb.copy(raw, y * (stride + 1) + 1, y * stride, (y + 1) * stride);
  return png(raw, w, h, 2);
}

module.exports = { archive, pcx, pngUrl, indexedPng, pngSignature, rgbPng };
