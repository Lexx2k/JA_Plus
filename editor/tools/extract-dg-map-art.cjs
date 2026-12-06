'use strict';

// Bundle the map editor's Deadly Games graphics from a local installation.
const fs = require('node:fs');
const path = require('node:path');
const { archive, pcx, pngUrl } = require('./asset-format.cjs');

const dg = process.argv[2] || process.env.JA_DG_INSTALL || 'D:/Games/Jagged Alliance - DG';
const out = process.argv[3] || path.join(__dirname, '../desktop/dg-map-art.json');
const read = name => fs.readFileSync(path.join(dg, 'DAT', name));
const edit = archive(read('EDIT.DAT'));
const panels = pcx(archive(read('MAIN.DAT')).get('PANELS.PCX'));
const icons = pcx(edit.get('ICON1.PCC'));
const info = pcx(edit.get('NPCINFO.PCC'));
const items = read('SINV.DAT');
if (icons.w !== 312 || icons.h !== 53 || info.w !== 224 || info.h !== 196 ||
    panels.w !== 320 || panels.h !== 300 || items.readUInt32LE(0) !== 132)
    throw Error('This is not the expected Deadly Games editor and tactical art.');

function crop(sheet, x, y, w, h) {
    const pixels = Buffer.alloc(w * h);
    for (let row = 0; row < h; ++row) {
        const at = (y + row) * sheet.w + x;
        sheet.px.copy(pixels, row * w, at, at + w);
    }
    return pngUrl(pixels, w, h, sheet.pal, 0);
}

function itemProgram(picture) {
    const base = 4 + items.readUInt32LE(0) * 4;
    const start = base + items.readUInt32LE(4 + picture * 4);
    const end = base + items.readUInt32LE(8 + picture * 4);
    if (start >= end || end > items.length) throw Error('Invalid tactical item artwork.');
    return items.subarray(start, end).toString('base64');
}

const regions = {
    Wall: [53, 22, 12, 11], Building: [234, 33, 13, 11],
    Door: [0, 22, 13, 11], Window: [27, 22, 13, 11],
    Water: [157, 33, 12, 11], 'Water depth': [169, 33, 13, 11],
    Erase: [209, 22, 12, 11], Deployment: [195, 22, 13, 11],
};
// Keep the toolbar crops used by the desktop map editor.
const tools = Object.fromEntries(Object.entries(regions).map(([name, box]) => [name, crop(icons, ...box)]));
const art = {
    doorLocks: {
        key: crop(icons, 0x21aa % 320, Math.floor(0x21aa / 320), 14, 15),
        padlock: crop(icons, 0xeea % 320, Math.floor(0xeea / 320), 14, 15),
    },
    sprites: {
        previous: crop(info, 90, 29, 20, 16),
        next: crop(info, 193, 29, 20, 16),
        facing: [[50, 33], [70, 33], [72, 50], [70, 67], [50, 67], [31, 67], [29, 50], [31, 33]]
            .map(([x, y]) => crop(info, x - 8, y - 8, 17, 17)),
        hidden: crop(icons, 221, 11, 13, 11),
        tools,
        waypoint: crop(panels, 88, 123, 10, 8),
    },
    // The map editor applies the selected tileset's palette to these two sprites.
    mapItemPrograms: { charge: itemProgram(73), switch: itemProgram(62) },
};
fs.writeFileSync(out, JSON.stringify(art, null, 2) + '\n');
