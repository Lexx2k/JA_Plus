// adds the guest eflags to the SAVEREAD line of host64-dbg.c
const fs = require('fs'); const p = process.argv[2]; let s = fs.readFileSync(p, 'utf8');
const a = 'dest %08X\\n", dbg_reads++, count, r->edx)';
if (!s.includes(a)) throw new Error('anchor');
s = s.replace(a, 'dest %08X flags %08X\\n", dbg_reads++, count, r->edx, r->flags)');
fs.writeFileSync(p, s);
