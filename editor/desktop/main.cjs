// The editor as a desktop window (Electron). It shows the same page as the browser version
// (index.html) and gives it direct access to the game's data folder, so "Save to game" writes
// the files without a folder prompt.
const { app, BrowserWindow, ipcMain, dialog, shell } = require('electron');
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const { installRoot, discRoot } = require('../tools/game-roots.cjs');

const editorDir = path.resolve(__dirname, '..');
const dataDir = path.resolve(process.env.JA_DATA_DIR || path.join(editorDir, '../game/data'));
// Only the files the editor writes, and only inside the data folder.
const allowed = /^(mercs[.]json|items[.]json|recipes[.]json|micky[.]json|stringtable[.]xml|portraits[/][0-9]+(-face)?[.]png|pictures[/][0-9]+[.]png|mercs[/][a-z0-9_-](?:[a-z0-9_.-]{0,61}[a-z0-9_-])?[/](?:merc[.]json|stringtable[.]xml|portrait(?:-face)?[.]png))$/;
const target = (name) => {
  if (typeof name !== 'string' || !allowed.test(name)) throw new Error('Unexpected file name: ' + name);
  return path.join(dataDir, name);
};

// Refreshes the generated game data before loading the editor page.
function readGame() {
  if (!readMapRoots()) return false;
  const run = spawnSync(process.execPath, [
    path.join(editorDir, 'tools', 'extract.mjs'), '--install', mapRoots.install, '--disc', mapRoots.disc,
  ], {
    cwd: editorDir, env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' }, encoding: 'utf8', windowsHide: true,
  });
  if (run.status !== 0) dialog.showErrorBox('JA+ Editor', 'Reading the game files failed.\n\n' + (run.stderr || run.stdout || run.error || ''));
  return run.status === 0;
}

ipcMain.handle('ja-write', (event, name, content) => {
  const file = target(name);
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, typeof content === 'string' ? content : Buffer.from(content));
});
ipcMain.handle('ja-remove', (event, name) => { fs.rmSync(target(name), { force: true }); });
ipcMain.handle('ja-stringtable', (_, name = 'stringtable.xml') => {
  if (!name.endsWith('stringtable.xml')) throw new Error('Expected a stringtable');
  return fs.readFileSync(target(name), 'utf8');
});
ipcMain.on('ja-data-dir', (event) => { event.returnValue = dataDir; });

// Savegames category: the game's save files in game\saves (JA_SAVES_DIR).
require('./saves.cjs').registerSaves(ipcMain, path.resolve(process.env.JA_SAVES_DIR || path.join(editorDir, '../game/saves')));

const windowState = require('./window-state.cjs');
const mapFiles = require('./maps.cjs');
const scriptDefaults = require('../app/script-defaults.js');
const scriptsDir = path.join(dataDir, 'scripts');
const isLua = name => typeof name === 'string' && !/[\\/:\x00-\x1f]/.test(name) && /\.lua$/i.test(name);
function scriptTarget(name, create = false) {
  if (!isLua(name)) throw new Error('Expected a Lua script filename.');
  if (create) {
    if (/[<>"|?*]/.test(name) || /^(con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])\s*\./i.test(name))
      throw new Error('Choose a filename supported on Windows.');
    if (!fs.lstatSync(scriptsDir, { throwIfNoEntry: false }))
      fs.mkdirSync(scriptsDir, { recursive: true });
  }
  if (!fs.lstatSync(scriptsDir, { throwIfNoEntry: false })?.isDirectory()) throw new Error('The scripts folder is unavailable.');
  const file = path.join(scriptsDir, name);
  if (!create && !fs.lstatSync(file, { throwIfNoEntry: false })?.isFile()) throw new Error('That script is no longer in the folder.');
  return file;
}

ipcMain.handle('ja-scripts-list', () => {
  const info = fs.lstatSync(scriptsDir, { throwIfNoEntry: false });
  if (!info) return [];
  if (!info.isDirectory()) throw new Error('The scripts folder is unavailable.');
  return fs.readdirSync(scriptsDir, { withFileTypes: true })
    .filter(entry => entry.isFile() && isLua(entry.name)).map(entry => entry.name);
});
const readScript = file => new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(fs.readFileSync(file));
ipcMain.handle('ja-script-read', (_, name) => readScript(scriptTarget(name)));
ipcMain.handle('ja-script-create', (_, name) => {
  const file = scriptTarget(name, true);
  try { fs.writeFileSync(file, '', { flag: 'wx' }); }
  catch (error) {
    if (error.code === 'EEXIST') throw new Error('A file with that name already exists.');
    throw error;
  }
});
ipcMain.handle('ja-script-delete', (_, name, original) => {
  const file = scriptTarget(name);
  if (readScript(file) !== original) throw new Error('This script changed on disk. Reload it before deleting.');
  fs.unlinkSync(file);
});
ipcMain.handle('ja-script-write', (_, name, original, content) => {
  if (typeof original !== 'string' || typeof content !== 'string') throw new Error('Expected Lua source text.');
  const file = scriptTarget(name);
  if (readScript(file) !== original) throw new Error('This script changed on disk. Copy your edits before reloading it.');
  mapFiles.atomicWrite(file, content);
});
ipcMain.handle('ja-scripts-restore', () => {
  const files = Object.entries(scriptDefaults).map(([name, content]) => {
    const file = scriptTarget(name, true);
    const info = fs.lstatSync(file, { throwIfNoEntry: false });
    if (info && !info.isFile()) throw new Error('Cannot restore ' + name + ' because its path is occupied.');
    return { file, content };
  });
  for (const { file, content } of files) mapFiles.atomicWrite(file, content);
});

const { getMetavira } = require('./metavira.cjs');
const mapRoots = { artDir: path.join(editorDir, '../game/art') };
function readMapRoots() {
  try {
    const install = installRoot();
    Object.assign(mapRoots, { install, disc: discRoot(install) });
    return true;
  } catch (error) {
    dialog.showErrorBox('JA+ Editor', error.message);
    return false;
  }
}
ipcMain.handle('ja-metavira', () => getMetavira(mapRoots, dataDir));
ipcMain.handle('ja-metavira-items', () => mapFiles.listItemLocations(mapRoots, dataDir));
ipcMain.handle('ja-map-load', (_, sector) => mapFiles.loadSector(mapRoots, dataDir, sector));
ipcMain.handle('ja-map-tileset', (_, tileset) => {
  const atlas = require('./map-format.cjs').readTileset(mapRoots, tileset);
  return { ...atlas, deploymentSprites: mapFiles.deploymentSprites(mapRoots, atlas.colors),
    tacticalItemSprites: mapFiles.tacticalItemSprites(mapRoots, atlas, dataDir) };
});
ipcMain.handle('ja-map-save', (_, data) => mapFiles.saveSector(mapRoots, dataDir, data));
ipcMain.handle('ja-map-restore', (_, sector) => mapFiles.restoreSector(dataDir, sector));
ipcMain.handle('ja-map-open', async (event, sector) => {
  const result = await dialog.showOpenDialog(BrowserWindow.fromWebContents(event.sender), {
    title: 'Open Jagged Alliance map', properties: ['openFile'],
    filters: [{ name: 'Jagged Alliance terrain', extensions: ['map', 'ter', 'dat'] }],
  });
  return result.canceled ? null : mapFiles.loadFile(mapRoots, result.filePaths[0], sector);
});
ipcMain.handle('ja-map-export', async (event, data) => {
  const bytes = mapFiles.encodePayload(data);
  const result = await dialog.showSaveDialog(BrowserWindow.fromWebContents(event.sender), {
    title: 'Export Jagged Alliance map', defaultPath: data.sector ? 'sector-' + data.sector + '.map' : 'map.map',
    filters: [{ name: 'Jagged Alliance terrain', extensions: ['map'] }],
  });
  if (result.canceled) return false;
  mapFiles.atomicWrite(result.filePath, bytes);
  return true;
});

function openWindow() {
  // The window opens where and as large as it was last closed (window-state.cjs); test runs leave that alone.
  const remembered = !process.env.JA_EDITOR_TEST_SCRIPT;
  const { maximized, ...options } = (remembered ? windowState.restoreOptions : (o) => o)({
    width: 1500, height: 950, minWidth: 900, minHeight: 600, backgroundColor: '#1a1a18',
    title: 'JA+ Editor', autoHideMenuBar: true,
    icon: path.join(editorDir, 'app', 'ja-plus-editor.ico'),
    webPreferences: { preload: path.join(__dirname, 'preload.cjs'), contextIsolation: true, nodeIntegration: false },
  });
  const win = new BrowserWindow(options);
  if (maximized) win.maximize();
  if (remembered) windowState.track(win);
  win.webContents.setWindowOpenHandler(({ url }) => { if (/^https?:/.test(url)) shell.openExternal(url); return { action: 'deny' }; });
  // F5 reads the game and data files again, e.g. after editing the JSON files by hand.
  win.webContents.on('before-input-event', (event, input) => {
    if (input.type === 'keyDown' && input.key === 'F5') { event.preventDefault(); readGame(); win.reload(); }
  });
  win.loadFile(path.join(editorDir, 'app', 'index.html'));
  // For automated checks: run a script in the page once it has loaded, print its result and quit.
  if (process.env.JA_EDITOR_TEST_SCRIPT) win.webContents.once('did-finish-load', async () => {
    try { console.log(JSON.stringify(await win.webContents.executeJavaScript(fs.readFileSync(process.env.JA_EDITOR_TEST_SCRIPT, 'utf8'), true))); }
    catch (err) { console.log('test script failed: ' + err.message); }
    app.quit();
  });
}

app.whenReady().then(() => {
  if (process.argv.includes('--no-extract')) readMapRoots();
  else readGame();
  openWindow();
});
app.on('window-all-closed', () => app.quit());
