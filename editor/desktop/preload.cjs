// What the editor page may do in the desktop window: write and remove its own files in the
// game's data folder (names are checked in main.cjs).
const { contextBridge, ipcRenderer } = require('electron');

contextBridge.exposeInMainWorld('jaDesktop', {
  dataDir: ipcRenderer.sendSync('ja-data-dir'),
  write: (name, content) => ipcRenderer.invoke('ja-write', name, content),
  readStringtable: (name) => ipcRenderer.invoke('ja-stringtable', name),
  metavira: () => ipcRenderer.invoke('ja-metavira'),
  metaviraItems: () => ipcRenderer.invoke('ja-metavira-items'),
  loadSector: sector => ipcRenderer.invoke('ja-map-load', sector),
  loadTileset: tileset => ipcRenderer.invoke('ja-map-tileset', tileset),
  saveMap: data => ipcRenderer.invoke('ja-map-save', data),
  restoreMap: sector => ipcRenderer.invoke('ja-map-restore', sector),
  openMap: sector => ipcRenderer.invoke('ja-map-open', sector),
  exportMap: data => ipcRenderer.invoke('ja-map-export', data),
  remove: (name) => ipcRenderer.invoke('ja-remove', name),
  scripts: {
    list: () => ipcRenderer.invoke('ja-scripts-list'),
    read: name => ipcRenderer.invoke('ja-script-read', name),
    create: name => ipcRenderer.invoke('ja-script-create', name),
    remove: (name, original) => ipcRenderer.invoke('ja-script-delete', name, original),
    restore: () => ipcRenderer.invoke('ja-scripts-restore'),
    write: (name, original, content) => ipcRenderer.invoke('ja-script-write', name, original, content),
  },
  saves: {
    dir: () => ipcRenderer.invoke('ja-saves-dir'),
    list: () => ipcRenderer.invoke('ja-saves-list'),
    read: (name) => ipcRenderer.invoke('ja-saves-read', name),
    write: (name, content) => ipcRenderer.invoke('ja-saves-write', name, content),
    backup: (name) => ipcRenderer.invoke('ja-saves-backup', name),
  },
});
