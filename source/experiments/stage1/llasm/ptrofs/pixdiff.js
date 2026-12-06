// usage: node pixdiff.js a.bmp b.bmp -> number of differing pixels of the 320x200 frame (and palette equality)
const fs = require("fs");
const [a, b] = process.argv.slice(2).map(f => fs.readFileSync(f));
const off = x => x.readUInt32LE(10);
const pa = a.subarray(off(a), off(a) + 64000), pb = b.subarray(off(b), off(b) + 64000);
let n = 0; for (let i = 0; i < 64000; i++) if (pa[i] !== pb[i]) n++;
const palSame = a.subarray(54, off(a)).equals(b.subarray(54, off(b)));
console.log(`${n} of 64000 pixels differ, palette ${palSame ? "same" : "differs"}`);
