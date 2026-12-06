'use strict';

const {createHash}=require('node:crypto');

// Dominant patch size in native pixels, direction in degrees, and the amount
// of exposed skin. Assign these per portrait so the silhouettes differ.
const patches={
  '06-Doc':[16,32,.26], '12-Larry':[12,-64,.27], '14-Moses':[18,-20,.30],
  '19-Bernie':[15,78,.28], '22-Kelly':[16,-45,.19], '23-Tex':[14,24,.24],
  '28-Raffi':[13,65,.24], '31-Mike':[16,-32,.04], '32-Hector':[13,-15,.23],
  '37-Leech':[15,53,.22], '38-Cliff':[17,-72,.26], '40-Lance':[13,26,.29],
  '41-Stella':[16,-22,.23], '43-Elroy':[14,75,.25], '45-Skitz':[12,-52,.21],
  '47-Static':[16,33,.25], '48-Turtle':[17,-68,.24], '55-Scully':[13,22,.20],
  '56-Carp':[18,-36,.29], 'dg-dyno':[14,-56,.28], 'dg-mouse':[15,47,.23],
  'dg-scope':[14,69,.04], 'custom-201':[15,-38,.22], 'custom-206':[13,25,.23],
  'custom-207':[17,42,.04], 'custom-208':[16,-61,.24], 'custom-209':[13,18,.26],
  'custom-211':[14,73,.21], 'custom-212':[17,-25,.24], 'custom-215':[14,-47,.22]
};

function smooth(x) {
  const t=Math.max(0,Math.min(1,x));
  return t*t*(3-2*t);
}

// Local additions in native 56x50 portrait coordinates. Each entry supplies
// centre, horizontal/vertical reach, pigment load and olive fraction.
const touchups={
  '06-Doc':[[31,41,12,10,.78,.61],[24,48,13,9,.76,.42],[38,46,8,7,.71,.36]],
  '12-Larry':[[16,7,11,13,.83,.44],[21,13,9,10,.72,.72]],
  '32-Hector':[[18,42,12,10,.86,.37],[40,41,12,10,.88,.72],[27,44,10,7,.80,.52]],
  '48-Turtle':[[17,7,12,16,.91,.49],[11,22,13,15,.84,.71],[17,34,11,10,.78,.28]],
  'custom-215':[[29,10,24,17,.74,.34],[39,24,15,19,.89,.73],[30,40,18,12,.72,.28],[8,30,9,15,.70,.58]],
  'custom-212':[[23,12,17,14,.86,.67],[27,24,20,13,.81,.38],[37,32,14,13,.78,.73],[38,44,12,10,.83,.36],[25,44,9,10,.84,.60],[23,49,9,6,.78,.38]],
  'dg-mouse':[[34,28,12,10,.78,.62],[29,40,12,8,.60,.28]],
  'custom-201':[[21,17,11,15,.72,.68],[18,33,12,15,.82,.39],[31,44,13,9,.63,.74]],
  'custom-209':[[40,23,11,15,.83,.80],[37,35,12,9,.64,.27]],
  'custom-206':[[16,7,17,10,.85,.77],[15,19,10,14,.68,.39],[35,9,15,16,.88,.39],[25,28,21,15,.80,.70],[36,42,18,12,.84,.34],[16,38,12,13,.74,.58]],
  '14-Moses':[[34,5,16,10,.90,.72],[40,20,11,14,.71,.37],[12,24,11,19,.78,.67],[35,33,13,8,.60,.72],[23,38,12,10,.91,.41],[35,41,11,10,.89,.74],[26,47,14,7,.80,.32]],
  '19-Bernie':[[18,3,14,12,.87,.45],[33,8,15,12,.89,.76],[41,19,9,13,.67,.40]],
  '23-Tex':[[33,24,8,14,.86,.54],[36,31,9,8,.82,.62],[29,30,10,7,.66,.72]]
};
function touchUp(field,name,boundary) {
  const regions=touchups[name];
  if(!regions) return;
  for(let y=0;y<50;y++)for(let x=0;x<56;x++){
    const p=y*56+x,allowed=boundary[p]/255;
    if(!allowed) continue;
    const i=p*3;
    for(const [cx,cy,rx,ry,load,olive] of regions) {
      const dx=x-cx,dy=y-cy;
      const d=Math.hypot((dx+.16*dy+1.6*Math.sin(.28*y))/rx,(dy+1.8*Math.sin(.22*x))/ry);
      const pressure=smooth((1.38-d)/.85)*load;
      const extra=Math.max(0,allowed*pressure-field[i]-field[i+1]);
      field[i]+=extra*olive;
      field[i+1]+=extra*(1-olive);
    }
    if(name==='06-Doc'){
      // One sweep bends below the temple. The second runs up from the jaw.
      const temple=(y-8)/23, jaw=(y-26)/22;
      const mark=(t,offset,radius)=>smooth((1.45-Math.abs(offset)/radius)/1.1)*
        smooth(t*5)*smooth((1-t)*5);
      const upper=mark(temple,x-(44-13*temple*temple),2.6);
      const lower=mark(jaw,x-(7+13*jaw*jaw),2.1);
      const deposit=.94*Math.max(upper,lower);
      field[i]*=1-deposit;
      field[i+1]=field[i+1]*(1-deposit)+allowed*deposit;
    }
    if(name==='14-Moses'){
      const mix=.47*smooth(1-Math.hypot((x-28)/8,(y-28)/10));
      const earth=field[i]*mix;
      field[i]-=earth;
      field[i+1]+=earth;
    }
  }
}
// Each irregular cell carries a material. Touching cells of the same colour
// merge; a small transition at unlike boundaries keeps the native pixel texture.
function patchPigment(name,boundary) {
  const [size,angle,bare]=patches[name];
  let seed=createHash('sha256').update('patch '+name).digest().readUInt32LE();
  const random=()=>(seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296;
  const phase=random()*6.28, phase2=random()*6.28;
  const cos=Math.cos(angle*Math.PI/180),sin=Math.sin(angle*Math.PI/180);
  const cells=[];
  for(let j=-5;j<=5;j++)for(let i=-5;i<=5;i++) {
    const x=(i+.85*(random()-.5))*size, y=(j+.85*(random()-.5))*size;
        const choice=random();
    const mix=((.41*i+.37*j+.47*random()+12)%1);
    const olive=mix<.54?.94:.07;
    cells.push({x,y,olive,ink:choice<bare?(bare<.1?.50:.04):.76+.18*random()});
  }
  const field=new Float32Array(56*50*3);
  const green=[.64+.09*random(),.73+.08*random(),.36+.07*random()];
  const earth=[.52+.08*random(),.40+.06*random(),.28+.05*random()];
  for(let y=0;y<50;y++)for(let x=0;x<56;x++){
    const p=y*56+x;
    if(!boundary[p])continue;
    const u=x-27.5,v=y-25;
    const warpX=3.0*Math.sin(.17*v+phase)+1.4*Math.cos(.31*u+.13*v+phase2);
    const warpY=2.9*Math.sin(.14*u-.12*v+phase2)+1.2*Math.sin(.32*v+.17*u);
    const a=(u*cos+v*sin)*.86+warpX,b=(-u*sin+v*cos)*1.14+warpY+.0025*u*u;
    let first=null,second=null,d1=Infinity,d2=Infinity;
    for(const cell of cells) {
      const d=(a-cell.x)**2+(b-cell.y)**2;
      if(d<d1){second=first;d2=d1;first=cell;d1=d;}
      else if(d<d2){second=cell;d2=d;}
    }
    const separation=(d2-d1)/(2*Math.hypot(first.x-second.x,first.y-second.y));
    const weight=.5+.5*smooth(separation/2.1);
    const wear=.91+.09*Math.sin(.25*u+.18*v+phase)*Math.cos(.15*v+phase2);
    for(const [cell,w] of [[first,weight],[second,1-weight]]){
      const density=cell.ink*wear*w*boundary[p]/255;
      const olive=cell.ink<=.5?.62:cell.olive;
      field[3*p]+=density*olive;
      field[3*p+1]+=density*(1-olive);
    }
  }
  touchUp(field,name,boundary);
  if(name==='06-Doc') for(let c=0;c<3;c++) earth[c]*=.70;
  return {field,green,earth,paintBeard:name==='14-Moses'};
}
module.exports={patches,patchPigment};
