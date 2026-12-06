// Lists code->code fixup targets SR did not treat as code and shows what follows each label in the listing.
const fs=require('fs');
const targets=[...new Set(fs.readFileSync(process.argv[2],'utf8').split(/\r?\n/).filter(Boolean))];
const lines=fs.readFileSync(process.argv[3],'utf8').split(/\r?\n/);
const at=new Map(); lines.forEach((l,i)=>{ if(l.endsWith(':')) at.set(l.slice(0,-1),i); });
for(const t of targets){
  const i=at.get(t);
  if(i===undefined){ console.log(t,'NOLABEL'); continue; }
  let bytes=[],j=i+1,kind='code';
  while(j<lines.length && bytes.length<12){ const m=/^db (\d+)$/.exec(lines[j]); if(!m) break; bytes.push((+m[1]).toString(16).padStart(2,'0')); j++; }
  if(bytes.length) kind='data';
  // previous non-comment line
  let k=i-1; while(k>0 && (lines[k].startsWith(';')||lines[k].startsWith('align'))) k--;
  console.log(t,kind,kind==='data'?bytes.join(' '):lines[i+1],'| prev:',lines[k]);
}
