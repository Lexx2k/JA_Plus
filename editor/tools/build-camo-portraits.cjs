'use strict';

// Usage: node editor/tools/build-camo-portraits.cjs <original MAIN.DAT> [output data folder] [preview.html] [guide.json]
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { inflateSync } = require('node:zlib');
const { archive, pcx, pngSignature, rgbPng } = require('./asset-format.cjs');

const contours = require('./camo-mouth-contours.json');
const { createHash } = require('node:crypto');
const { pigmentField, shade } = require('./camo-pigment.cjs');
const repo = path.resolve(__dirname, '../..');
const edits = path.join(repo, 'source/resources/camo');
const gameData = path.join(repo, 'game/data');
const sheetWidth = 148, sheetHeight = 69;
const faceWidth = 56, faceHeight = 50;
const strips = [
  { name: 'eyes', sheetX: 56, height: 23, faceY: 5 },
  { name: 'mouth', sheetX: 102, height: 20, faceY: 30 },
];
// Boss's cigarette is drawn into each original speaking strip. Preserve the paper and ember
// at the coordinates of each pose, including the two poses where the cigarette hangs lower.
const bossCigarette = [
  [[29, 41], [29, 42], [29, 43], [30, 43], [29, 44], [30, 44], [30, 45], [31, 45]],
  [[29, 42], [29, 43], [29, 44], [29, 45], [29, 46]],
  [[29, 43], [29, 44], [29, 45], [29, 46], [30, 47], [30, 48]],
];

function paeth(left, above, diagonal) {
  const predicted = left + above - diagonal;
  const a = Math.abs(predicted - left), b = Math.abs(predicted - above), c = Math.abs(predicted - diagonal);
  if (a <= b && a <= c) return left;
  return b <= c ? above : diagonal;
}

// The game's sheets use RGB, RGBA or indexed pixels. Keep their unpremultiplied RGB values,
// as the detailed portrait renderer does, regardless of the alpha channel.
function readPng(file, width, height) {
  const png = fs.readFileSync(file);
  assert(png.subarray(0, 8).equals(pngSignature), file);
  assert.equal(png.readUInt32BE(16), width, file);
  assert.equal(png.readUInt32BE(20), height, file);
  assert.equal(png[24], 8, `Expected 8-bit channels in ${file}`);
  assert.equal(png[28], 0, `Expected a non-interlaced PNG in ${file}`);
  const channels = { 2: 3, 3: 1, 6: 4 }[png[25]];
  assert(channels, `Unsupported PNG colour type in ${file}`);
  const chunks = [];
  let palette;
  for (let at = 8; at + 12 <= png.length;) {
    const bytes = png.readUInt32BE(at);
    const type = png.toString('ascii', at + 4, at + 8);
    const data = png.subarray(at + 8, at + 8 + bytes);
    if (type === 'IDAT') chunks.push(data);
    if (type === 'PLTE') palette = data;
    if (type === 'IEND') break;
    at += 12 + bytes;
  }
  const raw = inflateSync(Buffer.concat(chunks));
  const stride = width * channels;
  assert.equal(raw.length, (stride + 1) * height, file);
  const rgb = Buffer.alloc(width * height * 3);
  let previous = Buffer.alloc(stride), row = Buffer.alloc(stride);
  const filters = [() => 0, left => left, (_, above) => above,
    (left, above) => (left + above) >> 1, paeth];
  for (let y = 0; y < height; ++y) {
    const start = y * (stride + 1);
    const filter = filters[raw[start]];
    assert(filter, `Unknown PNG filter in ${file}`);
    for (let x = 0; x < stride; ++x) {
      const left = x >= channels ? row[x - channels] : 0;
      const diagonal = x >= channels ? previous[x - channels] : 0;
      row[x] = raw[start + 1 + x] + filter(left, previous[x], diagonal);
    }
    for (let x = 0; x < width; ++x) {
      const source = palette ? 3 * row[x] : channels * x;
      (palette || row).copy(rgb, 3 * (y * width + x), source, source + 3);
    }
    [row, previous] = [previous, row];
  }
  return rgb;
}

function customPortraitName(id) {
  const folder = path.join(gameData, 'portraits/custom');
  const matches = [id, 'm_' + id, 'w_' + id].map(stem => stem + '.png')
    .filter(name => fs.existsSync(path.join(folder, name)));
  assert.equal(matches.length, 1, 'Expected one custom portrait for ' + id);
  return matches[0];
}

function originalSheet(name, stock) {
  const custom = /^custom-(\d+)\.png$/.exec(name);
  if (custom) return readPng(path.join(gameData, 'portraits/custom', customPortraitName(custom[1])), sheetWidth, sheetHeight);
  const pack = /^(?:dg|merc)-([a-z0-9-]+)\.png$/.exec(name);
  if (pack) return readPng(path.join(gameData, 'mercs', pack[1], 'portrait.png'), sheetWidth, sheetHeight);
  const base = /^(\d+)-.+\.png$/.exec(name);
  assert(base, `Unknown camo portrait filename ${name}`);
  const entry = stock.get(String(Number(base[1])));
  assert(entry, `No original detail portrait for ${name}`);
  const { w, h, px, pal } = pcx(entry);
  assert(w === sheetWidth && h === sheetHeight, `Unexpected original portrait size for ${name}`);
  const rgb = Buffer.alloc(w * h * 3);
  for (let i = 0; i < px.length; ++i) pal.copy(rgb, 3 * i, 3 * px[i], 3 * (px[i] + 1));
  return rgb;
}

function samePixel(a, i, b, j) {
  return a[i] === b[j] && a[i + 1] === b[j + 1] && a[i + 2] === b[j + 2];
}

const clamp = (value, limit) => Math.max(0, Math.min(value, limit));
const faceAt = (x, y) => y * faceWidth + x;

function colourDistance(a, ai, b, bi) {
  return Math.abs(a[ai] - b[bi]) + 2 * Math.abs(a[ai + 1] - b[bi + 1]) + Math.abs(a[ai + 2] - b[bi + 2]);
}

function patchCost(neutral, pose, x, y, dx, dy) {
  let cost = 0;
  for (let py = -2; py <= 2; ++py) {
    const target = 3 * faceAt(x, y + py);
    const origin = 3 * faceAt(x + dx, y + py + dy);
    for (let px = -2; px <= 2; ++px) {
      const weight = 4 - Math.abs(px) - Math.abs(py);
      const error = colourDistance(pose, target + 3 * px, neutral, origin + 3 * px);
      cost += weight * Math.min(110, error);
    }
  }
  return cost;
}

// Backward motion maps a point in the speaking or blinking pose to its closest neutral
// feature. Matching neighbourhoods discourages a dark lip or lid from matching a single
// unrelated dark pixel. Where no match improves on the original position, leave paint there.
function fitMotion(neutral, pose, top, height) {
  const size = faceWidth * faceHeight;
  const dx = new Float32Array(size), dy = new Float32Array(size), confidence = new Float32Array(size);
  for (let y = top; y < top + height; ++y) {
    for (let x = 5; x < 51; ++x) {
      const p = faceAt(x, y);
      if (y < 2 || y >= faceHeight - 2) continue;
      const zero = patchCost(neutral, pose, x, y, 0, 0);
      if (!zero) continue;
      let best = zero;
      for (let sy = Math.max(-6, 2 - y); sy <= Math.min(6, faceHeight - 3 - y); ++sy) {
        for (let sx = -3; sx <= 3; ++sx) {
          if (!sx && !sy) continue;
          const cost = patchCost(neutral, pose, x, y, sx, sy) + 52 * (Math.abs(sx) + Math.abs(sy));
          if (cost >= best) continue;
          best = cost;
          dx[p] = sx;
          dy[p] = sy;
        }
      }
      confidence[p] = clamp((zero - best) / Math.max(170, .52 * zero), 1);
    }
  }
  return { dx, dy, confidence };
}

// Many of the hand-drawn poses translate a small native patch exactly, even
// when the surrounding cheek stretches. Use that correspondence before smoothing.
function exactMotion(neutral,pose,x,y) {
  let match=null;
  for(let dy=-4;dy<=4;dy++) {
    if(y+dy<1 || y+dy>=faceHeight-1) continue;
    for(let dx=-3;dx<=3;dx++) {
      const centre=faceAt(x,y)*3, offset=(dy*faceWidth+dx)*3;
      if (!samePixel(pose,centre,neutral,centre+offset)) continue;
      let equal=true;
      for(let v=-1;v<=1 && equal;v++) for(let u=-1;u<=1 && equal;u++) {
        const i=centre+(v*faceWidth+u)*3;
        equal=samePixel(pose,i,neutral,i+offset);
      }
      if(equal) {
        if(match) return null;
        match=[dx,dy];
      }
    }
  }
  return match;
}
function localMotion(flow, x, y, top, height) {
  const center=faceAt(x,y);
  if (flow.confidence[center]>.82) return [flow.dx[center],flow.dy[center]];
  let totalX = 0, totalY = 0, weight = 0;
  for (let sy = Math.max(top, y - 2); sy < Math.min(top + height, y + 3); ++sy) {
    for (let sx = Math.max(5, x - 2); sx < Math.min(51, x + 3); ++sx) {
      const p = faceAt(sx, sy);
      const spatial = 1 / (1 + Math.abs(sx - x) + Math.abs(sy - y));
      const match = spatial * flow.confidence[p];
      totalX += match * flow.dx[p];
      totalY += match * flow.dy[p];
      weight += spatial * (0.12 + 0.88 * flow.confidence[p]);
    }
  }
  return [totalX / weight, totalY / weight];
}

function sampleColour(field, x, y, channel) {
  const left = Math.floor(x), top = Math.floor(y);
  const a = x - left, b = y - top;
  const tl = field[faceAt(left, top) * 3 + channel];
  const tr = field[faceAt(left + 1, top) * 3 + channel];
  const bl = field[faceAt(left, Math.min(top + 1, faceHeight - 1)) * 3 + channel];
  const br = field[faceAt(left + 1, Math.min(top + 1, faceHeight - 1)) * 3 + channel];
  return (tl * (1 - a) + tr * a) * (1 - b) + (bl * (1 - a) + br * a) * b;
}

// Scanline contours were traced separately on the neutral and three native
// speaking poses. A closed lip seam can have no exposed oral material.
function mouthInterior(pose, runs) {
  const inside = new Uint8Array(faceWidth * faceHeight);
  for (const [y, left, right] of runs) {
    for (let x=left; x<=right; x++) inside[faceAt(x,y)] = 1;
  }
  // Recover antialiased tooth edges immediately adjacent to the trace. Match
  // the local tooth colour, since neighbouring cheek highlights may also be pale.
  const traced = inside.slice();
  for (const [y,left,right] of runs) {
    for (let x=left; x<=right; x++) {
      const p=faceAt(x,y), i=3*p;
      if (pose[i+1]<83 || pose[i]-pose[i+2]>52) continue;
      for (const q of [p-1,p+1,p-faceWidth,p+faceWidth]) {
        if (traced[q] || Math.abs(pose[3*q]-pose[i])>12 ||
          Math.abs(pose[3*q+1]-pose[i+1])>12 || Math.abs(pose[3*q+2]-pose[i+2])>12) continue;
        inside[q]=1;
      }
    }
  }
  return inside;
}
// A lip pixel can become a tooth or the mouth cavity on the next pose.
// Preserve the pigment hue but keep the native shading close to that edge.
function lipLighting(interiors) {
  const weights=new Float32Array(faceWidth*faceHeight);
  for(const mask of interiors) for(let p=0;p<mask.length;p++) {
    if(!mask[p]) continue;
    const px=p%faceWidth, py=Math.floor(p/faceWidth);
    for(let y=Math.max(0,py-3);y<=Math.min(faceHeight-1,py+3);y++)
      for(let x=Math.max(0,px-3);x<=Math.min(faceWidth-1,px+3);x++) {
        const q=faceAt(x,y);
        weights[q]=Math.max(weights[q],Math.max(0,1-Math.hypot(px-x,py-y)/3));
      }
  }
  return weights;
}

function retainLipLight(sheet,dst,pose,src,weight) {
  if(!weight) return;
  const light=(rgb,i)=>.299*rgb[i]+.587*rgb[i+1]+.114*rgb[i+2];
  const painted=light(sheet,dst);
  const delta=(light(pose,src)-painted-6)*weight;
  if(delta<=0) return;
  for(let c=0;c<3;c++) sheet[dst+c]=Math.min(255,Math.round(sheet[dst+c]+delta));
}
function paintSheet(clean, boundary, name, totals) {
  const palette = pigmentField(name, boundary);
  const { field } = palette;
  const neutral = Buffer.alloc(faceWidth * faceHeight * 3);
  const sheet = Buffer.from(clean);
  for (let y = 0; y < faceHeight; y++) {
    const row = y * sheetWidth * 3;
    clean.copy(neutral, y * faceWidth * 3, row, row + faceWidth * 3);
  }
  const trace = contours[name];
  assert(trace && trace.hash === createHash('sha256').update(clean).digest('hex'),
    name + ': mouth contour requires verification against the original sheet');
  const mouths = [neutral];
  for (let frame=0; frame<3; frame++) {
    const pose=Buffer.from(neutral);
    for(let y=0;y<20;y++) {
      const row=3*((frame*20+y)*sheetWidth+102);
      clean.copy(pose,3*faceAt(5,y+30),row,row+46*3);
    }
    mouths.push(pose);
  }
  const interiors=mouths.map((pose,i)=>mouthInterior(pose,trace.poses[i]));
  // If two native frames reuse exactly the same 3x3 patch, that patch has
  // the same material. Reconcile one-pixel tracing discrepancies there.
  for(let a=0;a<4;a++) for(let b=a+1;b<4;b++) {
    for(let y=30;y<49;y++) for(let x=5;x<51;x++) {
      const p=faceAt(x,y);
      if(interiors[a][p]===interiors[b][p]) continue;
      let equal=true;
      for(let v=-1;v<=1 && equal;v++) for(let u=-1;u<=1 && equal;u++) {
        const i=3*faceAt(x+u,y+v);
        equal=samePixel(mouths[a],i,mouths[b],i);
      }
      if(equal) interiors[a][p]=interiors[b][p]=1;
    }
  }
  const neutralInterior=interiors[0];
  // The native highlights on #211 already define the lips in all four poses.
  const lipLight=name==='custom-211.png' ? null : lipLighting(interiors);
  for (let y = 0; y < faceHeight; y++) {
    const row = y*sheetWidth*3;
    for (let x = 0; x < faceWidth; x++) {
      const i = faceAt(x, y) * 3;
      if (!neutralInterior[i/3]) shade(sheet, row+3*x, neutral, i, field[i], field[i+1], palette,y>=30);
      if(lipLight) retainLipLight(sheet,row+3*x,neutral,i,lipLight[i/3]);
    }
  }
  for (const strip of strips) {
    for (let frame = 0; frame < 3; frame++) {
      const pose = Buffer.from(neutral);
      const sheetAt = (x,y) => 3*((frame*strip.height+y)*sheetWidth+strip.sheetX+x);
      const changed = new Uint8Array(faceWidth*faceHeight);
      for (let y=0; y<strip.height; y++) {
        const first = faceAt(5,strip.faceY+y);
        clean.copy(pose, 3*first, sheetAt(0,y), sheetAt(46,y));
        for (let p=first; p<first+46; p++) changed[p]=Number(!samePixel(pose,3*p,neutral,3*p));
      }
      const mouth=strip.name==='mouth';
      const interior=mouth ? interiors[frame+1] : null;
      const flow = fitMotion(neutral,pose,strip.faceY,strip.height);
      for (let y=0; y<strip.height; y++) {
        for (let x=0; x<46; x++) {
          const fx=x+5, fy=y+strip.faceY, p=faceAt(fx,fy), i=p*3, dst=sheetAt(x,y);
          const exact=fy>0 && fy<faceHeight-1 && (changed[p] || flow.confidence[p]>.1)
            ? exactMotion(neutral,pose,fx,fy) : null;
          const [dx,dy]=exact || localMotion(flow,fx,fy,strip.faceY,strip.height);
          const cigarette=mouth && name==='03-Boss.png' &&
            bossCigarette[frame].some(([cx,cy]) => fx===cx && fy===cy);
          if (cigarette || interior?.[p]) {
            pose.copy(sheet,dst,i,i+3);
            continue;
          }
          if (!(mouth && neutralInterior[p]) && !changed[p] && (flow.confidence[p]<.5 || Math.hypot(dx,dy)<.6)) {
            const src=3*(fy*sheetWidth+fx);
            sheet.copy(sheet,dst,src,src+3);
            totals.stationary++;
            continue;
          }
          const sx=clamp(fx+dx,faceWidth-2), sy=clamp(fy+dy,faceHeight-1);
          // Keep the user's exclusions, including eyes, at the destination as well.
          let olive=sampleColour(field,sx,sy,0), brown=sampleColour(field,sx,sy,1);
          const limit=Math.min(1,(boundary[p]/255)/Math.max(.0001,olive+brown));

          shade(sheet,dst,pose,i,olive*limit,brown*limit,palette,mouth);
          if (lipLight && !cigarette) retainLipLight(sheet,dst,pose,i,lipLight[p]);
          if (exact && boundary[p]>0 && boundary[p]>=boundary[faceAt(fx+dx,fy+dy)] &&
              !(mouth && neutralInterior[faceAt(fx+dx,fy+dy)])) {
            const from=3*((fy+dy)*sheetWidth+fx+dx);
            sheet.copy(sheet,dst,from,from+3);
          }
          // At a moving paint edge retain the changed pose's anatomy and hue, but
          // bound extra flashes relative to the brightness change of the native pose.
          const src=3*(fy*sheetWidth+fx);
          const light=(rgb,pos)=>.299*rgb[pos]+.587*rgb[pos+1]+.114*rgb[pos+2];
          const targetLight=light(sheet,dst);
          const nativeLight=light(pose,i);
          const allowed=light(sheet,src)+Math.max(0,nativeLight-light(neutral,i))+9;
          const protectedMaterial=mouth && nativeLight>85 && pose[i]-pose[i+2]<47;
          if (!cigarette && !protectedMaterial && boundary[p] && targetLight>allowed) {
            const scale=allowed/targetLight;
            for (let c=0;c<3;c++) sheet[dst+c]=Math.round(sheet[dst+c]*scale);
          }
          if (Math.hypot(dx,dy)>.65) totals.transported++;
        }
      }
      totals.strips++;
      if (changed.some(Boolean)) totals.moving++;
    }
  }
  return sheet;
}
function previewPortrait(name, clean, camo) {
  const png = rgb => rgb && `data:image/png;base64,${rgbPng({ w: sheetWidth, h: sheetHeight, rgb }).toString('base64')}`;
  const category = /^(?:custom|merc)-/.test(name) ? 'Custom' : name.startsWith('dg-') ? 'Deadly Games' : 'Base game';
  const label = name.startsWith('merc-') ? name[5].toUpperCase() + name.slice(6) :
    name.startsWith('custom-') ? `Custom #${name.slice(7)}` : category === 'Deadly Games' ?
    name[3].toUpperCase() + name.slice(4) : name.replace('-', ' · ');
  return { label, category, normal: png(clean), camo: png(camo) };
}

function build(original, output, preview, guideFile = path.join(edits, 'camo-mask-guide.json')) {
  const stock = archive(fs.readFileSync(original));
  const guide = JSON.parse(fs.readFileSync(guideFile, 'utf8'));
  assert(guide.format==='ja-camo-boundary-v2' && guide.width===faceWidth && guide.height===faceHeight);
  const masks=new Map(guide.portraits.map(({name,pixels})=>[name,Buffer.from(pixels,'base64')]));
  assert.equal(masks.size,guide.portraits.length);
  const names = [...masks.keys()].sort();
  assert(names.length > 0, 'No camo portraits found');
  const totals = { strips: 0, moving: 0, stationary: 0, transported: 0 };
  const files = [];
  const previews = [];
  const stockSlots = new Set();
  for (const name of names) {
    const clean = originalSheet(name, stock);
    const mask = masks.get(name); assert.equal(mask?.length, faceWidth*faceHeight, name);
    let hash = 2166136261;
    for (let i = 0; i < clean.length; i += 3) hash = Math.imul(hash ^ clean.readUIntBE(i, 3), 16777619) >>> 0;
    const suffix = `-${hash.toString(16).padStart(8, '0')}.png`;
    const stem = path.basename(name, '.png');
    let filename = path.join('portraits/camo', stem + suffix);
    if (stem.startsWith('custom-')) filename = path.join('portraits/custom', customPortraitName(stem.slice(7)).replace(/\.png$/, '-camo.png'));
    if (/^(?:dg|merc)-/.test(stem)) filename = path.join('mercs', stem.slice(stem.indexOf('-') + 1), 'portrait-camo' + suffix);
    const rgb = paintSheet(clean, mask, name, totals);
    files.push({ filename: path.join(output, filename), png: rgbPng({ w: sheetWidth, h: sheetHeight, rgb }) });
    if (preview) previews.push(previewPortrait(stem, clean, rgb));
    if (/^\d+-/.test(stem)) stockSlots.add(Number(stem.split('-')[0]));
  }
  for (const { filename, png } of files) {
    fs.mkdirSync(path.dirname(filename), { recursive: true });
    fs.writeFileSync(filename, png);
  }
  if (preview) {
    for (let id = 0; id <= 66; ++id) {
      if (stockSlots.has(id)) continue;
      const name = `${String(id).padStart(2, '0')}-Portrait`;
      previews.push(previewPortrait(name, originalSheet(`${name}.png`, stock), null));
    }
    const categories = ['Base game', 'Deadly Games', 'Custom'];
    previews.sort((a, b) => categories.indexOf(a.category) - categories.indexOf(b.category) || a.label.localeCompare(b.label));
    const template = fs.readFileSync(path.join(__dirname, 'camo-preview.template.html'), 'utf8');
    fs.mkdirSync(path.dirname(preview), { recursive: true });
    fs.writeFileSync(preview, template.replace('/* PORTRAITS */ []', () => JSON.stringify(previews).replaceAll('<', '\\u003c')));
    console.log(`Preview written with ${previews.length} portraits to ${preview}`);
  }
  console.log(`${names.length} edited faces, ${totals.strips} strips (${totals.moving} moving), ${totals.stationary} fixed pixels preserved, ${totals.transported} motion samples above 0.65 px`);
}

module.exports = { readPng, originalSheet, mouthInterior };

if (require.main === module) {
  const [, , original, output = gameData, preview, guideFile] = process.argv;
  assert(original, 'Usage: node editor/tools/build-camo-portraits.cjs <original MAIN.DAT> [output data folder] [preview.html] [guide.json]');
  build(original, output, preview, guideFile);
}
