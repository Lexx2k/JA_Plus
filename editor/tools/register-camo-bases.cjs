'use strict';

// Usage: node editor/tools/register-camo-bases.cjs <original MAIN.DAT> [output folder] [review.html] [editor.html] [guide.json]
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { archive, rgbPng } = require('./asset-format.cjs');
const { readPng, originalSheet } = require('./build-camo-portraits.cjs');
const { remake } = require('./camo-base-paint.cjs');

const repo = path.resolve(__dirname, '../..');
const baseFolder = path.join(repo, 'source/resources/camo');
const width = 56, height = 50, sheetWidth = 148;
const positions = (x, y) => (y * width + x) * 3;
const luma = (rgb, p) => (77 * rgb[p] + 150 * rgb[p + 1] + 29 * rgb[p + 2]) / 256;
const clamp = (n, low, high) => Math.min(high, Math.max(low, n));

const acceptedEdits = new Set([
  '10-Bud.png', '16-Grunty.png', '19-Bernie.png', '26-Biff.png', '29-Fox.png',
  '33-Snake.png', '42-Eli.png', '43-Elroy.png', '57-It.png',
]);
const editedFeatures = new Map([
  ['10-Bud.png', ['mouth']],
  ['16-Grunty.png', ['mouth']],
  ['19-Bernie.png', ['mouth', 'nose']],
  ['29-Fox.png', ['right eye', 'mouth', 'nose']],
]);

const features = [
  { name: 'left eye', sheetX: 56, stripHeight: 23, faceY: 5, x0: 6, x1: 27, y0: 9, y1: 27, x: 17, y: 18, rx: 9, ry: 5 },
  { name: 'right eye', sheetX: 56, stripHeight: 23, faceY: 5, x0: 28, x1: 49, y0: 9, y1: 27, x: 38, y: 18, rx: 9, ry: 5 },
  { name: 'mouth', sheetX: 102, stripHeight: 20, faceY: 30, x0: 10, x1: 45, y0: 33, y1: 46, x: 28, y: 39, rx: 12, ry: 6 },
];

function neutralFace(sheet) {
  const face = Buffer.alloc(width * height * 3);
  for (let y = 0; y < height; ++y) {
    const start = y * sheetWidth * 3;
    sheet.copy(face, y * width * 3, start, start + width * 3);
  }
  return face;
}

function weightedMiddle(values, fallback) {
  const total = values.reduce((sum, item) => sum + item.weight, 0);
  if (total < 1) return fallback;
  let seen = 0;
  for (const { coordinate, weight } of values) {
    seen += weight;
    if (seen >= total / 2) return coordinate;
  }
  return fallback;
}

// Locate the features from the original sprite. The blink and speaking strips are read
// only for landmark evidence. The registered base always samples the original neutral pose.
function locate(sheet, face, feature) {
  const columns = Array.from({ length: width }, (_, coordinate) => ({ coordinate, weight: 0 }));
  const rows = Array.from({ length: height }, (_, coordinate) => ({ coordinate, weight: 0 }));
  for (let y = feature.y0; y <= feature.y1; ++y) {
    for (let x = feature.x0; x <= feature.x1; ++x) {
      const base = luma(face, positions(x, y));
      let change = 0;
      for (let pose = 0; pose < 3; ++pose) {
        const row = y - feature.faceY + pose * feature.stripHeight;
        const p = (row * sheetWidth + feature.sheetX + x - 5) * 3;
        change = Math.max(change, Math.abs(luma(sheet, p) - base));
      }
      const weight = clamp((change - 15) / 46, 0, 1);
      columns[x].weight += weight;
      rows[y].weight += weight;
    }
  }
  return { ...feature, x: weightedMiddle(columns, feature.x), y: weightedMiddle(rows, feature.y) };
}

function samePixel(a, b, p) {
  return a[p] === b[p] && a[p + 1] === b[p + 1] && a[p + 2] === b[p + 2];
}

function featureGrade(original, authored, feature) {
  let base = 0, camo = 0;
  for (let y = feature.y - feature.ry; y <= feature.y + feature.ry; ++y) {
    for (let x = feature.x - feature.rx; x <= feature.x + feature.rx; ++x) {
      if (x < 0 || x >= width || y < 0 || y >= height) continue;
      const p = positions(x, y);
      base += luma(original, p);
      camo += luma(authored, p);
    }
  }
  return base ? clamp(camo / base, 0.62, 1.03) : 1;
}

function weightAt(feature, x, y) {
  const dx = Math.max(0, Math.abs(x - feature.x) - feature.rx);
  const dy = Math.max(0, Math.abs(y - feature.y) - feature.ry);
  return clamp(1 - Math.hypot(dx, dy) / 3, 0, 1);
}

// Change luminance without moving a pixel or changing the relationships between its RGB
// channels. At the gamut limits reduce saturation only as much as the requested light needs.
function applyLight(result, p, source, current, desired) {
  let chroma = 1;
  for (let c = 0; c < 3; ++c) {
    const delta = source[p + c] - current;
    if (delta > 0) chroma = Math.min(chroma, (255 - desired) / delta);
    if (delta < 0) chroma = Math.min(chroma, desired / -delta);
  }
  for (let c = 0; c < 3; ++c) result[p + c] = Math.round(desired + (source[p + c] - current) * chroma);
}

function register(sheet, authored, selectedFeatures) {
  const clean = neutralFace(sheet);
  const [left, right, mouth] = features.map(feature => locate(sheet, clean, feature));
  const nose = { name: 'nose', x: Math.round((left.x + right.x + 2 * mouth.x) / 4),
    y: Math.round((Math.max(left.y, right.y) + mouth.y) / 2), rx: 6, ry: 5 };
  const regions = [left, right, mouth, nose].map(feature => ({ ...feature, grade: featureGrade(clean, authored, feature) }));
  const registered = Buffer.from(authored);
  let protectedPixels = 0, untouched = 0;

  for (let y = 0; y < height; ++y) {
    for (let x = 0; x < width; ++x) {
      const p = positions(x, y);
      if (samePixel(clean, authored, p)) {
        ++untouched;
        continue;
      }
      let weight = 0, gradeTotal = 0, gradeWeight = 0;
      for (const region of regions) {
        if (selectedFeatures && !selectedFeatures.includes(region.name)) continue;
        const strength = weightAt(region, x, y);
        weight = Math.max(weight, strength);
        gradeTotal += strength * region.grade;
        gradeWeight += strength;
      }
      if (!gradeWeight) continue;
      const grade = gradeTotal / gradeWeight;
      const originalLight = luma(clean, p);
      const editedLight = luma(authored, p);
      const desired = clamp(editedLight + weight * (grade * originalLight - editedLight), 0, 255);
      applyLight(registered, p, authored, editedLight, desired);
      if (weight === 1) {
        assert(Math.abs(luma(registered, p) - clamp(grade * originalLight, 0, 255)) < 0.51);
        ++protectedPixels;
      }
    }
  }
  return { clean, registered, regions, protectedPixels, untouched };
}

function recoverSkinThroughBottom(original, result) {
  const missing = [];
  for (let x = 1; x < width - 1; ++x) {
    const bottom = positions(x, height - 1), above = bottom - width * 3, high = above - width * 3;
    const difference = (a, b, p, q) => Math.max(...[0, 1, 2].map(c => Math.abs(a[p + c] - b[q + c])));
    const skin = original[bottom] - original[bottom + 2] > 28 && luma(original, bottom) > 46;
    if (skin && difference(result, original, bottom, bottom) < 8 &&
        difference(result, original, above, above) >= 20 && difference(result, original, high, high) >= 15 &&
        difference(original, original, bottom, above) <= 23) missing.push(x);
  }
  const covered = new Set(missing);
  for (const x of missing) {
    if (!covered.has(x - 1) && !covered.has(x + 1)) continue;
    const bottom = positions(x, height - 1), above = bottom - width * 3;
    for (let c = 0; c < 3; ++c) result[bottom + c] =
      clamp(original[bottom + c] + result[above + c] - original[above + c], 0, 255);
  }
}

function limitHighlights(clean, authored, registered, name) {
  const area = name === '47-Static.png' ? [26, 17, 47, 33] : [8, 6, 48, 47];
  const [left, top, right, bottom] = area;
  for (let y = top + 1; y < bottom; ++y) {
    for (let x = left + 1; x < right; ++x) {
      const p = positions(x, y);
      if (samePixel(clean, authored, p)) continue;
      const strength = clamp(Math.min(x - left, right - x, y - top, bottom - y) / 3, 0, 1);
      const edited = luma(authored, p), current = luma(registered, p);
      const limit = name === '47-Static.png' ? edited + 1.5 : edited + 3 - 0.22 * Math.max(0, edited - 107);
      if (current > limit) applyLight(registered, p, registered, current, current - strength * (current - limit));
    }
  }
}

function label(stem) {
  if (stem.startsWith('custom-')) return `Custom #${stem.slice(7)}`;
  if (stem.startsWith('dg-')) return stem[3].toUpperCase() + stem.slice(4);
  return stem.replace('-', ' · ');
}

function png(rgb) {
  return rgbPng({ w: width, h: height, rgb });
}

function estimateMask(original, camo) {
  return Buffer.from(Array.from({ length: width * height }, (_, i) => {
    const p = i * 3;
    const change = Math.max(...[0, 1, 2].map(c => Math.abs(camo[p + c] - original[p + c])));
    return Math.round(255 * clamp(change / Math.max(19, 0.44 * luma(original, p)), 0, 1));
  }));
}

function estimateBoundary(original, paint) {
  const boundary = Buffer.alloc(paint.length);
  for (let y = 0; y < height; ++y) {
    for (let x = 0; x < width; ++x) {
      const i = y * width + x;
      if (paint[i] > 0) {
        boundary[i] = 255;
        continue;
      }
      const seen = (dx, dy, reach) => {
        for (let d = 1; d <= reach; ++d) {
          const sx = x + d * dx, sy = y + d * dy;
          if (sx < 0 || sx >= width || sy < 0 || sy >= height) break;
          if (paint[sy * width + sx] >= 55) return true;
        }
        return false;
      };
      const across = seen(-1, 0, 9) && seen(1, 0, 9);
      const vertical = seen(0, -1, 8) && seen(0, 1, 8);
      const p = i * 3;
      const skin = original[p] - original[p + 2] > 27 && luma(original, p) > 40;
      if (across || (vertical && skin)) boundary[i] = 255;
      else if (skin && [[-1, 0], [1, 0], [0, -1], [0, 1]].some(([dx, dy]) => seen(dx, dy, 1))) boundary[i] = 144;
    }
  }
  return boundary;
}

function readGuides(file) {
  if (!file) return { masks: new Map(), legacy: false };
  const guide = JSON.parse(fs.readFileSync(file, 'utf8'));
  const legacy = guide.format === 'ja-camo-mask-v1';
  assert((legacy || guide.format === 'ja-camo-boundary-v2') && guide.width === width && guide.height === height &&
    Array.isArray(guide.portraits), 'Unexpected camo mask guide format');
  const masks = new Map();
  for (const { name, pixels } of guide.portraits) {
    assert(typeof name === 'string' && !masks.has(name) && typeof pixels === 'string', 'Invalid mask entry');
    const decoded = Buffer.from(pixels, 'base64');
    assert(decoded.length === width * height, `${name}: wrong mask size`);
    masks.set(name, decoded);
  }
  return { masks, legacy };
}

function boundaryFromLegacy(estimate, oldPaint, guide) {
  return Buffer.from(estimate.map((value, i) => oldPaint[i] === guide[i] ? value : guide[i]));
}

function applyBoundary(clean, draft, boundary) {
  const result = Buffer.from(draft);
  for (let i = 0; i < boundary.length; ++i) {
    if (boundary[i] === 255) continue;
    const p = i * 3;
    const weight = boundary[i] / 255;
    for (let c = 0; c < 3; ++c) {
      result[p + c] = Math.round(clean[p + c] + (draft[p + c] - clean[p + c]) * weight);
    }
  }
  return result;
}

function writePage(output, template, cards) {
  const src = fs.readFileSync(path.join(__dirname, template), 'utf8');
  fs.mkdirSync(path.dirname(output), { recursive: true });
  fs.writeFileSync(output, src.replace('/* PORTRAITS */ []', () => JSON.stringify(cards).replaceAll('<', '\\u003c')));
}

function build(original, output, review, editor, guide) {
  assert.notEqual(path.resolve(output), path.resolve(baseFolder), 'Choose a separate output folder');
  const stock = archive(fs.readFileSync(original));
  const names = fs.readdirSync(baseFolder).filter(name => name.endsWith('.png')).sort();
  assert(names.length, 'No camo base PNGs found');
  const { masks, legacy } = readGuides(guide);
  for (const name of masks.keys()) assert(names.includes(name), `No base portrait for guide ${name}`);
  fs.mkdirSync(output, { recursive: true });
  let checked = 0, untouched = 0;
  const cards = [];
  const editable = [];
  for (const name of names) {
    const authored = readPng(path.join(baseFolder, name), width, height);
    const sheet = originalSheet(name, stock);
    const { clean, registered, regions, protectedPixels, untouched: unchanged } = register(sheet, authored);
    assert(protectedPixels > 0, `${name}: no painted facial features were checked`);
    checked += protectedPixels;
    untouched += unchanged;
    const freshPaint = remake(name, clean, regions);
    let result = freshPaint?.face ?? registered;
    if (acceptedEdits.has(name)) {
      const selected = editedFeatures.get(name);
      result = selected ? register(sheet, authored, selected).registered : authored;
      // The manual fixes at the bottom of the crop take precedence over the feathered region.
      if (selected) authored.copy(result, positions(0, height - 1), positions(0, height - 1));
    }
    if (name === '47-Static.png' || name === 'dg-malice.png') limitHighlights(clean, authored, result, name);
    if (name === '47-Static.png') recoverSkinThroughBottom(clean, result);
    const oldPaint = editor || masks.has(name) ? (freshPaint?.weights ?? estimateMask(clean, result)) : null;
    const estimate = oldPaint ? (freshPaint?.skinWeights ?? estimateBoundary(clean, oldPaint)) : null;
    const saved = masks.get(name);
    const guideMask = saved && legacy ? boundaryFromLegacy(estimate, oldPaint, saved) : saved;
    if (guideMask) result = freshPaint ? remake(name, clean, regions, guideMask).face : applyBoundary(clean, result, guideMask);
    const after = png(result);
    fs.writeFileSync(path.join(output, name), after);
    if (review || editor) {
      const url = bytes => `data:image/png;base64,${bytes.toString('base64')}`;
      const stem = path.basename(name, '.png');
      const group = stem.startsWith('custom-') ? 'Custom' : stem.startsWith('dg-') ? 'Deadly Games' : 'Base game';
      const title = label(stem), native = url(png(clean)), camo = url(after);
      if (review) cards.push({ label: title, group, images: [native, url(png(authored)), camo],
        mask: freshPaint && !guideMask ? url(png(freshPaint.mask)) : undefined });
      if (editor) editable.push({ name, label: title, group, original: native, camo, mask: estimate.toString('base64'),
        oldPaint: oldPaint.toString('base64'), guide: guideMask?.toString('base64') });
    }
  }
  if (review) writePage(review, 'camo-base-review.template.html', cards);
  if (editor) writePage(editor, 'camo-mask-editor.template.html', editable);
  console.log(`${names.length} neutral portraits, ${checked} registered feature pixels, ${untouched} originally unpainted pixels kept`);
}

module.exports = { register, applyBoundary };

if (require.main === module) {
  const [, , original, output = path.join(repo, 'source/resources/camo-registered'), review, editor, guide] = process.argv;
  assert(original, 'Usage: node editor/tools/register-camo-bases.cjs <original MAIN.DAT> [output folder] [review.html] [editor.html] [guide.json]');
  build(original, output, review, editor, guide);
}
