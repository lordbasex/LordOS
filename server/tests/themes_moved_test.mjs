// themes_moved_test.mjs — official themes that left LordOS (sdk/themesmovedmodel.js): 0.8.9.6.3, Celeste became a
// community theme. node server/tests/themes_moved_test.mjs
import { MOVED_THEMES, MOVED_TO, moveRetiredTheme, movedThemeNotice } from '../../sdk/themesmovedmodel.js';
import fs from 'node:fs';

let n = 0, bad = 0;
const eq = (what, got, want) => {
  n++;
  if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`FAIL ${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); }
};

eq('Celeste is listed with its author', MOVED_THEMES.celeste, { name: 'Celeste', author: 'u/ExcuseOutside4981' });
eq('to Flow', MOVED_TO, 'default');
const before = { theme: 'celeste', wallpaper: 'cat:anime-15-shooting-stars', wallpapers: { 'DP-1': 'image:0123456789abcdef' }, accent: 'violeta', themeOptions: { celeste: { scheme: 'rose' } } };
const after = moveRetiredTheme(before);
eq('Celeste → Flow, the rest kept', after, { ...before, theme: 'default', themeMoved: 'celeste' });
eq('the input is not changed', before.theme, 'celeste');
for (const id of ['default', 'classic', 'workspaces', 'luna', 'meridian', null, undefined, 7]) eq(`unchanged: ${id}`, moveRetiredTheme({ theme: id }), { theme: id });
eq('no settings', moveRetiredTheme(null), null);
eq('the community Celeste already installed: stays', moveRetiredTheme({ theme: 'celeste' }, (id) => id === 'celeste'), { theme: 'celeste' });
eq('another theme installed: still moved', moveRetiredTheme({ theme: 'celeste' }, (id) => id === 'meridian').theme, 'default');
eq('a check that throws: moved', moveRetiredTheme({ theme: 'celeste' }, () => { throw new Error('x'); }).theme, 'default');
eq('an inherited name is not a moved theme', moveRetiredTheme({ theme: 'toString' }), { theme: 'toString' });
eq('the notice', movedThemeNotice(after), { name: 'Celeste', author: 'u/ExcuseOutside4981' });
eq('no notice without the key', movedThemeNotice({ theme: 'default' }), null);
eq('no notice for an unknown id', movedThemeNotice({ themeMoved: 'other' }), null);
eq('no notice for an inherited name', movedThemeNotice({ themeMoved: '__proto__' }), null);
// the theme is gone from the tree: nothing would load it as an official theme any more
eq('themes/celeste is not in the tree', fs.existsSync(new URL('../../themes/celeste', import.meta.url)), false);
const cat = JSON.parse(fs.readFileSync(new URL('../../themes/catalog.json', import.meta.url), 'utf8'));
eq('nor in the pinned catalog', cat.themes.map((t) => t.id).includes('celeste'), false);
eq('the pinned catalog keeps the official styles', ['default', 'classic', 'workspaces', 'luna'].every((id) => cat.themes.some((t) => t.id === id)), true);

console.log(bad ? `themes-moved-test: ${bad} of ${n} failed` : `themes-moved-test: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
