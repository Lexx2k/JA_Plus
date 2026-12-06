'use strict';

const {createHash} = require('node:crypto');
const {layouts,portraitBrushes}=require('./camo-portrait-brushes.cjs');
const {patches,patchPigment}=require('./camo-patch-pigment.cjs');
const {studies,studyPigment,washes,washPigment}=require('./camo-colour-studies.cjs');
const W = 56, H = 50;
const unit = v => Math.max(0, Math.min(1, v));
function smooth(v) {
  const t = unit(v);
  return t * t * (3 - 2 * t);
}

// Work in head-relative coordinates. The row outline describes the turn at the
// temples and jaw even on portraits that are cropped or posed off centre.
function pigmentField(name, boundary) {
  const stem=name.slice(0,-4);
  if(washes[stem]) return washPigment(stem,boundary);
  if(studies[stem]) return studyPigment(stem,boundary);
  if(patches[stem]) return patchPigment(stem,boundary);
  let state = createHash('sha256').update(name).digest().readUInt32LE();
  const random = () => (state = (Math.imul(state, 1664525) + 1013904223) >>> 0) / 4294967296;
  const range = (a,b) => a + random() * (b-a);
  const rows = Array.from({length:H}, (_,y) => {
    let l=W, r=-1;
    for (let x=0;x<W;x++) if (boundary[y*W+x]>48) { l=Math.min(l,x); r=x; }
    return r-l>6 ? [(l+r)/2,(r-l)/2] : null;
  });
  // Overlapping, tapered daubs follow the cheek and forehead. Treat each side
  // separately so a single gesture does not run straight across the nose.
  const strokes = [];
  const lean = range(-.85,.85);
  for (const side of [-1,1]) {
    const start = range(-4,5);
    for (let y=start; y<57; y+=range(9,15)) {
      const angle = lean + side*range(-.80,.85) + range(-.50,.50);
      strokes.push({x:side*range(7,19), y, cos:Math.cos(angle), sin:Math.sin(angle),
        length:range(10,23), width:range(4.5,8), curve:range(-5,5),
        phase:range(0,6.28), strength:range(.74,.97), olive:random()<.63});
    }
  }
  const green = [range(.78,.89),range(.80,.88),range(.40,.52)];
  const earth = [range(.69,.84),range(.48,.64),range(.34,.48)];
  const layout=layouts[name.slice(0,-4)];
  const brushes=layout && portraitBrushes(name.slice(0,-4),layout,random);
  // Field channels store pigment fractions, never pixels from the face.
  const field = new Float32Array(W*H*3);
  for (let y=0;y<H;y++) {
    const near=rows.slice(Math.max(0,y-4),y+5).filter(Boolean);
    const centre=near.length ? near.reduce((s,r)=>s+r[0],0)/near.length : 27.5;
    const radius=near.length ? Math.max(13,near.reduce((s,r)=>s+r[1],0)/near.length) : 24;
    for (let x=0;x<W;x++) {
      const p=y*W+x, edge=(x-centre)/radius;
      const u=(x-centre)*(1+.22*edge*edge);
      const v=y+2.7*edge*edge-2.2*Math.exp(-((y-28)**2)/50-u*u/36);
      if(brushes) {
        const [olive,brown]=brushes.pigment(u,v,x,y);
        field[p*3]=olive*boundary[p]/255;
        field[p*3+1]=brown*boundary[p]/255;
        continue;
      }
      let olive=0, brown=0;
      for (const s of strokes) {
        const dx=u-s.x, dy=v-s.y;
        const along=(dx*s.cos+dy*s.sin)/s.length;
        const across=(-dx*s.sin+dy*s.cos-s.curve*along*along)/s.width;
        const edgeNoise=.11*Math.sin(.28*u+.17*v+s.phase)+.07*Math.sin(.41*v-.12*u+s.phase);
        const dist=Math.hypot(along,across)+edgeNoise;
        const pressure=.93+.07*Math.sin(u*.32+v*.19+s.phase);
        const alpha=pressure*s.strength*smooth((1.18-dist)/.46);
        olive=olive*(1-alpha)+(s.olive?alpha:0);
        brown=brown*(1-alpha)+(s.olive?0:alpha);
      }
      field[p*3]=olive*boundary[p]/255;
      field[p*3+1]=brown*boundary[p]/255;
    }
  }
  return {field,green:brushes?.green ?? green,earth:brushes?.earth ?? earth};
}

// Every expression supplies its own RGB and shading. Only the pigment fractions
// are transported; resampling anatomy would introduce doubled lips and eyelids.
function shade(out, dst, pose, at, olive, brown, palette, mouth) {
  const r=pose[at], g=pose[at+1], b=pose[at+2];
  const light=.299*r+.587*g+.114*b;
  const preserve=mouth ? smooth((light-66)/48)*smooth((59-(r-b))/25) : 0;
  let paleProtection=preserve;
  if(palette.paintBeard && mouth) {
    // The white beard caught the legacy tooth highlight filter. The speaking
    // poses already have separately traced openings that preserve actual teeth.
    const x=(at/3)%W, y=Math.floor(at/(3*W));
    const beard=smooth((1.4-Math.hypot((x-29)/13,(y-41)/8))/.75);
    paleProtection*=1-.88*beard;
  }
  olive*=1-paleProtection; brown*=1-paleProtection;
  for(let c=0;c<3;c++)
    out[dst+c]=Math.round(pose[at+c]*(1-olive-brown)+light*(olive*palette.green[c]+brown*palette.earth[c]));
}
module.exports={pigmentField,shade};
