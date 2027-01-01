const fs = require('node:fs');
const path = require('node:path');

// The launcher sets the working directory to the folder containing the EXE.
// In a checkout, use live sources so edits don't require a new binary.
const folder = process.cwd();
const checkout = path.basename(folder).toLowerCase() === 'editor' &&
  fs.existsSync(path.join(folder, 'desktop', 'main.cjs')) &&
  fs.existsSync(path.join(folder, 'tools', 'extract.mjs'));
const editorDir = checkout ? folder : path.dirname(__dirname);
if (!checkout) {
  process.env.JA_EDITOR_GAME_DIR = fs.existsSync(path.join(folder, 'japlus.exe'))
    ? folder : path.join(folder, 'game');
}
const configFile = path.join(__dirname, 'editor-config.json');
if (fs.existsSync(configFile)) {
  const config = JSON.parse(fs.readFileSync(configFile, 'utf8').replace(/^\uFEFF/, ''));
  process.env.JA_EDITOR_INSTALL_FALLBACK = config.install;
}

process.chdir(editorDir);
require(path.join(editorDir, 'desktop', 'main.cjs'));
