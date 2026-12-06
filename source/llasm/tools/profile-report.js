// Turns a JA_PROFILE sample file (source/host/host-platform-os-win32.c: "<address> <count>" lines)
// into the functions and object files the time went to, using the MSVC linker map of the same exe.
//   node source/llasm/tools/profile-report.js <samples> <exe.map> [top] [runtime-base-hex]
// Pass the runtime base for an older capture that has no image-base header.
const fs = require('fs');
const [samplesPath, mapPath, topArg, baseArg] = process.argv.slice(2);
if (!samplesPath || !mapPath || (baseArg && !/^(?:0x)?[0-9a-f]+$/i.test(baseArg))) {
    console.error('usage: profile-report.js <samples> <exe.map> [top] [runtime-base-hex]');
    process.exit(2);
}
const top = Number(topArg || 40);
const sampleText = fs.readFileSync(samplesPath, 'latin1');
const mapText = fs.readFileSync(mapPath, 'latin1');
const recordedBase = /^# image-base ([0-9a-f]+)\s*$/im.exec(sampleText);
const preferredBase = /Preferred load address is ([0-9a-f]+)/i.exec(mapText);
const runtimeBase = baseArg || recordedBase?.[1];
const hex = value => BigInt('0x' + value.replace(/^0x/i, ''));
if (runtimeBase && !preferredBase) {
    console.error('Linker map is missing its preferred load address');
    process.exit(2);
}
const relocation = runtimeBase ? hex(preferredBase[1]) - hex(runtimeBase) : 0n;

const symbols = [];
const codeSections = [];
const segmentBases = new Map();
for (const line of mapText.split(/\r?\n/)) {
    const section = /^\s*([0-9a-f]{4}):([0-9a-f]{8})\s+([0-9a-f]+)H\s+\S+\s+CODE\s*$/i.exec(line);
    if (section) codeSections.push({ segment: hex(section[1]), offset: hex(section[2]), length: hex(section[3]) });
    const m = /^\s*([0-9a-f]{4}):([0-9a-f]{8})\s+(\S+)\s+([0-9a-f]{8,16})\s+(?:f\s+)?(?:i\s+)?(\S+)\s*$/i.exec(line);
    if (!m || m[5] === '<absolute>') continue;
    const segment = hex(m[1]);
    const address = hex(m[4]);
    segmentBases.set(segment, address - hex(m[2]));
    symbols.push({ segment, address, name: m[3], object: m[5] });
}
symbols.sort((a, b) => (a.address < b.address ? -1 : a.address > b.address ? 1 : 0));
const codeRanges = codeSections.filter(s => segmentBases.has(s.segment)).map(s => {
    const start = segmentBases.get(s.segment) + s.offset;
    return { segment: s.segment, start, end: start + s.length };
});
function find(address) {
    const range = codeRanges.find(r => address >= r.start && address < r.end);
    if (!range) return null;
    let lo = 0, hi = symbols.length - 1, best = -1;
    while (lo <= hi) {
        const mid = (lo + hi) >> 1;
        if (symbols[mid].address <= address) { best = mid; lo = mid + 1; } else hi = mid - 1;
    }
    return best < 0 || symbols[best].segment !== range.segment ? null : symbols[best];
}

const byName = new Map(), byObject = new Map();
let total = 0;
for (const line of sampleText.split(/\r?\n/)) {
    const m = /^([0-9A-Fa-f]+) (\d+)$/.exec(line);
    if (!m) continue;
    const count = Number(m[2]);
    total += count;
    const s = find(hex(m[1]) + relocation);
    const name = s ? s.name : '(outside mapped code)', object = s ? s.object : '(unattributed)';
    byName.set(name + '  [' + object + ']', (byName.get(name + '  [' + object + ']') || 0) + count);
    byObject.set(object, (byObject.get(object) || 0) + count);
}
const show = (title, map, n) => {
    console.log(`${title} (${total} samples)`);
    [...map.entries()].sort((a, b) => b[1] - a[1]).slice(0, n)
        .forEach(([k, v]) => console.log(`${(100 * v / total).toFixed(1).padStart(6)} %  ${k}`));
    console.log('');
};
show('By object file', byObject, 20);
show('By function', byName, top);
