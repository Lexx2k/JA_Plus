// Picture helpers for the editor: the game's PCX portraits, its archive format and image import.
// A merc portrait is a 148x69 PCX: the 56x50 face at the top left, three eye frames (44x23 each,
// at x 56) that the game pastes over face (5,5), and three mouth frames (48x20 each, at x 100)
// that go over face (3,30). All portraits use one palette. The small face used in the panels
// is 28x29 in the palette of FACES.PCX.
window.JAPIC = (() => {
  const fromB64 = (t) => Uint8Array.from(atob(t), c => c.charCodeAt(0));
  const toB64 = (u) => { let t = ''; for (let i = 0; i < u.length; i += 0x8000) t += String.fromCharCode.apply(null, u.subarray(i, i + 0x8000)); return btoa(t); };

  function pcxDecode(d) {
    const view = new DataView(d.buffer, d.byteOffset, d.byteLength);
    const w = view.getUint16(8, true) - view.getUint16(4, true) + 1, h = view.getUint16(10, true) - view.getUint16(6, true) + 1;
    const pitch = view.getUint16(66, true), pal = d.subarray(d.length - 768), px = new Uint8Array(w * h);
    let r = 128;
    for (let i = 0; i < pitch * h && r < d.length - 769;) {
      let v = d[r++], n = 1;
      if ((v & 192) === 192) { n = v & 63; v = d[r++]; }
      while (n--) { const x = i % pitch, y = (i / pitch) | 0; i++; if (x < w && y < h) px[y * w + x] = v; }
    }
    return { w, h, px, pal };
  }
  // header: the 128 header bytes of an existing portrait (same size), pal: 768 palette bytes.
  function pcxEncode(px, w, h, header, pal) {
    const out = [...header];
    for (let y = 0; y < h; y++) {
      for (let x = 0; x < w;) {
        const v = px[y * w + x]; let n = 1;
        while (x + n < w && n < 63 && px[y * w + x + n] === v) n++;
        if (n > 1 || (v & 192) === 192) out.push(192 | n, v); else out.push(v);
        x += n;
      }
    }
    out.push(12, ...pal);
    return Uint8Array.from(out);
  }
  function toUrl(px, w, h, pal, x0 = 0, y0 = 0, cw = w, ch = h, clear = -1, shadow = -1) {
    const canvas = Object.assign(document.createElement('canvas'), { width: cw, height: ch });
    const ctx = canvas.getContext('2d'), img = ctx.createImageData(cw, ch);
    for (let y = 0; y < ch; y++) for (let x = 0; x < cw; x++) {
      const c = px[(y0 + y) * w + x0 + x], a = (y * cw + x) * 4;
      img.data[a] = pal[c * 3]; img.data[a + 1] = pal[c * 3 + 1]; img.data[a + 2] = pal[c * 3 + 2]; img.data[a + 3] = c === clear ? 0 : 255;
      if (c === shadow) { img.data[a] = img.data[a + 1] = img.data[a + 2] = 0; img.data[a + 3] = 110; }
    }
    ctx.putImageData(img, 0, 0);
    return canvas.toDataURL();
  }
  // PNG file bytes of a paletted picture. clear: colour drawn fully see-through; shadow: colour
  // drawn as black at alpha 110 (the game host and the extractor read those two back that way).
  function toPng(px, w, h, pal, clear = -1, shadow = -1) {
    const canvas = Object.assign(document.createElement('canvas'), { width: w, height: h });
    const ctx = canvas.getContext('2d'), img = ctx.createImageData(w, h);
    for (let i = 0; i < w * h; i++) {
      const c = px[i], a = i * 4;
      if (c === clear) continue;
      if (c === shadow) { img.data[a + 3] = 110; continue; }
      img.data[a] = pal[c * 3]; img.data[a + 1] = pal[c * 3 + 1]; img.data[a + 2] = pal[c * 3 + 2]; img.data[a + 3] = 255;
    }
    ctx.putImageData(img, 0, 0);
    return new Promise((done, fail) => canvas.toBlob(async (blob) => (blob ? done(new Uint8Array(await blob.arrayBuffer())) : fail(new Error('Could not make the PNG.'))), 'image/png'));
  }
  // Nearest palette colour among the allowed indices for every pixel of an RGBA image.
  function quantize(rgba, count, pal, allowed) {
    const out = new Uint8Array(count), cache = new Map();
    for (let i = 0; i < count; i++) {
      const r = rgba[i * 4], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2], key = (r << 16) | (g << 8) | b;
      let best = cache.get(key);
      if (best === undefined) {
        let dist = Infinity;
        for (const c of allowed) { const dr = pal[c * 3] - r, dg = pal[c * 3 + 1] - g, db = pal[c * 3 + 2] - b, d = dr * dr * 2 + dg * dg * 4 + db * db * 3; if (d < dist) { dist = d; best = c; } }
        cache.set(key, best);
      }
      out[i] = best;
    }
    return out;
  }
  // Full 148x69 portrait from a 56x50 face: eye and mouth frames repeat the face (no animation).
  function portraitFromFace(face) {
    const px = new Uint8Array(148 * 69);
    const copy = (sx, sy, w, h, dx, dy) => { for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) px[(dy + y) * 148 + dx + x] = face[(sy + y) * 56 + sx + x]; };
    copy(0, 0, 56, 50, 0, 0);
    for (let k = 0; k < 3; k++) { copy(5, 5, 44, 23, 56, k * 23); copy(3, 30, 48, 20, 100, k * 20); }
    return px;
  }
  function fileToPortrait(file) {
    return new Promise((done, fail) => {
      const img = new Image();
      const url = URL.createObjectURL(file);
      const draw = (w, h, sourceWidth, sourceHeight, native) => {
        const canvas = Object.assign(document.createElement('canvas'), { width: w, height: h }), ctx = canvas.getContext('2d');
        const scale = Math.max(w / sourceWidth, h / sourceHeight);
        const sw = native ? sourceWidth : w / scale, sh = native ? sourceHeight : h / scale;
        ctx.imageSmoothingEnabled = !native;
        if (!native) ctx.imageSmoothingQuality = 'high';
        ctx.drawImage(img, (sourceWidth - sw) / 2, (sourceHeight - sh) / 2, sw, sh, 0, 0, w, h);
        return ctx.getImageData(0, 0, w, h).data;
      };
      img.onload = () => {
        URL.revokeObjectURL(url);
        try {
          const sheet = img.naturalWidth === 148 && img.naturalHeight === 69;
          done({
            sheet,
            portrait: sheet ? draw(148, 69, 148, 69, true) : draw(56, 50, img.naturalWidth, img.naturalHeight, false),
            small: sheet ? draw(28, 29, 56, 50, true) : draw(28, 29, img.naturalWidth, img.naturalHeight, false),
          });
        } catch (error) { fail(error); }
      };
      img.onerror = () => {
        URL.revokeObjectURL(url);
        fail(new Error('That file could not be read as a picture.'));
      };
      img.src = url;
    });
  }
  // The game's archive: a 32-byte header slot (name, number of places at 16, used places
  // including the header at 20), then 32-byte entries (name[16], offset, size); data starts
  // after the last place. Returns a copy with entries added or replaced and 256 places, which
  // is what our game build reads (the original reads 160).
  function archiveWith(bytes, extra) {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), count = view.getUint32(20, true) - 1, entries = [];
    for (let i = 0; i < count; i++) {
      const e = 32 + i * 32; let name = '';
      for (let k = 0; k < 16 && bytes[e + k]; k++) name += String.fromCharCode(bytes[e + k]);
      entries.push({ name, data: bytes.subarray(view.getUint32(e + 16, true), view.getUint32(e + 16, true) + view.getUint32(e + 20, true)) });
    }
    for (const [name, data] of Object.entries(extra)) {
      const old = entries.find(x => x.name.toUpperCase() === name.toUpperCase());
      if (old) old.data = data; else entries.push({ name, data });
    }
    const places = 256, table = places * 32;
    if (entries.length + 1 > places) throw new Error('The picture archive is full.');
    const out = new Uint8Array(table + entries.reduce((n, x) => n + x.data.length, 0)), ov = new DataView(out.buffer);
    out.set(bytes.subarray(0, 16));
    ov.setUint32(16, places, true); ov.setUint32(20, entries.length + 1, true);
    let at = table;
    entries.forEach((x, i) => {
      const e = 32 + i * 32;
      for (let k = 0; k < Math.min(15, x.name.length); k++) out[e + k] = x.name.charCodeAt(k);
      ov.setUint32(e + 16, at, true); ov.setUint32(e + 20, x.data.length, true);
      out.set(x.data, at); at += x.data.length;
    });
    return out;
  }
  return { fromB64, toB64, pcxDecode, pcxEncode, toUrl, toPng, quantize, portraitFromFace, fileToPortrait, archiveWith };
})();
