// usage: node sym.js map stackfile  - symbolizes code addresses (x64 build map, section 0002)
const fs=require("fs");const map=fs.readFileSync(process.argv[2],"utf8").split("\n");const syms=[];
for(const l of map){const m=l.match(/^\s*0002:[0-9a-f]+\s+(loc_[0-9A-F]+)\s+([0-9a-f]{16})/);if(m)syms.push([parseInt(m[2],16),m[1]]);}
syms.sort((a,b)=>a[0]-b[0]);
for(const line of fs.readFileSync(process.argv[3],"utf8").trim().split("\n")){const v=line.trim().split(" ").slice(2).map(x=>parseInt(x,16));
const out=[];v.forEach((x,k)=>{if(x>=syms[0][0]&&x<=syms[syms.length-1][0]+0x1000){let lo=0,hi=syms.length-1;while(lo<hi){const mid=(lo+hi+1)>>1;if(syms[mid][0]<=x)lo=mid;else hi=mid-1;}out.push("["+k+"] "+syms[lo][1]+"+"+(x-syms[lo][0]).toString(16));}});console.log(out.join("  "));console.log("--");}
