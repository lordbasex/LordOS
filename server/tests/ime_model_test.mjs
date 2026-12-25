// ime_model_test.mjs — what the words chosen before do in a field (sdk/imemodel.js), and that every text field of LordOS
// asks for it as it should (GitHub #537).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { imeWords } from '../../sdk/imemodel.js';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const src = (p) => fs.readFileSync(path.join(root, p), 'utf8');
let bad = 0;
const is = (name, got, want) => { const ok = got === want; if (!ok) bad++; console.log(`${ok ? 'ok' : 'FAIL'} ${name}${ok ? '' : `: ${JSON.stringify(got)}, want ${JSON.stringify(want)}`}`); };

is('an ordinary field', imeWords({ words: 'keep', on: true }), 'keep');
is('a private field', imeWords({ words: 'use', on: true }), 'use');
is('a field that asks for nothing', imeWords({ on: true }), '');
is('an unknown word', imeWords({ words: 'all', on: true }), '');
for (const words of ['keep', 'use']) is(`switched off: ${words}`, imeWords({ words, on: false }), '');

const c = src('sdk/components.jsx');
is('TextInput: no input method while secure, nothing remembered of a field that was', /focused === token && !secureRef\.current\) ime\.attach\(token, caretRect, \{ inline: true, words: privateRef\.current \? 'use' : 'keep' \}\)/.test(c)
  && /privateRef\.current = privateRef\.current \|\| !!secure \|\| !!secret;/.test(c), true);
is('Terminal: nothing remembered while a program asks for a password', /words: asking \? 'use' : 'keep'/.test(src('apps/terminal/Panes.jsx')) && /const asking = !!m\.secret;/.test(src('apps/terminal/Panes.jsx')), true);
is('Linux apps: password and private fields never compose', /PURPOSE_PASSWORD[\s\S]{0,200}HINT_HIDDEN_TEXT \| ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA/.test(src('server/src/wl/wl_textinput.c')), true);
is('the file is on the deny list', /"\/\.local\/share\/lordos\/ime\/learned",[\s\S]*"\/\.local\/share\/lordos\/ime\/learned\.tmp"/.test(src('server/src/fsprotect.h')), true);
is('and out of Backups', /default_excl\[\] = \{[^}]*"\.local\/share\/lordos\/ime\/learned"/.test(src('server/src/backup/backup.c')), true);
is('web apps: a page\'s password field is said to be one', /pw \? ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD/.test(src('server/src/web/webwin.c')), true);
is('lord-server decides again at each word', /safelist_was_open\(\) \? IME_LEARN_SESSION : IME_LEARN_KEEP/.test(src('server/src/ui/js_sys.c')) && /ime_learn_limit\(ime_words_limit\)/.test(src('server/src/ui/js_sys.c')), true);
process.exit(bad ? 1 : 0);
