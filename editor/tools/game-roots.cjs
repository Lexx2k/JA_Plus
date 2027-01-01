const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { createHash } = require('node:crypto');

const root = path.resolve(__dirname, '../..');
const gameDir = process.env.JA_EDITOR_GAME_DIR || path.join(root, 'game');

function installRoot(override) {
  if (override || process.env.JA_INSTALL) return path.resolve(override || process.env.JA_INSTALL);
  const settingsFile = path.join(gameDir, 'settings.json');
  if (fs.existsSync(settingsFile)) {
    const settings = JSON.parse(fs.readFileSync(settingsFile, 'utf8').replace(/^\uFEFF/, ''));
    if (typeof settings.gameFolder === 'string' && settings.gameFolder.trim()) {
      return path.resolve(path.dirname(settingsFile), settings.gameFolder);
    }
  }
  return path.resolve(process.env.JA_EDITOR_INSTALL_FALLBACK || 'D:/Games/Jagged Alliance');
}

function discRoot(install, override) {
  if (override || process.env.JA_CD_ROOT) return path.resolve(override || process.env.JA_CD_ROOT);
  const image = path.join(install, 'JA1.gog');
  const imageInfo = fs.statSync(image, { throwIfNoEntry: false });
  if (!imageInfo?.isFile()) return path.join(root, 'temp', 'disc');

  const cache = path.join(root, 'temp', 'editor-disc');
  const key = createHash('sha256').update(JSON.stringify([image, imageInfo.size, imageInfo.mtimeMs])).digest('hex');
  const disc = path.join(cache, key);
  if (fs.existsSync(disc)) return disc;

  const tar = process.platform === 'win32' && process.env.SystemRoot
    ? path.join(process.env.SystemRoot, 'System32', 'tar.exe')
    : 'tar';
  const runTar = args => {
    const result = spawnSync(tar, args, { encoding: 'utf8', windowsHide: true });
    if (result.status !== 0) {
      throw new Error(`Could not read ${image}: ${result.error || result.stderr.trim()}`);
    }
    return result.stdout;
  };
  const entries = runTar(['-tf', image]).split(/\r?\n/).filter(Boolean);
  if (entries.some(name => /^(?:[\\/]|[a-z]:)|(?:^|[\\/])\.\.(?:[\\/]|$)/i.test(name))) {
    throw new Error(`Unexpected file path in ${image}.`);
  }

  fs.mkdirSync(cache, { recursive: true });
  const staging = fs.mkdtempSync(path.join(cache, 'extract-'));
  try {
    runTar(['-xf', image, '-C', staging, 'DAT', 'MISC', 'AIM']);
    try { fs.renameSync(staging, disc); }
    catch (error) { if (!fs.existsSync(disc)) throw error; }
  } finally {
    fs.rmSync(staging, { recursive: true, force: true });
  }
  return disc;
}

module.exports = { gameDir, installRoot, discRoot };
