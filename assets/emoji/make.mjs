// Builds this folder from third_party/emoji: <code>.svg and index.json. Run by hand: node assets/emoji/make.mjs
// Files listed in simplified.json were converted by hand and are left alone.
import { existsSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const source = join(here, '../../third_party/emoji');
const list = join(here, 'simplified.json');
const simplified = existsSync(list) ? JSON.parse(readFileSync(list, 'utf8')) : {};
const groups = ['Smileys & Emotion', 'People & Body', 'Animals & Nature', 'Food & Drink', 'Travel & Places',
                'Activities', 'Objects', 'Symbols', 'Flags'];
const order = new Intl.Collator('en-u-co-emoji');
if (order.resolvedOptions().collation !== 'emoji') throw new Error('This Node.js has no emoji order.');

const all = [];
for (const dir of readdirSync(source, { withFileTypes: true })) {
  if (!dir.isDirectory()) continue;
  const m = JSON.parse(readFileSync(join(source, dir.name, 'metadata.json'), 'utf8'));
  const code = m.unicode.trim().replaceAll(' ', '-');
  if (!/^[0-9a-f]+(-[0-9a-f]+)*$/.test(code) || !groups.includes(m.group)) throw new Error(dir.name);
  if (!(code in simplified)) writeFileSync(join(here, code + '.svg'), readFileSync(join(source, dir.name, 'flat.svg')));
  const words = [...new Set(m.keywords.map(w => w.toLowerCase()))].filter(w => w !== m.cldr.toLowerCase());
  all.push({ code, name: m.cldr, group: groups.indexOf(m.group), words, glyph: m.glyph });
}
if (new Set(all.map(e => e.code)).size !== all.length) throw new Error('codes are not unique');
all.sort((a, b) => a.group - b.group || order.compare(a.glyph, b.glyph) || (a.code < b.code ? -1 : 1));
const lines = all.map(({ glyph, ...e }) => JSON.stringify(e));
writeFileSync(join(here, 'index.json'), `{"groups":${JSON.stringify(groups)},\n"emoji":[\n${lines.join(',\n')}\n]}\n`);
console.log(all.length, 'emojis');
