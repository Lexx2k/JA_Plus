'use strict';

// Individual brush layouts in portrait space. Each triple is the start, bend
// and end of a broad swipe, followed by its radius. Coordinates are relative
// to the horizontal centre of the face and the top of the original sheet.
// Styles describe the finish of the pigment. Biographical cues come from the
// stock and DG merc stringtables; custom slots have no fixed character history.
const layouts = {
  '01-Gary': ['rubbed', [-24,10,-10,12,8,2,6], [21,16,12,28,-6,39,7]],
  '04-Smoke': ['rough', [18,-2,10,14,-16,29,8], [-23,32,-14,37,8,51,6]],
  '06-Doc': ['muted', [-18,0,-13,15,4,24,7], [24,22,12,35,-2,45,7]],
  '09-Lynx': ['deep', [16,-2,8,12,-20,22,6], [25,24,2,27,-16,47,7]],
  '12-Larry': ['rubbed', [-23,3,-17,18,0,20,8], [19,20,15,36,-4,45,7]],
  '14-Moses': ['worn', [20,1,-1,9,-18,18,7], [-8,26,10,31,20,45,6]],
  '16-Grunty': ['olive', [-22,13,-8,12,8,-2,6], [22,20,12,29,-5,40,8]],
  '19-Bernie': ['muted', [20,6,9,13,-4,20,6], [-22,18,-15,33,0,40,8]],
  '22-Kelly': ['deep', [-17,-3,-12,14,7,23,7], [22,22,12,35,-9,45,6]],
  '23-Tex': ['bold', [-24,15,-9,13,9,0,6], [23,15,15,31,-1,43,8]],
  '24-Fidel': ['rough', [14,-3,8,11,-20,24,9], [24,27,5,28,-19,47,6]],
  '27-Spike': ['deep', [-22,8,-1,10,17,1,7], [-11,21,3,33,22,37,7]],
  '28-Raffi': ['worn', [20,0,7,15,-14,22,8], [-22,29,-3,31,10,44,6]],
  '31-Mike': ['muted', [19,-2,9,10,-17,20,8], [23,21,9,31,-12,45,7]],
  '32-Hector': ['olive', [-23,2,-13,16,4,21,8], [23,23,10,36,-9,43,7]],
  '33-Snake': ['deep', [-23,16,-7,11,11,-1,6], [-18,45,-8,30,20,22,7]],
  '37-Leech': ['olive', [16,-1,10,12,-16,24,6], [-21,34,-8,37,13,49,7]],
  '38-Cliff': ['muted', [-20,0,-6,12,13,19,7], [18,27,2,37,-12,41,7]],
  '39-Hitman': ['deep', [-22,5,-12,12,9,17,8], [-21,28,-2,29,16,44,7]],
  '40-Lance': ['rubbed', [23,7,3,13,-9,22,6], [-21,24,-15,38,5,47,8]],
  '41-Stella': ['olive', [-20,-2,-16,14,7,22,7], [21,26,5,34,-11,47,6]],
  '43-Elroy': ['worn', [22,3,8,8,-17,19,7], [17,21,6,34,-10,39,6]],
  '45-Skitz': ['bold', [11,-3,5,15,-22,27,9], [23,20,18,37,-2,50,6]],
  '46-Wally': ['rubbed', [-22,6,-9,10,11,19,8], [-16,24,-2,36,19,43,7]],
  '47-Static': ['worn', [24,1,10,13,-8,19,7], [-23,22,-14,36,4,43,8]],
  '48-Turtle': ['umber', [-16,-1,-4,11,18,17,7], [-24,29,-5,32,12,46,8]],
  '50-Kaboom': ['rough', [-23,11,-8,16,5,3,9], [22,23,4,36,-11,43,8]],
  '54-Mitch': ['muted', [19,-2,13,13,-7,22,7], [-19,27,-8,38,13,43,6]],
  '55-Scully': ['deep', [-22,1,-6,14,14,22,8], [-24,28,-4,32,14,46,7]],
  '56-Carp': ['worn', [19,0,6,16,-16,23,7], [23,30,7,37,-3,48,7]],
  '58-Vinny': ['rubbed', [-24,13,-7,12,7,0,8], [21,19,10,32,-3,44,7]],
  '59-Bob': ['muted', [-20,0,-6,11,15,16,6], [21,24,8,37,-9,42,7]],
  'dg-dyno': ['rubbed', [23,5,7,13,-12,18,8], [-22,25,-10,35,7,46,6]],
  'dg-leon': ['deep', [-22,10,-5,10,14,-1,7], [24,24,5,30,-15,44,8]],
  'dg-mouse': ['muted', [-18,-1,-9,15,7,21,6], [-22,32,-3,31,17,44,7]],
  'dg-nails': ['bold', [-22,0,-13,15,8,22,9], [20,26,11,41,-5,48,8]],
  'dg-scope': ['deep', [23,8,4,12,-11,21,6], [-21,22,-12,36,9,44,7]],
  'custom-201': ['olive', [-22,12,-4,10,13,0,7], [16,20,9,37,-10,44,8]],
  'custom-206': ['deep', [19,-2,5,15,-18,23,7], [-21,30,-3,34,11,48,6]],
  'custom-207': ['umber', [-21,5,-8,15,12,20,8], [23,20,15,34,-3,46,7]],
  'custom-208': ['worn', [17,0,7,13,-16,22,7], [23,31,2,33,-7,45,7]],
  'custom-209': ['olive', [-22,4,-9,11,11,14,6], [-19,22,-12,36,9,45,8]],
  'custom-211': ['deep', [18,2,7,10,-20,16,7], [-22,26,-5,29,8,44,7]],
  'custom-212': ['muted', [-21,11,-7,13,10,0,7], [20,18,16,33,-3,43,7]],
  'custom-215': ['bold', [16,-3,8,13,-14,25,8], [-23,34,-4,33,14,46,6]],
  'custom-219': ['olive', [-21,2,-10,13,10,22,7], [22,23,6,35,-10,47,8]],
};

// Palette factors multiply the original luminance. Pressure and wear change
// how much of the source skin shows through each swipe.
const finishes = {
  muted: [[.73,.80,.48],[.70,.57,.40],.83,.11],
  deep:  [[.65,.73,.39],[.57,.49,.35],.92,.09],
  worn:  [[.78,.81,.49],[.75,.61,.41],.86,.24],
  rubbed:[[.74,.81,.43],[.76,.55,.37],.85,.19],
  olive: [[.76,.84,.42],[.70,.55,.34],.92,.13],
  bold:  [[.71,.80,.39],[.61,.46,.32],.98,.14],
  rough: [[.73,.79,.41],[.69,.50,.33],.93,.26],
  umber: [[.76,.81,.46],[.74,.54,.35],.94,.13],
};

function makeBrush(points,phase) {
  const [ax,ay,bx,by,cx,cy,radius]=points;
  const samples=[];
  for(let i=0;i<=24;i++) {
    const t=i/24, s=1-t;
    samples.push([s*s*ax+2*t*s*bx+t*t*cx,s*s*ay+2*t*s*by+t*t*cy,
      radius*(.48+.65*Math.sin(Math.PI*(.09+.83*t)))*(1+.12*Math.sin(9*t+phase))]);
  }
  return samples;
}

// Accent swipes follow an individual temple, cheekbone or turning jaw. A radius
// of two native pixels keeps a tapered tip legible at the game's display size.
const accents = {
  '31-Mike':[[-22,2,-13,15,4,19,2.1],[22,25,17,40,-2,49,2.6]],
  '22-Kelly':[[19,4,17,14,6,20,2.5],[-21,29,-17,40,0,45,2]],
  '09-Lynx':[[-23,13,-13,17,2,13,2.4],[24,27,15,40,-4,45,2.3]],
  '16-Grunty':[[20,8,18,24,3,31,2.5]],
  '27-Spike':[[22,14,14,26,-4,32,2.4],[-20,36,-15,43,0,48,2.2]],
  '33-Snake':[[21,4,14,21,-4,29,2.5],[-23,27,-16,43,0,49,2]],
  '39-Hitman':[[23,15,18,29,2,36,2.4]],
  '41-Stella':[[-23,12,-15,22,0,26,2],[22,31,12,43,-5,47,2.5]],
  '48-Turtle':[[-22,11,-14,19,4,24,2.5]],
  '55-Scully':[[22,12,15,26,-2,32,2.5]],
  '59-Bob':[[20,10,16,24,2,30,2.2]],
  'dg-scope':[[22,1,16,15,1,22,2.2],[-21,27,-18,41,0,47,2.1]],
  'dg-mouse':[[-22,4,-18,17,-4,23,2.3]],
  'custom-201':[[22,10,16,27,1,33,2.4]],
  'custom-209':[[-22,1,-17,14,2,19,2.5],[21,30,14,44,-2,48,2]],
  'custom-212':[[23,4,19,19,7,28,2.4]],
  'custom-219':[[-24,22,-17,40,-2,47,2.5]],
};
// Native 56×50 coordinates, taken on the unpainted face. The first curve follows
// the cheek ridge and the second turns from the outer ear under the jaw.
// They have separate anchors even on near-frontal faces.
const cheekAndJaw = {
  '06-Doc': [[3,21,11,30,24,34],[49,23,48,38,33,49]],
  '12-Larry': [[45,18,40,28,30,34],[10,23,9,38,20,48]],
  '14-Moses': [[3,20,9,30,21,34],[49,22,50,37,41,46]],
  '19-Bernie': [[50,18,43,29,30,34],[5,18,8,36,23,48]],
  '22-Kelly': [[5,16,10,26,24,32],[50,19,49,35,34,49]],
  '23-Tex': [[3,21,14,30,26,35],[49,20,49,36,34,49]],
  '27-Spike': [[48,17,42,30,33,33],[12,21,10,36,25,48]],
  '28-Raffi': [[46,20,37,31,29,33],[6,22,11,37,26,48]],
  '31-Mike': [[49,14,46,26,32,31],[5,19,6,36,22,48]],
  '32-Hector': [[4,21,11,30,25,34],[52,19,50,35,38,49]],
  '37-Leech': [[49,20,41,29,29,33],[2,21,8,38,19,48]],
  '38-Cliff': [[4,15,9,27,21,33],[49,17,46,37,31,47]],
  '39-Hitman': [[49,21,41,34,33,36],[2,22,7,38,17,49]],
  '40-Lance': [[3,19,13,31,24,35],[52,19,51,36,37,49]],
  '41-Stella': [[52,18,41,29,30,34],[3,21,9,38,24,48]],
  '43-Elroy': [[4,17,11,29,24,33],[50,19,47,37,31,49]],
  '45-Skitz': [[48,22,44,31,33,35],[2,19,9,37,23,49]],
  '47-Static': [[14,22,16,29,29,34],[48,18,49,36,36,49]],
  '48-Turtle': [[49,20,41,30,29,34],[2,19,4,36,19,47]],
  '50-Kaboom': [[4,20,14,30,27,33],[51,21,48,36,35,48]],
  '55-Scully': [[50,18,42,31,32,34],[3,22,7,38,23,49]],
  '56-Carp': [[4,18,11,28,22,33],[51,22,52,36,36,49]],
  '59-Bob': [[48,19,41,28,29,32],[3,19,7,38,23,49]],
  'custom-201': [[4,16,14,28,24,32],[47,17,45,33,30,48]],
  'custom-206': [[4,20,10,28,24,34],[51,21,48,37,34,49]],
  'custom-207': [[49,16,42,27,30,32],[5,21,7,38,24,49]],
  'custom-208': [[7,22,14,29,25,34],[46,20,43,37,31,48]],
  'custom-209': [[49,17,42,27,31,32],[4,20,8,36,23,48]],
  'custom-211': [[40,20,36,29,22,35],[4,20,5,39,19,49]],
  'custom-212': [[6,17,14,27,35,34],[8,24,12,41,34,49]],
  'custom-215': [[45,16,40,26,28,31],[6,21,9,37,22,49]],
  'custom-219': [[8,18,15,29,27,34],[45,21,46,37,32,49]],
  'dg-dyno': [[48,18,42,29,31,32],[5,18,9,38,25,49]],
  'dg-leon': [[7,18,12,27,25,33],[45,20,46,34,38,42]],
  'dg-mouse': [[45,21,40,31,30,34],[9,24,13,38,24,48]],
  'dg-nails': [[12,23,17,30,26,33],[46,21,45,31,36,37]],
  'dg-scope': [[7,20,15,30,25,34],[47,19,46,36,32,49]],
};
// Native portrait coordinates. Curves may cross the brow, skirt a temple,
// turn below an ear, or end on the chin. The first number adjusts pigment
// brightness for that portrait; the last coordinate of each curve is its radius.
const softStrokes = {
  '06-Doc':[.79,[14,2,11,13,16,23,2.4],[46,24,43,38,28,44,2.5]],
  '12-Larry':[.84,[40,7,48,20,39,29,2.8],[11,29,12,43,25,48,2.3]],
  '14-Moses':[.87,[33,1,24,7,14,9,2.5],[46,22,44,33,38,38,2.8]],
  '19-Bernie':[.83,[4,23,11,33,20,34,2.5],[41,3,44,13,41,20,2],[36,43,30,48,19,49,2.1]],
  '22-Kelly':[.82,[7,3,19,12,32,13,2.5],[49,21,49,31,42,38,2.2],[15,33,19,43,29,48,2.6]],
  '23-Tex':[.70,[47,9,43,19,34,23,2.3],[6,26,10,37,29,45,2.8]],
  '28-Raffi':[.74,[7,14,10,26,21,29,2.7],[42,32,38,43,25,48,2.3]],
  '31-Mike':[.75,[44,3,39,12,28,16,2.2],[7,26,12,40,28,46,2.8],[47,27,42,32,36,33,1.8]],
  '32-Hector':[.79,[11,6,13,20,5,28,2.8],[42,27,40,39,31,45,2.7]],
  '37-Leech':[.72,[7,14,10,22,17,25,2],[49,19,48,34,32,46,2.7]],
  '38-Cliff':[.83,[39,1,31,8,15,12,2.5],[4,25,11,37,24,40,2.5]],
  '39-Hitman':[.74,[50,13,47,24,39,28,2.4],[8,29,10,44,25,49,2.5]],
  '40-Lance':[.77,[16,3,19,13,33,16,2.8],[47,25,46,37,37,42,3]],
  '41-Stella':[.78,[6,13,6,27,17,38,2.6],[47,21,40,24,33,24,2.0],[37,44,31,49,23,49,1.8]],
  '43-Elroy':[.83,[45,6,38,17,32,20,2.3],[9,32,20,43,37,47,2.8]],
  '45-Skitz':[.74,[12,3,11,19,5,25,3],[47,17,43,32,30,36,2.5]],
  '47-Static':[.84,[46,12,48,25,41,33,2.6],[15,29,16,38,27,43,2.1]],
  '48-Turtle':[.76,[36,2,27,8,22,14,2.7],[4,19,7,31,14,34,2.4],[40,36,34,46,21,48,2.4]],
  '50-Kaboom':[.73,[8,11,10,24,22,28,3.2],[42,29,47,41,35,49,2.4]],
  '55-Scully':[.77,[50,17,42,22,32,24,2.5],[10,29,12,42,27,48,3]],
  '56-Carp':[.83,[16,3,26,9,36,8,2.2],[49,26,47,40,33,45,2.8]],
  'dg-dyno':[.84,[9,8,14,18,8,25,2.4],[49,24,48,37,34,42,2.5]],
  'dg-leon':[.88,[31,2,42,7,43,16,2.6],[8,19,11,30,23,33,2.3]],
  'dg-mouse':[.75,[10,18,11,31,21,36,2.1],[42,11,40,19,32,22,2.4]],
  'dg-scope':[.76,[42,6,37,15,26,18,2.2],[9,27,13,40,30,47,2.5]],
  'custom-201':[.78,[9,6,18,13,29,12,2.6],[47,17,44,33,35,38,2.5]],
  'custom-206':[.81,[47,14,43,24,32,27,2.2],[8,33,20,46,33,49,3]],
  'custom-207':[.78,[13,0,9,12,12,19,2.7],[45,27,39,41,23,48,2.6]],
  'custom-208':[.76,[14,14,14,25,23,30,2.5],[44,23,44,36,37,42,2.1]],
  'custom-209':[.75,[35,5,31,13,17,17,2.5],[9,29,17,39,34,44,2.9]],
  'custom-211':[.81,[38,13,35,24,24,27,2.4],[6,29,8,40,18,46,2.6]],
  'custom-212':[.78,[12,15,18,22,32,25,2.4],[10,29,18,42,35,47,2.6]],
  'custom-215':[.73,[15,2,19,12,33,15,2.5],[44,24,39,37,28,42,2.7]],
  'custom-219':[.76,[8,14,10,23,18,26,2.5],[44,28,42,41,29,48,2.4]]
};
function portraitBrushes(name,layout,random) {
  const [finish,a,b]=layout;
  const [green,earth,pressure,wear]=finishes[finish];
  const direction=Math.sign(a[4]-a[0]);
  const jitter=()=>random()*6-3;
  const upper=[direction*21,0,direction*15,11+jitter(),direction*22,24,7+jitter()/2];
  const lower=[-direction*24,23+jitter(),-direction*18,41,direction*2,53,8];
  const jaw=[direction*27,31+jitter(),direction*17,45,direction*4,52,6];
  const paths=[upper,lower,a,jaw,b].map(points=>makeBrush(points,random()*7));
  const fine=(accents[name] || []).map(points=>makeBrush(points,random()*7));
  const phase=random()*7;
  const phase2=random()*7;
  const contour=cheekAndJaw[name];
  const lines=[];
  const revised=softStrokes[name];
  if(revised) {
    for(const points of revised.slice(1)) {
      const samples=makeBrush(points,random()*7);
      samples.forEach((point,j)=>{
        const t=j/(samples.length-1);
        point[2]*=.33+.67*Math.sin(Math.PI*(.1+.86*t));
      });
      lines.push(samples);
    }
  } else if(contour) {
    for(const [i,points] of contour.entries())
      lines.push(makeBrush([...points,1.35+random()*.72+(i===0?.34:0)],random()*7));
    // A shorter return stroke on the far cheek helps define the opposite plane.
    const [x,y,cx,cy,ex,ey]=contour[0];
    const mid=(contour[1][4]+ex)*.5;
    const outer=2*mid-x, ridge=2*mid-cx;
    const inset=.18+.32*random();
    lines.push(makeBrush([outer,y-8-random()*3,outer,y+4,
      ridge+(2*mid-ex-ridge)*inset,cy+2,1.3+random()*.64],random()*7));
    for(const samples of lines) {
      for(const [j,point] of samples.entries()) {
        const t=j/(samples.length-1);
        point[2]*=.22+.78*Math.sin(Math.PI*(.17+.83*t));
      }
    }
  }
  function pigment(u,v,faceX,faceY) {
    // Uneven loading along a brush edge gives small breaks at native resolution.
    const warp=.8*Math.sin(.28*u+.17*v+phase)+.48*Math.sin(.44*v-.31*u);
    const grain=.5+.5*Math.sin(.43*u+.29*v+phase)*Math.cos(.16*u-.38*v);
    let olive=0,brown=0;
    for(const [index,samples] of paths.entries()) {
      let margin=-Infinity;
      for(const [x,y,r] of samples) margin=Math.max(margin,r*.86-Math.hypot(u-x,v-y));
      const t=Math.max(0,Math.min(1,(margin+warp+1.4)/3.3));
      const deposit=t*t*(3-2*t)*pressure*(1-wear*grain)*(index<2?.83:1);
      const isGreen=index===1||index===2||index===4&&finish!=='umber';
      // The brush picks up umber and olive unevenly. Vary the load along
      // the face rather than laying down one flat island of either pigment.
      const cloud=Math.sin(.24*u+.12*v+phase+1.4*Math.sin(.19*v+phase2))+
        .68*Math.cos(.18*u-.27*v+phase2)+.32*Math.sin(.51*v+.12*u+phase);
      const blend=Math.max(0,Math.min(1,.5+.58*cloud));
      const worn=Math.max(0,Math.min(1,(cloud+.55)*1.3));
      const alpha=deposit*(.63+.37*worn);
      const greenShare=isGreen ? .30+.70*blend : .08+.42*blend;
      olive=olive*(1-alpha)+alpha*greenShare;
      brown=brown*(1-alpha)+alpha*(1-greenShare);
    }
    for(const samples of fine) {
      let margin=-Infinity;
      for(const [x,y,r] of samples) margin=Math.max(margin,r-Math.hypot(u-x,v-y));
      const t=Math.max(0,Math.min(1,(margin+.42*warp+.65)/1.8));
      const alpha=t*t*(3-2*t)*(.75-.18*grain);
      const greenShare=olive+brown<.25 ? .82 : Math.max(0,Math.min(1,.5+2*(brown-olive)));
      olive=olive*(1-alpha)+alpha*greenShare;
      brown=brown*(1-alpha)+alpha*(1-greenShare);
    }
    if(contour) {
      // Retain a rubbed-in base, with breathing room between the narrower swipes.
      const backing=.57+.17*grain+.17*Math.max(0,1-faceY/22);
      olive*=backing;
      brown*=backing;
      for(const [i,samples] of lines.entries()) {
        let margin=-Infinity;
        for(const [x,y,r] of samples) margin=Math.max(margin,r-Math.hypot(faceX-x,faceY-y));
        const edge = revised ? (margin+.45*warp+1.5)/3.35 : (margin+.28*warp+.55)/1.25;
        const t=Math.max(0,Math.min(1,edge));
        const alpha=t*t*(3-2*t)*(.95-.16*grain);
        const greenShare=i===1 ? .23+.18*grain : .87-.15*grain;
        olive=olive*(1-alpha)+alpha*greenShare;
        brown=brown*(1-alpha)+alpha*(1-greenShare);
      }
    }
    return [olive,brown];
  }
  if(revised) return {green:green.map(v=>v*revised[0]),earth:earth.map(v=>v*revised[0]),pigment};
  return {green,earth,pigment};
}
module.exports={layouts,portraitBrushes};
