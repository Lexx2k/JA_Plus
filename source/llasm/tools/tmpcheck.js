// stage1 fix: static check of an llasm listing: reports temporaries (tmp0..tmpN, tmpcnd, tmpadr) that a
// procedure reads before writing them. Temporaries are per-procedure allocas in llasm, so such a read
// uses an undefined value (this is how the loc_27BF0 replacement with swapped cmovz operands showed up).
// usage: node tmpcheck.js seg01_code.llinc
const fs = require('fs');
const lines = fs.readFileSync(process.argv[2], 'utf8').split(/\r?\n/);
const isTmp = s => /^tmp(\d+|cnd|adr)$/.test(s);
// index of the written operand(s) per instruction word; all other tmp operands are reads
const dstIndex = {
  cmovz: [1], cmoveq: [2], cmovult: [2], cmovugt: [2], cmovslt: [2], cmovsgt: [2],
  umul: [0, 1], imul: [0, 1], udiv: [0, 1], idiv: [0, 1],
  store: [], store8: [], store16: [], ctcallz: [], ctcallnz: [], tcall: [], call: [], PUSH: [],
  POP: [0],
};
let proc = '', written = new Set(), reports = 0;
for (let i = 0; i < lines.length; ++i) {
  const raw = lines[i].replace(/;.*$/, '').trim();
  if (!raw) continue;
  const m = raw.match(/^(\S+)\s*(.*)$/); const word = m[1];
  if (word === 'proc') { proc = m[2]; written = new Set(); continue; }
  if (word === 'endp') continue;
  const ops = m[2] ? m[2].split(',').map(s => s.trim()) : [];
  let dsts = dstIndex[word];
  if (!dsts) dsts = (/^[a-z]/.test(word) && ops.length >= 2) ? [0] : [];   // generic "op dst, src..."
  ops.forEach((op, k) => {
    if (dsts.includes(k)) return;
    for (const t of op.split(/[^A-Za-z0-9_]+/)) if (isTmp(t) && !written.has(t)) {
      if (reports++ < 200) console.log(`line ${i + 1} ${proc}: ${t} read before written: ${lines[i].trim()}`);
    }
  });
  dsts.forEach(k => { if (ops[k] && isTmp(ops[k])) written.add(ops[k]); });
  if (word === "call" || /^[A-Z]/.test(word)) written.add("tmp0");   // a func call (also inside macros) returns its value in tmp0
}
console.log(`${reports} reads of unwritten temporaries`);
