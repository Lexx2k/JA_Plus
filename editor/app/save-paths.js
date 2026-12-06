// Each campaign has its own quicksave rotation and manual save directories.
(function () {
  const file = /^(quick|day|office|game\d*)\.sav$/i;
  const campaign = /^(?:game[1-9]\d*|legacy)$/i;
  const slot = /^slot[1-9]\d*$/i;
  const campaignSlot = /^(?:slot[1-9]\d*|quick[23])$/i;

  function isChild(parent, name) {
    if (!parent) return /^(saves|working)$/i.test(name) || campaign.test(name);
    if (campaign.test(parent)) return campaignSlot.test(name);
    if (parent.toLowerCase() === 'saves') return campaign.test(name) || slot.test(name);
    const parts = parent.split('/');
    return parts.length === 2 && parts[0].toLowerCase() === 'saves' && campaign.test(parts[1]) && campaignSlot.test(name);
  }
  function validFile(path) {
    const parts = path.split('/');
    return file.test(parts.pop()) && parts.every((name, i) => isChild(parts.slice(0, i).join('/'), name))
      && (!parts.length || /^working$/i.test(parts.join('/')) || campaignSlot.test(parts[parts.length - 1]));
  }
  function folderOf(path) {
    const parent = path.slice(0, Math.max(0, path.lastIndexOf('/')));
    return campaignSlot.test(parent.split('/').pop()) ? parent : '';
  }
  function campaignTime(record) {
    const header = (record || '').split(/\r?\n/, 1)[0];
    const m = /^(?:JA_CAMPAIGN_1|JA_SLOT_1 \d+ \d+|JA_SLOT_2 [TO] \d+ \d+ \d+) (\d{4}) (\d{1,2}) (\d{1,2}) (\d{1,2}) (\d{1,2})\s*$/.exec(header);
    if (!m) return '';
    const [year, month, day, hour, minute] = m.slice(1).map(Number);
    const leap = year % 4 === 0 && (year % 100 !== 0 || year % 400 === 0);
    const days = [31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31];
    if (!year || month < 1 || month > 12 || day < 1 || day > days[month - 1] || hour > 23 || minute > 59) return '';
    const pad = v => String(v).padStart(2, '0');
    return m[1] + '-' + pad(month) + '-' + pad(day) + ' ' + pad(hour) + ':' + pad(minute);
  }
  function campaignDates(files, records) {
    const dates = Object.create(null);
    for (const f of files) {
      const slot = folderOf(f.path);
      if (!slot) continue;
      const group = slot.slice(0, slot.lastIndexOf('/'));
      const key = group.split('/').pop().toLowerCase();
      const birth = campaignTime(records[group]);
      const fallback = campaignTime(f.slot);
      if (birth) dates[key] = birth;
      else if (fallback && (!dates[key] || fallback < dates[key])) dates[key] = fallback;
    }
    return dates;
  }
  function campaignLabel(key, dates) {
    if (key === 'legacy') return 'Legacy Games';
    if (key === 'saves') return 'Original slots';
    return (dates[key] || 'Undated') + ' #' + key.slice(4);
  }
  function slotLabel(key, name) {
    const folder = key.split('/').pop().toLowerCase();
    if (folder === 'slot1') return 'Quicksave 1';
    if (folder.startsWith('quick')) return 'Quicksave ' + folder.slice(5);
    return name || 'Save ' + folder.slice(4);
  }
  function currentFolder(text, prefix = 'saves/') {
    const m = /^(?:(0|[1-9]\d*)\s+)?([1-9]\d*)$/.exec(text.trim());
    if (!m) return '';
    const campaign = m[1] === undefined ? '' : m[1] === '0' ? 'legacy/' : 'game' + m[1] + '/';
    const folder = m[1] !== undefined && m[2] === '2147483646' ? 'quick2'
      : m[1] !== undefined && m[2] === '2147483647' ? 'quick3' : 'slot' + m[2];
    return prefix + campaign + folder;
  }
  function listed(files, direct, migrated) {
    return files.filter(f => {
      if (direct) return /^(game[1-9]\d*|legacy|working)\//i.test(f.path);
      return !migrated || !/^saves\/slot[1-9]\d*\//i.test(f.path);
    });
  }
  const api = { isChild, validFile, folderOf, campaignDates, campaignLabel, slotLabel, currentFolder, listed };
  if (typeof module !== 'undefined') module.exports = api;
  else window.JASavePaths = api;
})();
