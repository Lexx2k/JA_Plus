// Stage 1 helper: proposes instruction_flags.sci entries for SR's llasm errors
// "unknown flags on start of region" (a region starts with a flag-reading instruction whose
// flags are set in another region). For a region start X needing flags F it adds "X,0,F"
// (flags are taken from eflags at X) and "P,F,0" for every producer P on each path into X
// (the last flag-writing instruction before each jump to X and before X itself on fall-through),
// so that P writes F into eflags (the mark sits on the jump after P, or on the instruction before X,
// which avoids SR's "mixing flags and instruction flags" error). Paths that leave through a call or cross another label are listed
// for manual work. usage: node flagfix.js translate.log x86-seg01.inc code.o > proposal.txt
const fs = require('fs'), cp = require('child_process');
const [logFile, incFile, obj] = process.argv.slice(2);
const BASE = 0x10000;
const inc = fs.readFileSync(incFile, 'latin1').split(/\r?\n/);
const labelLine = new Map(), labels = [];
inc.forEach((l, i) => { const m = /^loc_([0-9A-F]+):$/.exec(l); if (m) { labelLine.set(parseInt(m[1], 16), i); labels.push(parseInt(m[1], 16)); } });
labels.sort((a, b) => a - b);
const labelSet = new Set(labels);
function prevLabel(a) { let lo = 0, hi = labels.length - 1, r = -1; while (lo <= hi) { const m = (lo + hi) >> 1; if (labels[m] < a) { r = labels[m]; lo = m + 1; } else hi = m - 1; } return r; }
function disasm(from, to) {
  const out = cp.execFileSync('llvm-objdump', ['-d', '--no-show-raw-insn', '-M', 'intel', '--start-address=0x' + (from - BASE).toString(16), '--stop-address=0x' + (to - BASE).toString(16), obj], { encoding: 'latin1', maxBuffer: 1 << 26 });
  const ins = [];
  for (const l of out.split(/\r?\n/)) { const m = /^\s+([0-9a-f]+):\s+(.*)$/.exec(l); if (m) ins.push({ a: parseInt(m[1], 16) + BASE, t: m[2].replace(/\s+/g, ' ').trim() }); }
  return ins;
}
const NONE = /^(mov|movzx|movsx|lea|push|pop|j\w+|set\w+|cmov\w+|nop|xchg|not|bswap|cld|std|cbw|cwde|cdq|cwd|lods\w|stos\w|movs\w|rep stos\w|rep movs\w|f\w+|wait|in|out|sti|cli)\b/;
const CALL = /^(call|ret|retn|iret|int|jmp|ljmp|lcall)\b/;
const NOCF = /^(inc|dec)\b/;
function walkBack(ins, idx, F, stopAt) {
  // ins[idx] is the consumer side (jump or X); look at ins[idx-1] downwards
  for (let i = idx - 1; i >= 0; i--) {
    const t = ins[i].t, mn = t.split(' ')[0];
    if (CALL.test(t)) return { kind: 'call', at: ins[i] };
    if (NONE.test(t) && !/^rep[nez]* (scas|cmps)/.test(t)) { if (i > 0 && labelSet.has(ins[i].a) && ins[i].a !== stopAt) return { kind: 'label', at: ins[i] }; continue; }
    if (NOCF.test(mn) && (F & 1)) return { kind: 'partial', at: ins[i] };
    return { kind: 'producer', at: ins[i] };
  }
  return { kind: 'label', at: ins[0] };
}
const flags = new Map(); const manual = [];
function add(a, set, clr) { const e = flags.get(a) || [0, 0]; e[0] |= set; e[1] |= clr; flags.set(a, e); }
const hex = a => 'loc_' + a.toString(16).toUpperCase();
for (const l of fs.readFileSync(logFile, 'latin1').split(/\r?\n/)) {
  const m = /unknown flags on start of region - \d+ - \d+ \(0x([0-9a-f]+)\) - 0x([0-9a-f]+)/.exec(l); if (!m) continue;
  const X = parseInt(m[1], 16), F = parseInt(m[2], 16);
  const notes = []; let ok = true;
  // fall-through predecessor
  const L = prevLabel(X);
  const ft = disasm(L, X + 16);
  const xi = ft.findIndex(i => i.a === X);
  if (xi < 0) { manual.push(`${hex(X)} 0x${F.toString(16)}: X is not an instruction boundary from ${hex(L)}`); continue; }
  const before = xi > 0 ? ft[xi - 1].t : '';
  if (xi > 0 && !/^(jmp|ret)/.test(before)) {
    const r = walkBack(ft, xi, F, L);
    if (r.kind === 'producer') { add(ft[xi - 1].a, F, 0); notes.push(`fall-through producer ${hex(r.at.a)} ${r.at.t}`); }
    else { ok = false; notes.push(`fall-through: ${r.kind} at ${hex(r.at.a)} ${r.at.t}`); }
  }
  // jumps to X
  const target = hex(X);
  inc.forEach((line, i) => {
    if (!new RegExp('^\\s*j\\w*( short| near)? ' + target + '\\b').test(line)) return;
    let k = i; while (k > 0 && !/^loc_[0-9A-F]+:$/.test(inc[k])) k--;
    const J0 = parseInt(inc[k].slice(4, -1), 16);
    let end = J0 + 0x400; const nl = labels.find(a => a > J0 && a > X - 0 && false); // unused
    const code = disasm(J0, Math.min(J0 + 0x2000, BASE + 0x7ac7d));
    const ji = code.findIndex(c => /^j/.test(c.t) && new RegExp('^j\\w* 0x' + (X - BASE).toString(16) + '\\b').test(c.t));
    if (ji < 0) { ok = false; notes.push(`jump in region ${hex(J0)} not found`); return; }
    if (/^jmp/.test(code[ji].t)) { // unconditional: flags come from before the jmp
      const r = walkBack(code, ji, F, J0);
      if (r.kind === 'producer') { add(code[ji].a, F, 0); notes.push(`jmp at ${hex(code[ji].a)}: producer ${hex(r.at.a)} ${r.at.t}`); }
      else { ok = false; notes.push(`jmp at ${hex(code[ji].a)}: ${r.kind} at ${hex(r.at.a)} ${r.at.t}`); }
    } else {
      const r = walkBack(code, ji, F, J0);
      if (r.kind === 'producer') { add(code[ji].a, F, 0); notes.push(`${code[ji].t} at ${hex(code[ji].a)}: producer ${hex(r.at.a)} ${r.at.t}`); }
      else { ok = false; notes.push(`${code[ji].t} at ${hex(code[ji].a)}: ${r.kind} at ${hex(r.at.a)} ${r.at.t}`); }
    }
  });
  add(X, 0, F);
  (ok ? console.error : (s => manual.push(s)))(`${hex(X)} 0x${F.toString(16)} ${ft[xi].t}: ${notes.join('; ')}`);
}
const keys = [...flags.keys()].sort((a, b) => a - b);
for (const a of keys) { const [s, c] = flags.get(a); console.log(`${hex(a)},0x${s.toString(16)},0x${c.toString(16)}`); }
fs.writeFileSync(process.argv[5] || 'manual.txt', manual.join('\n') + '\n');
