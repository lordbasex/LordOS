// locale_language_test.mjs — every place that turns the computer's locale into a LordOS language says the same (QA
// 0.8.10.3 R2: the login screen spoke Spanish (Spain) on an es_ES computer and a new account the Argentine Spanish).
// Compared: the desktop and the login screen (sdk/localename.js languageOfLocale), a new account (homedirs_ui_lang, by
// build/homedirs-test <locale>…; it uses web/weblangid.h, the command-line tools' and the web apps'), and the two
// scripts that go the other way, from a language to its locale and folders: the live system's lordos-live-prep and the
// Raspberry Pi's firstboot.
//
//   node tests/locale_language_test.mjs        (from server/, after make build/homedirs-test; run_suites.sh runs it)
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '../..');
const { languageOfLocale } = await import(path.join(root, 'sdk/localename.js'));
let n = 0, bad = 0;
const eq = (name, got, want) => { n++; if (got !== want) { bad++; console.log(`✗ ${name}: want ${JSON.stringify(want)}, got ${JSON.stringify(got)}`); } };

const dir = path.join(root, 'assets/locales');
const ids = fs.readdirSync(dir).filter((d) => fs.existsSync(path.join(dir, d, 'meta.json')));
const locales = [...ids.map((id) => `${JSON.parse(fs.readFileSync(path.join(dir, id, 'meta.json'), 'utf8')).region}.UTF-8`),
  'es_ES', 'es_ES.UTF-8@euro', ...['AR', 'BO', 'CL', 'CO', 'CR', 'CU', 'DO', 'EC', 'GT', 'HN', 'MX', 'NI', 'PA', 'PE', 'PR', 'PY', 'SV', 'US', 'UY', 'VE'].map((c) => `es_${c}.UTF-8`),
  'en_GB.UTF-8', 'pt_PT.UTF-8', 'fr_CA.UTF-8', 'zh_HK.UTF-8', 'zh_SG.UTF-8', 'ca_ES.UTF-8@valencia', 'eu_ES.UTF-8', 'C.UTF-8', 'POSIX'];
const desktop = (loc) => languageOfLocale(loc, ids) || 'en';

const bin = path.join(root, 'server/build/homedirs-test');
if (fs.existsSync(bin)) {
  const r = spawnSync(bin, locales, { encoding: 'utf8' });
  const got = r.stdout.split('\n');
  locales.forEach((loc, i) => eq(`${loc}: a new account and the desktop`, got[i], desktop(loc)));
} else console.log('locale-language: skipped the new account: needs build/homedirs-test');

// lordos-live-prep: lordos.lang=<id> on the kernel's line → LOC and the folders
const live = fs.readFileSync(path.join(root, 'tools/iso/rootfs/usr/lib/lordos/lordos-live-prep'), 'utf8');
const liveCase = live.slice(live.indexOf('case "$LANG_UI" in'));
const sh = (script, ...args) => spawnSync('sh', ['-c', script, 'sh', ...args], { encoding: 'utf8' }).stdout.trim();
const liveOf = (id) => sh(`LANG_UI=$1\n${liveCase.slice(0, liveCase.indexOf('esac') + 4)}\nprintf '%s|%s' "$LOC" "$DIRS"`, id).split('|');

// firstboot: lang= of lordos-user.txt, the locale and the folders' names (install and getent do nothing here)
const fb = fs.readFileSync(path.join(root, 'tools/rpi/rootfs/usr/lib/lordos/rpi/firstboot'), 'utf8');
const pick = (re) => { const m = re.exec(fb); if (!m) { bad++; console.log(`✗ firstboot changed: ${re}`); return ':'; } return m[0]; };
const fromFile = pick(/case "\$L" in .*esac/), toLocale = pick(/case "\$LANG_UI" in .*esac/), dirsFn = pick(/^user_dirs\(\) \{[\s\S]*?^\}/m);
const piOf = (id) => sh(`L=$1; LANG_UI=none\n${fromFile}\n${toLocale}\nprintf '%s|%s|' "$LANG_UI" "$LOC"
getent() { echo x:x:1:1::H; }; install() { for a; do :; done; printf '%s ' "$a"; }\n${dirsFn}\nuser_dirs u "$LANG_UI"`, id).split('|');

for (const id of ['en', 'es', 'es-ES', 'pt', 'fr', 'it']) {
  const [loc, dirs] = liveOf(id);
  eq(`live system: ${id} → ${loc} → the same language`, desktop(loc), id);
  const [lang, ploc, pdirs] = piOf(id);
  eq(`Raspberry Pi: lang=${id} is taken`, lang, id);
  eq(`Raspberry Pi: ${id} has the live system's locale`, ploc, loc);
  eq(`Raspberry Pi: ${id} has the live system's folders`, (pdirs || '').trim().replace(/H\//g, ''), dirs.replace(/_/g, ' '));
}

console.log(bad ? `locale-language: ${bad} of ${n} failed` : `locale-language: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
