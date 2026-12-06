// port-patches.js: carries the changes the patch scripts (source\patches) make to the x86 listing
// over to SR's llasm listing of the same JA.EXE. Run by source\build\build-llasm.ps1.
//
//   node port-patches.js <pre> <post> <in> [report]
//     <pre>   the x86 listing before the patches (seg01.inc, seg02.inc, ja.asm; build-and-probe.ps1
//             -PrePatch), <post> the same after them, <in> the llasm listing (seg01_code.llinc,
//             seg01_data.llinc, seg02_data.llinc, ja.llasm), changed in place; also writes
//             <in>\patches.llinc (declarations and the patches' own data) and <in>\exports.txt (the
//             names C uses for labels of the listing: "name symbol offset").
//
// How. The patches are written once, against the x86 listing. The x86 listing before and after
// them is diffed line by line. SR's llasm listing carries every x86 instruction as a comment line
// (";mov al, [loc_92DD4]") in front of its llasm form, so every x86 line before the patches is
// matched to its place in the llasm listing (labels to procedures, data by address). Lines the
// patches kept keep SR's llasm; lines they added, and kept lines whose SR form no longer fits (see
// "Flags"), are translated here from x86 to llasm (x86.js: the instruction subset the patches use,
// after NASM's %define, %macro, %if and local labels are expanded here).
//
// Flags. SR's llasm computes only the flags a later instruction reads, often into the temporary
// tmpcnd, which lives inside one llasm procedure. Translated instructions always write CF, ZF, SF
// and OF into eflags and read conditions from eflags. Where a patch puts something between an
// original flag producer and its consumer that may change the flags or split the procedure (a new
// label, a call, a jump, a hook), or where a translated instruction reads flags an original one
// produced, both ends are translated instead of using SR's form. PF and AF are not computed by
// translated instructions (they keep their previous value).
'use strict';
const fs = require('fs');
const path = require('path');
const X86 = require('./x86.js');

const report = [];
function note(s) { report.push(s); }
function fail(s) { throw new Error(s); }
function readLines(file) { return fs.readFileSync(file, 'latin1').replace(/\r\n/g, '\n').replace(/\n$/, '').split('\n'); }

// ---- line diff (patience diff with an LCS fallback) ------------------------------------------------

function diffLines(a, b) {
    const ops = [];   // in order: {op:'keep', a, b} | {op:'del', a} | {op:'ins', b}
    function lcs(a0, a1, b0, b1) {
        const n = a1 - a0, m = b1 - b0;
        if (n === 0) { for (let j = b0; j < b1; j++) ops.push({ op: 'ins', b: j }); return; }
        if (m === 0) { for (let i = a0; i < a1; i++) ops.push({ op: 'del', a: i }); return; }
        if (n * m > 30e6) {
            note(`diff: unmatched block of ${n} x ${m} lines treated as replaced`);
            for (let i = a0; i < a1; i++) ops.push({ op: 'del', a: i });
            for (let j = b0; j < b1; j++) ops.push({ op: 'ins', b: j });
            return;
        }
        const w = m + 1, t = new Uint32Array((n + 1) * w);
        for (let i = n - 1; i >= 0; i--)
            for (let j = m - 1; j >= 0; j--)
                t[i * w + j] = a[a0 + i] === b[b0 + j] ? t[(i + 1) * w + j + 1] + 1 : Math.max(t[(i + 1) * w + j], t[i * w + j + 1]);
        let i = 0, j = 0;
        while (i < n && j < m) {
            if (a[a0 + i] === b[b0 + j]) { ops.push({ op: 'keep', a: a0 + i, b: b0 + j }); i++; j++; }
            else if (t[(i + 1) * w + j] >= t[i * w + j + 1]) { ops.push({ op: 'del', a: a0 + i }); i++; }
            else { ops.push({ op: 'ins', b: b0 + j }); j++; }
        }
        for (; i < n; i++) ops.push({ op: 'del', a: a0 + i });
        for (; j < m; j++) ops.push({ op: 'ins', b: b0 + j });
    }
    function patience(a0, a1, b0, b1) {
        while (a0 < a1 && b0 < b1 && a[a0] === b[b0]) { ops.push({ op: 'keep', a: a0, b: b0 }); a0++; b0++; }
        let ae = a1, be = b1;
        while (ae > a0 && be > b0 && a[ae - 1] === b[be - 1]) { ae--; be--; }
        if (a0 < ae && b0 < be) {
            const ca = new Map(), cb = new Map();
            for (let i = a0; i < ae; i++) ca.set(a[i], ca.has(a[i]) ? -1 : i);
            for (let j = b0; j < be; j++) cb.set(b[j], cb.has(b[j]) ? -1 : j);
            const pairs = [];
            for (let j = b0; j < be; j++) { const i = ca.get(b[j]); if (i !== undefined && i >= 0 && cb.get(b[j]) === j) pairs.push([i, j]); }
            const tails = [], prev = new Array(pairs.length);
            for (let k = 0; k < pairs.length; k++) {
                let lo = 0, hi = tails.length;
                while (lo < hi) { const mid = (lo + hi) >> 1; if (pairs[tails[mid]][0] < pairs[k][0]) lo = mid + 1; else hi = mid; }
                prev[k] = lo > 0 ? tails[lo - 1] : -1;
                tails[lo] = k;
            }
            const chain = [];
            for (let k = tails.length ? tails[tails.length - 1] : -1; k >= 0; k = prev[k]) chain.push(pairs[k]);
            chain.reverse();
            if (!chain.length) lcs(a0, ae, b0, be);
            else {
                let pa = a0, pb = b0;
                for (const [i, j] of chain) { patience(pa, i, pb, j); ops.push({ op: 'keep', a: i, b: j }); pa = i + 1; pb = j + 1; }
                patience(pa, ae, pb, be);
            }
        } else lcs(a0, ae, b0, be);
        for (let k = 0; ae + k < a1; k++) ops.push({ op: 'keep', a: ae + k, b: be + k });
    }
    patience(0, a.length, 0, b.length);
    return ops;
}

// ---- llasm code: procedures and instruction groups ---------------------------------------------------

function parseLlasmCode(lines) {
    const procs = [];
    let proc = null, group = null, afterBlank = false;
    for (const line of lines) {
        const t = line.trim().startsWith(';') ? line.trim() : line.replace(/;.*$/, '').trim();   // code lines may end in a comment
        if (t.startsWith('proc ')) {
            proc = { name: t.split(/\s+/)[1], header: t, groups: [], tail: [] };
            procs.push(proc); group = null; afterBlank = false; continue;
        }
        if (t === 'endp') { proc = null; group = null; continue; }
        if (!proc) { if (t) fail('llasm code outside a procedure: ' + t); continue; }
        if (t === '') { afterBlank = true; continue; }
        if (t.startsWith(';')) {
            // (a profile replacement explains itself in parentheses: "call esi (tile program: ...)")
            const x86 = t.slice(1).split(';').map(s => X86.normalize(s).replace(/ \((?=[^)]*\s)[^)]*\)?$/, '')).filter(s => s);
            group = { x86, ll: [] }; proc.groups.push(group); afterBlank = false; continue;
        }
        if (afterBlank || !group) {
            if (!proc.tail.length && group && /^tcall \S+$/.test(t)) { proc.tail.push(t); continue; }
            group = { x86: [], ll: [...proc.tail, t] }; proc.tail = []; proc.groups.push(group); afterBlank = false; continue;
        }
        group.ll.push(t);
    }
    for (let p = 0; p < procs.length; p++) {
        const pr = procs[p];
        if (pr.tail.length === 1 && p + 1 < procs.length && pr.tail[0] === 'tcall ' + procs[p + 1].name) pr.tail = [];
        else if (pr.tail.length) { pr.groups.push({ x86: [], ll: pr.tail }); pr.tail = []; }
    }
    return procs;
}

// ---- llasm data: lines with addresses ------------------------------------------------------------------

function parseLlasmData(lines, base) {
    // each line: {text, addr (of its first byte), size}; dlabel lines size 0
    const out = []; let addr = base;
    for (const line of lines) {
        const t = line.trim();
        const item = { text: line, addr, size: 0 };
        let m;
        if ((m = /^dlabel (\S+)/.exec(t))) {
            const lm = /^loc_([0-9A-F]+)$/.exec(m[1]);
            if (lm) { addr = parseInt(lm[1], 16); item.addr = addr; }
            item.label = m[1];
        } else if ((m = /^db (\S+)(?: dup (\S+))?$/.exec(t))) item.size = m[2] ? Number(m[2]) : 1;
        else if (/^daddr /.test(t)) item.size = 4;
        else if ((m = /^dalign (\d+)$/.exec(t))) item.size = (Number(m[1]) - addr % Number(m[1])) % Number(m[1]);
        else if ((m = /^dskip (\d+)$/.exec(t))) item.size = Number(m[1]);
        addr += item.size;
        out.push(item);
    }
    return out;
}

// ---- main ---------------------------------------------------------------------------------------------

function main(preDir, postDir, inDir, reportFile) {
    const pre = { s1: readLines(path.join(preDir, 'seg01.inc')), s2: readLines(path.join(preDir, 'seg02.inc')), asm: readLines(path.join(preDir, 'ja.asm')) };
    const post = { s1: readLines(path.join(postDir, 'seg01.inc')), s2: readLines(path.join(postDir, 'seg02.inc')), asm: readLines(path.join(postDir, 'ja.asm')) };
    const codeLines = readLines(path.join(inDir, 'seg01_code.llinc'));
    const data1Lines = readLines(path.join(inDir, 'seg01_data.llinc'));
    const data2Lines = readLines(path.join(inDir, 'seg02_data.llinc'));
    const mainLines = readLines(path.join(inDir, 'ja.llasm'));

    // names: SR's global aliases (define loc_X name) and the profile's external procedures
    const defineMap = new Map();
    for (const l of mainLines) { const m = /^define (\S+) (\S+)$/.exec(l.trim()); if (m) defineMap.set(m[1], m[2]); }

    const procs = parseLlasmCode(codeLines);
    const procIndex = new Map(procs.map((p, i) => [p.name, i]));
    note(`llasm: ${procs.length} procedures, ${procs.reduce((n, p) => n + p.groups.length, 0)} instruction groups`);

    // ---- align the x86 listing before the patches with the llasm code -----------------------------
    const S = [];                       // flattened llasm stream
    procs.forEach((p, pi) => {
        S.push({ proc: pi });
        p.groups.forEach((g, gi) => {
            if (!g.x86.length) S.push({ orphan: true, p: pi, g: gi });
            g.x86.forEach((text, k) => S.push({ p: pi, g: gi, k, text }));
        });
    });
    const sIndexOfProc = new Map(); S.forEach((e, i) => { if (e.proc !== undefined) sIndexOfProc.set(e.proc, i); });
    function procOfLabel(name) {
        for (const n of [name, defineMap.get(name), name.startsWith('_') ? name.slice(1) : null])
            if (n && procIndex.has(n)) return procIndex.get(n);
        return undefined;
    }
    const preCls = pre.s1.map(l => X86.classify(l));
    // the profile's external procedures: SR's llasm comments name them (call win_register_timer)
    const extMap = new Map();
    for (const l of readLines(path.join(__dirname, 'profile', 'external_procedures.sci'))) { const m = /^(loc_[0-9A-F]+),(\w+)/.exec(l); if (m) extMap.set(m[1], m[2]); }
    const norm = (text) => text.replace(/\bloc_[0-9A-F]+\b/g, w => extMap.get(w) || w);
    const unitOfPre = new Array(pre.s1.length).fill(null);   // pre line -> unit
    const units = [];
    function newUnit(kind) { const u = { kind, pre: [], items: [], after: [] }; units.push(u); return u; }
    let j = 0, lastUnit = newUnit('start');
    const groupUnit = new Map();       // "p:g" -> unit
    let unaligned = 0, unalignedRegions = 0;
    function attachAnchored() {        // stream entries without an x86 line of their own follow the last unit
        while (j < S.length && S[j].text === undefined) {
            const e = S[j];
            if (e.proc !== undefined) lastUnit.after.push({ proc: e.proc });
            else lastUnit.after.push({ group: [e.p, e.g] });
            j++;
        }
    }
    // the routines the llasm build has in C (host-routines.txt): their x86 lines form one 'host' unit
    // each and are kept out of the alignment (SR's llasm has nothing for them; matched line by line,
    // a routine's prologue would take the next routine's)
    const hostUnitOf = new Map();       // pre line -> its host unit
    for (const l of readLines(path.join(__dirname, 'host-routines.txt'))) {
        if (!l.trim() || l.startsWith('#')) continue;
        const [first, after] = l.trim().split(/\s+/);
        const start = preCls.findIndex(c => c.kind === 'label' && c.name === first);
        const end = preCls.findIndex(c => c.kind === 'label' && c.name === after);
        if (start < 0 || end <= start) fail(`host-routines.txt: ${first} .. ${after} not found in the x86 listing`);
        const u = { kind: 'host', pre: [], items: [], after: [], text: `${first} (in C)` };
        for (let k = start; k < end; k++) hostUnitOf.set(k, u);
    }
    for (let i = 0; i < pre.s1.length; i++) {
        const c = preCls[i];
        const host = hostUnitOf.get(i);
        if (host) {
            if (!host.added) { host.added = true; units.push(host); }
            if (c.kind === 'label' || c.kind === 'instr') { host.pre.push(i); unitOfPre[i] = host; }
            continue;
        }
        if (c.kind === 'label') {
            const p = procOfLabel(c.name);
            const u = newUnit('label'); u.pre.push(i); unitOfPre[i] = u; u.label = c.name;
            if (p !== undefined) {
                const si = sIndexOfProc.get(p);
                u.proc = p;
                if (si >= j) {
                    // stream entries before it without x86 lines: anchored to what came before
                    while (j < si && S[j].text === undefined) { attachAnchored(); }
                    if (j < si) {      // llasm groups with no x86 counterpart: they stay with the previous unit
                        while (j < si) {
                            const e = S[j];
                            if (e.text !== undefined && !lastUnit.after.some(a => a.group && a.group[0] === e.p && a.group[1] === e.g)) lastUnit.after.push({ group: [e.p, e.g], unmatched: true });
                            else if (e.proc !== undefined) lastUnit.after.push({ proc: e.proc });
                            j++;
                        }
                        note(`align: llasm groups before ${c.name} without x86 lines`);
                    }
                    u.items.push({ proc: p }); j = si + 1;
                }
            }
            lastUnit = u;
            continue;
        }
        if (c.kind !== 'instr') continue;
        attachAnchored();
        const e = S[j];
        if (e && e.text === norm(c.text)) {
            const key = e.p + ':' + e.g;
            let u = groupUnit.get(key);
            if (!u) { u = newUnit('group'); u.items.push({ group: [e.p, e.g] }); groupUnit.set(key, u); }
            u.pre.push(i); unitOfPre[i] = u; lastUnit = u; j++;
            continue;
        }
        // mismatch (the two profiles' replacements differ here). First a short gap on either side
        // after which three lines match again (no label inside), else up to the next label both have.
        {
            const PI = [];
            for (let k = i; k < pre.s1.length && PI.length < 64; k++) { if (preCls[k].kind === 'label') break; if (preCls[k].kind === 'instr') PI.push(k); }
            const SJ = [];
            for (let k = j; k < S.length && SJ.length < 64; k++) { if (S[k].proc !== undefined) break; if (S[k].text !== undefined) SJ.push(k); }
            let best = null;
            for (let sum = 1; sum < 60 && !best; sum++)
                for (let da = 0; da <= sum && !best; da++) {
                    const db = sum - da;
                    if (da + 3 > PI.length || db + 3 > SJ.length) continue;
                    let ok = true;
                    for (let t = 0; t < 3 && ok; t++) ok = norm(preCls[PI[da + t]].text) === S[SJ[db + t]].text;
                    if (ok) best = [da, db];
                }
            if (best) {
                const u = newUnit('unaligned'); unalignedRegions++;
                for (let k = 0; k < best[0]; k++) { u.pre.push(PI[k]); unitOfPre[PI[k]] = u; unaligned++; }
                const seen = new Set();
                for (; j < SJ[best[1]]; j++) {
                    const s = S[j];
                    if (s.proc !== undefined) u.items.push({ proc: s.proc });
                    else { const key = s.p + ':' + s.g; if (!seen.has(key) && !groupUnit.has(key)) { seen.add(key); u.items.push({ group: [s.p, s.g] }); } }
                }
                u.text = u.pre.map(k => pre.s1[k]).join(' / ') || '(llasm only) ' + c.text;
                if (!u.pre.length) { u.pre.push(-1); }
                lastUnit = u.pre[0] === -1 ? lastUnit : u;
                if (u.pre[0] === -1) { u.pre = []; lastUnit.after.push(...u.items); units.pop(); }
                i = (best[0] ? PI[best[0]] : i) - 1;
                continue;
            }
        }
        if (unalignedRegions < 400) note(`  align: x86 line ${i + 1} '${c.text}' vs llasm '${e ? (e.text !== undefined ? e.text : JSON.stringify(e)) : 'end'}'`);
        let i2 = i + 1;
        for (; i2 < pre.s1.length; i2++) {
            if (preCls[i2].kind !== 'label') continue;
            const p = procOfLabel(preCls[i2].name);
            if (p !== undefined && sIndexOfProc.get(p) > j) break;
        }
        const u = newUnit('unaligned'); unalignedRegions++;
        for (let k = i; k < i2; k++) if (preCls[k].kind === 'instr' || preCls[k].kind === 'label') { u.pre.push(k); unitOfPre[k] = u; unaligned++; }
        const j2 = i2 < pre.s1.length ? sIndexOfProc.get(procOfLabel(preCls[i2].name)) : S.length;
        const seen = new Set();
        for (; j < j2; j++) {
            const s = S[j];
            if (s.proc !== undefined) u.items.push({ proc: s.proc });
            else { const key = s.p + ':' + s.g; if (!seen.has(key)) { seen.add(key); u.items.push({ group: [s.p, s.g] }); } }
        }
        u.text = pre.s1.slice(i, Math.min(i2, i + 3)).join(' / ');
        lastUnit = u; i = i2 - 1;
    }
    attachAnchored();
    // llasm code after the last x86 line (code SR reached only through the fixups): at the end
    const trailing = [];
    for (; j < S.length; j++) { const s = S[j]; if (s.proc !== undefined) trailing.push({ proc: s.proc }); else if (!trailing.some(x => x.group && x.group[0] === s.p && x.group[1] === s.g)) trailing.push({ group: [s.p, s.g], unmatched: true }); }
    note(`align: ${unaligned} x86 lines in ${unalignedRegions} regions without a line-by-line match (the profiles differ there)`);

    // ---- diffs ------------------------------------------------------------------------------------------
    const ops1 = diffLines(pre.s1, post.s1);
    const ops2 = diffLines(pre.s2, post.s2);
    const opsA = diffLines(pre.asm, post.asm);
    const count = (ops, k) => ops.filter(o => o.op === k).length;
    note(`diff seg01: ${count(ops1, 'ins')} lines added, ${count(ops1, 'del')} removed; seg02: +${count(ops2, 'ins')} -${count(ops2, 'del')}; ja.asm: +${count(opsA, 'ins')} -${count(opsA, 'del')}`);

    // ---- the patched x86 listing as a stream of items (preprocessed) -----------------------------------
    const ctx = X86.newContext();
    // ja.asm: what comes before the include of seg01.inc applies to seg01 (NASM reads in order)
    const asmItems = X86.preprocess(ctx, opsA.map(o => o.op === 'del' ? null : { text: post.asm[o.b], kept: o.op === 'keep' ? o.a : null }).filter(x => x));
    const s1Items = X86.preprocess(ctx, ops1.map(o => o.op === 'del' ? { del: o.a } : { text: post.s1[o.b], kept: o.op === 'keep' ? o.a : null }));
    const s2Items = X86.preprocess(ctx, ops2.map(o => o.op === 'del' ? { del: o.a } : { text: post.s2[o.b], kept: o.op === 'keep' ? o.a : null }));

    const result = require('./port-emit.js').emit({ procs, units, unitOfPre, preCls, pre, s1Items, s2Items, asmItems, ctx, defineMap,
        data1: parseLlasmData(data1Lines, 0x10000), data2Lines, note, fail, procIndex, extMap, trailing });

    fs.writeFileSync(path.join(inDir, 'seg01_code.llinc'), result.code.join('\n') + '\n', 'latin1');
    fs.writeFileSync(path.join(inDir, 'seg01_data.llinc'), result.data1.join('\n') + '\n', 'latin1');
    fs.writeFileSync(path.join(inDir, 'seg02_data.llinc'), result.data2.join('\n') + '\n', 'latin1');
    fs.writeFileSync(path.join(inDir, 'patches.llinc'), result.decls.join('\n') + '\n', 'latin1');
    fs.writeFileSync(path.join(inDir, 'exports.txt'), result.exports.join('\n') + '\n', 'latin1');
    fs.writeFileSync(path.join(inDir, 'ccalls.txt'), result.ccalls.join('\n') + '\n', 'latin1');
    fs.writeFileSync(path.join(inDir, 'relocs.txt'), result.relocs.join('\n') + '\n', 'latin1');
    if (reportFile) fs.writeFileSync(reportFile, report.join('\n') + '\n');
    console.log(report.filter(l => !l.startsWith('  ') && !l.startsWith('align: llasm groups')).join('\n'));
}

module.exports = { diffLines, parseLlasmCode, parseLlasmData, readLines };
if (require.main === module) {
    try { main(...process.argv.slice(2)); }
    catch (e) {
        if (process.argv[5]) fs.writeFileSync(process.argv[5], report.join('\n') + '\n' + String(e.stack) + '\n');
        console.error(report.slice(-20).join('\n'));
        console.error('port-patches: ' + e.message);
        process.exit(1);
    }
}
