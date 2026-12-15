// panel_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the emoji panel and the
// clipboard panel over a password field typed outside JavaScript (sdk/passwordfield.jsx SecretInput). Its keys are
// lord-server's own (only this computer's keyboards reach it), so neither panel can type or paste into it from
// JavaScript: before, the emoji panel's pick vanished and the clipboard panel's said nothing and was never pasted. Now
// each panel holds the keyboard while it shows (runtime holdKeyboard, E-1), its pick is copied with a notice saying to
// paste with Ctrl+V, and the field has the keys back for the person's own Ctrl+V. lord.secret is the stand-in of
// tests/secret_fields_scene.mjs. Synthetic text only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, secretFieldFocused } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { PasswordField, usePassword } from '../../sdk/passwordfield.jsx';
import { EmojiPanel, emoji, panel as emojiPanel } from '../../sdk/emoji.jsx';
import { ClipboardPanel, clipboard, clipboardPanel, openClipboardPanel, toast } from '../../sdk/clipboard.js';
import shellEn from '../../assets/locales/en/shell.json';
import emojiEn from '../../assets/locales/en/emoji.json';

const { clip } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
const CAT = { shell: shellEn, emoji: emojiEn };
lord.locale.catalog = (lang, ns) => (lang === 'en' && CAT[ns] ? JSON.stringify(CAT[ns]) : shellCatalog(lang, ns));

// ---- lord-server's side, as tests/secret_fields_scene.mjs plays it ----
const sec = { fields: new Map(), next: 1, keys: 0, clip: '' };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
lord.secret = {
  open: () => { const k = sec.next++; sec.fields.set(k, ''); sec.keys = k; return k; },
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  paste: (k) => { if (!sec.fields.has(k) || !sec.clip) return false; sec.fields.set(k, sec.fields.get(k) + sec.clip); tell(k, 'change'); return true; },
  caps: () => false,
  usable: () => true,
};
// this computer's keyboard while a secret field has the keys: nothing of it is a key event of the shell's
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
// the person's own Ctrl+V into the secret field: lord-server pastes its copy of the clipboard (secfield.c)
const personPaste = async () => { if (!sec.keys) return false; sec.clip = clip.text; const ok = lord.secret.paste(sec.keys); await flush(); return ok; };
// a key to the shell, as lord-server sends one with libxkbcommon
const key = async (name, chr = '') => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); __lordKey(0, 0, name, '', '', 0); await flush(); await wait(10); await flush(); };

let pass = null;
registerBuiltinApp({ id: 'demo', Component: () => { pass = usePassword(); return h(rt.View, { lordWin: 'demo', style: { width: 600 } }, h(PasswordField, { field: pass, autoFocus: true, placeholder: 'Password' })); } });
wm.open('demo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'demo', focused: true }), h(EmojiPanel), h(ClipboardPanel)));
await flush();
await wait(80);
await flush();

check('the password field is a secret field with the keys', !!pass?.native && sec.keys > 0 && secretFieldFocused(), `native ${pass?.native}, keys ${sec.keys}`);
const field = sec.keys;
await type('ab');
check('typing goes into it', sec.fields.get(field) === 'ab', sec.fields.get(field));

// the emoji panel: holds the keyboard, Return picks, the pick is copied and said, the field has the keys back
emoji.open();
await flush();
check('the emoji panel holds the keyboard', rt.shellHasKeyboard() && emojiPanel.get() === true);
check('the field gave up the keys to the panel', sec.keys !== field, `keys ${sec.keys}`);
toast.set(null);
clip.text = '';
await key('Enter');
await wait(20);
await flush();
const picked = clip.text;
check('Return picks: the panel is closed and the keyboard given back', emojiPanel.get() === false && !rt.shellHasKeyboard());
check('the emoji is copied', !!picked && picked !== 'ab', JSON.stringify(picked));
check('a notice says to paste it with Ctrl+V', String(toast.get() || '').includes(picked) && String(toast.get()).includes('Ctrl+V'), JSON.stringify(toast.get()));
check('nothing was typed into the field from JavaScript', sec.fields.get(field) === 'ab', sec.fields.get(field));
check('the field has the keys back', sec.keys === field && secretFieldFocused(), `keys ${sec.keys}`);
check('the person\'s Ctrl+V pastes the emoji into it', (await personPaste()) && sec.fields.get(field) === `ab${picked}`, sec.fields.get(field));

// the clipboard panel: the same, with the latest item
clipboard.set('hello-clip');
clip.text = 'hello-clip';
await flush();
openClipboardPanel('quick');
await flush();
check('the clipboard panel holds the keyboard', rt.shellHasKeyboard() && clipboardPanel.get() === 'quick');
check('the field gave up the keys to the clipboard panel', sec.keys !== field, `keys ${sec.keys}`);
toast.set(null);
const before = sec.fields.get(field);
await key('Enter');
await wait(20);
await flush();
check('Return picks: the clipboard panel is closed and the keyboard given back', !clipboardPanel.get() && !rt.shellHasKeyboard());
check('the item is on the clipboard', clip.text === 'hello-clip', JSON.stringify(clip.text));
check('a notice says it was only copied', toast.get() === shellEn['clipboard.copiedOnly'], JSON.stringify(toast.get()));
check('nothing was pasted into the field from JavaScript', sec.fields.get(field) === before, sec.fields.get(field));
check('the field has the keys back after the clipboard panel', sec.keys === field && secretFieldFocused(), `keys ${sec.keys}`);
check('the person\'s Ctrl+V pastes the item into it', (await personPaste()) && sec.fields.get(field) === `${before}hello-clip`, sec.fields.get(field));
process.exit(0);
