// hands_deny_test.mjs — the surfaces an AI agent never reaches (sdk/handsdeny.js, docs/HANDS.md "Never"): every key names
// a real Settings page or app (a dead key fails), the pages and apps that must be there are, and the places that use
// the lists really use them (no local copy that could drift).
import { readdirSync, readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { PERSON_ONLY_SETTINGS, PERSON_ONLY_APPS, settingsPageDenied, appDenied, LENDABLE_SETTINGS, LENDABLE_APPS, settingsPageDeny, appDeny, NEVER_APPS, appNever, capturePatch } from '../../sdk/handsdeny.js';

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
// the "Run in the background" list (an Android app that may run with no window; the rest are stopped when their last
// window closes, 2026-12-14) is the person's own: Settings → Android is person-only and never lent to an agent
yes('Settings → Android (the background list) is the person\'s own', settingsPageDenied('android') && !LENDABLE_SETTINGS.includes('android'));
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
// (QA Round 11, HF-1) Force Quit ends any of the person's apps without asking: person-only, never lent, opened at `full`
yes('Force Quit is person-only, never lent, not never', appDenied('forcequit') && appDenied('forcequit#2') && appDeny('forcequit') === true && !LENDABLE_APPS.includes('forcequit') && !appNever('forcequit'));
yes('its button is final everywhere', /<Button destructive final label=\{tr\('forcequit\.quit'\)\}/.test(readFileSync(`${root}apps/forcequit/index.jsx`, 'utf8')));
yes('and forceQuit refuses an agent\'s input below full whatever drew the button', /export function forceQuit\(key\) \{\n  if \(agentInputBelowFull\(\)\) return refuseAgentInput\(\);/.test(readFileSync(`${root}sdk/appcontrol.js`, 'utf8')));
{
  // (QA Round 11, HF-1) the natives' check: an agent's input below `full` is refused, the person's and `full` are not
  const { agentInputBelowFull, refuseAgentInput } = await import('../../sdk/handsdeny.js');
  const said = [];
  const prev = globalThis.lord;
  let inj = false, open = false;
  globalThis.lord = { hands: { injecting: () => inj, agentOpen: () => open, refuseInput: (w) => said.push(w) } };
  yes('the person\'s input is not refused', agentInputBelowFull() === false);
  inj = true;
  yes('an agent\'s input below full is', agentInputBelowFull() === true);
  open = true;
  yes('an agent at full is not', agentInputBelowFull() === false);
  globalThis.lord = { hands: { injecting: () => { throw new Error('x'); } } };
  yes('a check that throws refuses (fail closed)', agentInputBelowFull() === true);
  globalThis.lord = { hands: { refuseInput: (w) => said.push(w) } };
  yes('the refusal tells the call hidden-from-agent and gives the error key', refuseAgentInput() === 'hands.refused' && said.join() === 'hidden-from-agent');
  globalThis.lord = prev;
  // the sweep's other places that end a process, force a machine off or throw away what was not saved: final
  const src = (f) => readFileSync(`${root}${f}`, 'utf8');
  const mach = src('apps/machines/library.jsx') + src('apps/machines/vmwindow.jsx');
  const rows = [...mach.matchAll(/\{ label: tr\('machines\.cmd\.(?:poweroff|reset)'\)[^}]*\}/g)].map((x) => x[0]);
  yes(`Machines: every Force Off and Reset row is final (${rows.length})`, rows.length >= 5 && rows.every((r) => /final: true/.test(r)));
  yes('Machines: the shutting-down card\'s Force Off and the group\'s Force Off Both are final', /<Btn key="f" danger final label=\{tr\('machines\.cmd\.poweroff'\)\}/.test(mach) && /final: x\.k === 'delete' \|\| x\.k === 'poweroff'/.test(mach));
  yes('Terminal: closing what has processes running is final', /<Button label=\{tr\('terminal\.dialog\.close'\)\} primary final /.test(src('apps/terminal/Chrome.jsx')));
  yes('Terminal: and its Enter refuses an agent\'s input below full', /if \(e\.key === 'Enter'\) \{ if \(agentInputBelowFull\(\)\) \{ refuseAgentInput\(\); return; \}/.test(src('apps/terminal/index.jsx')));
  // (review) the rows are drawn by Machines' own PopMenu (the library's ··· and right-click menus, the window's power
  // button): its MenuItem must carry the rows' final marks, or a final: true there would mark nothing
  yes('Machines: its own menus put the rows\' Hands marks on them', /handsFinal=\{rowFinal\(it\)\}/.test(src('apps/machines/ui.jsx')));
  yes('Text Editor: Don\'t save is final', /<Button final label=\{tr\('editor\.confirm\.discard'\)\}/.test(src('apps/editor/index.jsx')));
  yes('Mail: dropping a recovered message is final', /<Button small final label=\{sure === o\.slot/.test(src('apps/mail/Recovered.jsx')));
  yes('Databases: Discard (and ↻ while edits wait) is final', /<Btn small final label=\{tr\('databases\.discard'\)\}/.test(src('apps/databases/structure.jsx')) && /final=\{changes\.length > 0\}/.test(src('apps/databases/structure.jsx')));
  const sen = src('sdk/sentinela.js');
  yes('Sentinela: End and block and a machine\'s shutdown refuse an agent\'s input below full (Settings, notification, centre)', /AGENT_REFUSED = new Set\(\['end_block', 'vm_shutdown'\]\)/.test(sen) && /if \(AGENT_REFUSED\.has\(id\) && agentInputBelowFull\(\)\)/.test(sen)
    && /\(action === 'end' \|\| action === 'blocklist'\) && agentInputBelowFull\(\)/.test(sen));
  yes('Sentinela\'s and Get Info\'s buttons that end a process are final', /final=\{id === 'end_block' \|\| id === 'vm_shutdown' \|\| undefined\}/.test(src('apps/settings/Sentinela.jsx'))
    && /final=\{a === 'end' \|\| a === 'blocklist' \|\| undefined\}/.test(src('apps/monitor/Describe.jsx')));
}
{
  // (QA Round 11, HF-1 sweep) every Monitor button that ends a process is final: Quit, Force Quit, Quit all
  const src = readFileSync(`${root}apps/monitor/Processes.jsx`, 'utf8');
  const ends = [...src.matchAll(/<Button [^>]*onClick=\{\(\) => run\('(?:KILL|TERM)'[^>]*\/>/g)].map((x) => x[0]);
  yes(`Monitor: every button that ends a process is final (${ends.length})`, ends.length >= 7 && ends.every((b) => / final /.test(b)));
}
// (levels, docs/HANDS.md) what no level opens, `full` included
yes('Passwords is never an agent\'s, at any level', appDeny('passwords') === 'never' && appDeny('passwords#2') === 'never' && appNever('passwords') && NEVER_APPS.every((id) => PERSON_ONLY_APPS.includes(id) && !LENDABLE_APPS.includes(id)));
{
  // (maintainer, 2026-12-04) the camera and the microphone are the person's at every level: the Camera, LordOS Studio and
  // the Voice Recorder are 'never' like Passwords (not opened, read, clicked or lent; black in a screenshot), and the
  // natives that start a camera or a microphone or take a capture are refused to an agent's input (hands.c)
  const { CAPTURE_APPS } = await import('../../sdk/handsdeny.js');
  yes('the three capture apps', [...CAPTURE_APPS].sort().join() === 'camera,recorder,studio');
  yes('Camera, LordOS Studio and the Voice Recorder are never an agent\'s, at any level',
    CAPTURE_APPS.every((id) => appDenied(id) && appNever(id) && appDeny(id) === 'never' && appDeny(`${id}#2`) === 'never' && PERSON_ONLY_APPS.includes(id) && NEVER_APPS.includes(id) && !LENDABLE_APPS.includes(id)));
  yes('each declares the camera or the microphone', CAPTURE_APPS.every((id) => { const m = JSON.parse(readFileSync(`${root}apps/${id}/manifest.json`, 'utf8')); return (m.permissions || []).some((p) => p === 'camera' || p === 'microphone'); }));
  // every LordOS app whose manifest asks for the camera is one of them (a new camera app must be decided here)
  const camApps = readdirSync(`${root}apps`).filter((id) => { try { return (JSON.parse(readFileSync(`${root}apps/${id}/manifest.json`, 'utf8')).permissions || []).includes('camera'); } catch (e) { return false; } });
  yes(`an app that asks for the camera is a capture app (${camApps.join(', ')})`, camApps.length >= 2 && camApps.every((id) => CAPTURE_APPS.includes(id)));
  yes('no other app is never: full opens them', PERSON_ONLY_APPS.filter((id) => id !== 'passwords' && !CAPTURE_APPS.includes(id)).every((id) => !appNever(id) && appDeny(id) !== 'never'));
  yes('what no level opens', [...NEVER_APPS].sort().join() === 'camera,passwords,recorder,studio');
  const hc = readFileSync(`${root}server/src/hands/hands.c`, 'utf8'), jm = readFileSync(`${root}server/src/ui/js_media.c`, 'utf8'), jv = readFileSync(`${root}server/src/ui/js_voice.c`, 'utf8');
  yes('the capture natives are on the closed list an agent\'s input never sets off', /"media\.camera", "media\.photo", "media\.audioRecord", "studio\.preview",/.test(hc) && /"media\.screenshot", "media\.screenRecord",/.test(hc));
  yes('a video\'s start is refused in the native, its end never',
    /static JSValue f_camera_record\([\s\S]{0,500}?MM_RECORD, 2, NULL, NULL, 0, NULL, 0\);\s*return JS_NewBool\(c, r == 0\);\s*\}\s*if \(tmp\[0\]\) return JS_FALSE;[\s\S]{0,400}?if \(hands_capture_on_refused\(0, 1, js_run_origin\(\)\)\) return js_throw_code\(c, "hands\.refused", NULL\);/.test(jm));
  yes('Dictation is refused in the native too', /if \(hands_capture_on_refused\(0, 1, js_run_origin\(\)\)\) return js_throw_code\(c, "hands\.refused", NULL\);\s*\/\* an agent never turns on a microphone \*\//.test(jv));
  // Machines: a machine's microphone, a USB camera or sound device, a rule that gives one by itself (one place: hands.c)
  const vmc = readFileSync(`${root}server/src/ui/js_vm.c`, 'utf8');
  yes('a machine\'s microphone is not turned on by an agent\'s input', /int was = hands_capture_same\(m\.microphone, m\.sound_in, in\), live_n = 0;/.test(vmc) &&
    /int same = hands_capture_same\(s->mic_allowed, s->snd_in, in\);\s*was = live_n\+\+ \? \(was && same\) : same;\s*\}\s*if \(hands_capture_on_refused\(was, mi, js_run_origin\(\)\)\) return JS_NULL;/.test(vmc));
  yes('nor is another input device chosen for it: the running session\'s word, not only the file\'s', !/hands_capture_on_refused\(m\.microphone, mi\)/.test(vmc));
  {
    const stc = readFileSync(`${root}server/src/ui/js_studio.c`, 'utf8');
    yes('LordOS Studio\'s camera for every app, and another camera for it, are not an agent\'s input',
      /hands_capture_on_refused\(hands_capture_same\(on_now, cam_now, have_cam \? camera : cam_now\), s\.on != 0, js_run_origin\(\)\)/.test(stc) && /have_cam && strcmp\(cam_now, camera\) && hands_capture_on_refused\(0, 1, js_run_origin\(\)\)/.test(stc));
  }
  yes('nor a USB camera or sound device given to it', /if \(usb_capture_refused\(s, bus, dev\)\) return JS_NewString\(c, "hands\.refused"\);/.test(vmc) &&
    /int capture = vmusb_find\(VMUSB_SYS, bus, dev, &d\) \? 1 : \(d\.flags & \(VMUSB_F_VIDEO \| VMUSB_F_AUDIO\)\) != 0;\s*return capture && hands_capture_on_refused\(0, 1, js_run_origin\(\)\);/.test(vmc));
  yes('nor a rule that gives a device by itself, with the machine running or off', /if \(hands_capture_on_refused\(0, JS_ToBool\(c, argv\[2\]\), js_run_origin\(\)\)\) return JS_FALSE;/.test(vmc) &&
    /if \(ok && !usb_rule_known\(dir, ua\[i\]\) && hands_capture_on_refused\(0, 1, js_run_origin\(\)\)\) ok = 0;/.test(vmc));
  const sndc = readFileSync(`${root}server/src/ui/js_sound.c`, 'utf8');
  yes('the input level meter and a microphone\'s wave are not turned on by an agent\'s input', /if \(hands_capture_on_refused\(0, idx != 0xffffffffu, js_run_origin\(\)\)\) return JS_FALSE;/.test(sndc) && /if \(hands_capture_on_refused\(0, kind == SND_SOURCE, js_run_origin\(\)\)\) return JS_FALSE;/.test(sndc));
  yes('a microphone un-muted, another default microphone or port, a recording moved to another microphone: not an agent\'s input',
    /hands_capture_on_refused\(0, \(kind == SND_SOURCE \|\| kind == SND_OUTPUT\) && !JS_ToBool\(c, argv\[2\]\), js_run_origin\(\)\)/.test(sndc) && (sndc.match(/if \(hands_capture_on_refused\(0, kind == SND_SOURCE, js_run_origin\(\)\)\) return JS_FALSE;/g) || []).length === 3 &&
    /if \(hands_capture_on_refused\(0, kind == SND_OUTPUT, js_run_origin\(\)\)\) return JS_FALSE;/.test(sndc));
  // (review 2026-12-05) a card's profile with more inputs than its active one (a headset's microphone mode) is a
  // microphone brought up: refused by the card's own profile data, before it is sent
  yes('a profile that adds inputs is not an agent\'s input', /if \(hands_capture_on_refused\(0, snd_profile_adds_inputs\(idx, profile\), js_run_origin\(\)\)\) \{ JS_FreeCString\(c, profile\); return JS_FALSE; \}\s*int ok = snd_set_profile\(idx, profile\) == 0;/.test(sndc));
  // a microphone, or an app's recording, raised from silence is turned on like un-muting; lowering and outputs never
  yes('a microphone raised from silence is not an agent\'s input', (sndc.match(/if \(hands_capture_on_refused\(0, \(kind == SND_SOURCE \|\| kind == SND_OUTPUT\) && snd_level_from_zero\(kind, idx, (?:&v, 1|vol, n)\), js_run_origin\(\)\)\) return JS_FALSE;\s*return JS_NewBool\(c, snd_set_(?:level|volume)\(/g) || []).length === 2);
  yes('a web app\'s permission question is answered by the person only', /"webapps\.answer",/.test(hc));
  yes('one place decides it', (hc.match(/int hands_capture_on_refused\(int was_on, int now_on, int origin\) \{\s*if \(!now_on \|\| was_on\) return 0;/g) || []).length === 1);
  // (review 2026-12-05) by the run's origin too: a timer or a promise the agent's click started stays refused after the
  // person's key, as the named list (hands_origin_refused); and every capture native passes the run's origin
  yes('an agent-origin run is refused, the sticky check kept for every origin',
    /int hands_capture_on_refused\(int was_on, int now_on, int origin\) \{\s*if \(!now_on \|\| was_on\) return 0;[^\n]*\n\s*return S\.injecting \|\| S\.shell_depth > 0 \|\| origin >= HANDS_ORIGIN_AGENT \|\| hands_agent_owns_input\(\);/.test(hc));
  {
    const js = readFileSync(`${root}server/src/ui/js.c`, 'utf8');
    yes('js_run_origin is the run\'s origin, the agent\'s while its input is delivered', /int js_run_origin\(void\) \{ return hands_delivering\(\) \? HANDS_ORIGIN_AGENT : run_origin; \}/.test(js));
    const files = ['js_sound.c', 'js_vm.c', 'js_studio.c', 'js_media.c', 'js_voice.c'].map((f) => [f, readFileSync(`${root}server/src/ui/${f}`, 'utf8')]);
    const calls = files.flatMap(([f, src]) => [...src.matchAll(/hands_capture_on_refused\((.*)$/gm)].map((m) => [f, m[1]]));
    yes(`every capture check passes the run's origin (${calls.length})`, calls.length >= 14 && calls.every(([, rest]) => /js_run_origin\(\)\)/.test(rest)));
    yes('a video\'s start and dictation no longer look only at the sticky input', !/hands_agent_owns_input\(\)\) return js_throw_code\(c, "hands\.refused", NULL\);\s*\/\* an agent never turns on a microphone/.test(files[4][1]));
  }
  const bc = readFileSync(`${root}server/src/sec/brokercam.c`, 'utf8'), bs = readFileSync(`${root}server/src/sec/brokersrv.c`, 'utf8');
  yes('an isolated app\'s camera, photo, video and microphone are refused in the broker', (bc.match(/if \((?:!s->mic && )?brokersrv_hands_owns\(\)\) \{ hands_refuse\(/g) || []).length === 3 && /if \(!a->mic && hands_agent_owns_input\(\)\) \{/.test(bs));
  // LordOS Studio outside its window: the capture popover's panels (the live preview, the switch for every app, Mic Mode)
  const sj = readFileSync(`${root}sdk/studio.jsx`, 'utf8');
  yes('Studio\'s panels in the capture popover are never an agent\'s', (sj.match(/<DenyView handsDeny="never" style=\{\{ width: 320, padding: 12, maxHeight: room \}\}>/g) || []).length === 2 &&
    !/<View style=\{\{ width: 320, padding: 12, maxHeight: room \}\}>/.test(sj));
  // Settings → Hands: the list of apps an agent may be kept to offers none that no level opens, and says so
  const hp = readFileSync(`${root}apps/settings/HandsPage.jsx`, 'utf8');
  yes('"Only these apps" offers no app that no level opens', /const apps = listApps\(\)\.filter\(\(a\) => !appNever\(a\.id\)\)/.test(hp));
  yes('the page says the camera and the microphone are never an agent\'s', /'hands\.settings\.never5'/.test(hp) && (hp.match(/tr\('hands\.settings\.fullWarnCapture', captureNames\(tr\)\)/g) || []).length === 2);
  // a QA desktop has no camera and no microphone (server/src/sec/capgate.h; build/capgate-test has the rest)
  const mainc = readFileSync(`${root}server/src/main.c`, 'utf8');
  yes('--hands-qa closes the capture gate', /if \(hands_qa_flag\) \{\s*capgate_close\(\);\s*mstudio_hub_off\(\);/.test(mainc));
}
yes('Flatpak, Updates and Session are never lent', ['flatpak', 'updates', 'session'].every((id) => settingsPageDeny(id) === true));
{
  const { NEVER_SETTINGS, settingsPageNever } = await import('../../sdk/handsdeny.js');
  yes('Privacy and Sharing are never an agent\'s, at any level: not lendable, not opened at full',
    ['privacy', 'sharing'].every((id) => settingsPageDeny(id) === 'never' && settingsPageNever(id) && !LENDABLE_SETTINGS.includes(id) && PERSON_ONLY_SETTINGS.includes(id)) &&
    NEVER_SETTINGS.length === 2 && !settingsPageNever('network'));
}
yes('an ordinary page and app: no handsDeny', settingsPageDeny('appearance') === undefined && appDeny('notes') === undefined);
// (security scan 0.8.9.6.2, F4) the whole content column of a person-only page, its header included, and Cloud's sheets
yes('a person-only page: the whole content column is handsDeny (header too)', /<DenyView handsDeny=\{denied\} handsSurface=\{denied \? `settings:\$\{section\}` : undefined\} style=\{\{ flex: 1, minWidth: 0 \}\}>\s*<View style=\{\{ height: 48/.test(settingsSrc));
yes('Cloud\'s sheets are handsDeny never with the page (a sign-in, the recovery kit)', /<CloudSheets handsDeny=\{denied\} \/>/.test(settingsSrc) &&
  /<DenyView handsDeny=\{handsDeny \? 'never' : undefined\} handsSurface=\{handsDeny \? 'settings:cloud' : undefined\} style=\{\{ position: 'absolute'/.test(readFileSync(`${root}apps/settings/Cloud.jsx`, 'utf8')));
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
  yes('Mail Settings applies a section\'s handsDeny', /<DenyView handsDeny=\{sec\.handsDeny \|\| undefined\}/.test(src));
}
yes('every app window uses appDeny', /handsDeny=\{appDeny\(app\.id\)\}/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')));
{
  // (2026-12-13) the value: the dialog's own handsDeny, else the stronger of the person-only surface it was opened in
  // (sdk/handsscope.js) and its being destructive; on the dialog's root, and what its key listener goes by
  const cs = readFileSync(`${root}sdk/controls.jsx`, 'utf8');
  yes('every destructive confirmation is handsDeny', /const deny = strongerDeny\(strongerDeny\(scope\?\.deny, handsDeny \|\| undefined\), !!destructive\) \|\| false;/.test(cs)
    && /<View ref=\{root\} handsDeny=\{deny\} /.test(cs) && /const personal = !!deny;/.test(cs));
  const sc = readFileSync(`${root}sdk/handsscope.js`, 'utf8'), ly = readFileSync(`${root}sdk/layers.js`, 'utf8');
  yes('a person-only surface hands its handsDeny to what it draws elsewhere (sheets, layers, overlays)',
    (ly.match(/\.\.\.scopeProps\(scope\)/g) || []).length >= 4 && /export function DenyView\(/.test(sc)
    && /<HandsDenyScope deny=\{appDeny\(app\.id\)\}/.test(readFileSync(`${root}sdk/components.jsx`, 'utf8')));
  // "can't forget": no app draws a person-only container as a bare <View handsDeny=…> (a self-closing one draws nothing
  // inside): it is a <DenyView>, which is the View and the scope its sheets, dialogs and lists inherit
  const bare = [];
  // the whole opening tag, braces and strings followed (a style or a handler of any depth)
  const tagEnd = (src, j) => { let b = 0, q = ''; for (; j < src.length; j++) { const c = src[j]; if (q) { if (c === q) q = ''; } else if ((c === '"' || c === '\'' || c === '`') && b === 0) q = c; else if (c === '{') b++; else if (c === '}') b--; else if (c === '>' && b === 0) return j; } return -1; };
  const scan = (p) => {
    const src = readFileSync(p, 'utf8');
    for (const m of src.matchAll(/<View(?=[\s>/])/g)) {
      const e = tagEnd(src, m.index + 5);
      const tag = e < 0 ? '' : src.slice(m.index, e + 1);
      // handsDeny with or without a value (the boolean shorthand too)
      if (e < 0 || (/\shandsDeny(?=[\s=>/])/.test(tag) && !tag.endsWith('/>'))) bare.push(`${p.slice(root.length)}:${src.slice(0, m.index).split('\n').length}`);
    }
  };
  const walk = (dir) => { for (const e of readdirSync(dir, { withFileTypes: true })) { const p = `${dir}/${e.name}`; if (e.isDirectory()) walk(p); else if (e.name.endsWith('.jsx')) scan(p); } };
  walk(`${root}apps`);
  // the SDK's own person-only panels too (its dialogs, its controls and the window frame say handsDeny on purpose:
  // sdk/controls.jsx, components.jsx, windowshell.jsx, and are the scope's own ends)
  scan(`${root}sdk/studio.jsx`);
  yes(`no bare <View handsDeny> container in apps/ (use DenyView)${bare.length ? `: ${bare.join(', ')}` : ''}`, bare.length === 0);
  // the only way out of place is sdk/layers.js (Layer, WindowSheet, Overlay, Portal: each carries the scope): no app, SDK
  // module or theme source calls the reconciler's createPortal itself, so nothing is drawn elsewhere without its opener
  const raw = [];
  const portals = (dir) => { for (const e of readdirSync(dir, { withFileTypes: true })) {
    const p = `${dir}/${e.name}`;
    if (e.isDirectory()) { if (e.name !== 'node_modules') portals(p); continue; }
    if (!/\.(jsx?|mjs)$/.test(e.name) || /\.bundle\.js$/.test(e.name) || p === `${root}sdk/layers.js`) continue;
    if (/\bcreatePortal\b/.test(readFileSync(p, 'utf8'))) raw.push(p.slice(root.length));
  } };
  for (const d of ['apps', 'sdk', 'themes']) portals(`${root}${d}`);
  yes(`createPortal only in sdk/layers.js${raw.length ? `: ${raw.join(', ')}` : ''}`, raw.length === 0);
  yes('Overlay asks the nodes above its anchor too, and Portal carries the scope', /const scope = strongerScope\(ctx, scopeAbove\(a\)\);/.test(ly)
    && /return createPortal\(scope \? h\(ScopeBox, \{ scope \}, children\) : children, host\);/.test(ly));
}
yes('the trust dialog is handsDeny', /ConfirmDialog cautious handsDeny="never"/.test(readFileSync(`${root}apps/settings/Appearance.jsx`, 'utf8')));
yes('the power dialog is handsDeny', /handsDeny: true/.test(readFileSync(`${root}sdk/power.jsx`, 'utf8')));
{
  // (2026-12-29) Hands' settings are a group of the AI section's menu (sdk/settingsmenu.jsx, checked below) and one page
  // per row (apps/settings/HandsPage.jsx): every page is drawn under one root, handsDeny never; nothing of Hands is drawn
  // elsewhere
  const hp = readFileSync(`${root}apps/settings/HandsPage.jsx`, 'utf8'), ai = readFileSync(`${root}apps/settings/AI.jsx`, 'utf8');
  const fn = (name) => { const at = hp.search(new RegExp(`^(?:export )?function ${name}\\(`, 'm')); return at < 0 ? '' : hp.slice(at, hp.indexOf('\n}\n', at)); };
  const root1 = (name) => /\n  return \(\n    <DenyView handsDeny="never" style=/.test(fn(name));
  yes('Settings → AI → Hands is handsDeny never (its levels and its log too)', root1('HandsDetail') && !/handsDeny(=\{true\}| style|="person")/.test(hp) && !/handsDeny/.test(ai.replace(/^\s*\/\/.*$/gm, '')));
  const pages = ['HandsClaude', 'HandsAlma', 'HandsOther', 'HandsGeneral', 'HandsAudit', 'HandsConfirmBox', 'HandsLevel', 'HandsClients'];
  yes('every Hands page and the confirm box exist', pages.every((n) => fn(n).length > 0));
  // only HandsDetail is an exported component (handsNavDetail is a menu row's word): a page can't be drawn outside it
  yes('only the never root is exported', (hp.match(/^export function (\w+)/gm) || []).map((x) => x.slice(16)).sort().join() === 'HandsDetail,handsNavDetail');
  for (const n of pages) yes(`${n} is drawn only inside HandsDetail's tree`, !new RegExp(`<${n}\\b`).test(ai) && !new RegExp(`<${n}\\b`).test(settingsSrc));
  yes('the AI page draws the pages, in one place', /body = <HandsDetail place=\{handsPlaceFor\(view\)\}/.test(ai) && (ai.match(/<HandsDetail\b/g) || []).length === 1);
  // Skills' two pages are in a file of their own (HandsSkills.jsx): drawn by HandsDetail only, and each a never root
  // itself, so neither could be read by an agent wherever it were drawn; nothing in them is a weaker deny
  const hs = readFileSync(`${root}apps/settings/HandsSkills.jsx`, 'utf8');
  const others = readdirSync(`${root}apps/settings`).filter((f) => /\.jsx?$/.test(f) && f !== 'HandsPage.jsx' && f !== 'HandsSkills.jsx').map((f) => readFileSync(`${root}apps/settings/${f}`, 'utf8')).join('\n');
  for (const n of ['HandsInstalled', 'HandsAvailable']) {
    const at = hs.search(new RegExp(`^export function ${n}\\(`, 'm')), body = at < 0 ? '' : hs.slice(at, hs.indexOf('\n}\n', at));
    const returns = body.match(/\n\s+return \(\n\s+<[^\n]*/g) || [];
    yes(`${n} is a never root at every return`, returns.length > 0 && returns.every((r) => /<DenyView handsDeny="never" style=/.test(r)) && !/\n\s+return (?!\()/.test(body.replace(/\n\s+return;?\s*\}/g, '')));
    yes(`${n} is drawn only inside HandsDetail's tree`, new RegExp(`<${n} />`).test(fn('HandsDetail')) && (hp.match(new RegExp(`<${n}\\b`, 'g')) || []).length === 1 && !new RegExp(`\\b${n}\\b`).test(others) && !new RegExp(`<${n}\\b`).test(hs));
  }
  yes('Skills\' pages export only their two pages as components', (hs.match(/^export function (\w+)/gm) || []).map((x) => x.slice(16)).sort().join() === 'HandsAvailable,HandsInstalled'
    && !/handsDeny(=\{true\}| style|="person")/.test(hs));
  yes('the trail\'s Clear is asked in a never dialog', /<ConfirmDialog destructive handsDeny="never" title=\{tr\('hands\.settings\.auditClearTitle'\)\}/.test(hp));
}
{
  const hj = readFileSync(`${root}sdk/hands.jsx`, 'utf8');
  yes('Hands\' own prompt, approval, banner and turn card are never', !/handsDeny: true/.test(hj) && (hj.match(/handsDeny: 'never'/g) || []).length >= 6);
  yes('the approval prompt is in the system band', /at\('system', HandsPrompt, HandsApprove,/.test(readFileSync(`${root}sdk/index.js`, 'utf8')));
  yes('the permission sheets are never: Flatpak folders, Mail\'s file pick, a style\'s trust, a machine\'s recovery key',
    (readFileSync(`${root}sdk/flatpakfolders.jsx`, 'utf8').match(/handsDeny="never"/g) || []).length === 3 && !/handsDeny: true/.test(readFileSync(`${root}sdk/mailpick.jsx`, 'utf8')) &&
    /ConfirmDialog cautious handsDeny="never"/.test(readFileSync(`${root}apps/settings/Appearance.jsx`, 'utf8')) && /<DenyView handsDeny="never"/.test(readFileSync(`${root}apps/machines/vmkey.jsx`, 'utf8')));
  yes('the runtime passes never to the engine', /v === 'person' \|\| v === 'never' \? v : !!v/.test(readFileSync(`${root}runtime/index.js`, 'utf8')));
  yes('the levels and the approval\'s answer are the person\'s natives', /"hands\.approve", "hands\.approveApp", "hands\.androidForget", "hands\.log"/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) &&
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
      /if \(pkagent_key\(ev->code, ev->value\)\) break;[^\n]*\n            if \(secfield_key\(ev->code, ev->value\)\) break;[^\n]*\n[\s\S]{0,600}js_key\(ev->code, ev->value\);/.test(mainc) &&
      /static int prompt_blocks_injected\(int value\) \{ return pkagent_blocks_injected\(value\) \|\| secfield_blocks_injected\(value\); \}/.test(mainc) &&
      (mainc.match(/prompt_blocks_injected\(/g) || []).length >= 8 && !/[^_]pkagent_blocks_injected\(1\)/.test(mainc.replace(/static int prompt_blocks_injected[^\n]*/, '')));
    yes('the event to the shell carries a handle, a closed word and a number', /JSValueConst args\[3\] = \{ JS_NewInt32\(ctx, handle\), JS_NewString\(ctx, what\), JS_NewInt32\(ctx, chars > 1024 \? 1024 : \(int\)chars\) \};/.test(readFileSync(`${root}server/src/ui/js.c`, 'utf8')));
    yes('the lock and the shell\'s end wipe it', (readFileSync(`${root}server/src/remote/mirror.c`, 'utf8').match(/hands_away\(\); secfield_wipe_all\(\);/g) || []).length >= 3 &&
      /void js_shutdown\(void\) \{\n    secfield_wipe_all\(\);/.test(readFileSync(`${root}server/src/ui/js.c`, 'utf8')));
  }
  yes('typing the password for a change is the person\'s only', /"hands\.confirm", "hands\.confirmPassword",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) &&
    /static JSValue f_confirm_password\(JSContext \*c, JSValueConst t, int argc, JSValueConst \*argv\) \{\n    \(void\)t;\n    if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\) return js_throw_code\(c, "hands\.refused", NULL\);/.test(readFileSync(`${root}server/src/ui/js_hands.c`, 'utf8')));
  {
    // the Store's Android install, update, remove and repository switches: only a person's click's own synchronous run, never
    // a promise job (one queued before the click, or an await after it) that runs while the click is being dispatched
    const as = readFileSync(`${root}server/src/ui/js_androidstore.c`, 'utf8'), jsc = readFileSync(`${root}server/src/ui/js.c`, 'utf8');
    yes('the Store\'s Android actions refuse promise jobs inside a person\'s click',
      /return person_depth > 0 && !js_in_jobs\(\) && js_run_origin\(\) == HANDS_ORIGIN_SHELL/.test(as) &&
      /jobs_depth\+\+;\n    while \(\(r = JS_ExecutePendingJob\(rt, &c\)\) != 0\)\n        if \(r < 0\) dump_exception\(c\);\n    jobs_depth--;/.test(jsc) &&
      /js_jobs_mark\(1\);\n        while \(JS_ExecutePendingJob/.test(readFileSync(`${root}server/src/ui/js_wm.c`, 'utf8')) &&
      (jsc.match(/JS_ExecutePendingJob/g) || []).length === 1 &&
      /static JSValue f_set_repo[^]*?if \(!js_androidstore_person_now\(\)\)/.test(as) &&
      /static JSValue f_install[^]*?if \(!js_androidstore_person_now\(\)\)/.test(as) && /static JSValue f_remove[^]*?if \(!js_androidstore_person_now\(\)\)/.test(as));
  }
  yes('JavaScript can\'t ask the root helper whether a password is right', /admin_known\(a\) && !admin_js_refused\(a\) && !admin_js_refused_arg\(a, arg\) \? admin_send/.test(readFileSync(`${root}server/src/ui/js_sys.c`, 'utf8')) &&
    /static const char \*const no\[\] = \{ "user-verify", "android-app-install", "android-app-remove", "android-adb", NULL \};\s+if \(action\[0\] == 's' && action\[1\] == 'a' && action\[2\] == 'f' && action\[3\] == 'e' && action\[4\] == '-'\) return 1;/.test(readFileSync(`${root}server/src/adminjs.h`, 'utf8')) &&
    !/user-verify/.test(readFileSync(`${root}sdk/hands.jsx`, 'utf8')) && !/user-verify/.test(readFileSync(`${root}apps/settings/AI.jsx`, 'utf8')));
  yes('the action log is out of lord.fs', /"\/\.local\/state\/lordos\/hands",/.test(readFileSync(`${root}server/src/fsprotect.h`, 'utf8')));
}
// the person-only controls outside the denied pages and apps (security scan F1, F5)
const has = (f, re) => re.test(readFileSync(`${root}${f}`, 'utf8'));
yes('the Terminal\'s Passwords bar is handsDeny never', has('apps/terminal/SecretBar.jsx', /<DenyView handsDeny="never" style/));
yes('the Terminal\'s save-to-Passwords bar is handsDeny never', has('apps/terminal/SaveBar.jsx', /<DenyView handsDeny="never" style/));
yes('Monitor\'s per-app firewall switch is handsDeny never', has('apps/monitor/Network.jsx', /<DenyView handsDeny="never" onClick=\{\(e\) => \{ e\.stopPropagation\(\); flip\(\); \}\}/));
yes('the firewall rule sheet is handsDeny never', (readFileSync(`${root}apps/monitor/RuleSheet.jsx`, 'utf8').match(/<DenyView handsDeny="never"/g) || []).length === 2 &&
  !/<DenyView handsDeny style/.test(readFileSync(`${root}apps/monitor/RuleSheet.jsx`, 'utf8')));
yes('the blocklists are handsDeny never', has('apps/monitor/Blocklists.jsx', /<DenyView handsDeny="never" style/));
yes('Sentinela\'s blocklist Remove is handsDeny never', has('apps/settings/Sentinela.jsx', /<Button small handsDeny="never" label=\{tr\('sentinela\.block\.remove'\)\}/));

// (security review of the levels) what grants a permission or shows a secret is 'never', whatever the level
yes('a machine\'s automation consent and its transfer-folder answers are handsDeny never',
  (readFileSync(`${root}apps/machines/configure.jsx`, 'utf8').match(/\{askAuto \? <ConfirmDialog handsDeny="never" /g) || []).length === 2 &&
  /<DenyView handsDeny="never">\s*<Segmented small value=\{xw\}/.test(readFileSync(`${root}apps/machines/configure.jsx`, 'utf8')) &&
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
  yes('Files: Delete in the Trash and Empty Trash never on an agent\'s input', (files.match(/if \(agentRefused\(\)\) return;/g) || []).length >= 2);
  // (follow-up) and the agent's call is told why instead of "done"
  yes('Files: the drop tells the agent\'s call (refuseInput), and a throw counts as an agent', /const agentRefused = \(\) => \{\s*let agent = false;\s*try \{ agent = [^\n]*injecting\?\.\(\); \} catch \(e\) \{ agent = true; \}\s*if \(agent\) \{ try \{ lord\.hands\?\.refuseInput\?\.\('person-only'\);/.test(files));
  yes('Backups: Pause/Resume final', /<Button final label=\{st\.userPause/.test(rd('apps/backup/index.jsx')));
  yes('Network: VPN sign-in Cancel final', /<Button final label=\{tr\('network\.cancel'\)\} onClick=\{onCancel\}/.test(rd('apps/settings/Network.jsx')));
  yes('Cloud and Web apps: the colour pickers final', /onClick=\{\(\) => pick\(c\)\} handsFinal/.test(rd('apps/settings/Cloud.jsx')) && /onClick=\{\(\) => onPick\(id\)\} handsFinal/.test(rd('apps/settings/WebApps.jsx')));
}

{
  // (0.8.10) Disks' resize: Disks is lendable, so an agent may look at a lent window, but nothing that writes a
  // partition table or a file system is an agent's: Apply (the pending list's and the one after the dry run) is a final
  // button, the confirmation is destructive and person-only, and lord-server refuses disk-resize / disk-resize-probe
  // (every disk-* action) from an agent's input: hands.c's closed admin list has none of them
  const rz = readFileSync(`${root}apps/disks/resize.jsx`, 'utf8');
  const okList = (/static const char \*const ADMIN_OK\[\] = \{([^}]*)\}/.exec(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')) || [])[1] || '';
  yes('the agents\' admin list is found', /"wallpaper-get"/.test(okList));
  yes('no disk action is on the agents\' admin list', !/"disk-/.test(okList));
  yes('Disks: Apply in the pending list is final', /<Button small primary final label=\{tr\('disks\.queue\.apply'\)\}/.test(rz));
  yes('Disks: Apply after the dry run is final', /<Button primary final destructive label=\{tr\('disks\.apply\.go'\)\}/.test(rz));
  yes('Disks: the resize confirmation is destructive, handsDeny and final', /<ConfirmDialog destructive handsDeny final /.test(rz));
  yes('Disks: the real run happens only from the confirmation', /onOk=\{run\}/.test(rz) && (rz.match(/resizeArg\(op, false\)/g) || []).length === 1);
  yes('Disks stays lendable and person-only', appDeny('disks') === 'person' && LENDABLE_APPS.includes('disks'));
}

// ---- menus that take the keys with no node focused say so (handsPopup): lord-server then asks what they hold before
// an agent's key or text (handsmark.c hands_popup_why; QA 2026-12-13, Files' menu with a never row) ----
{
  const src = (f) => readFileSync(`${root}${f}`, 'utf8');
  yes('the context menu\'s box is marked handsPopup', /<View ref=\{boxRef\} handsPopup /.test(src('sdk/contextmenu.jsx')));
  const c = src('sdk/controls.jsx');
  yes('MenuButton\'s list is marked handsPopup', /<View ref=\{menu\} handsPopup /.test(c));
  yes('Dropdown\'s list is marked handsPopup', /<View ref=\{list\} handsPopup /.test(c));
  // a submenu's person rows are asked before the key that opens it: the row that opens it carries the mark
  yes('the context menu: a row whose submenu holds a person\'s row is marked', /submenu && holdsPersonRow\(it\.submenu\) \? <View handsDeny="never" style=\{SUBMENU_MARK_STYLE\} \/>/.test(src('sdk/contextmenu.jsx')));
  // Known limit (docs/HANDS.md): in an isolated app the session knows the app's never and person-only places
  // (BOP_HANDS_MARKS), not its final rows, so a menu there with a final row would take an agent's Down and the
  // person's Return would choose it. None has one today; this fails when one appears, so the mark kind is built first.
  const isolated = readdirSync(`${root}apps`).filter((id) => { try { return JSON.parse(src(`apps/${id}/manifest.json`)).process === 'isolated'; } catch (e) { return false; } });
  yes(`the isolated apps are found (${isolated})`, isolated.includes('mail') && isolated.includes('passwords') && isolated.length >= 5);
  const walk = (dir) => readdirSync(`${root}${dir}`, { withFileTypes: true }).flatMap((e) => (e.isDirectory() ? walk(`${dir}/${e.name}`) : /\.(jsx|js)$/.test(e.name) ? [`${dir}/${e.name}`] : []));
  const finalRows = isolated.flatMap((id) => walk(`apps/${id}`).flatMap((f) => src(f).split('\n').map((l, i) => [f, i + 1, l]).filter(([, , l]) => /\{[^{}]*\blabel:[^{}]*\bfinal: true|\{[^{}]*\bfinal: true[^{}]*\blabel:/.test(l)).map(([f2, n]) => `${f2}:${n}`)));
  yes(`no isolated app's menu has a final row (${finalRows})`, finalRows.length === 0);
  // (QA Round 15, HC-1) a delete with no Trash or undo is final everywhere (handsFinal true, never only 'auto'), in an
  // isolated app as in Files: its confirmation's button, or the button itself when it deletes at once. A menu row there
  // only opens a confirmation (it can't carry a final row, above)
  const ct = src('apps/contacts/index.jsx'), ce = src('apps/calendar/editor.jsx'), ci = src('apps/calendar/index.jsx'), ri = src('apps/reminders/index.jsx');
  yes('Contacts: the delete confirmation\'s Delete is final', /<Button key="d" primary destructive final label=\{t\('contacts\.delete'\)\}/.test(ct));
  yes('Contacts: deleting a group asks the same confirmation', /onDeleteGroup=\{\(g\) => setSheet\(\{ confirm: g \}\)\}/.test(ct) && !/onDeleteGroup=\{\(g\) => \{ contacts\.remove/.test(ct));
  yes('Calendar: an event\'s Delete and a series\' two answers are final buttons', /<Button destructive final label=\{t\('calendar\.delete'\)\}/.test(ce)
    && /<Button destructive final label=\{t\('calendar\.deleteThis'\)\}/.test(ce) && /<Button destructive final label=\{t\('calendar\.deleteAll'\)\}/.test(ce) && !/MenuList/.test(ce));
  yes('Calendar: "Delete calendar" only asks; the confirmation\'s Delete is final', /onClick: \(\) => onDelete\(cal\) \}/.test(ci) && !/calendars\.remove\(cal\.id\)/.test(ci)
    && /<Button key="d" primary destructive final label=\{t\('calendar\.delete'\)\}/.test(ci));
  yes('Reminders: a reminder\'s Delete is final; "Delete list" only asks and its confirmation\'s Delete is final', /<Button small destructive final label=\{t\('reminders\.delete'\)\} onClick=\{del\} \/>/.test(ri)
    && /onClick: \(\) => onDelete\(list\) \}/.test(ri) && !/calendars\.remove\(list\.id\)/.test(ri) && /<Button key="d" primary destructive final label=\{t\('reminders\.delete'\)\}/.test(ri));
  yes('Mail: the toolbar\'s Delete is final where it deletes for good', /final=\{deletesForGood\(\)\} onClick=\{\(\) => act\.remove\(\)\}/.test(src('apps/mail/Main.jsx')));
  yes('lord-maild refuses an agent\'s delete for good, whatever asked for it', /!strcmp\(op, "delete"\) && json_bool\(args, "hands", 0\)/.test(src('server/src/mail/maild.c'))
    && /op_marked\(const char \*op\) \{ return op_notifies\(op\) \|\| \(op && !strcmp\(op, "delete"\)\); \}/.test(src('server/src/mail/mailgate.c')));
  // one test (sdk/menunav.js rowDeny) for a row's own mark and for the submenu's: a row holdsPersonRow counts is marked itself
  yes('the SDK\'s menu rows take their handsDeny from rowDeny', /handsDeny=\{rowDeny\(it\)\}/.test(src('sdk/contextmenu.jsx')) && /handsDeny=\{rowDeny\(it\)\}/.test(c));
  yes('holdsPersonRow asks rowDeny', /rowDeny\(it\) !== undefined \|\| it\.final === true/.test(src('sdk/menunav.js')));
  // lord-server fails closed on a surface of the overlay or popover layer that nothing classified, so a theme's menu
  // needs no mark to be safe; and the field mark that lifts it is set by the SDK's focus code only, for a field's box
  const hm = src('server/src/hands/handsmark.c');
  yes('lord-server refuses an unclassified surface of the pop-up layers', /!popup_has\(c, 0, 1\) && popup_unclassified\(c, l->layout_ok\)\) return HANDS_WHY_DENIED_NODE/.test(hm) && /return popup_has\(c, 0, 0\) \? popup_loose\(c, 0, laid\) : popup_shows\(c, 0, laid\);/.test(hm));
  // which field has the keys is one holder in lord-server (hands_field_set), said by the SDK's focus code only; no node
  // prop exists for it, so nothing can be left set on a node, and a community theme's code on the stack only clears
  const users = ['apps', 'sdk', 'themes', 'runtime'].flatMap((d) => walk(d)).filter((f) => !/\.bundle\.js$/.test(f) && /hands\??\.textField|handsField/.test(src(f)));
  yes(`lord.hands.textField is called in one place, the SDK's focus code (${users})`, users.length === 1 && users[0] === 'sdk/components.jsx');
  yes('no handsField prop is left anywhere in lord-server', !/handsField|hands_field;/.test(src('server/src/ui/js.c') + src('server/src/ui/ui.h') + src('server/src/ui/js_theme.c')));
  yes('with a community theme\'s code on the stack the native only clears', /hands_field_set\(jst_on_stack\(c\) \? NULL : n\);/.test(src('server/src/ui/js_hands.c')));
  yes('and is never refused there (a refused clear would leave the last field standing)', /\{ "hands\.textField", 0, JST_ALLOW \}/.test(src('server/src/ui/js_theme.c')));
  yes('the holder is an id and a serial (a node that took a freed id is not the field)', /n->id == field_id && n->serial == field_serial/.test(hm));
  {
    // markField with the real code: every change of the text focus says the box, or 0; a menu's token says 0
    const cj = src('sdk/components.jsx');
    const code = cj.slice(cj.indexOf('const markField = (tok) => {'), cj.indexOf('const setFocus = (tok) => {'));
    const said = [];
    const boxes = new Map([['a', { current: { id: 7 } }], ['b', { current: { id: 9 } }], ['gone', { current: { id: 5, deleted: true } }], ['unmounted', { current: null }]]);
    const markField = new Function('lord', 'boxes', `${code}; return markField;`)({ hands: { textField: (id) => said.push(id) } }, boxes);
    for (const tok of ['a', 'b', 'menu-token', 'a', null, 'gone', 'unmounted', 'a', 'a']) markField(tok);
    yes(`markField: the field's box, or 0 for a menu's token, no focus, a deleted or unmounted box; said every time (${said})`, said.join() === '7,9,0,7,0,0,0,7,7');
    yes('setFocus says it before anything else runs', /const setFocus = \(tok\) => \{\n  focused = tok;\n  markField\(tok\);/.test(cj));
    const old = new Function('lord', 'boxes', `${code}; return markField;`)({}, boxes);
    let threw = false; try { old('a'); } catch (e) { threw = true; }
    yes('markField: a lord-server without the native: no mark, no throw', !threw);
  }
  // Log out, Restart and Shut Down are final wherever a menu or panel offers them (maintainer's rule, 2026-12-14). The
  // SDK's own: Search's "Log out" result and the row that draws it, the power dialog's confirm button.
  const sp = src('sdk/spotlight.js');
  yes('Search: the Log out result is final and its row says so', /id: 'logout', name: t\('shell\.menu\.logout'\), final: true/.test(sp) && /handsFinal: it\.final === true \? true : undefined/.test(sp));
  // (QA Round 7) HL-2: Lock screen is final too; O-1: a result that opens a person-only app or Settings page is final
  // (Store results, the optional apps' Store pages, an app or page of sdk/handsdeny.js), from the lists, not a copy
  yes('Search: the Lock screen result is final', /id: 'lock', name: t\('shell\.menu\.lock'\), final: true/.test(sp));
  yes('Search: personOpens uses the deny lists', /export const personOpens = \(kind, id\) => \(kind === 'app' \? appDenied\(id\) : kind === 'settings' \? settingsPageDenied\(id\) : false\)/.test(sp)
    && /import \{ appDenied, settingsPageDenied, appPersonOnlyWhy, settingsPageWhy \} from '\.\/handsdeny\.js'/.test(sp));
  yes('Search: an app result is final when the app is person-only', /final: personOpens\('app', a\.id\), finalWhy: personOpensWhy\('app', a\.id\), run: \(\) => launchApp\(a\.id\)/.test(sp));
  yes('Search: a Settings result is final when the page is person-only', /final: personOpens\('settings', x\.id\), finalWhy: personOpensWhy\('settings', x\.id\), run: \(\) => wm\.open\('settings'/.test(sp));
  yes('Search: every result that opens the Store is final', (sp.match(/wm\.open\('store'|openStorePage\(/g) || []).length === 2
    && /final: true, finalWhy: personOpensWhy\('app', 'store'\), run: \(\) => openStorePage\(a\.id\)/.test(sp) && /final: true, finalWhy: personOpensWhy\('app', 'store'\), run: \(\) => wm\.open\('store', \{ args: \{ search: query/.test(sp));
  yes('Search: both runs refuse a final result for an agent\'s input before the timer', (sp.match(/if \(item\.final && agentInput\(\)\) \{ console\.log\('hands: final result refused'\); return; \}/g) || []).length === 2);
  yes('the power dialog\'s Restart / Shut Down button is final', /primary: true, final: true, label: t\(reboot \? 'shell\.power\.restart'/.test(src('sdk/power.jsx')) && /handsFinal: final === true \? true : undefined/.test(src('sdk/power.jsx')));
  // Enter in a search surface runs the lit result, which no key gate could ask: the surface says which row that is
  // (handsSelected) and lord-server asks it before an agent's Enter; a surface that says nothing refuses the Enter.
  yes('Search (the SDK\'s panel): the lit row says handsSelected', /handsSelected: active,/.test(sp));
  yes('the runtime passes handsSelected to lord-server', /lord\.setProp\(inst\.id, 'handsSelected', !!next\.handsSelected\)/.test(src('runtime/index.js')));
  yes('lord-server: no lit row in the excused surface refuses the Enter (fail closed)', /if \(!seen && popup_unclassified\(c, l->layout_ok\)\) return HANDS_WHY_DENIED_NODE;/.test(hm));
  const hc = src('server/src/hands/hands.c');
  yes('the Enter is asked at each place an agent\'s Enter is sent (a key, typed text, the paced typing)', (hc.match(/enter_refused\(/g) || []).length === 4);
  if (/handsPopup/.test(src('themes/default/components/Menu.jsx'))) {
    yes('Flow\'s and Cube\'s launchers light the app Enter opens', ['themes/default/components/Launchpad.jsx', 'themes/cube/components/Launcher.jsx'].every((f) => /handsSelected=\{!!list\[0\] && list\[0\]\.id === a\.id\}/.test(src(f)) && /onSubmit=\{\(\) => list\[0\] && open\(list\[0\]\.id\)\}/.test(src(f))));
    yes('Classic\'s start menu lights its selected row and group', (src('themes/classic/components/StartMenu.jsx').match(/handsSelected=\{!!selected\}/g) || []).length === 2);
    yes('Workspaces\' Search lights its selected result and app', (src('themes/workspaces/components/Search.jsx').match(/handsSelected=\{!!selected\}/g) || []).length === 2);
  }
  // The themes: every place that calls session.quit / restart / shutdown from a row or a button marks it. The
  // official themes are a pinned snapshot: asked once the snapshot carries the marks (its Menu says handsPopup).
  if (/handsPopup/.test(src('themes/default/components/Menu.jsx'))) {
    const offers = walk('themes').filter((f) => /\.jsx$/.test(f) && !f.startsWith('themes/greeter/')).flatMap((f) => src(f).split('\n').map((l, i) => [f, i + 1, l]))
      .filter(([, , l]) => /session\.(quit|restart|shutdown|suspend)\(\)/.test(l) && !/^\s*(\/\/|\*)/.test(l));
    const bare = offers.filter(([f, , l]) => !/final: true|handsFinal/.test(l) && !(f === 'themes/luna/components/StartMenu.jsx' && /<FootButton /.test(l)));
    yes(`the themes offer them in ${offers.length} places, each final (${bare.map(([f, n]) => `${f}:${n}`)})`, offers.length >= 14 && bare.length === 0);
    yes('Luna\'s footer buttons (Log Out, Shut Down) are final', /<View handsFinal onClick=\{onClick\}/.test(src('themes/luna/components/StartMenu.jsx')));
    yes('Classic\'s power menu keeps final when it wraps the rows', /powerItems\.map\(\(it\) => \(it === '-' \? it : \{ \.\.\.it, onClick/.test(src('themes/classic/components/StartMenu.jsx')));
    yes('Search results carry final to their rows (Classic, Workspaces)', /final=\{it\.final\}/.test(src('themes/classic/components/StartMenu.jsx')) && /handsFinal=\{it\.final === true \? true : undefined\}/.test(src('themes/workspaces/components/Search.jsx')));
  }
  // The themes' own menus (themes/<id>/components/Menu.jsx) are a pinned snapshot of LordOS-themes-official
  // (tools/themes-sync.mjs). Unmarked, lord-server refuses an agent's keys in them whole. Marked (handsPopup), every
  // part must be there: the row's own mark from the same test the submenu's mark uses, and the submenu's mark.
  for (const id of ['default', 'cube', 'classic']) {
    const m = src(`themes/${id}/components/Menu.jsx`);
    if (!/handsPopup/.test(m)) { yes(`${id}'s menu says nothing of itself: refused whole by lord-server`, !/holdsPersonRow|rowDeny/.test(m)); continue; }
    yes(`${id}'s menu: the row's handsDeny comes from rowDeny`, /handsDeny=\{rowDeny\((it|item)\)\}/.test(m) && !/handsDeny === 'never' \? 'never' : undefined/.test(m));
    yes(`${id}'s menu: holdsPersonRow asks the same rowDeny`, /const rowDeny = /.test(m) && /rowDeny\(it\) !== undefined \|\| it\.final === true/.test(m));
    yes(`${id}'s menu: a row whose submenu holds a person's row is marked`, /submenu && holdsPersonRow\((it|item)\.submenu\) \? <View handsDeny="never" style=\{SUBMENU_MARK_STYLE\} \/>/.test(m));
    // (QA Round 7 review) LordOS's own rule (sdk/menunav.js rowFinal): final true; a danger or destructive row 'auto'
    yes(`${id}'s menu: a final row is marked, a danger row auto (rowFinal)`, /handsFinal=\{rowFinal\((it|item)\)\}/.test(m)
      && /const rowFinal = \(it\) => \(!it \|\| typeof it !== 'object' \? undefined : it\.final === true \? true : it\.final === false \? undefined : it\.danger \|\| it\.destructive \? 'auto' : undefined\);/.test(m));
  }
}

// Review 2026-12-14: the action behind a final result survives a deferral, and LordOS's own panels say what they are
{
  const src = (f) => readFileSync(`${root}${f}`, 'utf8');
  const sys = src('server/src/ui/js_sys.c'), sp = src('sdk/spotlight.js'), sr = src('sdk/sessionrestore.jsx'), js = src('server/src/ui/js.c');
  const fq = sys.slice(sys.indexOf('static JSValue f_quit('), sys.indexOf('static JSValue f_measure_text('));
  yes('lord.quit asks the run\'s origin (a timer an agent\'s click set is the agent\'s) before it ends anything',
    /hands_origin_refused\(js_run_origin\(\)\)/.test(fq) && fq.indexOf('hands_origin_refused') < fq.indexOf('ui.quit_requested = 1') && /hands\.refused/.test(fq));
  yes('a refused quit does not stay marked as the theme\'s', /ui\.quit_by_theme = 0;/.test(fq) && fq.indexOf('ui.quit_by_theme = 0') < fq.indexOf('ui.quit_requested = 1'));
  const lo = sr.slice(sr.indexOf('export function logOut()'), sr.indexOf('export function resumeSession()'));
  yes('logOut asks lord.quit first: a refusal leaves the session\'s saving as it was', lo.indexOf('lord.quit()') > 0 && lo.indexOf('lord.quit()') < lo.indexOf('flushSession(true)') && /try \{ lord\.quit\(\); \} catch/.test(lo));
  yes('the shared search run and the panel\'s own refuse a final result for an agent\'s input before the timer',
    (sp.match(/if \(item\.final && agentInput\(\)\)/g) || []).length === 2 && sp.split('if (item.final && agentInput())').slice(1).every((x) => x.indexOf('setTimeout') > 0));
  // the real code, a fake lord: run() with the agent's input on, and off
  {
    const body = sp.slice(sp.indexOf('const agentInput ='), sp.indexOf('// The same search for another surface'));
    const runSrc = sp.slice(sp.indexOf('  run(item, reveal = false) {'), sp.indexOf('};', sp.indexOf('  run(item, reveal = false) {')));
    const mk = new Function('lord', 'noteUse', 'setTimeout', 'console', `${body}; return { ${runSrc.trim()} };`);
    let inj = true, ran = 0, timers = 0;
    const o = mk({ hands: { injecting: () => inj } }, () => {}, (f) => { timers++; f(); }, { log() {} });
    o.run({ key: 'action:logout', final: true, run: () => { ran++; } });
    yes('run: a final result under an agent\'s input neither runs nor sets a timer', ran === 0 && timers === 0);
    o.run({ key: 'app:x', run: () => { ran++; } });
    yes('run: an ordinary result under an agent\'s input runs', ran === 1 && timers === 1);
    inj = false;
    o.run({ key: 'action:logout', final: true, run: () => { ran++; } });
    yes('run: the person\'s own choice of a final result runs', ran === 2);
  }
  yes('handsPopup "panel" is never a community theme\'s node', /if \(n && panel && n->theme_own\) n->hands_popup = 0;/.test(js));
  yes('the community facade\'s Overlay passes no panel', /h\(SDK\.Overlay, \{ anchor: refFromTheme\(p\.anchor\), onClose: [^}]*, layer \}/.test(src('sdk/themeapi.js')));
  yes('the runtime sends the panel word', /lord\.setProp\(inst\.id, 'handsPopup', now\)/.test(src('runtime/index.js')));
  for (const [f, re] of [['sdk/spotlight.js', /handsPopup: 'panel', onClick: \(\) => spotlight\.close\(\)/], ['sdk/livespeech.jsx', /<View handsPopup="panel" onClick=/], ['sdk/emoji.jsx', /emojiPanel: true,\n\s*handsPopup: 'panel'/],
    ['sdk/clipboard.js', /handsPopup: 'panel', onClick: close/], ['sdk/appswitcher.jsx', /handsPopup: 'panel'/], ['sdk/overview.jsx', /handsPopup: 'panel'/], ['sdk/maximizemenu.jsx', /handsPopup="panel"/],
    ['sdk/windowmenuui.jsx', /handsPopup="panel"/], ['sdk/deskwidgets.jsx', /handsPopup="panel"/], ['sdk/layers.js', /handsPopup: panel \? 'panel' : undefined/]])
    yes(`${f}: LordOS's own surface says it is a panel`, re.test(src(f)));
  yes('Settings\' own select list, which takes the keys, says it is a menu', /<View ref=\{menu\} handsPopup style=/.test(src('apps/settings/ui.jsx')));
  // every Overlay of the SDK and the apps in the pop-up layers is a panel (tooltips are another layer)
  const loose = [];
  for (const dir of ['sdk', ...readdirSync(`${root}apps`).map((a) => `apps/${a}`)]) {
    let names = [];
    try { names = readdirSync(`${root}${dir}`); } catch (e) { continue; }
    for (const n of names.filter((x) => /\.jsx?$/.test(x) && !/bundle|layers\.js|videowidget|statusplace|statusitems|traymodel|^index\.js$/.test(x))) {
      const t = src(`${dir}/${n}`);
      for (const m of t.matchAll(/<Overlay (?!panel)[^>]*>|h\(Overlay, \{ (?!panel)[^}]*\}/g)) if (!/layer="tooltip"|index=\{/.test(m[0])) loose.push(`${dir}/${n}: ${m[0].slice(0, 60)}`);
    }
  }
  yes(`no Overlay of LordOS's own is left unclassified (${loose.join(' | ')})`, loose.length === 0);
}

// (QA 2026-12-14) the refusal's word: "password" only for a secret field; a person-only app in front, a protected window or
// any other place deniedOrProtected names is "hidden-from-agent". The shell says which with `field`, next to `secure`
// (which alone decides the refusal), and hands.c picks the word from it.
{
  const hj = readFileSync(`${root}sdk/hands.jsx`, 'utf8');
  const hc = readFileSync(`${root}server/src/hands/hands.c`, 'utf8');
  yes('secretField looks only at accessibilityState.secure, up to the container', /const secretField = \(inst\) => \{[\s\S]*?own\(st, 'secure'\) === true\) return true;\s*if \(n\.isContainer\) return false;[\s\S]*?return false;\n\};/.test(hj));
  yes('focus: `secure` still counts the person-only app in front and the protected window', /const secure = held\.some\(\(n\) => deniedOrProtected\(n, a\.grant, a\.grantKey\)\) \|\| frontDenied \|\| !!\(f && wm\.get\(f\)\?\.protected\);/.test(hj));
  yes('focus: `field` is the secret field alone, sent with `secure`', /const field = held\.some\(\(n\) => secretField\(n\)\);\s*return \{ secure, field, nodes,/.test(hj));
  yes('resolve: `secure` as before, `field` next to it', /const secure = deniedOrProtected\(n, a\.grant, a\.grantKey\) \|\| !!\(st && own\(st, 'secure'\) === true\);\s*\/\/[^\n]*\n\s*return \{ node: n\.id,[^\n]*secure, field: secretField\(n\),/.test(hj));
  yes('set-value: a secret field is "password", any other such place "hidden-from-agent", both before the setter',
    /return \{ error: 'password' \};\s*if \(deniedOrProtected\(n, a\.grant, a\.grantKey\)\) return \{ error: 'hidden-from-agent' \};[\s\S]*?const set = own\(n\.props, 'handsSetValue'\);/.test(hj.split('  setvalue(a) {')[1].split('\n  },')[0]));
  yes('hands.c: `secure` refuses, `field` only picks the word (a shell that says nothing: password)',
    /int field = json_bool\(d\.root, "field", 1\);/.test(hc) && /if \(secure\) \{ \*why = field \? HANDS_WHY_PASSWORD : HANDS_WHY_DENIED_NODE; return HANDS_E_REFUSED; \}/.test(hc)
    && /if \(g->secure\) \{ \*why = g->secure == 2 \? HANDS_WHY_DENIED_NODE : HANDS_WHY_PASSWORD; return HANDS_E_REFUSED; \}/.test(hc));
}

// (QA Round 7 review) a person-only app never opens from an agent's click on a tile, the Dock or an icon (as open_app),
// the agent's ❖L doesn't lock, and Search's agent check fails closed
{
  const w = readFileSync(`${root}sdk/windows.js`, 'utf8'), ap = readFileSync(`${root}sdk/apps.js`, 'utf8');
  const hj = readFileSync(`${root}sdk/hands.jsx`, 'utf8'), sc = readFileSync(`${root}sdk/shortcuts.js`, 'utf8'), sp = readFileSync(`${root}sdk/spotlight.js`, 'utf8');
  yes('the launch gate refuses when its test throws', /export const agentLaunchRefused = \(id, args\) => \{ try \{ return !!agentLaunchGate && !!agentLaunchGate\(String\(id\), [^;]*\); \} catch \(e\) \{ return true; \} \};/.test(w));
  yes('wm.open asks it unless the exact window is open and no arguments are given', /if \(\(given \|\| !windows\.get\(\)\.some\(\(w\) => w\.id === id\)\) && agentLaunchRefused\(appId, given\)\) return null;/.test(w));
  yes('launchApp asks it first, unless that exact window is open (raised)', /export function launchApp\(id\) \{\s*\/\/[^\n]*\n\s*if \(!windows\.get\(\)\.some\(\(w\) => w\.id === id\) && agentLaunchRefused\(id\)\) return false;/.test(ap));
  yes('the refusal reaches the agent\'s call with its reason', /lord\.hands\.refuseInput\(word\)/.test(hj) && /const word = neverPage \|\| appNever\(id\) \? 'person-only' : 'hidden-from-agent';/.test(hj));
  yes('hands.jsx registers open_app\'s own test (appClosed), only for an agent\'s input',
    /setAgentLaunchGate\(\(id, args\) => \{\s*let agent = false;\s*try \{ agent = [^\n]*lord\.hands\.injecting\(\); \} catch \(e\) \{ agent = true; \}\s*if \(!agent\) return false;[\s\S]{0,300}?if \(!neverPage && !appClosed\(id\)\) return false;/.test(hj));
  yes('❖L: an agent\'s key does not lock', /const lockScreen = \(\) => \{ if \(agentKeys\(\)\) \{[^}]*return; \}/.test(sc) && /const agentKeys = \(\) => \{ try \{[^}]*\} catch \(e\) \{ return true; \} \};/.test(sc));
  yes('Search\'s agentInput fails closed', /const agentInput = \(\) => \{ try \{[^\n]*\} catch \(e\) \{ return true; \} \};/.test(sp));
}

// (QA Round 7 review) Lock and Switch user refused natively to the agent's input or its own run (not the sticky rule:
// the idle lock runs from callbacks), and a community theme's lock asks before its job
{
  const js = readFileSync(`${root}server/src/ui/js_sys.c`, 'utf8'), ta = readFileSync(`${root}sdk/themeapi.js`, 'utf8');
  yes('session_agent: the delivery or an agent-origin run only, and the call told why', /static int session_agent\(void\) \{\s*if \(!hands_delivering\(\) && js_run_origin\(\) < HANDS_ORIGIN_AGENT\) return 0;\s*hands_refuse_delivery\(HANDS_WHY_FINAL\);/.test(js));
  yes('lord.session.lock and switchUser ask it first', (js.match(/\{\s*\(void\)this_val; \(void\)argc; \(void\)argv;\s*if \(session_agent\(\)\) return js_throw_code\(c, "hands\.refused", NULL\);/g) || []).length === 2);
  yes('a community theme\'s lock asks before its job', /lock: \(\) => \{ if \(agentNow\(\)\) \{ try \{ lord\.hands\.refuseInput\?\.\('person-only'\); \} catch \(e\) \{ \/\* refused anyway \*\/ \} return; \} Promise\.resolve\(\)\.then\(lockForTheme\); \}/.test(ta));
}
// (follow-up) a Settings deep link to a page no level opens is refused to an agent's input, as a launch is
{
  const { deepLinkNever } = await import('../../sdk/handsdeny.js');
  yes('deep link: Privacy and Sharing refused', deepLinkNever('settings', { section: 'privacy' }) && deepLinkNever('settings', { section: 'sharing', nonce: 1 }));
  yes('deep link: an ordinary page, a person-only one (its page is handsDeny) and no section: not by this rule',
    !deepLinkNever('settings', { section: 'appearance' }) && !deepLinkNever('settings', { section: 'network' }) && !deepLinkNever('settings', {}) && !deepLinkNever('settings', null));
  yes('deep link: a section that is not a plain string refused', deepLinkNever('settings', { section: ['privacy'] }) && deepLinkNever('settings', { section: { toString: () => 'x' } }));
  yes('deep link: another app, or an instance of Settings', !deepLinkNever('notes', { section: 'privacy' }) && deepLinkNever('settings#2', { section: 'privacy' }));
  const hj = readFileSync(`${root}sdk/hands.jsx`, 'utf8'), w = readFileSync(`${root}sdk/windows.js`, 'utf8');
  yes('the gate asks it with the arguments wm.open was given', /const neverPage = deepLinkNever\(id, args\);/.test(hj) && /agentLaunchRefused\(appId, given\)/.test(w));
  yes('wm.open reads the arguments once: the gate and the window get the same copy', /const given = opts\.args && typeof opts\.args === 'object' \? \{ \.\.\.opts\.args \} : opts\.args \? \{\} : null;/.test(w) && /const args = given \? \{ \.\.\.given, nonce: seq\+\+ \} : null;/.test(w));
  const st = readFileSync(`${root}apps/settings/index.jsx`, 'utf8');
  yes('Settings: its sidebar, search, back/forward and a skin\'s open do not pick a never page for an agent (the call says person-only; a throw counts as an agent)',
    /const pick = \(id\) => \{ if \(agentPicksNever\(id\)\) return;/.test(st) && /const \[s, sp\] = splitPlace\(p\); if \(agentPicksNever\(s\)\) return;/.test(st) && /sectionShown\(id, hasPad, pi5, gpus\) && !agentPicksNever\(id\)\) setSection\(id\)/.test(st) && /if \(!settingsPageNever\(id\)\) return false;\s*let agent = false;\s*try \{ agent = [^\n]*injecting\?\.\(\); \} catch \(e\) \{ agent = true; \}\s*if \(agent\) \{ try \{ lord\.hands\?\.refuseInput\?\.\('person-only'\);/.test(st));
}
// (QA round 8) A-3: a launcher's row of a person-only app says open_app's reason (handsFinalWhy), never makes anything
// less final; HL-3: a minimized person-only window isn't restored for an agent's input (sdk/windows.js)
{
  const d = await import('../../sdk/handsdeny.js');
  yes('reason: a never app person-only, a lendable one hidden-from-agent, an ordinary one none',
    d.appPersonOnlyWhy('passwords') === 'person-only' && d.appPersonOnlyWhy('store') === 'hidden-from-agent' && d.appPersonOnlyWhy('notes') === undefined && d.appPersonOnlyWhy('store#2') === 'hidden-from-agent');
  yes('reason: Settings pages', d.settingsPageWhy('privacy') === 'person-only' && d.settingsPageWhy('network') === 'hidden-from-agent' && d.settingsPageWhy('appearance') === undefined);
  const sp = readFileSync(`${root}sdk/spotlight.js`, 'utf8'), rt = readFileSync(`${root}runtime/index.js`, 'utf8'), js = readFileSync(`${root}server/src/ui/js.c`, 'utf8');
  yes('Search: each person-only result carries its reason, the row says it only with its final mark',
    (sp.match(/finalWhy: personOpensWhy\(/g) || []).length === 4 && /handsFinal: it\.final === true \? true : undefined, handsFinalWhy: it\.final === true \? it\.finalWhy : undefined/.test(sp));
  yes('runtime: handsFinalWhy goes to lord-server, two words only', /const hw = \(v\) => \(v === 'person-only' \|\| v === 'hidden-from-agent' \? v : ''\);/.test(rt));
  yes('lord-server: handsFinalWhy sets only the reason', /!strcmp\(key, "handsFinalWhy"\)\) \{[\s\S]{0,500}?if \(n\) n->hands_final_why = \(uint8_t\)w;\s*\}/.test(js) && !/handsFinalWhy[\s\S]{0,500}?hands_final = /.test(js.slice(js.indexOf('"handsFinalWhy"'), js.indexOf('"handsFinalWhy"') + 600)));
  const w = readFileSync(`${root}sdk/windows.js`, 'utf8');
  yes('HL-3: focus, raise, opening, snapping and full screen of a minimized window ask the launch gate, for its own app',
    /const windowAppOf = \(w\) => \(w\.args\?\.surface && typeof w\.args\.own === 'string' && w\.args\.own\) \|\| w\.app \|\| /.test(w)
    && /if \(!w \|\| !w\.minimized\) return false;\s*if \(agentLaunchRefused\(windowAppOf\(w\), null\)\) return true;/.test(w)
    && /return fam\.some\(\(x\) => x\.id !== id && x\.minimized && agentLaunchRefused\(windowAppOf\(x\), null\)\);/.test(w)
    && /function snapTo\(id, zone, display\) \{\s*if \(agentRestoreRefused\(id\)\) return;/.test(w) && /if \(on && agentRestoreRefused\(id\)\) return;/.test(w)
    && /focus\(id\) \{\s*if \(agentRestoreRefused\(id\)\) return;/.test(w) && /raise: \(id\) => \{ if \(!agentRestoreRefused\(id\)\)/.test(w) && /if \(!given && agentRestoreRefused\(id\)\) return null;/.test(w));
}
// (Claude Security F1, 2026-12-21) Android's microphone switch is 'never' (full reaches the person-only page), and
// setAndroidMic refuses an agent's input before it saves the choice android-start passes to root
{
  const page = readFileSync(`${root}apps/settings/Android.jsx`, 'utf8'), sys = readFileSync(`${root}sdk/androidsys.js`, 'utf8');
  yes('Settings → Android: the microphone switch is never an agent\'s', /<Toggle small handsDeny="never" on=\{st\.mic\} onChange=\{\(v\) => setAndroidMic\(v\)/.test(page));
  yes('setAndroidMic refuses an agent\'s input before it asks root, and saves nothing itself', /export function setAndroidMic\(on\) \{\n  if \(agentInput\(\)\) return Promise\.reject\(codeError\(refuseAgentInput\('person-only'\)\)\);\n  return admin\.run\('android-mic', on \? 'on' : 'off'\)/.test(sys) && !/mic: !!on/.test(sys));
}
// (docs/ANDROID-ADB.md) debugging with adb goes around Hands' question, Stop and log: its switch, its password and its two
// natives are the person's at every level, and lord.admin.request never sends the action
{
  const page = readFileSync(`${root}apps/settings/Android.jsx`, 'utf8'), sys = readFileSync(`${root}sdk/androidsys.js`, 'utf8'), c = readFileSync(`${root}server/src/ui/js_droidsys.c`, 'utf8');
  yes('Settings → Android: Debugging (adb) is never an agent\'s', /<Toggle small handsDeny="never" on=\{st\.adb \|\| !!step\}/.test(page) && /<DenyView handsDeny="never" style=[^]*?<PasswordField field=\{pw\}/.test(page));
  yes('its two steps refuse an agent\'s input first', /export async function androidAdbReady\([^]*?\{\n  if \(agentInput\(\)\) throw/.test(sys) && /export function setAndroidAdb\(handle\) \{\n  if \(agentInput\(\)\) return Promise\.reject/.test(sys));
  yes('the natives refuse it too', (c.match(/if \(hands_delivering\(\) \|\| hands_agent_owns_input\(\)\)/g) || []).length === 2 && /"android\.adbOn", "android\.adbOff",/.test(readFileSync(`${root}server/src/hands/hands.c`, 'utf8')));
  yes('the bar\'s "turn off" row is never an agent\'s', /label: t\('android\.adb\.turnOff'\), final: true, handsDeny: 'never'/.test(readFileSync(`${root}sdk/androidstatus.jsx`, 'utf8')));
}
// (X23) so is the camera for Android apps, and lord-server refuses the permission itself (js_sec.c f_perm_set)
{
  const page = readFileSync(`${root}apps/settings/Android.jsx`, 'utf8'), cam = readFileSync(`${root}sdk/androidcam.js`, 'utf8'), sec = readFileSync(`${root}server/src/ui/js_sec.c`, 'utf8');
  yes('Settings → Android: the camera switch is never an agent\'s', /<Toggle small handsDeny="never" on=\{on\} onChange=\{\(v\) => set\(setAndroidCamera\(v\)\)\}/.test(page));
  yes('setAndroidCamera refuses an agent\'s input before the permission changes', /export function setAndroidCamera\(on\) \{\n  if \(on && agentInput\(\)\) return Promise\.reject\(codeError\(refuseAgentInput\('person-only'\)\)\);/.test(cam));
  // the screen's question and chooser (docs/LINUX-APP-PERMISSIONS.md 4): an agent's click, or a remote viewer's, may only cancel
  const hw = readFileSync(`${root}server/src/ui/js_hw.c`, 'utf8');
  yes('the screen\'s answers refuse an agent and a viewer', /#define PERSON_GUARD\(c\) do \{ HANDS_GUARD\(c\); if \(viewer_owns_input\(\)\) return js_throw_code/.test(hw)
    && /static int cast_barred\(void\) \{ return hands_agent_owns_input\(\) \|\| viewer_owns_input\(\); \}/.test(hw));
  yes('the first question', /f_portal_cast_allow\([^{]*\{\s+PERSON_GUARD\(c\);/.test(hw));
  yes('what is shared', /f_portal_cast\([^{]*\{\s[^}]*?if \(argc > 1 && JS_IsArray\(c, argv\[1\]\)\) \{\s+PERSON_GUARD\(c\);/.test(hw));
  yes('a screenshot and a color', (hw.match(/!JS_IsObject\(argv\[1\]\) \|\| cast_barred\(\)/g) || []).length === 2);
  yes('lord.perms.set of Android\'s camera is refused natively for an agent\'s input', /int droidcam = named && p == PERM_CAMERA && !strcmp\(app, DROIDCAM_APP\);\s+if \(droidcam && hands_capture_on_refused\(perm_get\(app, PERM_CAMERA\) == PERM_ALLOW, ns == PERM_ALLOW, js_run_origin\(\)\)\)/.test(sec));
}
{
  // safes (docs/ENCRYPTED-DISKS.md): every sheet, the closed rows, ⏏ and the menu's rows are the person's at every level
  const src = (f) => readFileSync(`${root}${f}`, 'utf8');
  const sheets = src('sdk/safesheets.jsx'), files = src('apps/files/index.jsx');
  yes('safes: the one sheet every screen is drawn in is never an agent\'s', /<DenyView handsDeny="never" handsSurface="safes"/.test(sheets) && (sheets.match(/<WindowSheet>/g) || []).length === 1);
  yes('safes: an agent can\'t say that a new recovery key is written down', /\(!agents\(\) && safe_noted\(id\)\) \|\| safe_cancel\(id\)/.test(src('server/src/ui/js_safe.c')));
  yes('safes: so are the menu\'s rows', /const own = \(label, onClick\) => \(\{ label, onClick, handsDeny: 'never' \}\)/.test(sheets) && (files.match(/label: tr\('safes\.menu\.new'\), handsDeny: 'never'/g) || []).length === 2);
  // a recovery key goes from its sheet, which is closed to agents, to the print dialog, which isn't: so it says that it is a secret
  const pd = src('sdk/printdialog.jsx');
  yes('a secret print is the person\'s alone, and out of every capture', /if \(src\.secret\) return <DenyView handsDeny="never" handsSurface="print"/.test(pd) && /<View protected=\{secret\}/.test(pd));
  yes('and it isn\'t offered as a PDF in a folder', /\.\.\.\(secret \? \[\] : \[\{ id: PDF_DEST/.test(pd) && /if \(dest === PDF_DEST && !secret\)/.test(pd));
  yes('every recovery key is printed as one', ['sdk/safesheets.jsx', 'apps/passwords/Lock.jsx'].every((f) => { const l = src(f).split('\n').filter((x) => /print\.open\(/.test(x)); return l.length === 1 && /secret: true/.test(l[0]); }));
  yes('safes: a closed row and ⏏ too', /<DenyView key=\{r\.path\} handsDeny=\{r\.open \? undefined : 'never'\}>/.test(files) && /onClick: \(\) => closeSafe\(r\.path\), handsDeny: 'never'/.test(files));
}
{
  // (2026-12-28) which microphone or camera an app uses, and recording with one, is never an agent's change
  // (the windows themselves: tests/source_settings_scene.mjs)
  const KEYS = ['mic', 'micSource', 'camera'];
  const saved = { mic: false, micSource: 'desk', timer: 0 };
  const was = globalThis.lord;
  const words = [];
  const by = (injecting) => { words.length = 0; globalThis.lord = { hands: { injecting, refuseInput: (w) => words.push(w) } }; };
  const same = (name, a, b) => yes(`capturePatch: ${name}`, JSON.stringify(a) === JSON.stringify(b));
  const all = { mic: true, micSource: 'usb', camera: 'cam', timer: 5 };
  by(() => false);
  same('the person\'s change is whole', [capturePatch(saved, all, KEYS), words], [all, []]);
  by(() => true);
  same('an agent\'s keeps only the rest, and is refused', [capturePatch(saved, all, KEYS), words], [{ timer: 5 }, ['person-only']]);
  same('an agent may turn one off', [capturePatch({ mic: true }, { mic: false }, KEYS)], [{ mic: false }]);
  same('back to the automatic one is a change too', [capturePatch(saved, { micSource: '' }, KEYS)], [{}]);
  words.length = 0;
  same('nothing changed: nothing refused', [capturePatch(saved, { micSource: 'desk', timer: 9 }, KEYS), capturePatch(null, { micSource: '' }, KEYS), words], [{ micSource: 'desk', timer: 9 }, { micSource: '' }, []]);
  by(() => { throw new Error('no answer'); });
  same('no answer about who it is: refused', capturePatch(saved, all, KEYS), { timer: 5 });
  globalThis.lord = was;
  const src = (f) => readFileSync(`${root}${f}`, 'utf8');
  const cards = src('sdk/sourcepicker.jsx');
  yes('the microphone and camera cards are never an agent\'s, in any window', (cards.match(/<DenyView handsDeny="never"/g) || []).length === 3);
  for (const f of ['apps/screenshots/state.js', 'apps/recorder/Settings.jsx', 'apps/camera/source.js', 'apps/settings/PersonalVoice.jsx', 'sdk/studio.jsx'])
    yes(`${f}: its write goes through capturePatch`, /capturePatch\(/.test(src(f)));
}
{
  // (docs/SETTINGS-MENUS.md) Settings' menus: the column of a wide window and the first page of a narrow one draw every
  // group in one box, never for the person's own (Hands), inside a box with the page's own handsDeny and surface
  const mj = readFileSync(`${root}sdk/settingsmenu.jsx`, 'utf8'), ms = readFileSync(`${root}apps/settings/menus.jsx`, 'utf8');
  const part = (name) => { const at = mj.search(new RegExp(`^(?:export )?function ${name}\\(`, 'm')); return at < 0 ? '' : mj.slice(at, mj.indexOf('\n}\n', at) + 3); };
  yes('menu: a never group is a never box', /return never \? <DenyView handsDeny="never">\{children\}<\/DenyView> : <View>/.test(part('MenuGroup')));
  const rows = part('SettingsMenuRows');
  yes('menu: both widths draw every group through that box, with its never', (rows.match(/groups\.map\(\(g\) => \(\s*<MenuGroup key=\{g\.id\} never=\{g\.never\}>/g) || []).length === 2 && (rows.match(/groups\.map\(/g) || []).length === 2);
  yes('menu: no other place draws a row', (mj.match(/<MenuRow\b/g) || []).length === 1 && /const row = \(r\) => <MenuRow /.test(rows) && !/<MenuRow\b/.test(settingsSrc + ms));
  for (const n of ['SettingsMenu', 'SettingsMenuPage']) yes(`menu: ${n} is a box with the page's handsDeny and surface`, /return \(\s*<DenyView handsDeny=\{handsDeny\} handsSurface=\{handsSurface\}/.test(part(n)) && /<SettingsMenuRows /.test(part(n)));
  yes('menu, wide window: Settings gives it the page\'s own', /<SettingsMenu key=\{section\} [^>]*handsDeny=\{denied\} handsSurface=\{denied \? `settings:\$\{section\}` : undefined\} \/>/.test(settingsSrc));
  // narrow: the menu is the page, inside the content column's DenyView (the 'whole content column' case above)
  yes('menu, narrow window: it is drawn inside the page\'s box', /<DenyView handsDeny=\{denied\} handsSurface=[^>]*maxWidth[^>]*>\s*\{menuFirst \? \(/.test(settingsSrc) && (settingsSrc.match(/<SettingsMenuPage\b/g) || []).length === 1);
  yes('menu, narrow window: the way back from a never row is never too', /<MenuGroup never=\{never\}>/.test(part('SettingsMenuBack')) && /<SettingsMenuBack never=\{rowNever\}/.test(settingsSrc) && /const rowNever = !!menu && !menuFirst && menu\.never\(row\);/.test(settingsSrc));
  yes('menu: a group\'s never goes from the model to what is drawn', /never: !!g\.never,/.test(ms));
  const { MENUS, rowNever } = await import('../../apps/settings/menumodel.js');
  yes('menu: Hands\' group is the never one, with every Hands row', MENUS.ai.groups.filter((g) => g.never).length === 1 && MENUS.ai.groups.every((g) => !!g.never === g.rows.some((x) => x.id.startsWith('hands/')) && (!g.never || g.rows.length === 7)));
  // the keyboard: the row itself has the focus, so an agent's key on it is refused as a click on it is (focus.js before(),
  // lord-server's gate on the focused node); the arrows never put the focus on a row out of its reach
  yes('menu: the focus is the row\'s, never the list\'s', /focusable=\{stop \? true : 'keys'\}/.test(part('MenuRow')) && !/focusable(?!=\{false\})/.test(rows + part('SettingsMenu') + part('SettingsMenuPage')));
  const fj = readFileSync(`${root}sdk/focus.js`, 'utf8');
  yes('focusTo asks agentRefused before it moves the focus', /export function focusTo\(n\) \{\s*if \(!n \|\| !canFocus\(n\) \|\| hiddenUp\(n\) \|\| agentRefused\(n\)\) return false;/.test(fj) && !/setState\(/.test(rows));
  // what focus.js asks (deniedUp: reachUp), on a tree like the drawn one, for each level: a Hands row is out of reach at
  // every one, the row above it isn't
  const { reachUp, setOpen } = await import('../../sdk/handsmodel.js');
  const box = (props, parent) => ({ props, parent, host: parent, type: 'view' });
  for (const [section, below, full] of [['ai', '', ''], ['sound', '', ''], ['privacy', 'never', 'never'], ['sharing', 'never', 'never'], ['network', 'never', ''], ['cloud', 'never', '']]) {
    const page = box({ handsDeny: settingsPageDeny(section), handsSurface: `settings:${section}` }, null);
    const reach = (g, open) => { setOpen(open); try { return reachUp(box({ focusable: 'keys', onClick() {} }, box(g.never ? { handsDeny: 'never' } : {}, page)), null, null).reach; } finally { setOpen(false); } };
    yes(`menu of ${section}: its rows are ${below || 'open'} below full control, ${full || 'open'} at it, as its page`, reach({}, false) === below && reach({}, true) === full);
    yes(`menu of ${section}: a never row is never at both`, reach({ never: true }, false) === 'never' && reach({ never: true }, true) === 'never');
  }
  yes('Settings: a visit or a link to a Hands row shows a page that is never itself (HandsDetail), as before the menus', rowNever(MENUS.ai.groups, 'hands/audit') && !rowNever(MENUS.ai.groups, 'voice'));
}
console.log(`hands-deny-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
