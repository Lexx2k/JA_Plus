// Inline paths keep the editor usable from file:// without an icon font or a network.
window.JAUI = (() => {
  const paths = {
    mercs: 'M15 20v-2a5 5 0 0 0-5-5H7a5 5 0 0 0-5 5v2 M12 7.5a3.5 3.5 0 1 1-7 0 3.5 3.5 0 0 1 7 0 M16 4.2a3.5 3.5 0 0 1 0 6.6 M17 13.5a5 5 0 0 1 5 5V20',
    items: 'M3 7l9-5 9 5v10l-9 5-9-5z M3 7l9 5 9-5 M12 12v10 M7.5 4.5l9 5v4',
    recipes: 'M4 3h16v16H6a2 2 0 0 0 0 4h14 M4 3v18 M8 3v16 M12 8h4 M12 12h3',
    micky: 'M3 10V8l2-5h14l2 5v2a3 3 0 0 1-6 0 3 3 0 0 1-6 0 3 3 0 0 1-6 0 M3 8h18 M5 13v8h14v-8 M10 21v-5h4v5',
    metavira: 'M2 5l7-3 6 3 7-3v17l-7 3-6-3-7 3z M9 2v17 M15 5v17',
    map: 'M3 3h18v18H3z M3 9h18 M3 15h18 M9 3v18 M15 3v18',
    scripts: 'M7 6l-6 6 6 6 M17 6l6 6-6 6 M14 3l-4 18',
    saves: 'M4 5a8 3 0 1 0 16 0 8 3 0 1 0-16 0 M4 5v14a8 3 0 0 0 16 0V5 M4 12a8 3 0 0 0 16 0',
    search: 'M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0 M15 15l6 6',
    save: 'M3 3h14l4 4v14H3z M7 3v6h9V3 M7 21v-8h10v8',
    discard: 'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0 M8.5 8.5l7 7 M15.5 8.5l-7 7',
    restore: 'M3 4v6h6 M3 10a9 9 0 1 1 2 8 M12 7v5l3 2',
    undo: 'M9 4l-6 6 6 6 M4 10h10a7 7 0 0 1 7 7v2',
    redo: 'M15 4l6 6-6 6 M20 10H10a7 7 0 0 0-7 7v2',
    add: 'M12 4v16 M4 12h16',
    close: 'M6 6l12 12 M18 6L6 18',
    open: 'M10 5H4v15h15v-6 M14 3h7v7 M21 3L10 14',
    remove: 'M3 6h18 M9 6V3h6v3 M5 6l1 15h12l1-15 M10 10v7 M14 10v7',
    picture: 'M3 4h18v16H3z M3 17l5-5 3 3 5-5 5 5 M10 9a1.5 1.5 0 1 1-3 0 1.5 1.5 0 1 1 3 0',
    copy: 'M9 9h12v12H9z M15 6V3H3v12h3',
    folder: 'M2 19V5h7l3 3h8v3 M2 19l3-8h17l-3 8z',
    file: 'M6 3h8l5 5v13H6z M14 3v6h5 M10 13h5 M10 17h3',
    download: 'M12 3v12 M6 10l6 6 6-6 M3 16v5h18v-5',
    refresh: 'M21 4v6h-6 M3 20v-6h6 M21 10a9 9 0 0 0-16-4 M3 14a9 9 0 0 0 16 4',
    previous: 'M15 5l-7 7 7 7',
    next: 'M9 5l7 7-7 7',
    ground: 'M7 6h15l-5 12H2z M8 10h.2 M14 14h.2 M16 9h.2',
    structure: 'M2 4h20v16H2z M2 9h20 M2 15h20 M12 4v5 M7 9v6 M17 9v6 M12 15v5',
    object: 'M12 2l-7 9h3l-5 6h18l-5-6h3z M12 17v5',
    cover: 'M2 13L12 3l10 10 M5 11v9h14v-9 M9 13h6',
    flags: 'M12 3a9 9 0 1 1 0 18 9 9 0 1 1 0-18v18 M12 8l4-4 M12 13l7-7 M12 18l9-9 M15 20l5-5',
    heal: 'M9 3h6v6h6v6h-6v6H9v-6H3V9h6z',
    rest: 'M3 19V5 M3 16h18v3 M3 10h5v6 M11 16V9h6a4 4 0 0 1 4 4v3',
    repair: 'M14 3a6 6 0 0 0-5 8L3 17a3 3 0 0 0 4 4l6-6a6 6 0 0 0 8-7l-4 4-5-5 4-4z',
    stats: 'M4 20v-5 M10 20v-9 M16 20V4 M11 9l5-5 5 5',
    locate: 'M20 12a8 8 0 1 1-16 0 8 8 0 0 1 16 0 M12 1v6 M12 17v6 M1 12h6 M17 12h6',
    paint: 'M9 13C12 8 19 1 21 3s-5 9-10 12 M9 13c-5-1-3 5-7 7 6 1 10-1 9-5z',
    area: 'M3 7V3h4 M10 3h4 M17 3h4v4 M21 10v4 M21 17v4h-4 M14 21h-4 M7 21H3v-4 M3 14v-4 M7 13l6-6 M11 17l6-6',
    fill: 'M3 13l9-9 7 7-9 9z M6 2l7 7 M4 12h14 M20 15c-1 2-2 3-2 4a2 2 0 0 0 4 0c0-1-1-2-2-4z',
    door: 'M3 21h18 M5 21V3h14v18 M8 21V6h8v15 M13 14h.2',
    window: 'M4 3h16v17H4z M12 3v17 M4 11h16 M2 21h20',
    water: 'M2 7q2 2 5 0t5 0 5 0 5 0 M2 12q2 2 5 0t5 0 5 0 5 0 M2 17q2 2 5 0t5 0 5 0 5 0',
    depth: 'M2 5q2 2 5 0t5 0 5 0 5 0 M12 9v12 M7 16l5 5 5-5',
    pick: 'M9 8l7 7 M11 10l-7 7-1 4 4-1 7-7 M11 8l5-5a3.5 3.5 0 0 1 5 5l-5 5',
    erase: 'M8 20l-5-5L15 3l6 6-11 11z M8 10l6 6 M10 20h11',
    eraseWall: 'M3 6V4h18v13 M3 10v10h13 M3 15h8 M8 15v5 M12 4v5 M8 10h13 M17 10v5 M2 2l20 20',
    removeRoom: 'M2 11L12 3l10 8 M5 9v12h14V9 M9 15h6',
    pan: 'M12 2v20 M8 6l4-4 4 4 M8 18l4 4 4-4 M2 12h20 M6 8l-4 4 4 4 M18 8l4 4-4 4',
    flag: 'M5 22V3h14l-4 5 4 5H5',
  };
  function icon(name) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('aria-hidden', 'true');
    svg.classList.add('glyph');
    const path = document.createElementNS(svg.namespaceURI, 'path');
    path.setAttribute('d', paths[name]);
    svg.append(path);
    return svg;
  }

  function action(name, label, onclick, hint = '') {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'action';
    if (['remove', 'close', 'restore', 'discard'].includes(name)) button.classList.add('danger');
    button.setAttribute('aria-label', label);
    button.title = hint ? label + '\n' + hint : label;
    button.append(icon(name));
    if (onclick) button.onclick = onclick;
    return button;
  }
  // Keep view preferences separate from edits. A section belongs to the view,
  // so changing the selected record doesn't give it a new preference.
  const storageKey = 'ja-editor-open-panels';
  const expanded = new Set();
  try {
    const saved = JSON.parse(localStorage.getItem(storageKey));
    if (Array.isArray(saved)) for (const key of saved) if (typeof key === 'string') expanded.add(key);
  } catch { /* Local storage may be unavailable in the browser. */ }

  function rememberToggle(key, control) {
    const details = control.tagName === 'DETAILS';
    const property = details ? 'open' : 'checked';
    // A native toggle event can still be queued when the view is rebuilt.
    const previous = document.querySelector(`[data-panel="${CSS.escape(key)}"]`);
    control.dataset.panel = key;
    control[property] = previous ? previous[property] : expanded.has(key);
    control.addEventListener(details ? 'toggle' : 'change', () => {
      if (control[property] === expanded.has(key)) return;
      if (control[property]) expanded.add(key);
      else expanded.delete(key);
      try { localStorage.setItem(storageKey, JSON.stringify([...expanded])); }
      catch { /* Keep the setting for this session. */ }
    });
    return control;
  }
  return { icon, action, rememberToggle };
})();
