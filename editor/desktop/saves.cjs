// Savegames category (app/savegame.js): read and write the game's save files in game\saves
// (and its slot folders) only. Registered by main.cjs.
const fs = require('node:fs');
const path = require('node:path');
const paths = require('../app/save-paths.js');

function registerSaves(ipcMain, savesDir) {
  const saveTarget = (name) => {
    if (typeof name !== 'string' || !paths.validFile(name)) throw new Error('Unexpected save file name: ' + name);
    return path.join(savesDir, name);
  };
  ipcMain.handle('ja-saves-dir', () => savesDir);
  ipcMain.handle('ja-saves-list', () => {
    const files = [];
    const campaignRecords = {};
    const scan = (rel) => {
      let entries = [];
      try { entries = fs.readdirSync(path.join(savesDir, rel), { withFileTypes: true }); } catch { return; }
      let slot = null;
      try { slot = fs.readFileSync(path.join(savesDir, rel, 'slot.txt'), 'latin1'); } catch { /* no slot.txt */ }
      for (const e of entries) {
        const name = rel ? rel + '/' + e.name : e.name;
        if (e.isFile() && /^game[1-9]\d*$/i.test(path.basename(rel)) && e.name.toLowerCase() === 'campaign.txt') {
          try { campaignRecords[rel] = fs.readFileSync(path.join(savesDir, name), 'latin1'); }
          catch (err) { if (err.code !== 'ENOENT') throw err; }
        } else if (e.isFile() && paths.validFile(name)) files.push({ path: name, slot });
        else if (e.isDirectory() && paths.isChild(rel, e.name)) scan(name);
      }
    };
    scan('');
    let current = '';
    const direct = fs.existsSync(path.join(savesDir, 'campaigns-merged.txt'));
    const library = direct ? savesDir : path.join(savesDir, 'saves');
    try { current = paths.currentFolder(fs.readFileSync(path.join(library, 'current.txt'), 'latin1'), direct ? '' : 'saves/'); } catch { /* none yet */ }
    const listed = paths.listed(files, direct, fs.existsSync(path.join(library, 'campaigns-merged.txt')));
    return { files: listed, dates: paths.campaignDates(listed, campaignRecords), current, direct };
  });
  ipcMain.handle('ja-saves-read', (event, name) => fs.readFileSync(saveTarget(name)));
  ipcMain.handle('ja-saves-write', (event, name, content) => { fs.writeFileSync(saveTarget(name), Buffer.from(content)); });
  // Keeps the file as it is beside it as <name>.bak, unless a backup is there already.
  ipcMain.handle('ja-saves-backup', (event, name) => {
    const file = saveTarget(name);
    if (fs.existsSync(file) && !fs.existsSync(file + '.bak')) fs.copyFileSync(file, file + '.bak');
  });
}

module.exports = { registerSaves };
