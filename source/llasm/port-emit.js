// port-emit.js: the second half of port-patches.js: decides which x86 lines keep SR's llasm and
// which are translated (flag analysis), and writes the patched llasm listing.
'use strict';
const X86 = require('./x86.js');

function emit(a) {
    const { procs, units, unitOfPre, preCls, pre, s1Items, s2Items, asmItems, defineMap, data1, data2Lines, note, fail, extMap } = a;
    const allItems = [...asmItems, ...s1Items, ...s2Items];

    // ---- names ----------------------------------------------------------------------------------------
    const procByName = new Map(procs.map((p, i) => [p.name, i]));
    const preLabelProc = new Map();     // x86 label name (before the patches) -> llasm procedure name
    const virtualLabels = new Set();    // x86 code labels without an llasm procedure
    for (const u of units) {
        if (u.kind !== 'label') continue;
        if (u.proc !== undefined) preLabelProc.set(u.label, procs[u.proc].name);
    }
    const dataLabels = new Map();       // name -> llasm dlabel name (seg01 data, seg02, the patches' data)
    for (const e of data1) if (e.label) dataLabels.set(e.label, e.label);
    for (const l of data2Lines) { const m = /^dlabel (\S+)/.exec(l.trim()); if (m) dataLabels.set(m[1], m[1]); }
    // x86 labels in front of data (they are dlabels in the llasm data) and code labels without a procedure
    for (let i = 0; i < pre.s1.length; i++) {
        const c = preCls[i];
        if (c.kind !== 'label' || preLabelProc.has(c.name)) continue;
        let k = i + 1; while (k < pre.s1.length && preCls[k].kind === 'label') k++;
        if (k < pre.s1.length && (preCls[k].kind === 'data' || preCls[k].kind === 'align')) { if (!dataLabels.has(c.name)) dataLabels.set(c.name, c.name); }
        else virtualLabels.add(c.name);
    }
    function sanitize(name) {
        let n = name;
        if (n.startsWith('..@')) n = 'm' + n.slice(3);
        else if (n.startsWith('_')) n = n.slice(1);
        return n.replace(/\./g, '__').replace(/[$@?]/g, '_');
    }
    // labels the patches add: code or data, by what follows them
    const newCode = new Map(), newData = new Map();
    for (const items of [s1Items, s2Items]) {
        for (let k = 0; k < items.length; k++) {
            const it = items[k];
            if (it.kind !== 'label' || it.kept !== null) continue;
            let q = k + 1;
            while (q < items.length && (items[q].kind === 'label' || items[q].kind === 'dir' || items[q].kind === 'equ' || items[q].del !== undefined)) q++;
            const next = items[q];
            const isData = items === s2Items || (next && (next.kind === 'data' || next.kind === 'align'));
            (isData ? newData : newCode).set(it.name, sanitize(it.name));
            it.isData = isData;
        }
    }
    const externs = new Set(), globals = new Set(), equs = new Map();
    for (const it of allItems) {
        if (it.kept !== null && it.kept !== undefined) continue;
        if (it.kind === 'dir') {
            const m = /^(extern|global) (.+)$/.exec(it.text);
            if (!m) continue;
            for (const n of m[2].split(',').map(s => s.trim().split(':')[0])) (m[1] === 'extern' ? externs : globals).add(n);
        }
        if (it.kind === 'equ') equs.set(it.name, it.value);
    }
    const thunks = new Set(['win_exit_game', 'win_register_timer', 'win_set_timer_period', 'win_set_timer_frequency', 'win_start_timer', 'win_release_timer']);
    const boundaryLabels = new Set();   // virtual x86 labels that translated code refers to
    function resolve(name, depth = 0) {
        if (depth > 8) fail('equ loop at ' + name);
        if (equs.has(name)) {
            const v = X86.evalExpr(equs.get(name), constOf);
            if (!v.sym) fail(`equ ${name} is a number where an address is needed`);
            if (v.c) fail(`equ ${name} has an offset; not supported in code`);
            return resolve(v.sym, depth + 1);
        }
        if (extMap.has(name)) return { name: extMap.get(name), kind: 'proc' };   // ja-host.llinc stands in for them
        if (preLabelProc.has(name)) return { name: preLabelProc.get(name), kind: 'proc' };
        if (newCode.has(name)) return { name: newCode.get(name), kind: 'proc' };
        if (virtualLabels.has(name)) { boundaryLabels.add(name); return { name: sanitize(name), kind: 'proc' }; }
        if (newData.has(name)) return { name: newData.get(name), kind: 'data' };
        if (dataLabels.has(name)) return { name: dataLabels.get(name), kind: 'data' };
        if (defineMap.has(name)) return { name: defineMap.get(name), kind: 'proc' };
        if (procByName.has(name) || thunks.has(name) || /^win_/.test(name)) return { name, kind: 'proc' };
        if (externs.has(name)) return { name: sanitize(name), kind: 'extern' };
        fail('unknown symbol in a patch: ' + name);
    }
    function constOf(name) {
        if (!equs.has(name)) return undefined;
        try { const v = X86.evalExpr(equs.get(name), constOf); return v.sym ? undefined : v.c; } catch { return undefined; }
    }
    let labelSerial = 0;
    const ccalls = new Set();          // C functions the listing calls directly
    const env = { resolve, constOf, label: (prefix) => `${prefix}_${++labelSerial}`, ccall: (name) => ccalls.add(name) };

    // ---- which units keep SR's llasm --------------------------------------------------------------------
    const s1Code = s1Items.filter(it => it.kind === 'label' || it.kind === 'instr' || it.del !== undefined);
    const posOfPre = new Map();
    s1Code.forEach((it, k) => { if (it.kept !== null && it.kept !== undefined) posOfPre.set(it.kept, k); });
    // 'host' units (port-patches.js): the x86 lines of a routine the llasm build has in C
    // (host-routines.txt). They have no llasm, and nothing of a patch's change there is carried over
    // (the C code is written to match the patched routine), so they count as intact and emit nothing.
    // x86 lines with no llasm counterpart: timer checkpoints the llasm profile's replacement left
    // out are translated (so both builds pass the same checkpoints); anything else stays out
    for (const u of units) {
        if (u.kind !== 'unaligned' || u.items.length) continue;
        if (u.pre.every(i => preCls[i].kind === 'instr' && /^ACTION_/.test(preCls[i].text))) { u.kind = 'group'; u.forceTranslate = true; note(`checkpoint the llasm profile left out, translated: ${u.text}`); }
        else u.kind = 'x86only';
    }
    for (const u of units) {
        if (u.kind === 'start' || u.kind === 'host') { u.intact = true; continue; }
        const positions = u.pre.map(i => posOfPre.get(i));
        u.intact = !u.forceTranslate && positions.every(p => p !== undefined) && positions.every((p, k) => k === 0 || p === positions[k - 1] + 1);
        if (!u.intact && (u.kind === 'unaligned' || u.kind === 'x86only')) fail(`a patch changes a region the two profiles translate differently: ${u.text}`);
    }
    function status(it) {               // 'S' SR's llasm, 'T' translated
        if (it.kept === null) return 'T';
        const u = unitOfPre[it.kept];
        return u && u.intact ? 'S' : 'T';
    }
    function markBroken(it, why) {
        const u = unitOfPre[it.kept];
        if (!u || !u.intact) return false;
        if (u.kind === 'unaligned') fail(`flags: a region the profiles translate differently would need translating (${why}): ${u.text}`);
        if (u.kind === 'label') return false;
        u.intact = false; u.why = why; return true;
    }
    // the flag producer of a pre-patch x86 line: nearest earlier instruction writing its flags
    // a label of the x86 listing that is a procedure boundary in SR's llasm (a label without one is
    // transparent for flags: SR's code runs through it)
    function srBoundaryPre(i) { const u = unitOfPre[i]; return !!(u && ((u.kind === 'label' && u.proc !== undefined) || u.kind === 'unaligned' || u.kind === 'x86only')); }
    function originalProducer(i, read) {
        for (let k = i - 1; k >= 0; k--) {
            const c = preCls[k];
            if (c.kind === 'label') { if (srBoundaryPre(k)) return 'label'; continue; }
            if (c.kind !== 'instr') continue;
            const e = X86.flagEffect(c.text);
            if (e.write & read) return k;
        }
        return 'label';
    }
    const effects = s1Code.map(it => it.kind === 'instr' ? X86.flagEffect(it.text) : null);
    function isBarrierLabel(it) {       // a label that is a procedure boundary in SR's listing too
        if (it.kept === null || it.kept === undefined) return false;
        return srBoundaryPre(it.kept);
    }
    for (let round = 0; ; round++) {
        let changed = false;
        // translated code: the labels it refers to (procedures needed), by translating it once
        for (const it of s1Code) {
            if (it.kind !== 'instr' || status(it) !== 'T') continue;
            try { X86.translate(it.text, env); } catch (e) { fail(`${e.message}\n  in: ${it.origin || it.text}`); }
        }
        for (let k = 0; k < s1Code.length; k++) {
            const C = s1Code[k], eff = effects[k];
            if (!eff || !eff.read) continue;
            let P = null, q;
            for (q = k - 1; q >= 0; q--) {
                const it = s1Code[q];
                if (it.del !== undefined) continue;
                if (it.kind === 'label') { if (it.kept !== null && !srBoundaryPre(it.kept) && !boundaryLabels.has(it.name)) continue; P = { label: it }; break; }
                if (effects[q].write & eff.read) { P = { item: it, k: q }; break; }
                if (effects[q].split && status(it) === 'T') { P = { label: { name: 'after ' + it.text, kept: null } }; break; }   // a translated jump ends the llasm procedure
            }
            if (!P) P = { label: null };
            const cs = status(C);
            if (cs === 'S') {
                let ok;
                const orig = originalProducer(C.kept, eff.read);
                if (P.label !== undefined) ok = P.label && isBarrierLabel(P.label) && orig === 'label';
                else ok = status(P.item) === 'S' && P.item.kept === orig;
                if (!ok && process.env.PORT_DEBUG) console.error('flags:', C.text, 'pre', C.kept, 'P', P.label !== undefined ? 'label ' + (P.label && P.label.name) : P.item.text + ' kept ' + P.item.kept + ' ' + status(P.item), 'orig', orig);
                if (!ok) {
                    changed = markBroken(C, `flags of ${C.text}`) || changed;
                    if (P.item && status(P.item) === 'S') changed = markBroken(P.item, `flags for ${C.text}`) || changed;
                    // a new boundary between: the producer on the fall-through path writes eflags
                    if (P.label) {
                        for (let r = q - 1; r >= 0; r--) {
                            const it = s1Code[r]; if (it.del !== undefined) continue;
                            if (it.kind === 'label') break;
                            if (effects[r].write & eff.read) { if (status(it) === 'S') changed = markBroken(it, `flags across ${P.label.name}`) || changed; break; }
                        }
                    }
                }
            } else {
                if (P.item && status(P.item) === 'S') changed = markBroken(P.item, `flags for translated ${C.text}`) || changed;
                if (P.label && C.kept === null && !/^(HOST_HOOK|pushfd)/.test(C.text)) note(`flags: added ${C.text} reads flags from before label ${P.label.name}`);
            }
        }
        if (!changed) break;
        if (round > 50) fail('flag analysis does not settle');
    }
    const brokenUnits = units.filter(u => u.kind === 'group' && !u.intact);
    note(`units: ${units.length}, translated instead of SR's llasm: ${brokenUnits.length}`);
    for (const u of brokenUnits.slice(0, 400)) note(`  translated: ${u.pre.map(i => pre.s1[i]).join(' / ')}${u.why ? '  (' + u.why + ')' : ''}`);

    // ---- code ---------------------------------------------------------------------------------------------
    const out = [];
    let open = false, terminated = false, dead = 0;
    const procNamesUsed = new Set(procs.map(p => p.name));
    function boundary(name, header) {
        if (open) { if (!terminated) out.push(`tcall ${name}`); out.push('endp', ''); }
        out.push(header || `proc ${name}`);
        open = true; terminated = false;
    }
    function lines(ll, comment) {
        if (!ll.length) { if (comment) out.push(comment); return; }
        if (!open || terminated) boundary(`ll_dead_${++dead}`);
        if (comment) out.push(comment);
        out.push(...ll, '');
        const last = ll[ll.length - 1];
        terminated = /^tcall \S+$/.test(last);
    }
    // A patch that renames a symbol also changes "dd <symbol>" lines in code the x86 listing has only
    // as bytes. Where llasm translates those bytes as code (fixup_interpret_as_code.sci), the rename
    // has to reach that code: a removed "dd A" followed by an added "dd B" renames A to B in it.
    const byteRenames = new Map();
    for (let k = 0; k + 1 < s1Items.length; k++) {
        const del = s1Items[k], add = s1Items[k + 1];
        if (del.del === undefined || preCls[del.del].kind !== 'data' || add.kind !== 'data' || add.kept !== null) continue;
        const a = /^dd (\w+)$/.exec(pre.s1[del.del].trim()), b = /^dd (\w+)$/.exec(add.text.trim());
        if (a && b && a[1] !== b[1]) byteRenames.set(a[1], b[1]);
    }
    const renameRe = byteRenames.size ? new RegExp(`\\b(${[...byteRenames.keys()].join('|')})\\b`) : null;
    const emittedProcs = new Set(), emittedGroups = new Set();
    let uncheckedGroups = 0;
    function emitItem(e) {
        if (e.proc !== undefined) {
            if (emittedProcs.has(e.proc)) return;
            emittedProcs.add(e.proc); boundary(procs[e.proc].name, procs[e.proc].header); return;
        }
        const key = e.group[0] + ':' + e.group[1];
        if (emittedGroups.has(key)) return;
        emittedGroups.add(key);
        const g = procs[e.group[0]].groups[e.group[1]];
        if (e.unmatched && renameRe && g.x86.some(l => renameRe.test(l))) {
            if (g.x86.length !== 1 || /^ACTION_|\b(call|j\w+|ret)\b/.test(g.x86[0])) fail(`a renamed symbol in llasm-only code needs a hand fix: ${g.x86.join('; ')}`);
            const text = g.x86[0].replace(renameRe, (m) => byteRenames.get(m));
            note(`  data: rename carried into llasm-only code: ${g.x86[0]} -> ${text}`);
            emitTranslated(text, g.x86[0]); return;
        }
        // code the x86 listing has only as bytes (reached through pointers: fixup_interpret_as_code.sci)
        // runs natively in the x86 build, without timer checkpoints; the same here
        if (e.unmatched && g.ll.some(l => /^ACTION_/.test(l))) { uncheckedGroups++; lines(g.ll.filter(l => !/^ACTION_/.test(l)), g.x86.length ? ';' + g.x86.join(';') + ' (no checkpoint: native code in the x86 build)' : null); return; }
        lines(g.ll, g.x86.length ? ';' + g.x86.join(';') : null);
    }
    function emitTranslated(text, origin) {
        let r;
        try { r = X86.translate(text, env); } catch (e) { fail(`${e.message}\n  in: ${origin || text}`); }
        lines(r.ll, ';' + text);
        if (r.next) boundary(r.next);
        else if (r.jump && !r.terminal) boundary(env.label('ll_next'));   // llasm: nothing after a conditional tail call
    }
    const lastPre = (u) => u.pre[u.pre.length - 1];
    units[0].after.forEach(emitItem);
    for (const it of s1Items) {
        if (it.del !== undefined) {
            const u = unitOfPre[it.del];
            if (u && u.kind !== 'label' && it.del === lastPre(u)) u.after.forEach(emitItem);
            if (u && u.kind === 'label') u.items.concat(u.after).forEach(emitItem);   // a removed label keeps its procedure
            continue;
        }
        if (it.kind === 'label') {
            if (it.kept !== null) {
                const u = unitOfPre[it.kept];
                if (u && u.kind === 'label') {
                    u.items.forEach(emitItem);
                    if (boundaryLabels.has(it.name) && u.proc === undefined) { boundary(sanitize(it.name)); procNamesUsed.add(sanitize(it.name)); }
                    u.after.forEach(emitItem);
                    continue;
                }
                if (u && u.kind === 'unaligned') continue;   // inside an unaligned unit: emitted with it
                continue;
            }
            if (it.isData) continue;
            const name = newCode.get(it.name);
            if (procNamesUsed.has(name) && !newCode.has(it.name)) fail('label name taken: ' + name);
            procNamesUsed.add(name);
            boundary(name);
            continue;
        }
        if (it.kind !== 'instr') continue;
        if (it.kept === null) { emitTranslated(it.text, it.origin); continue; }
        const u = unitOfPre[it.kept];
        if (!u) fail('x86 line without a place in the llasm listing: ' + it.text);
        if (u.intact) {
            if (it.kept === u.pre[0]) { u.items.forEach(emitItem); u.after.forEach(emitItem); }
            continue;
        }
        emitTranslated(it.text);
        if (it.kept === lastPre(u)) u.after.forEach(emitItem);
    }
    (a.trailing || []).forEach(emitItem);
    if (open) out.push('endp');
    note(`checkpoints left out in ${uncheckedGroups} llasm groups the x86 listing has as bytes`);

    // ---- seg01 data (the constant copy of the code segment's data) -----------------------------------
    // addresses of the x86 data lines before the patches
    const preAddr = new Map();
    {
        let addr = null;
        for (let i = 0; i < pre.s1.length; i++) {
            const c = preCls[i];
            if (c.kind === 'label') { const m = /^loc_([0-9A-F]+)$/.exec(c.name); if (m) addr = parseInt(m[1], 16); continue; }
            if (c.kind === 'instr') { addr = null; continue; }
            if (c.kind === 'align') { const n = X86.evalExpr(c.text.split(' ')[1]).c; if (addr !== null) addr = Math.ceil(addr / n) * n; continue; }
            if (c.kind === 'data') { if (addr !== null) preAddr.set(i, addr); const d = X86.parseData(c.text); if (addr !== null) addr += d.size; }
        }
    }
    const data1Out = data1.map(e => ({ text: e.text, addr: e.addr, size: e.size, before: [], after: [], del: false }));
    function entryAt(addr) {            // index of the llasm data line holding byte addr
        let lo = 0, hi = data1Out.length - 1;
        while (lo <= hi) {
            const mid = (lo + hi) >> 1, e = data1Out[mid];
            if (e.size && addr >= e.addr && addr < e.addr + e.size) return mid;
            if (e.addr + e.size <= addr) lo = mid + 1; else hi = mid - 1;
        }
        for (let k = Math.max(0, lo - 2); k < Math.min(data1Out.length, lo + 2); k++) { const e = data1Out[k]; if (e.size && addr >= e.addr && addr < e.addr + e.size) return k; }
        return -1;
    }
    const pseg = [];                    // the patches' own data (writable, as the x86 code segment is)
    function dataLines(text) {
        const d = X86.parseData(text, constOf);
        const outl = [];
        for (const item of d.items) {
            if (item.addr) {
                if (item.off) fail('data address with an offset: ' + text);
                const r = resolve(item.addr);
                // llasm's daddr names a procedure or a dlabel: a C symbol's address is filled in at start (relocs)
                if (r.kind === 'extern') outl.push(`;RELOC ${r.name}`, 'db 0 dup 4'); else outl.push(`daddr ${r.name}`);
            }
            else outl.push(`db ${item.byte}`);
        }
        return outl;
    }
    {
        let cursor = null;              // data line index after which added data goes, or null: the patches' segment
        let pendingLabels = [];
        let prevText = '';
        for (const it of s1Items) {
            const thisText = it.del !== undefined ? '(removed) ' + pre.s1[it.del] : (it.text || it.name || '');
            try { stepData(it); } finally { prevText = thisText; }
        }
        function stepData(it) {
            if (it.del !== undefined) {
                const i = it.del, c = preCls[i];
                if (c.kind === 'data') {
                    const addr = preAddr.get(i);
                    if (addr === undefined) { note(`  data: x86 line ${i + 1} follows code without a label (bytes no code reads), change left out: ${pre.s1[i]}`); cursor = 'dead'; return; }
                    const size = X86.parseData(c.text).size;
                    let k = entryAt(addr);
                    if (k < 0) { note(`  data: x86 line ${i + 1} at ${addr.toString(16)} is not in the llasm data image (bytes no code reads), change left out: ${pre.s1[i]}`); cursor = 'dead'; return; }
                    if (data1Out[k].addr !== addr) fail(`removed data at ${addr.toString(16)} (x86 line ${i + 1}: ${pre.s1[i]}) is not a line of the llasm data`);
                    let covered = 0, last = k;
                    for (; covered < size; last++) { if (data1Out[last].size) { data1Out[last].del = true; covered += data1Out[last].size; } }
                    if (covered !== size) fail(`removed data at ${addr.toString(16)} does not match the llasm data lines`);
                    cursor = last - 1;
                } else if (c.kind === 'label') { /* labels of data stay */ }
                else cursor = null;
                return;
            }
            if (it.kind === 'label') {
                if (it.kept !== null) { cursor = null; return; }
                if (!it.isData) { cursor = null; return; }
                pendingLabels.push(newData.get(it.name)); cursor = null; return;
            }
            if (it.kind === 'instr') { cursor = null; return; }
            if (it.kind === 'data' || it.kind === 'align') {
                if (it.kept !== null) {
                    const addr = preAddr.get(it.kept);
                    const k = addr === undefined ? -1 : entryAt(addr);
                    if (pendingLabels.length) {
                        if (k < 0 || data1Out[k].addr !== addr) fail('a label the patches add on existing data has no place in the llasm data: ' + pendingLabels.join(' '));
                        data1Out[k].before.push(...pendingLabels.map(n => `dlabel ${n}`)); pendingLabels = [];
                    }
                    if (k >= 0) { const size = it.kind === 'data' ? X86.parseData(it.text).size : 0; cursor = size ? entryAt(addr + size - 1) : k; }
                    else cursor = 'dead';   // bytes that are not in the llasm data image: no code reads them
                    return;
                }
                const ll = it.kind === 'align' ? [`dalign ${Math.min(4, X86.evalExpr(it.text.split(' ')[1]).c)}`] : dataLines(it.text);
                if (cursor === 'dead' && !pendingLabels.length) { note(`  data: added line left out with the bytes it replaces: ${it.text}`); return; }
                if (cursor === 'pseg' && !pendingLabels.length) { pseg.push(...ll); return; }
                if (cursor !== null && cursor !== 'dead' && !pendingLabels.length) { data1Out[cursor].after.push(...ll); return; }
                if (!pendingLabels.length) note(`  data: added data without a label of its own goes to the patches' segment: ${it.origin || it.text} (after: ${prevText})`);
                pseg.push(...pendingLabels.map(n => `dlabel ${n}`), ...ll); pendingLabels = [];
                cursor = 'pseg';
            }
        }
        if (pendingLabels.length) pseg.push(...pendingLabels.map(n => `dlabel ${n}`));
    }
    // the C addresses in the patches' data: placeholders, filled in at start (host_llasm_relocate)
    const relocs = [];
    {
        let offset = 0, label = null, labelOffset = 0;
        for (let k = 0; k < pseg.length; k++) {
            const l = pseg[k];
            let m;
            if ((m = /^dlabel (\S+)/.exec(l))) { label = m[1]; labelOffset = offset; continue; }
            if ((m = /^;RELOC (\S+)$/.exec(l))) { if (!label) fail('C address in the patches\' data before any label'); relocs.push(`${label} ${offset - labelOffset} ${m[1]}`); continue; }
            if ((m = /^db \S+(?: dup (\d+))?$/.exec(l))) { offset += m[1] ? Number(m[1]) : 1; continue; }
            if (/^daddr /.test(l)) { offset += 4; continue; }
            if ((m = /^dalign (\d+)$/.exec(l))) { const n = Number(m[1]); offset = Math.ceil(offset / n) * n; continue; }
        }
    }
    const data1Text = [];
    for (const e of data1Out) { data1Text.push(...e.before); if (!e.del) data1Text.push(e.text); data1Text.push(...e.after); }

    // ---- seg02 (same lines as the x86 seg02.inc) ------------------------------------------------------------
    if (pre.s2.length !== data2Lines.length) fail(`seg02: ${pre.s2.length} x86 lines, ${data2Lines.length} llasm lines`);
    const data2Text = [];
    for (const it of s2Items) {
        if (it.del !== undefined) continue;
        if (it.kept !== null) { data2Text.push(data2Lines[it.kept]); continue; }
        if (it.kind === 'label') { data2Text.push(`dlabel ${newData.get(it.name) || sanitize(it.name)}`); continue; }
        if (it.kind === 'data') { data2Text.push(...dataLines(it.text)); continue; }
        if (it.kind === 'align') { data2Text.push(`dalign ${Math.min(4, X86.evalExpr(it.text.split(' ')[1]).c)}`); continue; }
        if (it.kind === 'instr') fail('code added to seg02: ' + it.text);
    }

    // ---- declarations and exports ---------------------------------------------------------------------------
    const decls = [';; patches.llinc: generated by port-patches.js from the patch scripts'];
    const usedExterns = [...externs].filter(n => !/^_?Hook/.test(n));
    for (const n of usedExterns) if (!ccalls.has(sanitize(n))) decls.push(`extern ${sanitize(n)}`);
    for (const n of ccalls) decls.push(`funcv ll_ccall_${n} $`);
    if (pseg.length) decls.push('', 'datasegment pseg', ...pseg, 'endd');
    const exportsOut = [];
    for (const g of globals) {
        const cname = sanitize(g);
        let target, offset = 0;
        if (equs.has(g)) {
            const v = X86.evalExpr(equs.get(g), constOf);
            if (!v.sym) { note(`export ${g}: a number, not exported`); continue; }
            target = resolve(v.sym).name; offset = v.c;
        } else target = resolve(g).name;
        exportsOut.push(`${cname} ${target} ${offset}`);
    }
    note(`exports: ${exportsOut.length}, externs: ${usedExterns.length}, data in the patches' segment: ${pseg.length} lines`);
    for (const r of relocs) { const label = r.split(' ')[0]; if (!exportsOut.some(e => e.startsWith(label + ' '))) exportsOut.push(`${label} ${label} 0`); }
    return { code: out, data1: data1Text, data2: data2Text, decls, exports: exportsOut, ccalls: [...ccalls], relocs };
}

module.exports = { emit };
