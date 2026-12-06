'use strict';

const slots = 8;
const stats = [
  { key: 'facing', label: 'Initial facing', offset: 0x1a1, min: 1, max: 8,
    options: ['North', 'North-east', 'East', 'South-east', 'South', 'South-west', 'West', 'North-west'] },
  { key: 'orders', label: 'Orders', offset: 0x1d4, min: 0, max: 6, order: [0, 5, 1, 2, 6, 3, 4],
    options: ['Stationary', 'Close Patrol', 'Far Patrol', 'On Call', 'Seek Enemy', 'On Guard', 'Point Patrol'] },
  { key: 'attitude', label: 'In combat', offset: 0x1d3, min: 0, max: 5,
    options: ['Defensive', 'Brave Loner', 'Brave Buddy', 'Cunning Loner', 'Cunning Buddy', 'Aggressive'] },
  { key: 'health', label: 'Current health', offset: 0x183, min: 1, max: 100 },
  { key: 'maxHealth', label: 'Max. health', offset: 0x184, min: 1, max: 100 },
  { key: 'marksmanship', label: 'Marksmanship', offset: 0x191, min: 0, max: 100 },
  { key: 'agility', label: 'Agility', offset: 0x18b, min: 1, max: 100 },
  { key: 'dexterity', label: 'Dexterity', offset: 0x18c, min: 1, max: 100 },
  { key: 'wisdom', label: 'Wisdom', offset: 0x18d, min: 0, max: 100 },
  { key: 'explosives', label: 'Explosives', offset: 0x18f, min: 0, max: 100 },
  { key: 'level', label: 'Experience level', offset: 0x192, min: 1, max: 9 },
];
const armour = [
  { key: 'helmet', label: 'Helmet', offset: 0x18, min: 35, max: 38 },
  { key: 'bodyArmour', label: 'Body armour', offset: 0x3c, min: 45, max: 48 },
  { key: 'vest', label: 'Vest', offset: 0x48, min: 49, max: 53 },
];
const fields = [...stats, ...armour];
const bytes = fields.length * slots;
const stock = 255;

function decode(roster, data) {
  if (!roster) return [];
  if (roster.length !== 8192 || (data && data.length !== bytes)) throw Error('Invalid enemy profile table.');
  return Array.from({ length: slots }, (_, slot) => {
    const original = [0, 1].map(bank => {
      const at = (bank * slots + slot) * 512;
      return Object.fromEntries(fields.map(({ key, offset }) =>
        [key, roster[at + (key === 'maxHealth' ? 0x183 : offset)]]));
    });
    return { original, values: Object.fromEntries(fields.map(({ key }, i) => {
      const value = data?.[slot * fields.length + i] ?? stock;
      return [key, value === stock ? null : value];
    })) };
  });
}

function armourOptions(rules) {
  return Object.fromEntries(armour.map(field => [field.key, rules.filter(item =>
    item && item.id < stock && item.stackSize && item.behavesLike >= field.min && item.behavesLike <= field.max).map(item => item.id)]));
}

function edit(data, edits, allowedArmour) {
  if (!Array.isArray(edits) || edits.length > slots || (data && data.length !== bytes)) throw Error('Invalid enemy profile edits.');
  const result = data ? Buffer.from(data) : Buffer.alloc(bytes, stock);
  const used = new Set();
  for (const { slot, values } of edits) {
    if (!Number.isInteger(slot) || slot < 0 || slot >= slots || used.has(slot) || !values ||
        Object.keys(values).some(key => !fields.some(field => field.key === key))) throw Error('Invalid enemy profile slot.');
    used.add(slot);
    const at = slot * fields.length;
    fields.forEach(({ key, min, max, label }, i) => {
      if (!Object.hasOwn(values, key)) return;
      const value = values[key];
      if (value !== null && (!Number.isInteger(value) ||
          (allowedArmour[key] ? value !== 0 && !allowedArmour[key].includes(value) : value < min || value > max))) {
        throw Error('Invalid enemy profile value for ' + label + '.');
      }
      result[at + i] = value ?? stock;
    });
    if (result[at + 3] !== stock && result[at + 4] !== stock && result[at + 3] > result[at + 4]) {
      throw Error('Current health cannot exceed maximum health.');
    }
  }
  return result;
}

module.exports = { bytes, stock, stats, armour, armourOptions, decode, edit };
