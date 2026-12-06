// usage: node peek.js dump.bin guestoff(hex, relative to loc_90000 numbering) len
const fs=require('fs');const b=fs.readFileSync(process.argv[2]);const off=parseInt(process.argv[3],16)-0x90000;const len=+process.argv[4];
const d=b.subarray(8+off,8+off+len);for(let i=0;i<len;i+=32)console.log((off+0x90000+i).toString(16),d.subarray(i,i+32).toString('hex'));
