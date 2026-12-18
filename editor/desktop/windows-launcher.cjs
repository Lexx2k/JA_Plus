const fs = require('node:fs');
const path = require('node:path');

const editorDir = path.resolve(path.dirname(process.execPath), '../..');
const configFile = path.join(__dirname, 'editor-config.json');
if (fs.existsSync(configFile)) {
  const config = JSON.parse(fs.readFileSync(configFile, 'utf8').replace(/^\uFEFF/, ''));
  process.env.JA_EDITOR_INSTALL_FALLBACK = config.install;
}

process.chdir(editorDir);
require(path.join(editorDir, 'desktop', 'main.cjs'));
