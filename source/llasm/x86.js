// x86.js: the x86 side of port-patches.js. Classifies and preprocesses lines of the x86 listing
// (NASM syntax as SR writes it and as the patch scripts add it: %define, %macro/%endmacro with
// %1.. and %%local labels, %if/%else/%endif/%error, local .labels) and translates the instruction
// subset the patches use into SR's llasm (see port-patches.js for how the two listings meet).
'use strict';

const CF = 0x001, PF = 0x004, AF = 0x010, ZF = 0x040, SF = 0x080, OF = 0x800, DF = 0x400;
const ALL = CF | PF | AF | ZF | SF | OF;
const ARITH = CF | ZF | SF | OF;          // what translated instructions compute

// ---- lines ---------------------------------------------------------------------------------------------

function stripComment(line) {
    let quote = null;
    for (let i = 0; i < line.length; i++) {
        const c = line[i];
        if (quote) { if (c === quote) quote = null; }
        else if (c === '"' || c === "'" || c === '`') quote = c;
        else if (c === ';') return line.slice(0, i);
    }
    return line;
}

function normalize(line) {
    return stripComment(line).replace(/\s+/g, ' ').trim().replace(/^(j[a-z]+) (short|near) /, '$1 ');
}

function classify(line) {
    const t = normalize(line);
    if (t === '') return { kind: 'empty' };
    let m = /^([.%@$?A-Za-z_][\w.%@$?]*):\s*(.*)$/.exec(t);
    if (m && !/\s/.test(m[1])) {
        if (m[2]) return { kind: 'label+', name: m[1], rest: m[2] };
        return { kind: 'label', name: m[1] };
    }
    const word = t.split(' ')[0].toLowerCase();
    if (/^(db|dw|dd|times)$/.test(word)) return { kind: 'data', text: t };
    if (word === 'align' || word === 'alignb') return { kind: 'align', text: t };
    if (t.startsWith('%')) return { kind: 'pp', text: t };
    if (/^(extern|global|section|bits|default|cpu|common)$/.test(word)) return { kind: 'dir', text: t };
    if (/^\S+ equ /i.test(t)) return { kind: 'equ', text: t };
    return { kind: 'instr', text: t };
}

function splitArgs(s) {          // commas outside brackets, parentheses and quotes
    const out = []; let depth = 0, quote = null, cur = '';
    for (const c of s) {
        if (quote) { cur += c; if (c === quote) quote = null; continue; }
        if (c === '"' || c === "'" || c === '`') { quote = c; cur += c; continue; }
        if (c === '[' || c === '(') depth++;
        if (c === ']' || c === ')') depth--;
        if (c === ',' && depth === 0) { out.push(cur.trim()); cur = ''; continue; }
        cur += c;
    }
    if (cur.trim() !== '' || out.length) out.push(cur.trim());
    return out;
}

// ---- expressions: linear in at most one symbol ----------------------------------------------------------

function tokenize(s) {
    const out = []; let i = 0;
    while (i < s.length) {
        const c = s[i];
        if (/\s/.test(c)) { i++; continue; }
        let m;
        const rest = s.slice(i);
        if ((m = /^0x[0-9a-fA-F]+/.exec(rest)) || (m = /^[0-9][0-9a-fA-F]*h\b/.exec(rest)) || (m = /^[0-9]+/.exec(rest))) {
            let v = m[0];
            const n = v.startsWith('0x') ? parseInt(v, 16) : /h$/i.test(v) ? parseInt(v.slice(0, -1), 16) : parseInt(v, 10);
            out.push({ num: n }); i += m[0].length; continue;
        }
        if ((m = /^'([^']*)'/.exec(rest)) || (m = /^"([^"]*)"/.exec(rest))) {
            let n = 0; for (let k = m[1].length - 1; k >= 0; k--) n = n * 256 + m[1].charCodeAt(k);
            out.push({ num: n }); i += m[0].length; continue;
        }
        if ((m = /^[.A-Za-z_$@?][\w.$@?]*/.exec(rest))) { out.push({ sym: m[0] }); i += m[0].length; continue; }
        if ('+-*/%()~|&<>'.includes(c)) {
            if ((c === '<' || c === '>') && s[i + 1] === c) { out.push({ op: c + c }); i += 2; continue; }
            out.push({ op: c }); i++; continue;
        }
        throw new Error('cannot read expression: ' + s);
    }
    return out;
}

// value: { c: number, sym: string|null } (sym with coefficient 1)
function evalExpr(s, resolveConst) {
    const t = tokenize(s); let p = 0;
    const lin = (c, sym = null) => ({ c, sym });
    function add(a, b, sign) {
        if (b.sym && sign < 0) throw new Error('symbol subtracted in ' + s);
        if (a.sym && b.sym) throw new Error('two symbols in ' + s);
        return lin((a.c + sign * b.c) | 0, a.sym || b.sym);
    }
    function num(v, what) { if (v.sym) throw new Error(what + ' of a symbol in ' + s); return v.c; }
    function primary() {
        const k = t[p++];
        if (!k) throw new Error('expression ends early: ' + s);
        if (k.num !== undefined) return lin(k.num);
        if (k.op === '(') { const v = expr(); if (!t[p] || t[p].op !== ')') throw new Error(') missing: ' + s); p++; return v; }
        if (k.op === '-') return lin(-num(primary(), 'minus'));
        if (k.op === '+') return primary();
        if (k.op === '~') return lin(~num(primary(), 'not'));
        if (k.sym) { const r = resolveConst ? resolveConst(k.sym) : undefined; return r !== undefined ? lin(r) : lin(0, k.sym); }
        throw new Error('unexpected ' + JSON.stringify(k) + ' in ' + s);
    }
    function term() {
        let v = primary();
        while (t[p] && (t[p].op === '*' || t[p].op === '/' || t[p].op === '%')) {
            const op = t[p++].op; const w = primary();
            if (op === '*') {
                if (v.sym && w.sym) throw new Error('symbol product in ' + s);
                if (v.sym) { if (w.c !== 1) throw new Error('scaled symbol in ' + s); }
                else if (w.sym) { if (v.c !== 1) throw new Error('scaled symbol in ' + s); v = w; }
                else v = lin(Math.imul(v.c, w.c));
            } else if (op === '%') v = lin(num(v, 'modulo') % num(w, 'modulo'));
            else v = lin(Math.trunc(num(v, 'division') / num(w, 'division')));
        }
        return v;
    }
    function shift() {
        let v = term();
        while (t[p] && (t[p].op === '+' || t[p].op === '-')) { const op = t[p++].op; v = add(v, term(), op === '+' ? 1 : -1); }
        return v;
    }
    function expr() {
        let v = shift();
        while (t[p] && (t[p].op === '<<' || t[p].op === '>>' || t[p].op === '&' || t[p].op === '|')) {
            const op = t[p++].op; const a = num(v, op), b = num(shift(), op);
            v = lin(op === '<<' ? a << b : op === '>>' ? a >> b : op === '&' ? a & b : a | b);
        }
        return v;
    }
    const v = expr();
    if (p !== t.length) throw new Error('trailing tokens in expression: ' + s);
    return v;
}

// ---- data lines --------------------------------------------------------------------------------------------

function parseData(text, resolveConst) {
    // -> { size, items: [{byte}|{addr: sym, off}] }
    let m = /^times (.+?) (db|dw|dd) (.+)$/i.exec(text);
    if (m) {
        const n = evalExpr(m[1], resolveConst).c; const one = parseData(m[2] + ' ' + m[3], resolveConst);
        const items = []; for (let k = 0; k < n; k++) items.push(...one.items);
        return { size: one.size * n, items };
    }
    m = /^(db|dw|dd) (.*)$/i.exec(text);
    if (!m) return null;
    const width = { db: 1, dw: 2, dd: 4 }[m[1].toLowerCase()];
    const items = [];
    for (const arg of splitArgs(m[2])) {
        const q = /^(['"`])(.*)\1$/.exec(arg);
        if (q && width === 1) { for (const ch of q[2]) items.push({ byte: ch.charCodeAt(0) & 0xff }); continue; }
        const v = evalExpr(arg, resolveConst);
        if (v.sym) { if (width !== 4) throw new Error('address in a ' + m[1] + ': ' + text); items.push({ addr: v.sym, off: v.c }); continue; }
        for (let k = 0; k < width; k++) items.push({ byte: (v.c >>> (8 * k)) & 0xff });
    }
    return { size: items.reduce((n, it) => n + (it.addr ? 4 : 1), 0), items };
}

// ---- preprocessing -------------------------------------------------------------------------------------------

function newContext() { return { defines: new Map(), macros: new Map(), macroSerial: 0, lastLabel: '', conds: [] }; }

function substituteDefines(ctx, text) {
    if (!ctx.defines.size) return text;
    for (let n = 0; n < 8; n++) {
        const next = text.replace(/[A-Za-z_.$@?][\w.$@?]*/g, w => ctx.defines.has(w) ? '(' + ctx.defines.get(w) + ')' : w);
        if (next === text) return text;
        text = next;
    }
    return text;
}

function qualify(ctx, name) {
    if (name.startsWith('..@')) return name;
    if (name.startsWith('.')) return ctx.lastLabel + name;
    return name;
}

// entries: [{text, kept}|{del}] in diff order -> items:
//   {del: preIndex} | {kind:'label', name, kept} | {kind:'instr'|'data'|'align', text, kept}
//   | {kind:'dir', text} | {kind:'equ', name, value}
// "kept" is the pre index of an unchanged line, or null for an added one. Added lines get the
// %defines substituted and macros expanded; unchanged lines are SR's text as it was.
function preprocess(ctx, entries) {
    const out = [];
    const active = () => ctx.conds.every(c => c.on);
    function constOf(name) { const v = ctx.defines.get(name); if (v === undefined) return undefined; try { const r = evalExpr(v, constOf); return r.sym ? undefined : r.c; } catch { return undefined; } }
    function one(text, kept, origin) {
        const c = classify(text);
        if (c.kind === 'empty') return;
        if (c.kind === 'pp') {
            const t = c.text;
            let m;
            // %if / %ifdef / %ifidn(i) (textual compare; __OUTPUT_FORMAT__ is not elf32 here), their
            // negated forms and %elif.. variants
            if ((m = /^%(if|elif)(n?)(def|idni|idn)? ?(.*)$/.exec(t))) {
                const test = () => {
                    let r;
                    if (m[3] === 'def') r = ctx.defines.has(m[4].trim());
                    else if (m[3]) { const [x, y] = splitArgs(m[4]).map(s => m[3] === 'idni' ? s.toLowerCase() : s); r = x === y; }
                    else r = !!evalExpr(substituteDefines(ctx, m[4]), constOf).c;
                    return m[2] ? !r : r;
                };
                if (m[1] === 'if') {
                    if (!active()) { ctx.conds.push({ on: false, done: true }); return; }
                    const on = test(); ctx.conds.push({ on, done: on }); return;
                }
                const top = ctx.conds[ctx.conds.length - 1];
                if (top.done) { top.on = false; return; }
                const outer = ctx.conds.slice(0, -1).every(c2 => c2.on);
                top.on = outer && test(); top.done = top.on; return;
            }
            if (t === '%else') { const c2 = ctx.conds[ctx.conds.length - 1]; c2.on = !c2.done; c2.done = true; return; }
            if (t === '%endif') { ctx.conds.pop(); return; }
            if (!active()) return;
            if ((m = /^%error (.*)$/.exec(t))) throw new Error('%error in the listing: ' + m[1]);
            if ((m = /^%(x?i?define) (\S+)(?: (.*))?$/.exec(t))) { ctx.defines.set(m[2], m[3] === undefined ? '' : m[3]); return; }
            if ((m = /^%undef (\S+)$/.exec(t))) { ctx.defines.delete(m[1]); return; }
            if (/^%include /.test(t)) return;
            throw new Error('unsupported preprocessor line: ' + t);
        }
        if (!active()) return;
        if (c.kind === 'label+') { one(c.name + ':', kept, origin); one(c.rest, kept, origin); return; }
        if (c.kind === 'label') {
            const name = kept === null ? qualify(ctx, c.name) : c.name;
            if (!c.name.startsWith('.') && !c.name.startsWith('..@')) ctx.lastLabel = c.name;
            out.push({ kind: 'label', name, kept, origin });
            return;
        }
        if (c.kind === 'equ') {
            const m = /^(\S+) equ (.+)$/i.exec(c.text);
            out.push({ kind: 'equ', name: m[1], value: substituteDefines(ctx, m[2]), kept, origin }); return;
        }
        if (c.kind === 'dir') { out.push({ kind: 'dir', text: c.text, kept, origin }); return; }
        if (kept !== null) { out.push({ kind: c.kind, text: c.text, kept, origin }); return; }
        // an added line: macros, defines, local labels in operands
        const word = c.text.split(' ')[0];
        if (ctx.macros.has(word)) { expandMacro(ctx.macros.get(word), c.text.slice(word.length).trim(), origin); return; }
        let added = substituteDefines(ctx, c.text);
        added = added.replace(/(^|[\s,\[+(-])(\.[A-Za-z_][\w.]*)/g, (all, pre, local) => pre + ctx.lastLabel + local);
        out.push({ kind: c.kind, text: added, kept: null, origin });
    }
    function expandMacro(mac, argText, origin) {
        const args = argText === '' ? [] : splitArgs(argText);
        const serial = ++ctx.macroSerial;
        for (let line of mac.body) {
            line = line.replace(/%%([A-Za-z_]\w*)/g, (all, n) => `..@${serial}.${n}`)
                .replace(/%(\d+)/g, (all, n) => n === '0' ? String(args.length) : (args[Number(n) - 1] !== undefined ? args[Number(n) - 1] : all))
                .replace(/%\{(\d+)\}/g, (all, n) => args[Number(n) - 1]);
            one(line, null, origin);
        }
    }
    let recording = null;
    for (const e of entries) {
        if (e.del !== undefined) { if (!recording) out.push({ del: e.del }); continue; }
        const t = normalize(e.text);
        if (recording) {
            if (/^%endmacro\b/i.test(t)) { ctx.macros.set(recording.name, recording); recording = null; }
            else recording.body.push(e.text);
            continue;
        }
        const m = /^%i?macro (\S+)/i.exec(t);
        if (m && active()) { recording = { name: m[1], body: [] }; continue; }
        one(e.text, e.kept === undefined ? null : e.kept, e.text);
    }
    if (recording) throw new Error('%macro without %endmacro: ' + recording.name);
    return out;
}

// ---- operands ---------------------------------------------------------------------------------------------

const REG32 = ['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi'];
const REG16 = { ax: 'eax', cx: 'ecx', dx: 'edx', bx: 'ebx', sp: 'esp', bp: 'ebp', si: 'esi', di: 'edi' };
const REG8L = { al: 'eax', cl: 'ecx', dl: 'edx', bl: 'ebx' };
const REG8H = { ah: 'eax', ch: 'ecx', dh: 'edx', bh: 'ebx' };

function parseOperand(s0, env) {
    let s = s0.trim(), size = 0;
    let m = /^(byte|word|dword)\s+(.*)$/i.exec(s);
    if (m) { size = { byte: 1, word: 2, dword: 4 }[m[1].toLowerCase()]; s = m[2].trim(); }
    s = s.replace(/^(near|short)\s+/i, '');
    if (REG32.includes(s)) return { kind: 'reg', reg: s, size: 4, part: 'x' };
    if (REG16[s]) return { kind: 'reg', reg: REG16[s], size: 2, part: 'w' };
    if (REG8L[s]) return { kind: 'reg', reg: REG8L[s], size: 1, part: 'l' };
    if (REG8H[s]) return { kind: 'reg', reg: REG8H[s], size: 1, part: 'h' };
    m = /^\[(.*)\]$/.exec(s);
    if (m) {
        const mem = { kind: 'mem', size, base: null, index: null, scale: 1, disp: { c: 0, sym: null } };
        // terms of the address: registers (base, index*scale) and the rest (displacement)
        const inner = m[1].replace(/\s+/g, '');
        const terms = []; let depth = 0, cur = '', sign = '+';
        for (const ch of inner) {
            if (ch === '(') depth++;
            if (ch === ')') depth--;
            if ((ch === '+' || ch === '-') && depth === 0 && cur !== '') { terms.push(sign + cur); cur = ''; sign = ch; continue; }
            if ((ch === '+' || ch === '-') && depth === 0 && cur === '') { sign = sign === ch ? '+' : '-'; continue; }
            cur += ch;
        }
        if (cur !== '') terms.push(sign + cur);
        const dispParts = [];
        for (const t of terms) {
            const body = t.slice(1);
            let r;
            if (REG32.includes(body)) { if (t[0] === '-') throw new Error('negative register in ' + s0); if (!mem.base) mem.base = body; else if (!mem.index) mem.index = body; else throw new Error('three registers in ' + s0); continue; }
            if ((r = /^(e[a-z]{2})\*(\d)$/.exec(body)) && REG32.includes(r[1])) { mem.index = r[1]; mem.scale = Number(r[2]); continue; }
            if ((r = /^(\d)\*(e[a-z]{2})$/.exec(body)) && REG32.includes(r[2])) { mem.index = r[2]; mem.scale = Number(r[1]); continue; }
            dispParts.push(t);
        }
        if (dispParts.length) mem.disp = evalExpr(dispParts.join(''), env.constOf);
        return mem;
    }
    const v = evalExpr(s, env.constOf);
    return { kind: 'imm', value: v, size };
}

// ---- translation -------------------------------------------------------------------------------------------

const JCC = {
    o: ['of', false], no: ['of', true], b: ['cf', false], c: ['cf', false], nae: ['cf', false], ae: ['cf', true], nb: ['cf', true], nc: ['cf', true],
    e: ['zf', false], z: ['zf', false], ne: ['zf', true], nz: ['zf', true], be: ['cz', false], na: ['cz', false], a: ['cz', true], nbe: ['cz', true],
    s: ['sf', false], ns: ['sf', true], p: ['pf', false], pe: ['pf', false], np: ['pf', true], po: ['pf', true],
    l: ['lt', false], nge: ['lt', false], ge: ['lt', true], nl: ['lt', true], le: ['le', false], ng: ['le', false], g: ['le', true], nle: ['le', true],
};
const COND_READS = { of: OF, cf: CF, zf: ZF, cz: CF | ZF, sf: SF, pf: PF, lt: SF | OF, le: SF | OF | ZF };

// What an x86 line does to the flags, for the flag analysis: {read, write, split}
// split: the line ends an llasm procedure or calls out (a later consumer cannot use SR's tmpcnd).
function flagEffect(text) {
    const t = normalize(text); if (!t) return { read: 0, write: 0 };
    const [w0, ...restParts] = t.split(' '); const word = w0.toLowerCase(); const rest = restParts.join(' ');
    let m;
    if (word === 'host_hook') return { read: ALL, write: ALL, split: true };
    if (/^action_/i.test(word)) return { read: 0, write: 0 };
    if ((m = /^j(.+)$/.exec(word)) && JCC[m[1]]) return { read: COND_READS[JCC[m[1]][0]], write: 0, split: true };
    if ((m = /^set(.+)$/.exec(word)) && JCC[m[1]]) return { read: COND_READS[JCC[m[1]][0]], write: 0 };
    if ((m = /^cmov(.+)$/.exec(word)) && JCC[m[1]]) return { read: COND_READS[JCC[m[1]][0]], write: 0 };
    if (/^(jmp|call|ret|retn|jecxz)$/.test(word)) return { read: 0, write: ALL, split: true };
    if (/^loop/.test(word)) return { read: word === 'loop' ? 0 : ZF, write: 0, split: true };
    if (/^(add|sub|cmp|and|or|xor|test|neg|imul|mul|sar|shl|shr|sal|rol|ror|bt|bsf|bsr|scasb|scasw|scasd|cmpsb|cmpsw|cmpsd|div|idiv|popfd|popf|sahf)$/.test(word)) return { read: 0, write: ALL };
    if (/^(adc|sbb|rcl|rcr)$/.test(word)) return { read: CF, write: ALL };
    if (/^(inc|dec)$/.test(word)) return { read: 0, write: ALL & ~CF };
    if (/^(pushfd|pushf|lahf)$/.test(word)) return { read: ALL, write: 0 };
    if (/^(rep|repe|repz|repne|repnz)$/.test(word)) return /cmps|scas/.test(rest) ? { read: 0, write: ALL } : { read: 0, write: 0 };
    if (/^(stc|clc|cmc)$/.test(word)) return { read: word === 'cmc' ? CF : 0, write: CF };
    if (/^(int|into)$/.test(word)) return { read: ALL, write: ALL, split: true };
    if (/^f/.test(word)) return { read: 0, write: 0 };   // x87 (fcomi is not used)
    return { read: 0, write: 0 };
}

function newTemp(state) { const t = 'tmp' + (10 + state.temps++); if (state.temps > 9) throw new Error('out of temporaries'); return t; }

// Translates one x86 instruction. env: { resolve(sym) -> {name, kind:'proc'|'data'|'extern'}, constOf(sym),
// label(prefix) -> new procedure name }. -> { ll: [lines], terminal, kind }
function translate(text, env) {
    const st = { temps: 0 };
    const ll = [];
    const t = normalize(text);
    const sp = t.indexOf(' ');
    let word = (sp < 0 ? t : t.slice(0, sp)).toLowerCase();
    let argText = sp < 0 ? '' : t.slice(sp + 1).trim();
    let prefix = '';
    if (/^(rep|repe|repz|repne|repnz)$/.test(word)) { prefix = word; const s2 = argText.indexOf(' '); word = (s2 < 0 ? argText : argText.slice(0, s2)).toLowerCase(); argText = s2 < 0 ? '' : argText.slice(s2 + 1); }
    if (/^action_/i.test(word)) return { ll: [t], terminal: false };
    if (word === 'host_hook') return { ll: ['HOST_HOOK ' + argText], terminal: false };
    const args = argText === '' ? [] : splitArgs(argText);
    const ops = args.map(a => parseOperand(a, env));

    const sym = (name) => env.resolve(name);
    function constText(v) {               // a constant without symbol
        if (v.sym) throw new Error('address where a number is needed: ' + t);
        return String(v.c >>> 0 === v.c ? (v.c > 9 ? '0x' + v.c.toString(16) : v.c) : '0x' + (v.c >>> 0).toString(16));
    }
    function addrValue(v) {               // a value with a symbol: into a temporary
        if (!v.sym) return constText(v);
        const r = sym(v.sym);
        if (!v.c) return r.name;
        const tmp = newTemp(st);
        ll.push(`mov ${tmp}, ${r.name}`, `add ${tmp}, ${tmp}, ${constText({ c: v.c, sym: null })}`);
        return tmp;
    }
    function address(o) {                 // a memory operand's address: a name, or tmpadr
        const d = o.disp;
        if (!o.base && !o.index) {
            if (d.sym && !d.c) return sym(d.sym).name;
            if (!d.sym) return constText(d);
        }
        let first = true;
        const addTo = (v) => { if (first) { ll.push(`mov tmpadr, ${v}`); first = false; } else ll.push(`add tmpadr, tmpadr, ${v}`); };
        if (d.sym) addTo(sym(d.sym).name);
        if (o.base) addTo(o.base);
        if (o.index) {
            if (o.scale === 1) addTo(o.index);
            else { const tmp = newTemp(st); ll.push(`shl ${tmp}, ${o.index}, ${Math.log2(o.scale)}`); addTo(tmp); }
        }
        if (d.c) { if (first) { ll.push(`mov tmpadr, ${constText(d)}`); first = false; } else ll.push(`add tmpadr, tmpadr, ${constText({ c: d.c, sym: null })}`); }
        return 'tmpadr';
    }
    function sizeOf(...os) { for (const o of os) if (o && o.size) return o.size; throw new Error('operand size unknown: ' + t); }
    function read(o, size) {              // value of o, zero-extended to 32 bits, in a register/temp/constant
        if (o.kind === 'imm') {
            if (o.value.sym) { const v = addrValue(o.value); if (/^tmp/.test(v)) return v; const tmp = newTemp(st); ll.push(`mov ${tmp}, ${v}`); return tmp; }
            const v = size === 4 ? o.value.c >>> 0 : (o.value.c & (size === 2 ? 0xffff : 0xff));
            return String(v);
        }
        if (o.kind === 'reg') {
            if (o.part === 'x') return o.reg;
            const tmp = newTemp(st);
            if (o.part === 'w') ll.push(`and ${tmp}, ${o.reg}, 0xffff`);
            else if (o.part === 'l') ll.push(`and ${tmp}, ${o.reg}, 0xff`);
            else { ll.push(`lshr ${tmp}, ${o.reg}, 8`, `and ${tmp}, ${tmp}, 0xff`); }
            return tmp;
        }
        const a = address(o);
        const tmp = newTemp(st);
        const s = size || o.size;
        ll.push(`${s === 1 ? 'load8z' : s === 2 ? 'load16z' : 'load'} ${tmp}, ${a}, 1`);
        return tmp;
    }
    function write(o, value, size) {      // value (zero-extended register/temp/constant) into o
        if (o.kind === 'reg') {
            if (o.part === 'x') { if (value !== o.reg) ll.push(`mov ${o.reg}, ${value}`); return; }
            if (/^\d/.test(value)) { const c = newTemp(st); ll.push(`mov ${c}, ${value}`); value = c; }   // llasm: a constant only as the last operand
            if (o.part === 'w') { const tmp = newTemp(st); ll.push(`and ${tmp}, ${value}, 0xffff`, `and ${o.reg}, ${o.reg}, 0xffff0000`, `or ${o.reg}, ${o.reg}, ${tmp}`); return; }
            if (o.part === 'l') { ll.push(/^\d|^0x/.test(value) ? `and ${o.reg}, ${o.reg}, 0xffffff00` : `ins8ll ${o.reg}, ${o.reg}, ${value}`); if (/^\d|^0x/.test(value) && Number(value) & 0xff) ll.push(`or ${o.reg}, ${o.reg}, ${Number(value) & 0xff}`); return; }
            { const tmp = newTemp(st); ll.push(`and ${tmp}, ${value}, 0xff`, `shl ${tmp}, ${tmp}, 8`, `and ${o.reg}, ${o.reg}, 0xffff00ff`, `or ${o.reg}, ${o.reg}, ${tmp}`); return; }
        }
        if (o.kind !== 'mem') throw new Error('cannot write to ' + JSON.stringify(o) + ': ' + t);
        const s = size || o.size;
        const a = address(o);
        ll.push(`${s === 1 ? 'store8' : s === 2 ? 'store16' : 'store'} ${value}, ${a}, 1`);
    }
    function mask(size) { return size === 4 ? '0xffffffff' : size === 2 ? '0xffff' : '0xff'; }
    function signBit(size) { return size === 4 ? '0x80000000' : size === 2 ? '0x8000' : '0x80'; }
    // CF, ZF, SF, OF of an operation on size-bit values a, b with result r (r masked to size)
    function flags(kind, a, b, r, size, keepCF) {
        const w = newTemp(st), u = newTemp(st);
        ll.push(`and eflags, eflags, ${keepCF ? '~(ZF|SF|OF)' : '~(CF|ZF|SF|OF)'}`);
        ll.push(`cmovz ${r}, ${w}, ZF, 0`, `or eflags, eflags, ${w}`);
        const top = size * 8 - 1;
        ll.push(`and ${w}, ${r}, ${signBit(size)}`);
        if (top > 7) ll.push(`lshr ${w}, ${w}, ${top - 7}`);
        ll.push(`or eflags, eflags, ${w}`);
        if (kind === 'logic') return;
        if (!keepCF) {
            if (kind === 'add') ll.push(`cmovult ${r}, ${a}, ${w}, CF, 0`);
            else if (kind === 'sub') ll.push(`cmovult ${a}, ${b}, ${w}, CF, 0`);
            else if (kind === 'neg') ll.push(`cmovz ${a}, ${w}, 0, CF`);
            ll.push(`or eflags, eflags, ${w}`);
        }
        if (kind === 'add') ll.push(`xor ${w}, ${a}, ${r}`, `xor ${u}, ${r}, ${b}`, `and ${w}, ${w}, ${u}`);
        else if (kind === 'sub') ll.push(`xor ${w}, ${a}, ${b}`, `xor ${u}, ${a}, ${r}`, `and ${w}, ${w}, ${u}`);
        else if (kind === 'neg') ll.push(`and ${w}, ${a}, ${r}`);
        ll.push(`and ${w}, ${w}, ${signBit(size)}`);
        if (top > 11) ll.push(`lshr ${w}, ${w}, ${top - 11}`); else if (top < 11) ll.push(`shl ${w}, ${w}, ${11 - top}`);
        ll.push(`or eflags, eflags, ${w}`);
    }
    function condition(cc) {              // -> [temp, jumpIfNonZero]
        const [what, negate] = JCC[cc];
        const tmp = newTemp(st);
        switch (what) {
        case 'of': ll.push(`and ${tmp}, eflags, OF`); break;
        case 'cf': ll.push(`and ${tmp}, eflags, CF`); break;
        case 'zf': ll.push(`and ${tmp}, eflags, ZF`); break;
        case 'cz': ll.push(`and ${tmp}, eflags, CF|ZF`); break;
        case 'sf': ll.push(`and ${tmp}, eflags, SF`); break;
        case 'pf': ll.push(`and ${tmp}, eflags, PF`); break;
        case 'lt': ll.push(`lshr ${tmp}, eflags, OF_SHIFT - SF_SHIFT`, `xor ${tmp}, ${tmp}, eflags`, `and ${tmp}, ${tmp}, SF`); break;
        case 'le': { const z = newTemp(st); ll.push(`lshr ${tmp}, eflags, OF_SHIFT - SF_SHIFT`, `xor ${tmp}, ${tmp}, eflags`, `and ${tmp}, ${tmp}, SF`, `and ${z}, eflags, ZF`, `or ${tmp}, ${tmp}, ${z}`); break; }
        }
        return [tmp, !negate];
    }
    function target(o) {                  // a jump/call target: procedure name or a register/temp
        if (o.kind === 'imm') { if (!o.value.sym || o.value.c) throw new Error('jump target is not a label: ' + t); const r = sym(o.value.sym); if (r.kind !== 'proc') throw new Error('jump to a non-procedure ' + o.value.sym + ': ' + t); return r.name; }
        return read(o, 4);
    }
    const done = (extra = {}) => Object.assign({ ll, terminal: false }, extra);
    let m;

    switch (word) {
    case 'nop': return done();
    case 'mov': {
        const size = sizeOf(ops[0], ops[1]);
        if (ops[0].kind === 'reg' && ops[0].part === 'x' && ops[1].kind === 'mem') {
            const a = address(ops[1]); ll.push(`load ${ops[0].reg}, ${a}, 1`); return done();
        }
        write(ops[0], read(ops[1], size), size); return done();
    }
    case 'movzx': case 'movsx': {
        const size = ops[1].size || sizeOf(ops[1]);
        let v = read(ops[1], size);
        if (word === 'movsx') { const tmp = newTemp(st); ll.push(`${size === 1 ? 'ext8s' : 'ext16s'} ${tmp}, ${v}`); v = tmp; }
        write(ops[0], v, ops[0].size); return done();
    }
    case 'lea': {
        const a = address(ops[1]);
        write(ops[0], a, 4); return done();
    }
    case 'xchg': {
        const size = sizeOf(ops[0], ops[1]);
        const a = read(ops[0], size), b = read(ops[1], size);
        const ta = newTemp(st); ll.push(`mov ${ta}, ${a}`);
        write(ops[0], b, size); write(ops[1], ta, size); return done();
    }
    case 'add': case 'sub': case 'cmp': case 'and': case 'or': case 'xor': case 'test': case 'adc': case 'sbb': {
        const size = sizeOf(ops[0], ops[1]);
        const a = read(ops[0], size);
        let b = read(ops[1], size);
        const r = newTemp(st);
        const opw = { add: 'add', adc: 'add', sub: 'sub', sbb: 'sub', cmp: 'sub', and: 'and', test: 'and', or: 'or', xor: 'xor' }[word];
        // adc / sbb: r = a +- (b + CF); OF from a, b and r, CF also set when the carry in makes r wrap to a
        // (adc: r == a, sbb: a == b), which b + CF alone would miss when it wraps
        let carry = null, b2 = b;
        if (word === 'adc' || word === 'sbb') { carry = newTemp(st); ll.push(`and ${carry}, eflags, CF`); b2 = newTemp(st); ll.push(`add ${b2}, ${carry}, ${b}`); }
        ll.push(`${opw} ${r}, ${a}, ${b2}`);
        if (size < 4) ll.push(`and ${r}, ${r}, ${mask(size)}`);
        flags(opw === 'add' ? 'add' : opw === 'sub' ? 'sub' : 'logic', a, b, r, size);
        if (carry) {
            const w = newTemp(st);
            ll.push(word === 'adc' ? `cmoveq ${r}, ${a}, ${w}, CF, 0` : `cmoveq ${a}, ${b}, ${w}, CF, 0`, `and ${w}, ${w}, ${carry}`, `or eflags, eflags, ${w}`);
        }
        if (word !== 'cmp' && word !== 'test') write(ops[0], r, size);
        return done();
    }
    case 'inc': case 'dec': case 'neg': case 'not': {
        const size = sizeOf(ops[0]);
        const a = read(ops[0], size);
        const r = newTemp(st);
        if (word === 'not') { ll.push(`xor ${r}, ${a}, ${mask(size)}`); write(ops[0], r, size); return done(); }
        if (word === 'neg') ll.push(`sub ${r}, 0, ${a}`);
        else ll.push(`${word === 'inc' ? 'add' : 'sub'} ${r}, ${a}, 1`);
        if (size < 4) ll.push(`and ${r}, ${r}, ${mask(size)}`);
        if (word === 'neg') flags('neg', a, '0', r, size);
        else flags(word === 'inc' ? 'add' : 'sub', a, '1', r, size, true);
        write(ops[0], r, size); return done();
    }
    case 'shl': case 'sal': case 'shr': case 'sar': {
        const size = sizeOf(ops[0]);
        if (ops[1].kind !== 'imm' || ops[1].value.sym) throw new Error('shift by a register is not supported: ' + t);
        const n = ops[1].value.c & 31;
        if (!n) return done();
        let a = read(ops[0], size);
        if (word === 'sar' && size < 4) { const s = newTemp(st); ll.push(`${size === 1 ? 'ext8s' : 'ext16s'} ${s}, ${a}`); a = s; }
        const r = newTemp(st), c = newTemp(st);
        const op = word === 'sar' ? 'ashr' : word === 'shr' ? 'lshr' : 'shl';
        ll.push(`${op} ${r}, ${a}, ${n}`);
        if (size < 4) ll.push(`and ${r}, ${r}, ${mask(size)}`);
        if (op === 'shl') { ll.push(`lshr ${c}, ${a}, ${size * 8 - n}`); } else { ll.push(`lshr ${c}, ${a}, ${n - 1}`); }
        ll.push(`and ${c}, ${c}, 1`);
        flags('logic', a, '0', r, size);
        ll.push(`or eflags, eflags, ${c}`);
        if (n === 1 && op !== 'ashr') {   // OF: shl: top bit of the result xor CF; shr: top bit of the operand
            const o = newTemp(st);
            if (op === 'shl') ll.push(`lshr ${o}, ${r}, ${size * 8 - 1}`, `xor ${o}, ${o}, ${c}`); else ll.push(`lshr ${o}, ${a}, ${size * 8 - 1}`);
            ll.push(`and ${o}, ${o}, 1`, `shl ${o}, ${o}, OF_SHIFT`, `or eflags, eflags, ${o}`);
        }
        write(ops[0], r, size); return done();
    }
    case 'imul': {
        if (ops.length === 1) throw new Error('one-operand imul is not supported: ' + t);
        const size = sizeOf(ops[0]);
        if (size !== 4) throw new Error('imul below 32 bits is not supported: ' + t);
        const a = read(ops.length === 3 ? ops[1] : ops[0], 4), b = read(ops.length === 3 ? ops[2] : ops[1], 4);
        const lo = newTemp(st), hi = newTemp(st), s = newTemp(st);
        ll.push(`imul ${lo}, ${hi}, ${a}, ${b}`, `ashr ${s}, ${lo}, 31`, `and eflags, eflags, ~(CF|ZF|SF|OF)`,
                `cmoveq ${hi}, ${s}, ${s}, 0, CF|OF`, `or eflags, eflags, ${s}`);
        write(ops[0], lo, 4); return done();
    }
    case 'mul': case 'div': case 'idiv': {
        const size = sizeOf(ops[0]);
        if (size !== 4) throw new Error(word + ' below 32 bits is not supported: ' + t);
        const v = read(ops[0], 4);
        if (word === 'mul') { ll.push(`umul eax, edx, eax, ${v}`); const s = newTemp(st); ll.push(`and eflags, eflags, ~(CF|OF)`, `cmovz edx, ${s}, 0, CF|OF`, `or eflags, eflags, ${s}`); }
        else ll.push(`${word === 'div' ? 'DIV_64' : 'IDIV_64'} ${v}`);   // edx:eax (the _ZE/_SE forms assume edx is only eax's extension)
        return done();
    }
    case 'bt': {                        // CF = the bit; a memory bit string reaches past the dword
        const v = newTemp(st), b = newTemp(st);
        if (ops[0].kind === 'mem' && ops[1].kind === 'reg') {
            const off = read(ops[1], 4);
            const a = address(ops[0]);
            const d = newTemp(st);
            ll.push(`ashr ${d}, ${off}, 5`, `shl ${d}, ${d}, 2`, `add ${d}, ${d}, ${a}`, `load ${v}, ${d}, 1`, `and ${b}, ${off}, 31`);
        } else {
            ll.push(`mov ${v}, ${read(ops[0], 4)}`);
            if (ops[1].kind === 'imm') ll.push(`mov ${b}, ${ops[1].value.c & 31}`); else ll.push(`and ${b}, ${read(ops[1], 4)}, 31`);
        }
        ll.push(`lshr ${v}, ${v}, ${b}`, `and ${v}, ${v}, 1`, `and eflags, eflags, ~CF`, `or eflags, eflags, ${v}`);
        return done();
    }
    case 'cdq': ll.push('ashr edx, eax, 31'); return done();
    case 'cwde': { const tmp = newTemp(st); ll.push(`ext16s ${tmp}, eax`, `mov eax, ${tmp}`); return done(); }
    case 'cld': ll.push('and eflags, eflags, ~DF'); return done();
    case 'std': ll.push('or eflags, eflags, DF'); return done();
    case 'clc': ll.push('and eflags, eflags, ~CF'); return done();
    case 'stc': ll.push('or eflags, eflags, CF'); return done();
    case 'push': {
        if (ops[0].kind === 'imm' && ops[0].value.sym) { ll.push(`PUSH ${addrValue(ops[0].value)}`); return done(); }
        if (ops[0].kind === 'imm' && !ops[0].value.sym) { ll.push(`PUSH ${constText({ c: ops[0].value.c, sym: null })}`); return done(); }
        if (ops[0].kind === 'reg' && ops[0].part !== 'x') throw new Error('16-bit push is not supported: ' + t);
        ll.push(`PUSH ${read(ops[0], 4)}`); return done();
    }
    case 'pop': {
        if (ops[0].kind === 'reg') { if (ops[0].part !== 'x') throw new Error('16-bit pop: ' + t); ll.push(`POP ${ops[0].reg}`); return done(); }
        const tmp = newTemp(st); ll.push(`POP ${tmp}`); write(ops[0], tmp, 4); return done();
    }
    case 'pushad': ll.push('PUSHAD'); return done();
    case 'popad': ll.push('POPAD'); return done();
    case 'pushfd': ll.push('PUSHFD'); return done();
    case 'popfd': ll.push('POPFD'); return done();
    case 'movsb': case 'movsw': case 'movsd': case 'stosb': case 'stosw': case 'stosd': {
        if (prefix === 'rep') { ll.push(`REP_${word.toUpperCase()}`); return done(); }
        if (prefix) throw new Error(prefix + ' ' + word + ' is not supported');
        const s = { b: 1, w: 2, d: 4 }[word.slice(-1)];
        const step = newTemp(st), v = newTemp(st);
        if (word.startsWith('movs')) ll.push(`${s === 1 ? 'load8z' : s === 2 ? 'load16z' : 'load'} ${v}, esi, 1`, `${s === 1 ? 'store8' : s === 2 ? 'store16' : 'store'} ${v}, edi, 1`);
        else ll.push(`${s === 1 ? 'store8' : s === 2 ? 'store16' : 'store'} eax, edi, 1`);
        ll.push(`and ${step}, eflags, DF`, `cmovz ${step}, ${step}, ${s}, -${s}`);
        if (word.startsWith('movs')) ll.push(`add esi, esi, ${step}`);
        ll.push(`add edi, edi, ${step}`);
        return done();
    }
    case 'jmp': {
        const to = target(ops[0]);
        ll.push(`tcall ${to}`); return done({ terminal: true, jump: to });
    }
    case 'call': {
        if (ops[0].kind === 'imm' && ops[0].value.sym === 'SR_CheckTimer') { ll.push('call SR_CheckTimer'); return done(); }   // a timer checkpoint
        if (ops[0].kind === 'imm' && ops[0].value.sym && !ops[0].value.c && sym(ops[0].value.sym).kind === 'extern') {
            // a C function called from the listing (cdecl): a generated wrapper takes its arguments
            // from the game's stack (build-llasm.ps1, ll_ccall_<name>)
            const name = sym(ops[0].value.sym).name;
            if (env.ccall) env.ccall(name);
            ll.push(`call ll_ccall_${name} $`);
            return done();
        }
        const to = target(ops[0]);
        const back = env.label('ll_ret');
        ll.push(`PUSH ${back}`, `tcall ${to}`);
        return done({ terminal: true, call: to, next: back });
    }
    case 'ret': case 'retn': {
        const tmp = newTemp(st);
        ll.push(`POP ${tmp}`);
        if (ops.length) ll.push(`add esp, esp, ${constText(ops[0].value)}`);
        ll.push(`tcall ${tmp}`);
        return done({ terminal: true });
    }
    case 'int': ll.push(`INT ${constText(ops[0].value)}`); return done();
    }
    if ((m = /^j(.+)$/.exec(word)) && JCC[m[1]]) {
        const to = target(ops[0]);
        if (/^tmp|^e/.test(to)) throw new Error('conditional jump to a register: ' + t);
        const [c, ifNonZero] = condition(m[1]);
        ll.push(`${ifNonZero ? 'ctcallnz' : 'ctcallz'} ${c}, ${to}`);
        return done({ jump: to });
    }
    if ((m = /^set(.+)$/.exec(word)) && JCC[m[1]]) {
        const [c, ifNonZero] = condition(m[1]);
        const v = newTemp(st);
        ll.push(`cmovz ${c}, ${v}, ${ifNonZero ? 0 : 1}, ${ifNonZero ? 1 : 0}`);
        write(ops[0], v, 1); return done();
    }
    throw new Error('instruction not supported by the translator: ' + t);
}

module.exports = { CF, PF, AF, ZF, SF, OF, ALL, ARITH, normalize, classify, splitArgs, evalExpr, parseData, newContext, preprocess, flagEffect, translate, parseOperand };
