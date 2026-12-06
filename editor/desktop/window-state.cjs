// Remembers the editor window's size, position and maximized state between starts
// (window-state.json in Electron's per-user folder, %APPDATA%\<app name>).
const fs = require('node:fs');
const path = require('node:path');
const { app, screen } = require('electron');

const file = () => path.join(app.getPath('userData'), 'window-state.json');

// Options for new BrowserWindow(): the remembered bounds when they still fit on a connected screen.
function restoreOptions(defaults) {
  let saved = null;
  try { saved = JSON.parse(fs.readFileSync(file(), 'utf8')); } catch { return defaults; }
  const ok = (n) => Number.isFinite(n);
  if (!saved || !ok(saved.width) || !ok(saved.height)) return defaults;
  const width = Math.max(defaults.minWidth || 0, Math.round(saved.width));
  const height = Math.max(defaults.minHeight || 0, Math.round(saved.height));
  const out = { ...defaults, width, height };
  if (ok(saved.x) && ok(saved.y)) {
    // Use the position only if at least a corner of the title bar lands on a screen (a monitor may be gone).
    const visible = screen.getAllDisplays().some(({ workArea: a }) =>
      saved.x + 100 > a.x && saved.x < a.x + a.width - 100 && saved.y >= a.y - 10 && saved.y < a.y + a.height - 50);
    if (visible) Object.assign(out, { x: Math.round(saved.x), y: Math.round(saved.y) });
  }
  out.maximized = !!saved.maximized;
  return out;
}

// Keeps the window's state up to date; the file is written when the window closes.
function track(win) {
  let normal = win.getNormalBounds();
  const remember = () => { if (!win.isMaximized() && !win.isMinimized() && !win.isFullScreen()) normal = win.getBounds(); };
  win.on('resize', remember);
  win.on('move', remember);
  win.on('close', () => {
    try {
      fs.mkdirSync(path.dirname(file()), { recursive: true });
      fs.writeFileSync(file(), JSON.stringify({ ...normal, maximized: win.isMaximized() }));
    } catch { /* not remembered this time */ }
  });
}

module.exports = { restoreOptions, track };
