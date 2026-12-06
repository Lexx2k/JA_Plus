'use strict';

const olive = [93, 94, 47, 0.66];
const bark = [111, 71, 45, 0.64];
const earth = [115, 93, 54, 0.74];
const moss = [73, 83, 43, 0.57];
const styles = new Map([
  ['18-Ivan.png', {
    outline: [[9,14],[18,14],[24,13],[37,13],[46,12],[48,19],[47,34],[42,43],[37,48],[35,52],[22,52],[16,47],[10,39],[8,28]],
    ground: earth, strokes: [
      [olive,8,[[10,18],[16,26],[23,31],[29,34]]], [bark,7,[[47,18],[35,23],[33,27],[24,31]]],
      [moss,7,[[43,32],[39,41],[34,49],[29,54]]], [bark,5,[[10,39],[16,45],[20,52]]],
    ],
  }],
  ['21-Pops.png', {
    outline: [[13,-3],[38,-3],[44,7],[45,14],[49,16],[53,15],[54,25],[51,32],[47,33],[43,42],[39,49],[36,54],[19,54],[14,47],[10,39],[6,33],[2,34],[0,26],[0,19],[8,16],[10,9]],
    ground: earth, strokes: [
      [olive,8,[[15,-2],[18,7],[25,12],[34,15]]], [bark,6,[[48,15],[41,19],[32,20],[23,25]]],
      [moss,8,[[9,22],[13,28],[20,35],[27,38]]], [olive,7,[[48,30],[38,35],[35,43],[35,52]]],
      [bark,5,[[15,45],[21,50],[28,52]]],
    ],
  }],
  ['24-Fidel.png', {
    outline: [[6,17],[8,8],[13,3],[21,1],[29,2],[36,5],[43,10],[49,16],[49,26],[47,35],[43,42],[41,48],[38,52],[14,52],[11,45],[7,38],[4,29]],
    ground: bark, strokes: [
      [olive,9,[[10,9],[20,10],[27,14],[32,20]]], [earth,6,[[8,28],[17,24],[23,23]]],
      [moss,8,[[47,18],[40,24],[35,28],[32,34]]], [olive,8,[[9,38],[17,41],[22,52]]],
      [earth,6,[[46,36],[40,42],[34,50]]],
    ],
  }],
  ['28-Raffi.png', {
    outline: [[10,16],[12,10],[16,7],[20,5],[31,5],[39,6],[43,11],[46,19],[47,25],[50,27],[50,32],[47,36],[43,40],[42,44],[39,49],[39,52],[16,52],[14,47],[12,43],[8,37],[5,36],[4,32],[6,27],[9,24]],
    hairline: [[11,15],[13,10],[17,8],[19,6],[34,6],[38,7],[42,9],[45,14]],
    ground: earth, strokes: [
      [olive,6,[[16,7],[22,9],[29,8],[35,9]]], [bark,6,[[43,15],[38,20],[36,25],[39,28]]],
      [moss,6,[[5,32],[13,28],[20,27],[24,31]]], [bark,5,[[12,37],[16,42],[23,45],[20,52]]],
      [olive,6,[[49,31],[42,35],[39,42],[34,48],[33,52]]], [bark,4,[[29,31],[33,34],[32,38]]],
    ],
  }],
  ['36-Weasel.png', {
    outline: [[-1,12],[6,12],[10,12],[15,12],[22,13],[36,14],[47,12],[55,12],[55,24],[52,31],[46,33],[44,39],[41,45],[40,53],[15,53],[13,47],[10,39],[8,34],[4,33],[1,30],[-1,22]],
    hairline: [[9,14],[10,13],[14,13],[16,14],[22,14],[25,15],[39,15],[44,15],[47,16],[49,17]],
    ground: earth, strokes: [
      [olive,7,[[2,18],[12,16],[20,17],[27,21],[25,26]]], [bark,6,[[54,18],[46,17],[40,20],[42,26]]],
      [olive,4,[[54,22],[53,25],[51,29]]],
      [moss,7,[[5,29],[10,35],[15,38],[21,43],[21,51]]], [olive,7,[[49,32],[43,36],[37,39],[33,46],[34,54]]],
      [bark,5,[[22,31],[27,34],[33,34],[40,37]]],
    ],
  }],
  ['39-Hitman.png', {
    outline: [[8,-3],[43,-3],[45,8],[47,15],[50,15],[54,13],[57,17],[56,27],[52,35],[46,37],[43,46],[42,52],[13,52],[12,47],[10,42],[7,34],[4,33],[-1,30],[-2,21],[-1,13],[5,10],[7,13]],
    ground: earth, strokes: [
      [bark,6,[[14,-2],[13,5],[20,9],[23,14],[30,17]]], [olive,8,[[38,-4],[38,4],[33,12],[29,16]]],
      [moss,7,[[1,22],[10,22],[16,26],[19,32]]], [bark,8,[[54,23],[44,24],[39,29],[35,31],[32,38]]],
      [bark,4,[[2,11],[4,16],[5,21]]],
      [olive,7,[[11,37],[16,43],[23,45],[27,51]]], [moss,6,[[50,38],[43,39],[38,45],[37,53]]],
    ],
  }],
  ['55-Scully.png', {
    outline: [[7,24],[9,17],[16,18],[21,16],[25,18],[25,23],[30,20],[33,16],[40,16],[47,18],[50,24],[52,28],[49,37],[45,41],[42,48],[40,52],[17,52],[14,47],[10,40],[7,37],[4,32]],
    ground: earth, strokes: [
      [olive,8,[[4,26],[14,25],[20,29],[26,33]]], [bark,7,[[50,27],[39,25],[34,30]]],
      [moss,7,[[50,36],[42,37],[36,43],[33,52]]], [bark,6,[[10,38],[17,42],[22,51]]],
      [olive,5,[[18,49],[25,45],[31,44]]],
    ],
  }],
]);

function smooth(a, b, x) {
  const t = Math.max(0, Math.min(1, (x - a) / (b - a)));
  return t * t * (3 - 2 * t);
}

function segmentDistance(x, y, a, b) {
  const dx = b[0] - a[0], dy = b[1] - a[1];
  const t = Math.max(0, Math.min(1, ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy)));
  return Math.hypot(x - a[0] - t * dx, y - a[1] - t * dy);
}

function outlineCoverage(x, y, outline) {
  let inside = false, edge = Infinity;
  for (let i = 0, j = outline.length - 1; i < outline.length; j = i++) {
    const a = outline[j], b = outline[i];
    if ((a[1] > y) !== (b[1] > y) && x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0]) inside = !inside;
    edge = Math.min(edge, segmentDistance(x, y, a, b));
  }
  return smooth(-0.45, 1.15, inside ? edge : -edge);
}

function skinAtHairline(x, y, edge) {
  if (!edge || x < edge[0][0] || x > edge.at(-1)[0]) return 1;
  for (let i = 1; i < edge.length; ++i) {
    const [xa, ya] = edge[i - 1], [xb, yb] = edge[i];
    if (x > xb) continue;
    return smooth(-0.2, 0.8, y - (ya + (yb - ya) * (x - xa) / (xb - xa)));
  }
  return 1;
}

function luma(r, g, b) {
  return (77 * r + 150 * g + 29 * b) / 256;
}

function skinChroma(original, name, x, y, chroma) {
  const normal = smooth(16, 43, chroma);
  if (!['55-Scully.png', '28-Raffi.png'].includes(name) || x < 10 || x > 46 || y < 25 || y > 42) return normal;
  // The face is dithered with near-white pixels. On the cheeks, carry the paint through
  // those pixels if the surrounding skin is painted. The hair and eye line are outside this area.
  let support = 0;
  for (const [dx, dy] of [[-1, 0], [1, 0], [0, -1], [0, 1]]) {
    const neighbor = ((y + dy) * 56 + x + dx) * 3;
    support += smooth(16, 43, original[neighbor] - original[neighbor + 2]);
  }
  return Math.max(normal, smooth(1.6, 3.5, support));
}

function remake(name, original, regions, boundary) {
  const style = styles.get(name);
  if (!style) return null;
  const face = Buffer.from(original);
  const mask = Buffer.alloc(face.length);
  const weights = Buffer.alloc(face.length / 3);
  const skinWeights = Buffer.alloc(weights.length);
  for (let y = 0; y < 50; ++y) {
    for (let x = 0; x < 56; ++x) {
      const p = (y * 56 + x) * 3;
      const r = original[p], g = original[p + 1], b = original[p + 2];
      const light = luma(r, g, b);
      const wall = name === '36-Weasel.png' && (x < 10 || x > 46) &&
        [0x984428, 0xa45438, 0xac5c40].includes(r << 16 | g << 8 | b);
      const estimate = wall ? 0 : outlineCoverage(x + 0.5, y + 0.5, style.outline) * skinAtHairline(x + 0.5, y + 0.5, style.hairline) *
        smooth(19, 63, light) * skinChroma(original, name, x, y, r - b);
      skinWeights[p / 3] = Math.round(255 * estimate);
      const allowed = boundary?.[p / 3];
      const coverage = allowed === undefined || allowed === skinWeights[p / 3] ? estimate : allowed / 255;
      mask[p] = Math.round(light * (0.25 + 0.15 * coverage));
      mask[p + 1] = Math.round(light * 0.25 + 94 * coverage);
      mask[p + 2] = Math.round(light * 0.25 + 73 * coverage);
      if (!coverage) continue;
      const pigment = [...style.ground];
      let opacity = 0;
      for (const [color, radius, points] of style.strokes) {
        let distance = Infinity;
        for (let i = 1; i < points.length; ++i) distance = Math.min(distance, segmentDistance(x, y, points[i - 1], points[i]));
        const irregular = 0.9 * Math.sin(x * 0.51 + y * 0.44) + 0.55 * Math.cos(x * 0.31 - y * 0.62);
        const amount = 0.96 * (1 - smooth(radius * 0.78 - 1.0, radius * 0.78 + 1.25, distance + irregular));
        opacity += (1 - opacity) * amount;
        for (let c = 0; c < pigment.length; ++c) pigment[c] += (color[c] - pigment[c]) * amount;
      }
      if (!opacity) continue;
      mask[p] = Math.round(mask[p] + 85 * coverage * opacity);
      weights[p / 3] = Math.round(255 * coverage * opacity);
      let feature = 0, lips = 0;
      for (const area of regions) {
        const distance = Math.hypot((x - area.x) / (area.rx + 1), (y - area.y) / (area.ry + 1));
        feature = Math.max(feature, 1 - smooth(0.65, 1.34, distance));
        if (area.name === 'mouth') lips = 1 - smooth(0.40, 0.88, distance);
      }
      const pigmentLight = luma(pigment[0], pigment[1], pigment[2]);
      const shade = pigment[3] * (1 - 0.75 * feature) + 0.69 * (0.75 * feature);
      const target = light * shade;
      for (let c = 0; c < 3; ++c) {
        const tint = (pigment[c] - pigmentLight) * light / 132 * (1 - 0.72 * lips);
        const skin = (original[p + c] - light) * (0.23 + 0.13 * lips);
        face[p + c] = Math.round(Math.max(0, Math.min(255, original[p + c] + coverage * opacity * (target + tint + skin - original[p + c]))));
      }
    }
  }
  return { face, mask, weights, skinWeights };
}

module.exports = { remake };
