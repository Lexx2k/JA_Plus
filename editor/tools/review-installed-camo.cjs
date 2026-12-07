'use strict';

// Usage: node editor/tools/review-installed-camo.cjs <original MAIN.DAT> <review.html>
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { createHash } = require('node:crypto');
const { archive, rgbPng } = require('./asset-format.cjs');
const { originalSheet, readPng } = require('./build-camo-portraits.cjs');

const repo = path.resolve(__dirname, '../..');
const data = path.join(repo, 'game/data');
const sources = path.join(repo, 'source/resources/camo');
const w = 148, h = 69;
const sha = bytes => createHash('sha256').update(bytes).digest('hex');
const url = bytes => 'data:image/png;base64,' + bytes.toString('base64');

function nativeSuffix(rgb) {
  let hash = 2166136261;
  for (let i = 0; i < rgb.length; i += 3) hash = Math.imul(hash ^ rgb.readUIntBE(i, 3), 16777619) >>> 0;
  return hash.toString(16).padStart(8, '0');
}

function readData(name, id, label, category, stock, chooseCamo) {
  const normal = originalSheet(name, stock);
  const installed = chooseCamo(nativeSuffix(normal));
  let camo = null;
  if (installed && fs.existsSync(installed)) {
    readPng(installed, w, h);
    camo = fs.readFileSync(installed);
  }
  return {
    id, label, category, normal: url(rgbPng({ w, h, rgb: normal })), camo: camo ? url(camo) : null,
    normalSha256: sha(normal), camoSha256: camo ? sha(camo) : null,
  };
}

function build(original, output, previousReview) {
  const stock = archive(fs.readFileSync(original));
  const editableNames = fs.readdirSync(sources);
  const labels = new Map(editableNames.map(name => /^(\d+)-(.+)\.png$/.exec(name)).filter(Boolean)
    .map(([, id, name]) => [Number(id), name]));
  const portraits = [];
  const stockCamo = path.join(data, 'portraits/camo');
  const stockCamoNames = fs.readdirSync(stockCamo);
  for (let number = 0; number <= 66; ++number) {
    const id = String(number).padStart(2, '0');
    const label = labels.get(number) ?? 'Portrait';
    portraits.push(readData(`${id}-${label}.png`, `base:${number}`, `${id} · ${label}`, 'Base game', stock, hash => {
      const candidates = stockCamoNames.filter(name => name.startsWith(`${id}-`) && name.endsWith(`-${hash}.png`));
      return candidates.length === 1 ? path.join(stockCamo, candidates[0]) : null;
    }));
  }

  const packs = path.join(data, 'mercs');
  for (const pack of fs.readdirSync(packs).sort()) {
    if (!fs.existsSync(path.join(packs, pack, 'portrait.png'))) continue;
    portraits.push(readData(`dg-${pack}.png`, `pack:${pack}`, pack[0].toUpperCase() + pack.slice(1), 'Deadly Games', stock,
      hash => path.join(packs, pack, `portrait-camo-${hash}.png`)));
  }

  const custom = path.join(data, 'portraits/custom');
  const customNames = fs.readdirSync(custom).filter(name => /^(?:[mw]_)?\d+\.png$/.test(name)).sort();
  for (const name of customNames) {
    const stem = path.basename(name, '.png');
    const id = stem.replace(/^[mw]_/, '');
    portraits.push(readData(`custom-${id}.png`, `custom:${id}`, `Custom #${id}`, 'Custom', stock,
      () => path.join(custom, stem + '-camo.png')));
  }

  const snapshot = sha(JSON.stringify(portraits.map(({ id, normalSha256, camoSha256 }) =>
    [id, normalSha256, camoSha256])));
  let priorKeep = [];
  if (previousReview) {
    const review = JSON.parse(fs.readFileSync(previousReview,'utf8'));
    assert.equal(review.format,'ja-camo-review-v1');
    const current = new Map(portraits.map(p => [p.id,p]));
    priorKeep = review.keep.map(({id,camoSha256}) => {
      assert(current.has(id) && current.get(id).camoSha256===camoSha256,
        'Kept portrait has changed: '+id);
      return id;
    });
    assert.equal(new Set(priorKeep).size,priorKeep.length);
  }
  const src = fs.readFileSync(path.join(__dirname, 'camo-preview.template.html'), 'utf8');
  const page = src.replace('/* REVIEW_SNAPSHOT */ null', () => JSON.stringify(snapshot))
    .replace('/* PRIOR_KEEP */ []', () => JSON.stringify(priorKeep))
    .replace('/* PORTRAITS */ []', () => JSON.stringify(portraits).replaceAll('<', '\\u003c'));
  fs.mkdirSync(path.dirname(output), { recursive: true });
  fs.writeFileSync(output, page);
  console.log(`${portraits.length} portraits, ${portraits.filter(p => p.camo).length} installed camo variants, snapshot ${snapshot}`);
}

const [, , original, output, previousReview] = process.argv;
assert(original && output, 'Usage: node editor/tools/review-installed-camo.cjs <original MAIN.DAT> <review.html>');
build(original, output, previousReview);
