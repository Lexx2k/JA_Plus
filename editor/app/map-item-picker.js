(() => {
  let nextId = 0;

  function create(select, label, sprite) {
    const root = document.createElement('div');
    root.className = 'map-item-picker';
    select.hidden = true;
    const trigger = document.createElement('button');
    trigger.type = 'button';
    trigger.className = 'map-item-picker-trigger';
    trigger.setAttribute('aria-label', label);
    trigger.setAttribute('aria-haspopup', 'listbox');
    trigger.setAttribute('aria-expanded', 'false');
    const list = document.createElement('div');
    list.className = 'map-item-picker-list';
    list.popover = 'auto';
    const search = document.createElement('input');
    search.type = 'search';
    search.spellcheck = false;
    search.placeholder = 'Search items…';
    search.setAttribute('aria-label', 'Search ' + label.toLowerCase());
    search.className = 'map-item-picker-search';
    const results = document.createElement('div');
    results.id = 'map-item-picker-' + ++nextId;
    results.setAttribute('role', 'listbox');
    results.setAttribute('aria-label', label);
    const empty = document.createElement('div');
    empty.className = 'map-item-picker-empty';
    empty.setAttribute('role', 'status');
    empty.textContent = 'No matching items';
    empty.hidden = true;
    list.append(search, results, empty);
    trigger.setAttribute('aria-controls', results.id);
    trigger.popoverTargetElement = list;
    root.append(select, trigger, list);
    let choices = [];

    function content(node, choice) {
      const holder = document.createElement('span');
      holder.className = 'map-item-picker-icon';
      const id = Number(choice?.dataset.itemId ?? choice?.value);
      const url = id > 0 && sprite(id);
      if (url) {
        const image = new Image();
        image.src = url;
        image.alt = '';
        image.draggable = false;
        holder.append(image);
      }
      const name = document.createElement('span');
      name.className = 'map-item-picker-name';
      name.textContent = choice?.label ?? '';
      node.replaceChildren(holder, name);
    }
    function sync() {
      const selected = select.selectedOptions[0];
      content(trigger, selected);
      trigger.disabled = select.disabled;
      const hint = select.title || selected?.title;
      trigger.title = [...new Set([selected?.label, hint].filter(Boolean))].join('\n');
      trigger.setAttribute('aria-label', selected ? label + ': ' + selected.label : label);
    }
    function focus(choice) {
      if (!choice) return;
      choice.focus({ preventScroll: true });
      const box = choice.getBoundingClientRect();
      const top = search.getBoundingClientRect().bottom;
      const bottom = list.getBoundingClientRect().bottom;
      if (box.top < top) list.scrollTop += box.top - top;
      else if (box.bottom > bottom) list.scrollTop += box.bottom - bottom;
    }
    function choose(option) {
      list.hidePopover();
      trigger.focus({ preventScroll: true });
      if (select.value === option.value) return;
      select.value = option.value;
      sync();
      select.dispatchEvent(new Event('change', { bubbles: true }));
    }
    function filter() {
      choices = [];
      results.replaceChildren();
      const terms = search.value.toLocaleLowerCase().trim().split(/\s+/);
      let group;
      for (const option of select.options) {
        if (option.disabled || option.parentElement.disabled) continue;
        if (!terms.every(term => option.label.toLocaleLowerCase().includes(term))) continue;
        if (option.parentElement !== group) {
          group = option.parentElement;
          if (group.dataset.pickerHeading) {
            const heading = document.createElement('div');
            heading.className = 'map-item-picker-heading';
            heading.setAttribute('role', 'presentation');
            heading.textContent = group.label;
            results.append(heading);
          }
        }
        const row = document.createElement('button');
        row.type = 'button';
        row.tabIndex = -1;
        row.setAttribute('role', 'option');
        row.setAttribute('aria-selected', String(option.selected));
        content(row, option);
        row.onclick = () => choose(option);
        results.append(row);
        choices.push(row);
      }
      empty.hidden = choices.length > 0;
      list.scrollTop = 0;
    }
    search.addEventListener('input', filter);
    list.addEventListener('beforetoggle', event => {
      trigger.setAttribute('aria-expanded', String(event.newState === 'open'));
      if (event.newState !== 'open') return;
      search.value = '';
      filter();
    });
    list.addEventListener('toggle', event => {
      if (event.newState !== 'open') return;
      const box = trigger.getBoundingClientRect();
      const width = Math.min(Math.max(box.width, 210), window.innerWidth - 8);
      const below = window.innerHeight - box.bottom - 8;
      const above = box.top - 8;
      const openBelow = below >= Math.min(250, list.scrollHeight) || below >= above;
      list.style.width = width + 'px';
      list.style.left = Math.max(4, Math.min(box.left, window.innerWidth - width - 4)) + 'px';
      list.style.maxHeight = Math.min(360, Math.max(1, openBelow ? below : above)) + 'px';
      list.style.top = openBelow ? box.bottom + 2 + 'px' : box.top - list.offsetHeight - 2 + 'px';
      search.focus({ preventScroll: true });
    });
    trigger.addEventListener('keydown', event => {
      if (!['ArrowDown', 'ArrowUp'].includes(event.key)) return;
      event.preventDefault();
      if (!list.matches(':popover-open')) trigger.click();
    });
    list.addEventListener('keydown', event => {
      const current = choices.indexOf(document.activeElement);
      if (event.key === 'Escape') {
        event.preventDefault();
        list.hidePopover();
        trigger.focus({ preventScroll: true });
        return;
      }
      let target;
      if (event.target === search && event.key === 'Enter') {
        event.preventDefault();
        (choices.find(row => row.getAttribute('aria-selected') === 'true') ?? choices[0])?.click();
        return;
      }
      if (current >= 0 && event.key === 'Home') target = 0;
      else if (current >= 0 && event.key === 'End') target = choices.length - 1;
      else if (event.key === 'ArrowDown') target = Math.min(current + 1, choices.length - 1);
      else if (event.key === 'ArrowUp') {
        if (current === 0) {
          event.preventDefault();
          list.scrollTop = 0;
          search.focus({ preventScroll: true });
          return;
        }
        target = current < 0 ? choices.length - 1 : current - 1;
      } else if (current >= 0 && event.key.length === 1 && event.key !== ' ' && !event.ctrlKey && !event.altKey && !event.metaKey) {
        search.value += event.key;
        filter();
        search.focus({ preventScroll: true });
        event.preventDefault();
        return;
      } else return;
      event.preventDefault();
      focus(choices[target]);
    });
    sync();
    return { root, trigger, sync };
  }

  window.JAMapItemPicker = { create };
})();
