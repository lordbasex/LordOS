// hands_deny_test.mjs — the surfaces an AI agent never reaches (sdk/handsdeny.js, docs/HANDS.md "Never"): every key names
// a real Settings page or app (a dead key fails), the pages and apps that must be there are, and the places that use
// the lists really use them (no local copy that could drift).
import { readdirSync, readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { PERSON_ONLY_SETTINGS, PERSON_ONLY_APPS, settingsPageDenied, appDenied, LENDABLE_SETTINGS, LENDABLE_APPS, settingsPageDeny, appDeny, NEVER_APPS, appNever } from '../../sdk/handsdeny.js';

const root = fileURLToPath(new URL('../../', import.meta.url));
let pass = 0, fail = 0;
const yes = (name, v) => { if (v) pass++; else { fail++; console.log(`FAIL ${name}`); } };

const settingsSrc = readFileSync(`${root}apps/settings/index.jsx`, 'utf8');
const groups = settingsSrc.slice(settingsSrc.indexOf('const GROUPS'), settingsSrc.indexOf('const SECTIONS'));
const sections = new Set([...groups.matchAll(/\[\s*'([a-z]+)'\s*,/g)].map((m) => m[1]));
yes('Settings has its pages', sections.size > 20);
for (const id of PERSON_ONLY_SETTINGS) yes(`Settings page "${id}" exists`, sections.has(id));
for (const id of PERSON_ONLY_APPS) yes(`app "${id}" exists`, existsSync(`${root}apps/${id}/manifest.json`));
for (const id of ['network', 'sharing', 'cloud', 'privacy', 'users', 'webapps', 'flatpak', 'updates', 'session'])
  yes(`"${id}" is the person's own`, settingsPageDenied(id));
for (const id of ['store', 'passwords', 'backup', 'disks', 'imager']) yes(`the ${id} app is the person's own`, appDenied(id) && appDenied(`${id}#2`));
yes('an ordinary page and app are not', !settingsPageDenied('appearance') && !appDenied('notes'));
// the firewall and its rules live in Settings → Privacy (Monitor registers them there)
const monitor = readFileSync(`${root}apps/monitor/index.jsx`, 'utf8');
yes('the firewall views are Privacy sections', /registerPrivacySection\(\{ id: 'firewall'/.test(monitor) && /registerPrivacySection\(\{ id: 'fwrules'/.test(monitor));
// the places that apply the lists use them, never a copy
yes('Settings uses settingsPageDeny', /const denied = settingsPageDeny\(section\)/.test(settingsSrc) && !/PERSON_ONLY\s*=/.test(settingsSrc));
// a lent window (docs/HANDS.md "Preparing a window"): only the audited surfaces may be lent; Passwords, the Store and the
// other person-only pages and apps never
yes('lendable pages are person-only pages', LENDABLE_SETTINGS.every((id) => PERSON_ONLY_SETTINGS.includes(id) && settingsPageDeny(id) === 'person'));
yes('lendable apps are person-only apps', LENDABLE_APPS.every((id) => PERSON_ONLY_APPS.includes(id) && appDeny(id) === 'person' && appDeny(`${id}#2`) === 'person'));
yes('the Store, the installer, Remote Desktop and Imager are never lent', ['store', 'installer', 'remote-desk', 'imager'].every((id) => appDeny(id) === true));
// (levels, docs/HANDS.md) what no level opens, `full` included
yes('Passwords is never an agent\'s, at any level', appDeny('passwords') === 'never' && appDeny('passwords#2') === 'never' && appNever('passwords') && NEVER_APPS.every((id) => PERSON_ONLY_APPS.includes(id) && !LENDABLE_APPS.includes(id)));
yes('no other app is never: full opens them', PERSON_ONLY_APPS.filter((id) => id !== 'passwords').every((id) => !appNever(id) && appDeny(id) !== 'never'));
yes('Flatpak, Updates and Session are never lent', ['flatpak', 'updates', 'session'].every((id) => settingsPageDeny(id) === true));
{
  const { NEVER_SETTINGS, settingsPageNever } = await import('../../sdk/handsdeny.js');
  yes('Privacy and Sharing are never an agent\'s, at any level: not lendable, not opened at full',
    ['privacy', 'sharing'].every((id) => settingsPageDeny(id) === 'never' && settingsPageNever(id) && !LENDABLE_SETTINGS.includes(id) && PERSON_ONLY_SETTINGS.includes(id)) &&
    NEVER_SETTINGS.length === 2 && !settingsPageNever('network'));
}
yes('an ordinary page and app: no handsDeny', settingsPageDeny('appearance') === undefined && appDeny('notes') === undefined);
// (security scan 0.8.9.6.2, F4) the whole content column of a person-only page, its header included, and Cloud's sheets
yes('a person-only page: the whole content column is handsDeny (header too)', /<View handsDeny=\{denied\} handsSurface=\{denied \? `settings:\$\{section\}` : undefined\} style=\{\{ flex: 1, minWidth: 0 \}\}>\s*<View style=\{\{ height: 48/.test(settingsSrc));
yes('Cloud\'s sheets are handsDeny never with the page (a sign-in, the recovery kit)', /<CloudSheets handsDeny=\{denied\} \/>/.test(settingsSrc) &&
  /<View handsDeny=\{handsDeny \? 'never' : undefined\} handsSurface=\{handsDeny \? 'settings:cloud' : undefined\} style=\{\{ position: 'absolute'/.test(readFileSync(`${root}apps/settings/Cloud.jsx`, 'utf8')));
{
  const cloudSrc = readFileSync(`${root}apps/settings/Cloud.jsx`, 'utf8');
  const fn = (name) => cloudSrc.slice(cloudSrc.indexOf(`function ${name}(`), cloudSrc.indexOf('\n}\n', cloudSrc.indexOf(`function ${name}(`)));
  for (const name of ['RemoveSheet', 'EmptyTrashSheet']) {
    yes(`Cloud's ${name} confirms in a destructive ConfirmDialog`, /<ConfirmDialog destructive/.test(fn(name)));
    yes(`Cloud's ${name} has no plain red confirm`, !/backgroundColor: '#e5483f'/.test(fn(name)));
  }
}
// (F3) Mail's account setup, certificate and password sheets
{   // every sheet in Mail's setup (account, certificate, password, Microsoft sign-in…) is handsDeny, and there are at least 7
  const src = readFileSync(`${root}apps/mail/Setup.jsx`, 'utf8');
  const all = (src.match(/<Sheet\b/g) || []).length, denied = (src.match(/<Sheet( width=\{\d+\})? handsDeny="never">/g) || []).length;
  yes('Mail\'s setup sheets are handsDeny never (a sign-in: no Hands level opens them)', all >= 7 && denied === all);
}
{   // (Mail roadmap stage 1) Mail's Settings window: Accounts and Privacy & security are the person's own, as the accounts panel
  const src = readFileSync(`${root}apps/mail/Settings.jsx`, 'utf8');
  yes('Mail Settings → Accounts, Microsoft and Security are handsDeny never (sign-ins, keys: no Hands level opens them)',
    /\{ id: 'accounts', Comp: Accounts, handsDeny: 'never'[,} ]/.test(src) && /\{ id: 'microsoft', Comp: MsSettings, handsDeny: 'never'[,} ]/.test(src) &&
    /\{ id: 'security', Comp: Security, handsDeny: 'never'[,} ]/.test(src) && /<Button small primary handsDeny="never" final disabled=\{busy\} label=\{busy \? t\('mail\.crypto\.creating'\)/.test(src));
  yes('Mail Settings → Privacy & security is handsDeny', /\{ id: 'privacy', Comp: Privacy, handsDeny: true[,} ]/.test(src));
  yes('Mail Settings applies a section\'s handsDeny', /<View handsDeny=\{sec\.handsDeny \|\| undefined\}/.test(src));
}
yes('every app window uses appDeny', /handsDeny=\{appDeny\(app\.id\)\}/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')));
yes('every destructive confirmation is handsDeny', /handsDeny=\{handsDeny \?\? !!destructive\}/.test(readFileSync(`${root}sdk/controls.jsx`, 'utf8')));
yes('the trust dialog is handsDeny', /ConfirmDialog cautious handsDeny="never"/.test(readFileSync(`${root}apps/settings/Appearance.jsx`, 'utf8')));
yes('the power dialog is handsDeny', /handsDeny: true/.test(readFileSync(`${root}sdk/power.jsx`, 'utf8')));
yes('Settings → AI → Hands is handsDeny never (its levels and its log too)', /<View handsDeny="never" style/.test(readFileSync(`${root}apps/settings/AI.jsx`, 'utf8')) &&
  !/<View handsDeny style/.test(readFileSync(`${root}apps/settings/AI.jsx`, 'utf8')));
{
  const hj = readFileSync(`${root}sdk/hands.jsx`, 'utf8');
  yes('Hands\' own prompt, approval, banner and turn card are never', !/handsDeny: true/.test(hj) && (hj.match(/handsDeny: 'never'/g) || []).length >= 6);
  yes('the approval prompt is in the system band', /at\('system', HandsPrompt, HandsApprove,/.test(readFileSync(`${root}sdk/index.js`, 'utf8')));
  yes('the permission sheets are never: Flatpak folders, Mail\'s file pick, a style\'s trust, a machine\'s recovery key',
    (readFileSync(`${root}sdk/flatpakfolders.jsx`, 'utf8').match(/handsDeny="never"/g) || []).length === 3 && !/handsDeny: true/.test(readFileSync(`${root}sdk/mailpick.jsx`, 'utf8')) &&
    /ConfirmDialog cautious handsDeny="never"/.test(readFileSync(`${root}apps/settings/Appearance.jsx`, 'utf8')) && /<View handsDeny="never"/.test(readFileSync(`${root}apps/machines/vmkey.jsx`, 'utf8')));
  yes('the runtime passes never to the engine', /v === 'person' \|\| v === 'never' \? v : !!v/.test(readFileSync(`${root}runtime/index.js`, 'utf8')));
  yes('the levels and the approval\'s answer are the person\'s natives', /"hands\.approve", "hands\.log"/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) &&
    // (step 3) the levels are the grant's: no native sets them, a change is asked for by the person only (by name and in
    // the native) and applied by their password on the login screen
    /"hands\.confirm",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) && !/JS_CFUNC_DEF\("levels"/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8')) &&
    /static JSValue f_confirm\(JSContext \*c, JSValueConst t, int argc, JSValueConst \*argv\) \{\n    \(void\)t;\n    if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) return js_throw_code\(c, "hands\.refused", NULL\);/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8')) &&
    /if \(on && !hands_qa_mode\(\) && handsgrant_lockable\(\) && !handsgrant_get\(\)->on\) return js_throw_code\(c, "hands\.refused", NULL\);/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8')));
  // (option B, 2026-12-02) the in-place password prompt: LordOS's own, never an agent's; the password goes only from
  // lord.hands.confirmPassword to the root helper's user-verify, which JavaScript can't ask by itself
  yes('the password prompt is never an agent\'s and black in captures', /export function HandsConfirm\(\) \{[\s\S]*?h\(View, \{ handsDeny: 'never'[\s\S]*?h\(View, \{ protected: true[\s\S]*?h\(SecretField, \{/.test(hj) &&
    /at\('system', HandsPrompt, HandsApprove, HandsConfirm,/.test(readFileSync(`${root}sdk/index.js`, 'utf8')));
  // the login password never exists in JavaScript: the prompt has no text field of JS's, the SDK's secret field keeps a
  // count and a handle only, and lord.secret has no native that returns text
  {
    const body = hj.slice(hj.indexOf('export function HandsConfirm()'), hj.indexOf('export function HandsApprove()'));
    const sf = readFileSync(`${root}sdk/secretfield.jsx`, 'utf8');
    const js = readFileSync(`${root}server/src/ui/js_secfield.c`, 'utf8');
    const mainc = readFileSync(`${root}server/src/main.c`, 'utf8');
    yes('the prompt has no JavaScript text field and no password state', !/TextInput/.test(body) && !/setPw|value: pw|useState\(''\)/.test(body) && !/import \{[^}]*TextInput/.test(hj));
    yes('the password is sent as the field\'s handle', /a\.confirmPassword\(handle\) === true/.test(hj) && /secfield_take\(h, verify_send, &id\);/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8')) &&
      !/JS_ToCString|JS_GetArrayBuffer|JS_GetTypedArrayBuffer/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8').split('static JSValue f_confirm_password')[1].split('\n}')[0]));
    yes('the SDK\'s secret field holds a count and a handle, never text', /const \[chars, setChars\] = useState\(0\);/.test(sf) && !/\bvalue\b|onChange|clipboard|selection/i.test(sf.replace(/\/\/.*$/gm, '')));
    // a closed list: handles, counts and yes or no. No native returns what was typed (no string is ever made here)
    yes('lord.secret is a closed list of natives and nothing returns what was typed',
      (js.match(/JS_CFUNC_DEF\("[a-zA-Z]+"/g) || []).map((x) => x.slice(14, -1)).join() === 'open,close,chars,add,focus,same,check,fill,keep,keepDrop,store,keepSave,keepSaved,paste,caps,usable' && !/JS_NewStringLen|JS_NewAtom|JS_NewArrayBuffer/.test(js)
      // (stage 3) the only texts made here are closed words: a literal, a choice of literals, or the wifi rule's word
      && (js.match(/JS_NewString\(c, [^;]*;/g) || []).every((x) => (/"[a-z]+"/.test(x) || /seccheck_wifi_word\(/.test(x)) && !/\b(text|buf|bytes|pw|out|json|str|entry)\b/.test(x.replace(/"[a-z]+"/g, ''))));
    yes('(stage 3) reading lord-vault into a field, keeping, storing and saving are the person\'s only', /"secret\.open", "secret\.paste", "secret\.fill", "secret\.keep", "secret\.store", "secret\.keepSave",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8'))
      && ['f_fill', 'f_store', 'f_keep_save'].every((f) => /if \(refused\(\)\)/.test(js.split(`static JSValue ${f}(`)[1].split('\n}')[0])) && /if \(refused\(\)\) \{ if \(h > 0\) secfield_close\(h\);/.test(js.split('static JSValue f_keep(')[1])
      && /"net\.wifiConnect", "net\.vpnSave", "net\.vpnCredentials", "lan\.mount",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')));
    // (stage 1) a check answers yes or no from a closed table of rules, and the handle natives are the person's only
    yes('lord.secret.check answers a yes or no of a closed rule, never text', /return JS_NewBool\(c, rule && secfield_check\(h, rule\) == 1\);/.test(js.split('static JSValue f_check(')[1].split('\n}')[0])
      && /static const struct \{ const char \*name; SecCheck fn; \} rules\[\] = \{\n        \{ "hex64", seccheck_hex64 \},\n    \};/.test(readFileSync(`${root}server/src/secret/seccheck.c`, 'utf8')));
    yes('the stage 1 handle natives are refused on an agent\'s input', /"greeter\.login", "users\.rescue", "sshroot\.", "remote\.setIce", "install\.start", "vm\.keyEnterSecret", "sftp\.openRoot",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8'))
      && ['f_users_rescue', 'f_sshroot_set', 'f_sshroot_key', 'f_sshroot_password', 'f_remote_set_ice', 'f_install_start'].every((f) => /if \(secret_refused\(\)\) \{ users_secret_close\([^)]*\); return js_throw_code\(c, "hands\.refused", NULL\); \}/.test(readFileSync(`${root}server/src/ui/js_sys.c`, 'utf8').split(`static JSValue ${f}(`).pop()))
      && /if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) \{ if \(h > 0\) secfield_close\(h\); return js_throw_code/.test(readFileSync(`${root}server/src/ui/js_sys.c`, 'utf8').split('static JSValue f_greeter_login(')[1])
      && /hands_agent_owns_input\(\)\) \{ if \(h > 0\) secfield_close\(h\); return js_throw_code/.test(readFileSync(`${root}server/src/ui/js_vm.c`, 'utf8').split('static JSValue f_key_enter_secret(')[1])
      && /hands_agent_owns_input\(\)\) \{ if \(h > 0\) secfield_close\(h\); return js_throw_code/.test(readFileSync(`${root}server/src/ui/js_sftp.c`, 'utf8').split('static JSValue f_open_root(')[1]));
    {
      const fn = (name) => js.split(`static JSValue ${name}(`)[1].split('\n}')[0];
      yes('a secret field takes the keyboard, or the clipboard, only on the person\'s own input',
        /if \(h == 0\) \{ secfield_focus\(0\); return JS_TRUE; \}[^\n]*\n    if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) return js_throw_code/.test(fn('f_focus')) &&
        /if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) return js_throw_code/.test(fn('f_paste')) && /"secret\.open", "secret\.paste",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')));
      // the natives that use a field take its handle: none of them reads a password from a JavaScript string
      const sys = readFileSync(`${root}server/src/ui/js_sys.c`, 'utf8'), vault = readFileSync(`${root}server/src/ui/js_vault.c`, 'utf8'), bk = readFileSync(`${root}server/src/ui/js_backup.c`, 'utf8');
      const body = (src, name) => src.split(`static JSValue ${name}(`)[1].split('\n}')[0];
      yes('Users\' password natives take handles, are the person\'s only and compare the repeat natively',
        /secfield_same\(hn, hr\)/.test(body(sys, 'f_users_set_password')) && /secfield_take_all\(hs, hc > 0 \? 2 : 1, users_secret_send, &u\)/.test(body(sys, 'f_users_set_password')) &&
        /secfield_same\(hp, hr\)/.test(body(sys, 'f_users_create')) && [body(sys, 'f_users_set_password'), body(sys, 'f_users_create')].every((b) => /hands_delivering\(\) \|\| hands_agent_owns_input\(\)/.test(b)) &&
        /"users\.setPassword", "users\.create", "vault\.unlockLogin",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')));
      yes('…and send only the two actions they stand for', (sys.split('static void users_secret_send')[1].split('\n}')[0].match(/"user-[a-z]+"/g) || []).join() === '"user-add","user-passwd"');
      yes('the keyring\'s unlock takes a handle and is the person\'s only', /secfield_take\(h, unlock_send, &id\)/.test(body(vault, 'f_unlock_login')) &&
        /hands_delivering\(\) \|\| hands_agent_owns_input\(\)/.test(body(vault, 'f_unlock_login')) && !/JS_ToCString/.test(body(vault, 'f_unlock_login')));
      yes('Backups\' unlock takes handles', /secfield_take\(h, unlock_use, &u\)/.test(body(bk, 'f_unlock_secret')) && /secfield_same\(h, rep\)/.test(body(bk, 'f_unlock_secret')) && !/JS_ToCString/.test(body(bk, 'f_unlock_secret')));
      // the SDK's form field: a count and a handle on the secret side; an agent sees a password field with no value
      const pf = readFileSync(`${root}sdk/passwordfield.jsx`, 'utf8');
      yes('the form\'s password field is protected, secure and without a value or a way to set one',
        /protected: true, accessibilityRole: 'textfield', accessibilityLabel: placeholder \|\| undefined, accessibilityState: \{ secure: true \}/.test(pf) && !/handsSetValue|accessibilityValue/.test(pf));
    }
    yes('opening a secret field is the person\'s only', /"secret\.open",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) &&
      /static JSValue f_open\([^)]*\) \{\n    \(void\)t; \(void\)argc; \(void\)argv;\n    if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) return js_throw_code/.test(js));
    yes('this computer\'s keys reach a secret field before JavaScript; injected ones are dropped',
      /if \(pkagent_key\(ev->code, ev->value\)\) break;[^\n]*\n            if \(secfield_key\(ev->code, ev->value\)\) break;[^\n]*\n[\s\S]{0,200}js_key\(ev->code, ev->value\);/.test(mainc) &&
      /static int prompt_blocks_injected\(int value\) \{ return pkagent_blocks_injected\(value\) \|\| secfield_blocks_injected\(value\); \}/.test(mainc) &&
      (mainc.match(/prompt_blocks_injected\(/g) || []).length >= 8 && !/[^_]pkagent_blocks_injected\(1\)/.test(mainc.replace(/static int prompt_blocks_injected[^\n]*/, '')));
    yes('the event to the shell carries a handle, a closed word and a number', /JSValueConst args\[3\] = \{ JS_NewInt32\(ctx, handle\), JS_NewString\(ctx, what\), JS_NewInt32\(ctx, chars > 1024 \? 1024 : \(int\)chars\) \};/.test(readFileSync(`${root}server/src/ui/js.c`, 'utf8')));
    yes('the lock and the shell\'s end wipe it', (readFileSync(`${root}server/src/remote/mirror.c`, 'utf8').match(/hands_away\(\); secfield_wipe_all\(\);/g) || []).length >= 3 &&
      /void js_shutdown\(void\) \{\n    secfield_wipe_all\(\);/.test(readFileSync(`${root}server/src/ui/js.c`, 'utf8')));
  }
  yes('typing the password for a change is the person\'s only', /"hands\.confirm", "hands\.confirmPassword",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) &&
    /static JSValue f_confirm_password\(JSContext \*c, JSValueConst t, int argc, JSValueConst \*argv\) \{\n    \(void\)t;\n    if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) return js_throw_code\(c, "hands\.refused", NULL\);/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8')));
  yes('JavaScript can\'t ask the root helper whether a password is right', /admin_known\(a\) && strcmp\(a, "user-verify"\) \? admin_send/.test(readFileSync(`${root}server/src/ui/js_sys.c`, 'utf8')) &&
    !/user-verify/.test(readFileSync(`${root}sdk/hands.jsx`, 'utf8')) && !/user-verify/.test(readFileSync(`${root}apps/settings/AI.jsx`, 'utf8')));
  yes('the action log is out of lord.fs', /"\/\.local\/state\/lordos\/hands",/.test(readFileSync(`${root}server/src/fsops.c`, 'utf8')));
}
// the person-only controls outside the denied pages and apps (security scan F1, F5)
const has = (f, re) => re.test(readFileSync(`${root}${f}`, 'utf8'));
yes('the Terminal\'s Passwords bar is handsDeny never', has('apps/terminal/SecretBar.jsx', /<View handsDeny="never" style/));
yes('the Terminal\'s save-to-Passwords bar is handsDeny never', has('apps/terminal/SaveBar.jsx', /<View handsDeny="never" style/));
yes('Monitor\'s per-app firewall switch is handsDeny never', has('apps/monitor/Network.jsx', /<View handsDeny="never" onClick=\{\(e\) => \{ e\.stopPropagation\(\); flip\(\); \}\}/));
yes('the firewall rule sheet is handsDeny never', (readFileSync(`${root}apps/monitor/RuleSheet.jsx`, 'utf8').match(/<View handsDeny="never"/g) || []).length === 2 &&
  !/<View handsDeny style/.test(readFileSync(`${root}apps/monitor/RuleSheet.jsx`, 'utf8')));
yes('the blocklists are handsDeny never', has('apps/monitor/Blocklists.jsx', /<View handsDeny="never" style/));
yes('Sentinela\'s blocklist Remove is handsDeny never', has('apps/settings/Sentinela.jsx', /<Button small handsDeny="never" label=\{tr\('sentinela\.block\.remove'\)\}/));

// (security review of the levels) what grants a permission or shows a secret is 'never', whatever the level
yes('a machine\'s automation consent and its transfer-folder answers are handsDeny never',
  (readFileSync(`${root}apps/machines/configure.jsx`, 'utf8').match(/\{askAuto \? <ConfirmDialog handsDeny="never" /g) || []).length === 2 &&
  /<View handsDeny="never">\s*<Segmented small value=\{xw\}/.test(readFileSync(`${root}apps/machines/configure.jsx`, 'utf8')) &&
  /<ChoiceDialog handsDeny="never" title=\{tr\('machines\.xferAsk\.title'/.test(readFileSync(`${root}apps/machines/vmwindow.jsx`, 'utf8')));
yes('removing a Flatpak app\'s folder permission is handsDeny never', has('apps/settings/Flatpak.jsx', /<ConfirmDialog area=\{area\} handsDeny="never" title=/));
yes('a password field stays a secret for an agent while its app shows it (TextInput secret)',
  /protected=\{!!secure \|\| !!secret\}/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')) && /accessibilityState=\{\{ secure: !!secure \|\| !!secret \}\}/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')) &&
  /accessibilityValue=\{secure \|\| secret \? undefined/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')) && /handsSetValue=\{secure \|\| secret \? undefined/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')) &&
  (readFileSync(`${root}apps/imager/ui/StepCustomise.jsx`, 'utf8').match(/secure=\{!show\} secret /g) || []).length === 3 && !/secure=\{!show\}(?! secret)/.test(readFileSync(`${root}apps/imager/ui/StepCustomise.jsx`, 'utf8')));
{ // no field anywhere turns `secure` off from its app's own state without `secret` (a reveal toggle an agent could press at `full`)
  const bad = [];
  const walk = (d) => { for (const e of readdirSync(d, { withFileTypes: true })) { const f = `${d}/${e.name}`; if (e.isDirectory()) { if (!/node_modules|dist|build/.test(e.name)) walk(f); } else if (/\.jsx$/.test(e.name)) { const t = readFileSync(f, 'utf8'); for (const m of t.matchAll(/secure=\{!\w+\}(?! secret)/g)) bad.push(`${f}: ${m[0]}`); } } };
  walk(`${root}apps`); walk(`${root}sdk`); walk(`${root}themes`);
  yes(`no reveal toggle without secret${bad.length ? `: ${bad.join(', ')}` : ''}`, bad.length === 0);
}
yes('Tab skips person-only controls for an agent', has('sdk/focus.js', /agentKey\(\) && to && deniedUp\(to\)/));
yes('a person-only control swallows an agent\'s key', has('sdk/focus.js', /if \(agentKey\(\) && deniedUp\(n\)\) return true;/));
yes('a person-only app is never opened by an agent', has('sdk/hands.jsx', /if \(appClosed\(app\.id\)\) return \{ error: appNever\(app\.id\) \? 'person-only' : 'hidden-from-agent' \}/) &&
  has('sdk/hands.jsx', /const appClosed = \(id\) => \(openLevel\(\) \? appNever\(id\) : appDenied\(id\)\);/));
yes('a person-only app in front takes no agent key', has('sdk/hands.jsx', /frontDenied = !!\(f && appClosed\(appOfId\(f\)\) && !lentFront\)/));
// final steps outside a lent window (security review of handoff v2): Backups' pick saves at once, the Trash for good
{
  const rd = (f) => readFileSync(`${root}${f}`, 'utf8');
  yes('Backups: its folder pick is final (finalPick)', /<FilePicker mode="folder" cloud=\{false\} finalPick /.test(rd('apps/backup/index.jsx')));
  yes('FilePicker: an agent never picks with finalPick, its Choose is final', /finalPick && [^\n]*lord\.hands\.injecting\(\)\) return;/.test(rd('sdk/filepicker.jsx')) &&
    /<Button primary final=\{finalPick \|\| undefined\}/.test(rd('sdk/filepicker.jsx')));
  const files = rd('apps/files/index.jsx');
  yes('Files: Delete in the Trash and Empty Trash never on an agent\'s input', (files.match(/lord\.hands\?\.injecting\?\.\(\)\) return;/g) || []).length >= 2);
  yes('Backups: Pause/Resume final', /<Button final label=\{st\.userPause/.test(rd('apps/backup/index.jsx')));
  yes('Network: VPN sign-in Cancel final', /<Button final label=\{tr\('network\.cancel'\)\} onClick=\{onCancel\}/.test(rd('apps/settings/Network.jsx')));
  yes('Cloud and Web apps: the colour pickers final', /onClick=\{\(\) => pick\(c\)\} handsFinal/.test(rd('apps/settings/Cloud.jsx')) && /onClick=\{\(\) => onPick\(id\)\} handsFinal/.test(rd('apps/settings/WebApps.jsx')));
}

console.log(`hands-deny-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
