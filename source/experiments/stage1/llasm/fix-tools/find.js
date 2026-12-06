const fs=require('fs');const b=fs.readFileSync(process.argv[2]);const sav=fs.readFileSync(process.argv[3]);const fo=parseInt(process.argv[4],16);const pat=sav.subarray(fo,fo+(+process.argv[5]||24));
let i=-1;while((i=b.indexOf(pat,i+1))>=0)console.log('found at dump byte',i.toString(16),'guest-rel', (i-8+0x90000).toString(16));
