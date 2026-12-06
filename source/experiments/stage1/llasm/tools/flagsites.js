// Categorises the places where the llasm backend needs flags at the start of a region (stage 1 diagnostic).
const fs=require('fs');
const log=fs.readFileSync(process.argv[2],'utf8').split(/\r?\n/);
const lines=fs.readFileSync(process.argv[3],'utf8').split(/\r?\n/);   // x86 listing seg01.inc
const at=new Map(); lines.forEach((l,i)=>{ if(/^loc_[0-9A-F]+:$/.test(l)) at.set(l.slice(0,-1),i); });
const cat={};
for(const l of log){
  const m=/unknown flags on start of region - \d+ - \d+ \(0x([0-9a-f]+)\) - (0x[0-9a-f]+)/.exec(l); if(!m) continue;
  const lab='loc_'+m[1].toUpperCase(); const i=at.get(lab);
  let kind='no label in x86 listing (falls through from the previous instruction)', prev='';
  if(i!==undefined){ let k=i-1; while(k>0 && (lines[k].startsWith('ACTION')||lines[k].startsWith(';')||lines[k].startsWith('align'))) k--; prev=lines[k];
    kind=/^call /.test(prev)?'after a call (callee returns the flag)':/^(jmp|ret)/.test(prev)?'jump target only':/^db /.test(prev)?'after data':'label with fall-through'; }
  (cat[kind]=cat[kind]||[]).push(lab+' '+m[2]+' <- '+prev+' | '+(i!==undefined?lines[i+1]:''));
}
for(const k in cat){ console.log('== '+k+': '+cat[k].length); cat[k].slice(0,8).forEach(x=>console.log('   '+x)); }
