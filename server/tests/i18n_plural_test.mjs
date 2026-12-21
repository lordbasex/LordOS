// i18n_plural_test.mjs — sdk/i18n.js t(): a plural message whose {count} comes already formatted (formatNumber, with
// the language's thousands separator) picks its form by vars.plural (RC1-02: Files' status bar printed "50000
// elementos"; formatting the count made Number("50.000") pick the wrong form). Prints "ok"/"FAIL" lines; exit 1 on fail.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const loc = path.join(here, '../../assets/locales');
const read = (p) => { try { return fs.readFileSync(p, 'utf8'); } catch (e) { return null; } };
globalThis.lord = {
  locale: {
    catalog: (lang, ns) => read(path.join(loc, lang, `${ns}.json`)),
    languages: () => fs.readdirSync(loc).map((id) => ({ id, meta: read(path.join(loc, id, 'meta.json')) || '{}', user: false })),
    get: () => ({ user: {}, system: {} }),
  },
  settings: { load: () => '{}', get: () => '{}', set: () => {}, save: () => {} },
};
const { t, locale, formatNumber } = await import('../../sdk/i18n.js');

let fail = 0;
const eq = (name, got, want) => { if (got === want) console.log(`ok ${name}`); else { fail++; console.log(`FAIL ${name}: got ${JSON.stringify(got)} want ${JSON.stringify(want)}`); } };

locale.set({ lang: 'es', region: 'ES' });
const n = 50000;
eq('es: formatted count, plural by the number', t('files.items', { count: formatNumber(n), plural: n }), `${formatNumber(n)} elementos`);
eq('es: thousands separator present', /\d\D\d{3}/.test(formatNumber(n)), true);
eq('es: one by plural', t('files.items', { count: formatNumber(1), plural: 1 }), '1 elemento');
eq('es: count alone still works', t('files.items', { count: 1 }), '1 elemento');
locale.set({ lang: 'en', region: 'US' });
eq('en: 1,000 items', t('files.items', { count: formatNumber(1000), plural: 1000 }), '1,000 items');
eq('en: 1 item', t('files.items', { count: formatNumber(1), plural: 1 }), '1 item');
locale.set({ lang: 'pt', region: 'BR' });
eq('pt: plural form', t('files.items', { count: formatNumber(n), plural: n }).endsWith(' itens'), true);
process.exit(fail ? 1 : 0);
