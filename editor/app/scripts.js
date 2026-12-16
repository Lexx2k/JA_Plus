(() => {
  const drafts = new Map();
  let selected = '';
  let browserAccess;
  const defaults = Object.entries(window.JASCRIPTDEFAULTS);

  const normalized = text => text.replace(/^\uFEFF/, '').replace(/\r\n?/g, '\n');
  const serialized = ({ original, text }) =>
    (original.startsWith('\uFEFF') ? '\uFEFF' : '') + text.replace(/\n/g, original.match(/\r\n|\n|\r/)?.[0] ?? '\n');
  const changed = draft => draft && draft.text !== normalized(draft.original);

  function browserScripts(root) {
    const folder = () => root.getDirectoryHandle('scripts');
    const file = async name => (await folder()).getFileHandle(name);
    const read = async name => {
      const current = await (await file(name)).getFile();
      return new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(await current.arrayBuffer());
    };
    return {
      async list() {
        let directory;
        try { directory = await folder(); }
        catch (error) { if (error.name === 'NotFoundError') return []; throw error; }
        const names = [];
        for await (const entry of directory.values()) {
          if (entry.kind === 'file' && /\.lua$/i.test(entry.name)) names.push(entry.name);
        }
        return names;
      },
      read,
      async create(name) {
        const directory = await root.getDirectoryHandle('scripts', { create: true });
        try {
          await directory.getFileHandle(name);
          throw new Error('A file with that name already exists.');
        } catch (error) {
          if (error.name !== 'NotFoundError') throw error;
        }
        await directory.getFileHandle(name, { create: true });
      },
      async remove(name, original) {
        if (await read(name) !== original) throw new Error('This script changed on disk. Reload it before deleting.');
        await (await folder()).removeEntry(name);
      },
      async restore() {
        const directory = await root.getDirectoryHandle('scripts', { create: true });
        const files = [];
        for (const [name, content] of defaults) files.push({
          content, handle: await directory.getFileHandle(name, { create: true }),
        });
        for (const { handle, content } of files) {
          const stream = await handle.createWritable();
          await stream.write(content);
          await stream.close();
        }
      },
      async write(name, original, content) {
        if (await read(name) !== original) throw new Error('This script changed on disk. Copy your edits before reloading it.');
        const stream = await (await file(name)).createWritable();
        await stream.write(content);
        await stream.close();
      },
    };
  }

  window.JASCRIPTS = {
    hasUnsaved: () => [...drafts.values()].some(changed),
    show(region, chooseDataFolder) {
      let access = window.jaDesktop?.scripts || browserAccess;
      let names = [];
      let loading = false;
      let current = null;

      function node(tag, className, text) {
        const element = document.createElement(tag);
        element.className = className;
        if (text) element.textContent = text;
        return element;
      }
      const page = node('div', 'script-page');
      const toolbar = node('div', 'script-toolbar');
      const status = node('span', 'script-status');
      status.setAttribute('role', 'status');
      const heading = node('strong', 'script-heading');
      const { action } = window.JAUI;
      const save = action('save', 'Save script', null, 'Ctrl+S');
      save.classList.add('primary');
      const create = action('add', 'New script');
      const remove = action('remove', 'Delete script');
      const restore = action('restore', 'Restore defaults', null, 'Restore the bundled scripts.');
      const reload = action('discard', 'Reload script', null, 'Discard edits to this script and read it from disk.');
      const refresh = action('refresh', 'Refresh list', null, 'Check the scripts folder for changes.');
      const choose = action('folder', 'Open data folder…');
      const list = node('div', 'script-files');
      list.setAttribute('aria-label', 'Lua scripts');
      const text = node('textarea', 'script-source');
      text.wrap = 'off';
      text.spellcheck = false;
      text.setAttribute('aria-label', 'Lua source');
      const newScript = node('dialog', 'script-dialog');
      newScript.setAttribute('aria-label', 'New Lua script');
      const form = node('form', '');
      form.method = 'dialog';
      const label = node('label', '', 'Filename');
      const filename = node('input', '');
      filename.required = true;
      filename.placeholder = 'my-event.lua';
      filename.spellcheck = false;
      label.append(filename);
      const buttons = node('div', 'script-dialog-buttons');
      const cancel = node('button', '', 'Cancel');
      cancel.type = 'button';
      cancel.onclick = () => newScript.close();
      const submit = node('button', 'primary', 'Create script');
      submit.type = 'submit';
      buttons.append(cancel, submit);
      form.append(label, buttons);
      newScript.append(form);
      const body = node('div', 'script-body');
      body.append(list, text);
      toolbar.append(choose, create, refresh, heading, status, node('div', 'spacer'), save, reload, remove, restore);
      page.append(toolbar, body, newScript);
      region.replaceChildren(page);

      function controls() {
        const dirty = changed(current);
        heading.textContent = current ? current.name + (dirty ? ' *' : '') : 'Scripts';
        choose.hidden = !!access || !window.showDirectoryPicker;
        refresh.disabled = loading || !access;
        reload.disabled = loading || !current;
        save.disabled = loading || !dirty;
        create.disabled = loading || !access;
        remove.disabled = loading || !current;
        restore.disabled = loading || !access;
        text.disabled = loading || !current;
        for (const button of list.querySelectorAll('button')) button.disabled = loading;
      }

      function renderList() {
        list.replaceChildren(...names.map(name => {
          const button = node('button', name === current?.name ? 'on' : '', name);
          button.title = name;
          button.dataset.file = name;
          button.setAttribute('aria-pressed', String(name === current?.name));
          button.classList.toggle('changed', !!changed(drafts.get(name)));
          button.onclick = () => run(() => open(name));
          return button;
        }));
      }

      async function run(task) {
        if (loading) return;
        loading = true;
        controls();
        try { await task(); }
        catch (error) { if (error.name !== 'AbortError') status.textContent = error.message; }
        finally { loading = false; if (region.isConnected) controls(); }
      }

      async function open(name, force = false) {
        const draft = drafts.get(name);
        if (!force && current === draft && draft) return;
        let next = draft;
        if (force || !changed(draft)) {
          const original = await access.read(name);
          next = { name, original, text: normalized(original) };
        }
        if (!region.isConnected) return;
        drafts.set(name, next);
        selected = name;
        current = next;
        text.value = next.text;
        text.scrollTop = text.scrollLeft = 0;
        status.textContent = '';
        renderList();
      }

      async function refreshList() {
        const entries = await access.list();
        if (!region.isConnected) return;
        const missingDrafts = [...drafts].filter(([name, draft]) => changed(draft) && !entries.includes(name));
        names = [...entries, ...missingDrafts.map(([name]) => name)].sort((a, b) => a.localeCompare(b, 'en'));
        if (!names.includes(current?.name)) {
          current = null;
          text.value = '';
          renderList();
          if (names.length) await open(names.includes(selected) ? selected : names[0]);
        }
        renderList();
        if (!names.length) status.textContent = 'No Lua files in the scripts folder.';
      }

      choose.onclick = () => run(async () => {
        const root = await chooseDataFolder();
        if (!root || !region.isConnected) return;
        access = browserAccess = browserScripts(root);
        await refreshList();
      });
      refresh.onclick = () => run(refreshList);
      create.onclick = () => {
        newScript.showModal();
        filename.focus();
        filename.select();
      };
      filename.oninput = () => filename.setCustomValidity('');
      form.onsubmit = event => {
        event.preventDefault();
        const value = filename.value.trim();
        const name = /\.lua$/i.test(value) ? value : value + '.lua';
        if (!value || value === '.' || value === '..' || /[\\/:<>"|?*\x00-\x1f]/.test(name) ||
            /^(con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])\s*\./i.test(name)) {
          filename.setCustomValidity('Enter a Lua filename without a folder path or reserved characters.');
          filename.reportValidity();
          return;
        }
        newScript.close();
        run(async () => {
          await access.create(name);
          filename.value = '';
          const draft = drafts.get(name);
          if (changed(draft)) draft.original = '';
          if (!region.isConnected) return;
          selected = name;
          await refreshList();
          await open(name);
          status.textContent = 'Created ' + name + '.';
        });
      };
      remove.onclick = () => {
        const draft = current;
        if (!draft) return;
        const warning = changed(draft) ? ' Its unsaved edits will also be lost.' : '';
        if (!confirm('Permanently delete ' + draft.name + '?' + warning)) return;
        run(async () => {
          await access.remove(draft.name, draft.original);
          drafts.delete(draft.name);
          if (!region.isConnected) return;
          current = null;
          await refreshList();
          status.textContent = 'Deleted ' + draft.name + '. Restart JAPlus to apply the change.';
        });
      };
      restore.onclick = () => {
        if (!confirm('Restore the bundled Lua scripts? Saved and unsaved edits to those scripts will be replaced. Custom scripts will be kept.')) return;
        run(async () => {
          await access.restore();
          const wasBundled = defaults.some(([name]) => current?.name === name);
          for (const [name] of defaults) drafts.delete(name);
          if (!region.isConnected) return;
          if (wasBundled) current = null;
          await refreshList();
          status.textContent = 'Restored bundled scripts. Restart JAPlus to apply the changes.';
        });
      };
      reload.onclick = () => {
        if (!current || (changed(current) && !confirm('Discard this script’s edits and reload it from disk?'))) return;
        run(() => open(current.name, true));
      };
      save.onclick = () => run(async () => {
        const draft = current;
        if (!changed(draft)) return;
        const content = serialized(draft);
        await access.write(draft.name, draft.original, content);
        draft.original = content;
        if (region.isConnected) {
          status.textContent = 'Saved. Restart JAPlus to apply the script.';
          renderList();
        }
      });
      text.oninput = () => {
        if (!current) return;
        current.text = text.value;
        list.querySelector('button.on')?.classList.toggle('changed', changed(current));
        controls();
      };
      page.addEventListener('keydown', event => {
        if (!(event.ctrlKey || event.metaKey) || event.key.toLowerCase() !== 's') return;
        event.preventDefault();
        if (!save.disabled) save.click();
      });

      controls();
      if (access) run(refreshList);
      else status.textContent = window.showDirectoryPicker
        ? 'Open the game’s data folder to edit its scripts.'
        : 'Open the desktop editor to edit the scripts folder.';
    },
  };
})();
