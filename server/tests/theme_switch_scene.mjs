// theme_switch_scene.mjs — builds the test bundles of tests/theme_switch_headless.sh's live round (not run by itself):
// each of the four desktops exactly as tools/build-theme.mjs builds it, plus a small driver in the same SDK module
// instances that, in a real headless session, opens two LordOS apps and then switches to the next desktop through the
// SDK's own themes.use (what Settings → Appearance and the first-start chooser call), round all four and back to the
// first. It logs one line per JS context to shell.log: "SCENE <step> current=<id> apps=<ids>". Test only: the
// bundles go to the folder given and are never shipped.
//   node server/tests/theme_switch_scene.mjs OUT_DIR     (writes OUT_DIR/<id>/theme.bundle.js and theme.json)
//   node server/tests/theme_switch_scene.mjs OUT_DIR stack
//     (QA Round 10 TS-1, tests/droidact_headless.sh) Flow and Classic only, with another driver: once four Android-like
//     windows show (build/droidact-client stack), it opens Settings, which takes the front and the keyboard, and switches
//     to Classic through themes.use; the new context raises every Android window at 7 s as the composer's granted raise
//     would, and logs which window is in front and has the keyboard, again and again for 24 s:
//     "SCENE stack <phase> focused=<app or app_id> front=<same> droid=<count>".
//   node server/tests/theme_switch_scene.mjs OUT_DIR unsaved
//     (QA Round 12 TL-1) Flow and Classic only: step 0 opens the Text Editor and types into its Untitled tab, marks Files
//     as holding work that can't be carried (wm.setUnsavedWork, as Photos' edit does), checks that themes.use refuses
//     while it does (and that themes.unsavedWork lists it), then switches with { discard: true } as Settings' Switch
//     anyway does. Step 1 logs the editor's window title and its first tab's text as the new context restored them, and
//     whether the carry file was emptied: "SCENE unsaved <phase> …".
//   node server/tests/theme_switch_scene.mjs OUT_DIR login
//     (QA 0.8.10.3 R3, tests/loginonce_headless.sh) Flow and Classic: what starts with the session starts once. Step 0
//     says what opened, closes the login app, turns another one on and switches; step 1 says what opened, then changes the
//     language; a step from the file ~/.scene-step onwards only says what opened: "SCENE login <step> …".
import { build } from 'esbuild';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const outDir = path.resolve(process.argv[2] || '');
if (!process.argv[2]) { console.error('usage: theme_switch_scene.mjs OUT_DIR [stack]'); process.exit(2); }
const stackMode = process.argv[3] === 'stack';
const unsavedMode = process.argv[3] === 'unsaved';
const loginMode = process.argv[3] === 'login';
export const ORDER = stackMode || unsavedMode || loginMode ? ['default', 'classic'] : ['default', 'classic', 'workspaces', 'luna'];

// the same virtual '@lordos/apps' module as tools/build-theme.mjs
const appsPlugin = {
  name: 'lordos-apps',
  setup(b) {
    b.onResolve({ filter: /^@lordos\/apps$/ }, () => ({ path: 'apps', namespace: 'lordos-apps' }));
    b.onLoad({ filter: /.*/, namespace: 'lordos-apps' }, () => {
      const dir = path.join(root, 'apps');
      const ids = fs.readdirSync(dir).filter((d) => fs.existsSync(path.join(dir, d, 'manifest.json'))).sort();
      const lines = ids.map((id, i) => `import * as A${i} from ${JSON.stringify(path.join(dir, id, 'index.jsx'))};\n` +
        `import M${i} from ${JSON.stringify(path.join(dir, id, 'manifest.json'))};`);
      const iso = ids.map((id) => JSON.parse(fs.readFileSync(path.join(dir, id, 'manifest.json'), 'utf8')).process === 'isolated');
      const list = ids.map((_, i) => (iso[i]
        ? `{ ...M${i}, system: true, isolated: true, Component: isolatedApp(M${i}.id, A${i}.default), Icon: A${i}.Icon }`
        : `{ ...M${i}, system: true, Component: A${i}.default, Icon: A${i}.Icon }`)).join(',\n  ');
      const head = iso.some(Boolean) ? `import { isolatedApp } from ${JSON.stringify(path.join(root, 'sdk', 'packages.js'))};\n` : '';
      return { contents: `${head}${lines.join('\n')}\nexport const apps = [\n  ${list}\n];\n`, resolveDir: root, loader: 'js' };
    });
  },
};

// the driver: step n (kept in ~/.scene-step, the JS context is discarded at each switch) logs what it sees, the first
// one opens Settings and Files, and every one but the last switches to the next desktop through sdk themes.use
const driver = `
import { themes } from ${JSON.stringify(path.join(root, 'sdk', 'index.js'))};
import { launchApp } from ${JSON.stringify(path.join(root, 'sdk', 'apps.js'))};
import { windows } from ${JSON.stringify(path.join(root, 'sdk', 'windows.js'))};
import { settings } from ${JSON.stringify(path.join(root, 'sdk', 'settings.js'))};
import { themeSwitching } from ${JSON.stringify(path.join(root, 'sdk', 'themeswitch.jsx'))};
const ORDER = ${JSON.stringify(ORDER)};
const file = () => lord.fs.home() + '/.scene-step';
let step = 0;
try { step = parseInt(lord.fs.read(file()), 10) || 0; } catch (e) { step = 0; }
const apps = () => windows.get().map((w) => w.app).sort().join(',');
setTimeout(() => { if (step === 0) { launchApp('settings'); launchApp('files'); } }, 2500);
setTimeout(() => {
  const cur = themes.current();
  console.log('SCENE ' + step + ' current=' + cur + ' apps=' + apps());
  if (step >= ORDER.length) {
    // one that can't be switched to: false, and the choice stays the theme that runs
    const r = themes.use('no-such-theme');
    console.log('SCENE refused ' + r + ' theme=' + settings.get().theme);
    return;
  }
  lord.fs.write(file(), String(step + 1));
  const next = ORDER[(ORDER.indexOf(cur) + 1) % ORDER.length];
  const ok = themes.use(next);
  console.log('SCENE switch ' + cur + ' -> ' + next + ': ' + ok + ' overlay=' + (themeSwitching() ? 1 : 0));
}, 5000);
`;

// TS-1's driver: step 0 (Flow) waits for the Android-like windows, opens Settings and switches; step 1 (Classic) watches
const stackDriver = `
import { themes } from ${JSON.stringify(path.join(root, 'sdk', 'index.js'))};
import { launchApp } from ${JSON.stringify(path.join(root, 'sdk', 'apps.js'))};
import { windows, wm } from ${JSON.stringify(path.join(root, 'sdk', 'windows.js'))};
const file = () => lord.fs.home() + '/.scene-step';
let step = 0;
try { step = parseInt(lord.fs.read(file()), 10) || 0; } catch (e) { step = 0; }
const droid = (w) => String((w.args && w.args.appId) || '').startsWith('waydroid.');
const name = (w) => (w ? (droid(w) ? w.args.appId : w.app) : 'none');
const front = () => [...windows.get()].reverse().find((w) => !w.minimized);
const say = (phase) => console.log('SCENE stack ' + phase + ' focused=' + name(windows.get().find((w) => w.id === wm.focused())) +
  ' front=' + name(front()) + ' droid=' + windows.get().filter(droid).length);
if (step === 0) {
  let n = 0;
  const wait = setInterval(() => {
    n++;
    if (windows.get().filter(droid).length < 4 && n < 240) return;
    clearInterval(wait);
    // after the raises their maps asked for (the client sends them 1.5 s late, as Android does)
    setTimeout(() => {
      launchApp('settings');
      setTimeout(() => {
        say('before');
        lord.fs.write(file(), '1');
        console.log('SCENE stack switch ' + themes.use('classic'));
      }, 1500);
    }, 2500);
  }, 250);
} else {
  // Android's composer raising its windows after the switch, as its granted xdg-activation arrives in lord-server
  // (sdk/wayland.js 'activate'): Android's focus moves when its windows are configured again
  setTimeout(() => {
    for (const w of windows.get().filter(droid)) globalThis.__lordWayland(w.args.surface, 'activate', {});
    say('raised');
  }, 7000);
  for (const s of [2, 4, 6, 9, 12, 16, 20, 24]) setTimeout(() => say('after' + s), s * 1000);
  setTimeout(() => console.log('SCENE stack done'), 24500);
}
`;

// TL-1's driver: unsaved text in the editor survives the switch; a window that can't carry its work stops it
const unsavedDriver = `
import { themes } from ${JSON.stringify(path.join(root, 'sdk', 'index.js'))};
import { launchApp } from ${JSON.stringify(path.join(root, 'sdk', 'apps.js'))};
import { windows, wm, unsavedWorkOf } from ${JSON.stringify(path.join(root, 'sdk', 'windows.js'))};
import { settings } from ${JSON.stringify(path.join(root, 'sdk', 'settings.js'))};
const file = () => lord.fs.home() + '/.scene-step';
let step = 0;
try { step = parseInt(lord.fs.read(file()), 10) || 0; } catch (e) { step = 0; }
const ed = () => windows.get().find((w) => w.app === 'editor');
const firstText = () => { try { const c = unsavedWorkOf(ed().id).carry(); return c && c.tabs[0] ? c.tabs[0].text : null; } catch (e) { return null; } };
// what lord-server still keeps of it; and nothing of it is ever on the disk
const carryLeft = () => { let disk = 0; try { disk = lord.fs.read('.cache/lordos/theme-carry.json').length; } catch (e) { disk = 0; } return lord.themes.carried().length + disk; };
if (step === 0) {
  setTimeout(() => { launchApp('files'); launchApp('editor'); }, 2500);
  setTimeout(() => {
    wm.focus(ed().id);
    setTimeout(() => {
      for (const ch of 'carried words') { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); }
      setTimeout(() => {
        console.log('SCENE unsaved before title=' + JSON.stringify(ed().title) + ' text=' + JSON.stringify(firstText()));
        // Files as a window whose work can't be carried (Photos' edit, a PDF's annotations): the switch must ask
        wm.setUnsavedWork('files', { dirty: () => true });
        const asked = themes.unsavedWork().map((u) => u.app).join(',');
        const refused = themes.use('classic');
        console.log('SCENE unsaved gate asked=' + asked + ' use=' + refused + ' theme=' + settings.get().theme + ' current=' + themes.current() + ' left=' + carryLeft());
        lord.fs.write(file(), '1');
        console.log('SCENE unsaved switch ' + themes.use('classic', { discard: true }));
      }, 800);
    }, 600);
  }, 6000);
} else {
  setTimeout(() => {
    const w = ed();
    console.log('SCENE unsaved after current=' + themes.current() + ' title=' + JSON.stringify(w ? w.title : null) + ' text=' + JSON.stringify(w ? firstText() : null) +
      ' dirty=' + (w ? unsavedWorkOf(w.id).dirty() : null));
  }, 5000);
  // kept a while (a new style failing in its first seconds goes back to the old one, which reads it again), then emptied
  setTimeout(() => console.log('SCENE unsaved later left=' + carryLeft()), 20000);
}
`;

// R3's driver. The machines are made up (lord.vm.list), with Machines counted as installed; asks to vm-kvm are counted.
const loginDriver = `
import { themes } from ${JSON.stringify(path.join(root, 'sdk', 'index.js'))};
import { windows, wm } from ${JSON.stringify(path.join(root, 'sdk', 'windows.js'))};
import { settings } from ${JSON.stringify(path.join(root, 'sdk', 'settings.js'))};
import { setLanguage } from ${JSON.stringify(path.join(root, 'sdk', 'i18n.js'))};
const file = () => lord.fs.home() + '/.scene-step';
let step = 0;
try { step = parseInt(lord.fs.read(file()), 10) || 0; } catch (e) { step = 0; }
let vms = [], kvm = 0;
lord.vm.available = () => true;
lord.vm.list = () => ['m-one', 'm-two'].map((id) => ({ id, dir: '/nonexistent/' + id, name: id, state: 'off' }));
lord.vm.startDetached = (dir) => { vms.push(dir.split('/').pop()); return true; };
lord.vm.host = () => ({ kvm: false, kvmDevice: true });
lord.admin.available = () => true;
lord.admin.request = (action) => { if (action === 'vm-kvm') kvm++; return 0; };
const count = (app) => windows.get().filter((w) => w.app === app).length;
const say = (what) => console.log('SCENE login ' + what + ' theme=' + themes.current() + ' calculator=' + count('calculator') + ' clock=' + count('clock') + ' vms=' + vms.join(',') + ' kvm=' + kvm);
setTimeout(() => {
  say('step' + step);
  if (step === 0) {
    for (const w of windows.get()) if (w.app === 'calculator') wm.close(w.id, true);
    settings.set({ loginApps: ['app:calculator', 'app:clock'], machinesAtLogin: ['m-one', 'm-two'] });
    lord.fs.write(file(), '1');
    setTimeout(() => console.log('SCENE login switch ' + themes.use('classic')), 500);
  } else if (step === 1) {
    lord.fs.write(file(), '2');
    setLanguage('es');
    setTimeout(() => { say('language'); setLanguage('en'); }, 8000);
  }
}, 12500);
`;

fs.mkdirSync(outDir, { recursive: true });
for (const id of ORDER) {
  const dir = path.join(outDir, id);
  fs.mkdirSync(dir, { recursive: true });
  await build({
    stdin: { contents: `import ${JSON.stringify(path.join(root, 'themes', id, 'index.jsx'))};\n${stackMode ? stackDriver : unsavedMode ? unsavedDriver : loginMode ? loginDriver : driver}`, resolveDir: root, loader: 'js' },
    outfile: path.join(dir, 'theme.bundle.js'), bundle: true, format: 'iife', target: 'es2020', minify: true, jsx: 'automatic',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
    plugins: [appsPlugin], define: { 'process.env.NODE_ENV': '"production"' }, logLevel: 'warning',
  });
  fs.copyFileSync(path.join(root, 'themes', id, 'theme.json'), path.join(dir, 'theme.json'));
}
console.log(`scene bundles: ${ORDER.join(', ')} -> ${outDir}`);
