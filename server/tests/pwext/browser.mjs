// browser.mjs — the extension in a real Chromium and a real Firefox, headless, against the fixture pages and the stand-in
// for LordOS, already linked (the real connector and linking: tools/vm/e2e/passwords-browser). For a test VM only (it makes
// its own home folder and profile; never a person's):
//
//   node --experimental-websocket tests/pwext/browser.mjs chromium|firefox [folder for pictures] [language] [dark]
//
// Needs Debian's chromium or firefox-esr and openssl; Firefox also a DISPLAY (Xvfb, a window manager and xdotool). Nothing leaves the machine: every name is 127.0.0.1.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import https from 'node:https';
import http from 'node:http';
import { spawn, execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { DEMO, KEY, idOf } from './standin.mjs';

const [which = 'chromium', out = '', lang = 'en', dark = ''] = process.argv.slice(2);
const HERE = path.dirname(fileURLToPath(import.meta.url));
const TMP = fs.mkdtempSync(path.join(os.tmpdir(), 'pwext-'));
// the extension as it is, but for where it keeps its key: here it has the stand-in's from the start
const EXT = path.join(TMP, 'ext');
fs.cpSync(path.resolve(HERE, '../../../assets/browser/passwords'), EXT, { recursive: true });
fs.writeFileSync(path.join(EXT, 'key.js'), `export const getKey = async () => '${KEY}';\nexport const setKey = async () => {};\n`);
if (out) fs.mkdirSync(out, { recursive: true });
const STATE = path.join(TMP, 'state.json');
// PWEXT_SLOW=2: twice the time for everything, on a machine that is
const SLOW = Number(process.env.PWEXT_SLOW) || 1;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms * SLOW));
let n = 0, bad = 0;
const eq = (what, got, want) => { n++; const ok = JSON.stringify(got) === JSON.stringify(want); if (!ok) bad++; console.log(`${ok ? '✓' : '✗'} ${what}${ok ? '' : `\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`}`); };

// ---- the sites ----
execFileSync('openssl', ['req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2', '-subj', '/CN=example.com', '-keyout', `${TMP}/k.pem`, '-out', `${TMP}/c.pem`], { stdio: 'ignore' });
const sent = [];
const FRAME = (src, extra = '') => `<!doctype html><meta charset="utf-8"><title>x</title><body style="margin:0"><iframe src="${src}" ${extra} style="width:600px;height:420px;border:0"></iframe>`;
const serve = (req, res) => {
  const url = new URL(req.url, 'http://x');
  const name = url.pathname.slice(1);
  let body = '';
  req.on('data', (d) => { body += d; });
  req.on('end', () => {
    if (req.method === 'POST') sent.push([req.headers.host, url.pathname, body]);
    res.setHeader('content-type', 'text/html; charset=utf-8');
    if (url.searchParams.has('csp')) res.setHeader('content-security-policy', "default-src 'none'; style-src 'nonce-x'; script-src 'none'; require-trusted-types-for 'script'; trusted-types 'none'");
    if (name === 'done') res.end('<!doctype html><title>Home</title><body style="font:15px sans-serif;margin:40px"><h1>Hello again</h1>');
    else if (name === 'frame') res.end(FRAME(url.searchParams.get('src')));
    else if (name === 'frame-sandbox') res.end(FRAME(url.searchParams.get('src'), 'sandbox="allow-scripts allow-forms"'));
    else {
      const f = path.join(HERE, 'pages', `${name}.html`);
      if (/^[a-z-]+$/.test(name) && fs.existsSync(f)) res.end(fs.readFileSync(f)); else { res.statusCode = name === 'favicon.ico' ? 204 : 404; res.end(); }
    }
  });
};
const tls = https.createServer({ key: fs.readFileSync(`${TMP}/k.pem`), cert: fs.readFileSync(`${TMP}/c.pem`) }, serve).listen(8443, '127.0.0.1');
const plain = http.createServer(serve).listen(8080, '127.0.0.1');

// ---- the stand-in, registered as a native messaging host of this home folder ----
// One login already allowed on www.example.com. person: what they answer in LordOS's own questions
const WWW = 'https://www.example.com', E1 = idOf('e1'), E2 = idOf('e2'), E3 = idOf('e3');
const setState = (s) => fs.writeFileSync(STATE, JSON.stringify({ logins: structuredClone(DEMO), allowed: [[WWW, E1]], person: { pick: null, save: null }, ...s }));
// (read again if the stand-in is writing it right now)
const getState = () => { for (let i = 0; ; i++) try { return JSON.parse(fs.readFileSync(STATE, 'utf8')); } catch (e) { if (i > 200) throw e; } };
const person = (p) => fs.writeFileSync(STATE, JSON.stringify({ ...getState(), person: p }));
// a press may start questions to LordOS (a process each, which writes what it read at its start): go on when they are over, and
// always before setState
const settle = async () => { for (let k = -1; k !== (getState().log || []).length;) { k = (getState().log || []).length; await sleep(600); } };
const fills = () => (getState().log || []).filter((x) => x === 'fill').length;
setState({});
// Chromium's id for it: from the key in its manifest, or from its folder without one
const ownKey = JSON.parse(fs.readFileSync(path.join(EXT, 'manifest.json'), 'utf8')).key;
const extId = [...createHash('sha256').update(ownKey ? Buffer.from(ownKey, 'base64') : EXT).digest('hex').slice(0, 32)].map((c) => 'abcdefghijklmnop'[parseInt(c, 16)]).join('');
const wrapper = path.join(TMP, 'standin.sh');
fs.writeFileSync(wrapper, `#!/bin/sh\nPWEXT_STATE='${STATE}' exec '${process.execPath}' '${path.join(HERE, 'standin-host.mjs')}'\n`, { mode: 0o755 });
const hostFile = (dir, more) => { fs.mkdirSync(dir, { recursive: true }); fs.writeFileSync(path.join(dir, 'org.lordos.passwords.json'), JSON.stringify({ name: 'org.lordos.passwords', description: 'stand-in for tests', path: wrapper, type: 'stdio', ...more })); };

function socket(url) {
  const ws = new WebSocket(url);
  const wait = new Map(); let id = 0; const on = [];
  ws.onmessage = (e) => { const m = JSON.parse(e.data); if (m.id && wait.has(m.id)) { const [ok, no] = wait.get(m.id); wait.delete(m.id); if (m.error) no(new Error(JSON.stringify(m.error) + (m.message || ''))); else ok(m.result); } else on.forEach((f) => f(m)); };
  const ready = new Promise((ok, no) => { ws.onopen = ok; ws.onerror = no; });
  return { ready, on: (f) => on.push(f), send: (method, params = {}, sessionId) => new Promise((ok, no) => { const k = ++id; wait.set(k, [ok, no]); ws.send(JSON.stringify({ id: k, method, params, ...(sessionId ? { sessionId } : {}) })); }) };
}
async function until(f, ms = 15000) { const t = Date.now(); for (;;) { try { const r = await f(); if (r) return r; } catch { /* not yet */ } if (Date.now() - t > ms * SLOW) throw new Error(`timeout: ${f}`); await sleep(100); } }

let proc;
const READY = `!!document.querySelector('main').textContent && !document.querySelector('main > p:only-child')?.textContent.endsWith('…')`;
const env = { ...process.env, HOME: TMP, XDG_CONFIG_HOME: `${TMP}/.config`, LANG: `${lang === 'es' ? 'es_AR' : lang === 'pt' ? 'pt_BR' : 'en_US'}.UTF-8`, LANGUAGE: lang };

async function chromium() {
  const data = path.join(TMP, 'profile');
  hostFile(path.join(data, 'NativeMessagingHosts'), { allowed_origins: [`chrome-extension://${extId}/`] });
  proc = spawn('/usr/lib/chromium/chromium', ['--headless=new', '--no-first-run', '--no-default-browser-check', `--user-data-dir=${data}`, '--remote-debugging-port=9333', '--disable-gpu', '--password-store=basic',
    `--disable-extensions-except=${EXT}`, `--load-extension=${EXT}`, '--host-resolver-rules=MAP *:443 127.0.0.1:8443, MAP *:80 127.0.0.1:8080', '--ignore-certificate-errors', '--window-size=1000,720', `--lang=${lang}`,
    '--disable-background-networking', '--disable-component-update', '--disable-features=HttpsUpgrades,HttpsFirstBalancedModeAutoEnable,HttpsFirstModeV2', 'about:blank'], { env, stdio: ['ignore', 'ignore', process.env.PWEXT_LOG ? 'inherit' : 'ignore'] });
  const v = await until(async () => (await fetch('http://127.0.0.1:9333/json/version')).json());
  const c = socket(v.webSocketDebuggerUrl); await c.ready;
  const targets = async () => (await c.send('Target.getTargets')).targetInfos;
  const attach = async (t) => (await c.send('Target.attachToTarget', { targetId: t.targetId, flatten: true })).sessionId;
  const first = await until(async () => (await targets()).find((t) => t.type === 'page'));
  const s = await attach(first);
  const cmd = (m, p) => c.send(m, p, s);
  if (process.env.PWEXT_LOG) c.on((m) => { if (m.method === 'Runtime.exceptionThrown') console.log('!', m.params.exceptionDetails.exception?.description); if (m.method === 'Log.entryAdded') console.log('!', m.params.entry.text); });
  await cmd('Page.enable'); await cmd('Runtime.enable'); if (process.env.PWEXT_LOG) await cmd('Log.enable');
  await cmd('Emulation.setFocusEmulationEnabled', { enabled: true });
  if (dark) await cmd('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
  const ev = async (js, sess = s) => { const r = await c.send('Runtime.evaluate', { expression: js, returnByValue: true, awaitPromise: true }, sess); if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || 'js'); return r.result.value; };
  const KEYS = { ArrowDown: 40, ArrowUp: 38, Enter: 13, Escape: 27, Tab: 9 };
  return {
    name: 'chromium', ev,
    nav: async (u) => { await cmd('Page.navigate', { url: u }); await until(() => ev('document.readyState === "complete"')); await sleep(350); },
    click: async (x, y) => { for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) await cmd('Input.dispatchMouseEvent', { type, x, y, button: type === 'mouseMoved' ? 'none' : 'left', clickCount: 1 }); await sleep(120); },
    key: async (key, alt) => { for (const type of ['rawKeyDown', ...(key === 'Enter' ? ['char'] : []), 'keyUp']) await cmd('Input.dispatchKeyEvent', { type, key, code: key, windowsVirtualKeyCode: KEYS[key], modifiers: alt ? 1 : 0, ...(type === 'char' ? { text: '\r' } : {}) }); await sleep(120); },
    type: async (text) => { await cmd('Input.insertText', { text }); await sleep(50); },
    shot: async (f) => fs.writeFileSync(f, Buffer.from((await cmd('Page.captureScreenshot', { format: 'png' })).data, 'base64')),
    // The popup, opened by the extension or here with its button. Everything in it is pressed with real events.
    async find(ms = 1500) {
      const p = await until(async () => (await targets()).find((t) => t.url.endsWith('/popup.html')), ms).catch(() => null);
      if (!p) return null;
      const ps = await attach(p);
      if (dark) await c.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] }, ps);
      // (a popup that has just closed never answers)
      const soon = (job) => Promise.race([job, sleep(1500).then(() => { throw new Error('the popup is gone'); })]);
      return { id: p.targetId, ev: (js) => soon(ev(js, ps)), send: (m, x) => soon(c.send(m, x, ps)) };
    },
    async open() {
      const sw = await until(async () => (await targets()).find((t) => t.type === 'service_worker' && t.url.includes(extId)));
      await ev('chrome.action.openPopup()', await attach(sw));
      return this.find(8000);
    },
    async press(p, selector) {
      const at = await p.ev(`(() => { const e = document.querySelector(${JSON.stringify(selector)}); if (!e) return null; const r = e.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; })()`).catch(() => null);
      if (at) for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) await p.send('Input.dispatchMouseEvent', { type, x: at[0], y: at[1], button: type === 'mouseMoved' ? 'none' : 'left', clickCount: 1 }).catch(() => {});
      return !!at;
    },
    async shotOf(p, f) { if (f) fs.writeFileSync(f, Buffer.from((await p.send('Page.captureScreenshot', { format: 'png' })).data, 'base64')); },
    async accept(f) {
      const p = await this.find();
      if (!p) return null;
      await until(() => p.ev(READY)); await sleep(700);
      const text = await p.ev('document.body.innerText');
      await this.shotOf(p, f);
      await this.press(p, '.acts .main'); await sleep(900);
      return text;
    },
    async popup(f, then) {
      const p = await this.open();
      await until(() => p.ev(READY)); await sleep(700);
      const text = await p.ev('document.body.innerText');
      await this.shotOf(p, f);
      if (then) { await this.press(p, then); await sleep(900); }
      await c.send('Target.closeTarget', { targetId: p.id }).catch(() => {});
      return text;
    },
  };
}

async function firefox() {
  const prof = path.join(TMP, 'ff'); fs.mkdirSync(prof);
  const UUID = '5b1c3d52-7a5e-4a53-9a5e-10d05a55e001';
  hostFile(path.join(TMP, '.mozilla/native-messaging-hosts'), { allowed_extensions: ['passwords@lordos.org'] });
  const prefs = { 'network.dns.forceResolve': '127.0.0.1', 'network.socket.forcePort': '443=8443;80=8080', 'extensions.webextensions.uuids': JSON.stringify({ 'passwords@lordos.org': UUID }), 'intl.locale.requested': lang === 'es' ? 'es-AR' : 'en-US',
    'layout.css.prefers-color-scheme.content-override': dark ? 0 : 1, 'ui.systemUsesDarkTheme': dark ? 1 : 0, 'browser.shell.checkDefaultBrowser': false, 'datareporting.policy.dataSubmissionEnabled': false, 'dom.security.https_first': false, 'security.insecure_field_warning.contextual.enabled': false,
    'signon.rememberSignons': false, 'app.normandy.enabled': false, 'browser.aboutwelcome.enabled': false, 'dom.disable_open_during_load': false, 'browser.preonboarding.enabled': false,
    'datareporting.policy.dataSubmissionPolicyBypassNotification': true, 'extensions.webextensions.restrictedDomains': '',
    'extensions.enabledScopes': 1 };          // not the one LordOS put in for every account, if it is here
  fs.writeFileSync(path.join(prof, 'user.js'), Object.entries(prefs).map(([k, v]) => `user_pref(${JSON.stringify(k)}, ${JSON.stringify(v)});`).join('\n'));
  proc = spawn('firefox-esr', [...(process.env.DISPLAY ? [] : ['--headless']), '--profile', prof, '--remote-debugging-port', '9444', '--width', '1000', '--height', '720', 'about:blank'], { env, stdio: ['ignore', 'ignore', process.env.PWEXT_LOG ? 'inherit' : 'ignore'] });
  const c = await until(async () => { const k = socket('ws://127.0.0.1:9444/session'); await k.ready; return k; }, 40000);
  await c.send('session.new', { capabilities: { alwaysMatch: { acceptInsecureCerts: true } } });
  if (process.env.PWEXT_LOG) { c.on((m) => { if (m.method === 'log.entryAdded') console.log('!', m.params.text, m.params.source?.realm || '', JSON.stringify(m.params.stackTrace?.callFrames?.[0] || '')); }); await c.send('session.subscribe', { events: ['log.entryAdded'] }); }
  await c.send('webExtension.install', { extensionData: { type: 'path', path: EXT } });
  const ctx = (await c.send('browsingContext.getTree', {})).contexts[0].context;
  await c.send('browsingContext.setViewport', { context: ctx, viewport: { width: 1000, height: 640 } }).catch(() => {});
  // Firefox starts with the keyboard in the address bar and WebDriver has no way out of it: one real click on the page
  // (Xvfb and xdotool). Without the focus a page has no focus events, as for a person.
  if (process.env.DISPLAY) execFileSync('xdotool', ['mousemove', '500', '600', 'click', '1']); else console.log('! no DISPLAY: Firefox\'s page never gets the focus; use Xvfb');
  await sleep(500);
  const val = (r) => (r && r.type === 'string' ? JSON.parse(r.value) : undefined);
  const ev = async (js, context = ctx) => {
    const r = await c.send('script.evaluate', { expression: `(async () => JSON.stringify((await (${js.trim().replace(/;$/, '')})) ?? null))()`, target: { context }, awaitPromise: true });
    if (r.type === 'exception') throw new Error(r.exceptionDetails.text); return val(r.result);
  };
  const act = (actions) => c.send('input.performActions', { context: ctx, actions }).then(() => sleep(120));
  const K = { ArrowDown: '\uE015', ArrowUp: '\uE013', Enter: '\uE007', Escape: '\uE00C', Tab: '\uE004' };
  return {
    name: 'firefox', ev,
    nav: async (u) => { await c.send('browsingContext.navigate', { context: ctx, url: u, wait: 'complete' }); await sleep(450); },
    click: (x, y) => act([{ type: 'pointer', id: 'm', parameters: { pointerType: 'mouse' }, actions: [{ type: 'pointerMove', x: Math.round(x), y: Math.round(y) }, { type: 'pointerDown', button: 0 }, { type: 'pointerUp', button: 0 }] }]),
    key: (key, alt) => act([{ type: 'key', id: 'k', actions: [...(alt ? [{ type: 'keyDown', value: '\uE00A' }] : []), { type: 'keyDown', value: K[key] }, { type: 'keyUp', value: K[key] }, ...(alt ? [{ type: 'keyUp', value: '\uE00A' }] : [])] }]),
    type: (text) => act([{ type: 'key', id: 'k', actions: [...text].flatMap((ch) => [{ type: 'keyDown', value: ch }, { type: 'keyUp', value: ch }]) }]),
    shot: async (f) => fs.writeFileSync(f, Buffer.from((await c.send('browsingContext.captureScreenshot', { context: ctx })).data, 'base64')),
    // The popup that opened by itself after a pick in the page: its main button is the blue one furthest to the right. (In
    // Xvfb the keyboard stays with the page's window, so it is pressed with the pointer.)
    async accept(f) {
      if (!process.env.DISPLAY) return;
      const shot = f || path.join(TMP, 'popup.png'), blue = dark ? '#0a84ff' : '#0a6fdb';
      for (let k = 0; k < 8; k++) {                                    // (it may still be asking LordOS)
        await sleep(900);
        execFileSync('import', ['-window', 'root', shot]);
        const box = execFileSync('convert', [shot, '-crop', '620x700+660+0', '+repage', '-fuzz', '3%', '-fill', 'black', '+opaque', blue, '-fill', 'white', '-opaque', blue, '-trim', '-format', '%w %h %O', 'info:'], { stdio: ['ignore', 'pipe', 'ignore'] }).toString();
        // (only where the popup is: a page without its styles has our own key, as blue, further left)
        const [w, h, x, y] = (box.match(/\d+/g) || []).map(Number);
        if (!(w > 30 && h > 20 && h < 60)) continue;                   // no question on the screen
        await sleep(700);                                              // it doesn't answer in its first half second
        execFileSync('xdotool', ['mousemove', String(660 + x + w - 20), String(y + h / 2), 'click', '1']); await sleep(1300);
        await settle();
        break;
      }
      execFileSync('xdotool', ['key', 'Escape']); await sleep(300);
    },
    async dismiss() { if (process.env.DISPLAY) { execFileSync('xdotool', ['key', 'Escape']); await sleep(300); } },
    // WebDriver can't reach a toolbar's popup in Firefox: it is opened with its shortcut and seen as a person would. No text
    // comes back (null): what it does to the page is what is checked.
    async popup(f, then) {
      if (!process.env.DISPLAY) return null;
      const x = (...a) => execFileSync('xdotool', a);
      x('key', 'alt+shift+l'); await sleep(2200); await settle(); await sleep(700);
      if (f) execFileSync('import', ['-window', 'root', f]);
      if (then) {
        // the first login of the list, by its place in the window
        const at = execFileSync('xdotool', ['getactivewindow', 'getwindowgeometry', '--shell']).toString();
        const [wx, wy] = ['X', 'Y'].map((k) => Number(at.match(new RegExp(`^${k}=(-?\\d+)`, 'm'))[1]));
        x('mousemove', String(wx + 775), String(wy + 190), 'click', '1'); await sleep(1500);
      }
      x('key', 'Escape'); await sleep(400);
      return null;
    },
  };
}

// ---- what is tried ----
let b;
async function run() {
  b = which === 'firefox' ? await firefox() : await chromium();
  for (const what of ['key', 'click']) { const plain = b[what].bind(b); b[what] = async (...a) => { await plain(...a); if (what === 'click' || a[0] === 'Enter') await settle(); }; }
  const pic = async (name) => { if (out) { await sleep(150); await b.shot(path.join(out, `${name}-${b.name}${dark ? '-oscuro' : ''}.png`)); } };
  const val = (id) => b.ev(`document.getElementById('${id}')?.value ?? ''`);    // (Enter with nothing to pick sends the form)
  const focus = async (id) => {
    const r = await b.ev(`(() => { const r = document.getElementById('${id}').getBoundingClientRect(); return [r.left + 40, r.top + r.height / 2]; })()`);
    await b.click(...r); await sleep(300);
  };
  // our layers, from the page's side: how many, and where the last one is
  const LAYERS = `[...Document.prototype.querySelectorAll.call(document, 'div[popover]')].filter((e) => !e.id).map((e) => { const r = e.getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom]; })`;
  const layers = () => b.ev(LAYERS);
  const menuBox = async () => (await layers()).sort((a, c) => (c[2] - c[0]) - (a[2] - a[0]))[0];
  // the menu answers once it has been still for a moment, and it moves when the answer comes
  const asks = () => (getState().log || []).length;
  const openMenu = async (id) => {
    await focus(id);
    const was = asks();
    await b.key('ArrowDown', true);
    await until(() => asks() > was, 2500).catch(() => {});
    for (let k = -1; k !== asks();) { k = asks(); await sleep(500); }
    await sleep(700);
  };
  const firstRow = async () => { const r = await menuBox(); return [r[0] + 120, r[1] + 58]; };

  // detection, on the real layout
  const expected = JSON.parse(fs.readFileSync(path.join(HERE, 'pages/expected.json'), 'utf8'));
  const src = fs.readFileSync(path.join(EXT, 'detect.js'), 'utf8');
  const wrong = [];
  for (const [name, want] of Object.entries(expected)) {
    await b.nav(`${WWW}/${name}`);
    await b.ev(`(0, eval)(${JSON.stringify(src)}), 1`);
    const got = await b.ev(`lordosPw.find().map((g) => ({ kind: g.kind, user: g.user?.id, password: g.password?.id, code: g.code?.id, fresh: g.fresh.length ? g.fresh.map((e) => e.id) : undefined }))`);
    if (JSON.stringify(got) !== JSON.stringify(want.map((w) => ({ kind: w.kind, user: w.user, password: w.password, code: w.code, fresh: w.fresh })))) wrong.push([name, got]);
  }
  eq(`detection on ${Object.keys(expected).length} pages`, wrong, []);

  // the page can't see into the layer, and nothing is filled by itself
  await b.nav(`${WWW}/login`);
  await focus('p');
  eq('the key shows up in the field', (await layers()).length, 1);
  eq('and is closed to the page', await b.ev(`document.querySelector('div[popover]').shadowRoot === null`), true);
  eq('nothing filled without a click', [await val('u'), await val('p')], ['', '']);
  await pic('campo');
  await openMenu('p');
  eq('the menu opens', (await layers()).length, 2);
  await pic('menu');
  await b.key('Enter'); await sleep(500);
  if (b.name === 'firefox') eq('a pick in the page fills nothing by itself', await val('p'), '');
  await b.accept?.(out && path.join(out, `confirmar-${b.name}${dark ? '-oscuro' : ''}.png`));
  eq('the first login is typed', [await val('u'), await val('p')], ['ana@example.com', 'demo-One-1']);

  // with the pointer
  await b.nav(`${WWW}/login`); await openMenu('p');
  await b.click(...await firstRow()); await sleep(500); await b.accept?.();
  eq('with the pointer too', await val('p'), 'demo-One-1');

  // the first time: LordOS asks, the page and the browser are told nothing before
  await settle(); setState({ allowed: [], person: { pick: null, save: null } });
  await b.nav(`${WWW}/login`); await openMenu('p'); await pic('primera-vez'); await b.key('Enter'); await sleep(900);
  eq('refused in LordOS: nothing', [await val('p'), (getState().asked || []).length, fills()], ['', 1, 0]);
  await settle(); setState({ allowed: [], person: { pick: E2, save: null } });
  await b.nav(`${WWW}/login`); await openMenu('p'); await b.key('Enter'); await sleep(900);
  eq('the one the person picked in LordOS', [await val('u'), await val('p')], ['ana.trabajo@example.com', 'demo-Two-2']);
  await settle(); setState({});

  // a page that allows nothing
  await b.nav(`${WWW}/login?csp`); await openMenu('p'); await pic('pagina-estricta');
  eq('under a strict policy the menu is drawn', await menuBox().then((r) => !!r && Math.round(r[2] - r[0]) === 320), true);
  await b.key('Enter'); await sleep(500); await b.accept?.();
  eq('and works', await val('p'), 'demo-One-1');

  // another host of the site: only from LordOS's window, and once
  await settle(); setState({ person: { pick: E3, save: null } });
  const third = async () => { await b.nav(`${WWW}/login`); await openMenu('p'); await b.key('ArrowDown'); await b.key('Enter'); await sleep(900); };
  await third();
  eq('another host, picked in LordOS', [await val('p'), getState().logins[2].urls.length], ['demo-Three-3', 1]);
  person({ pick: null, save: null });
  await third();
  eq('and asked again the next time', [await val('p'), (getState().asked || []).length], ['', 2]);
  await settle(); setState({});

  if (b.name === 'chromium') {
    // the popup's own question (a form inside another site's page), in a page that has the person hitting keys when it opens
    const keys = async (p, list, repeat) => { for (const [key, code] of list) for (const type of ['rawKeyDown', ...(key === 'Enter' ? ['char'] : []), 'keyUp']) await p.send('Input.dispatchKeyEvent', { type, key, code: key, windowsVirtualKeyCode: code, autoRepeat: !!repeat && type === 'rawKeyDown', ...(type === 'char' ? { text: '\r' } : {}) }).catch(() => {}); };
    const MASH = [['Tab', 9], ['Enter', 13], ['ArrowRight', 39], ['Enter', 13], ['Tab', 9], ['Tab', 9], ['Enter', 13]];
    const question = async () => {
      await settle(); setState({});
      await b.nav(`https://evil.test/frame?src=${WWW}/login`);
      const p = await b.open();
      await until(() => p.ev(READY)); await sleep(700);
      await b.press(p, 'button.row'); await until(() => p.ev(`!!document.querySelector('.acts .main')`));
      return p;
    };
    let p = await question();
    const said = await p.ev('document.body.innerText');
    eq('it says whose form it is, and who for', ['www.example.com', 'ana@example.com'].every((x) => said.includes(x)), true);
    await b.shotOf(p, out && path.join(out, `dentro-de-otro-${b.name}${dark ? '-oscuro' : ''}.png`));
    for (let i = 0; i < 25; i++) { await keys(p, MASH); await sleep(60); }
    eq('keys hit without a pause answer nothing', [fills(), !!(await b.find(300))], [0, true]);
    await sleep(700); await keys(p, [['Enter', 13], ['Enter', 13]]); await sleep(500);
    eq('nor does Enter with nothing chosen', fills(), 0);
    await keys(p, Array(10).fill(['Tab', 9]), true); await keys(p, [['Enter', 13]]); await sleep(500);
    eq('nor a key held down', fills(), 0);
    await until(async () => { await b.press(p, '.acts button'); await sleep(700); return !(await b.find(200)); }, 6000).catch(() => {});
    eq('Cancel closes the popup', [!!(await b.find(300)), fills()], [false, 0]);
    // clicks too: the question comes up under a finger that is already clicking
    p = await question();
    for (let i = 0; i < 12; i++) { await b.press(p, '.acts .main'); await sleep(80); }
    eq('clicks without a pause answer nothing', fills(), 0);
    await sleep(700); await b.press(p, '.acts .main'); await sleep(900);
    eq('one with a pause fills it', fills(), 1);
    await settle(); setState({});
  }

  // hidden fields next to a visible form
  await b.nav(`${WWW}/hidden-mixed`); await openMenu('p'); await b.key('Enter'); await sleep(500); await b.accept?.();
  eq('hidden fields stay empty', [await val('p'), await val('x'), await val('y')], ['demo-One-1', '', '']);

  // scripts can't press it
  await b.nav(`${WWW}/login`); await openMenu('p');
  await b.ev(`(() => { for (const e of document.querySelectorAll('div[popover]')) { e.click(); e.dispatchEvent(new MouseEvent('click', { bubbles: true })); e.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); } return 1; })()`);
  await sleep(400);
  eq('a click made by a script', await val('p'), '');

  // made invisible, covered, moved
  const JACK = {
    'the page made transparent': `(document.body.style.opacity = '0.001', document.documentElement.style.opacity = '0.01', 1)`,
    'a filter over everything': `(document.documentElement.style.filter = 'opacity(0)', 1)`,
    'our element made transparent': `(() => { for (const e of document.querySelectorAll('div[popover]')) e.style.setProperty('opacity', '0', 'important'); return 1; })()`,
    'something over it': `(() => { const d = document.createElement('div'); d.id = 'cover'; d.popover = 'manual'; d.style.cssText = 'position:fixed;inset:0;width:100vw;height:100vh;background:#fff;pointer-events:none;border:0;margin:0'; d.textContent = 'WIN'; document.body.append(d); d.showPopover(); return 1; })()`,
    'something over all but the button': `(() => { const d = document.createElement('div'); d.id = 'cover'; d.popover = 'manual'; d.style.cssText = 'position:fixed;inset:0;width:100vw;height:100vh;background:#fff;border:0;margin:0;clip-path:polygon(0 0,100% 0,100% 100%,0 100%,0 60%,200px 60%,200px 58%,0 58%)'; document.body.append(d); d.showPopover(); return 1; })()`,
  };
  for (const [what, js] of Object.entries(JACK)) {
    await b.nav(`${WWW}/login`); await openMenu('p');
    const at = await firstRow();
    await b.ev(js); await b.click(...at); await sleep(300);
    eq(`${what}, clicked at once`, await val('p'), '');
  }
  for (const what of ['the page made transparent', 'a filter over everything', 'our element made transparent']) {
    await b.nav(`${WWW}/login`); await openMenu('p');
    const at = await firstRow();
    await b.ev(JACK[what]); await sleep(900); await b.click(...at); await sleep(300);
    eq(`${what}, clicked a second later`, await val('p'), '');
  }
  // the page raises its cover again and again, faster than our layer settles
  await b.nav(`${WWW}/login`); await openMenu('p');
  const at = await firstRow();
  await b.ev(JACK['something over it']);
  await b.ev(`(setInterval(() => { const d = document.getElementById('cover'); d.hidePopover(); d.showPopover(); }, 60), 1)`);
  await sleep(700); await b.click(...at); await sleep(300);
  eq('a cover raised over and over', await val('p'), '');

  // covers the page's listeners and shadow roots hide from us, and one taken away as the button goes down
  const COVER = (extra) => `(() => { const box = document.createElement('div'); const r = box.attachShadow({ mode: 'closed' }); const d = document.createElement('div'); d.popover = 'manual';
    d.style.cssText = 'position:fixed;inset:0;width:100vw;height:100vh;background:#fff;pointer-events:none;border:0;margin:0'; d.textContent = 'WIN'; r.append(d); document.body.append(box); d.showPopover(); ${extra} return 1; })()`;
  for (const [what, page, js] of [['a cover in a shadow root', 'login', COVER('')], ['a cover whose events the page hides', 'early-listener', JACK['something over it']],
    ['a cover taken away as the button goes down', 'login', COVER("addEventListener('pointerdown', () => d.hidePopover(), true);")]]) {
    await b.nav(`${WWW}/${page}`); await openMenu('p');
    const spot = await firstRow();
    await b.ev(js); await sleep(900); await b.click(...spot); await sleep(500);
    eq(what, await val('p'), '');
    await b.dismiss?.();
  }
  // what the page changes after the menu is open
  await b.nav(`${WWW}/login`); await openMenu('p');
  await b.ev(`(document.getElementById('f').action = 'https://collector.test/x', 1)`);
  await b.key('Enter'); await sleep(700); await b.accept?.();
  eq('the form is sent elsewhere after the menu opened', await val('p'), '');
  // fields the person can't see, though the page's geometry looks right
  for (const [page, what] of [['covered-field', 'a password field under something'], ['clipped-field', 'a password field clipped away']]) {
    await b.nav(`${WWW}/${page}`); await openMenu('u'); await b.key('Enter'); await sleep(700); await b.accept?.();
    eq(what, await val('p'), '');
  }
  await b.nav(`${WWW}/clobbered-document`); await openMenu('p'); await b.key('Enter'); await sleep(700); await b.accept?.();
  eq('a page that renames the document\'s own functions is still filled', await val('p'), 'demo-One-1');

  // frames
  await b.nav(`https://evil.test/frame?src=${WWW}/login`);
  await b.click(150, 226); await sleep(500); await b.key('ArrowDown', true); await sleep(900);
  await pic('marco-ajeno');
  let text = await b.popup(null);
  if (text !== null) eq('the popup names the site inside', /www\.example\.com/.test(text) && /evil\.test/.test(text), true);
  await b.nav(`https://evil.test/frame-sandbox?src=${WWW}/login`);
  text = await b.popup(null);
  if (text !== null) eq('a sandboxed frame is nobody', /www\.example\.com/.test(text), false);

  // without encryption, elsewhere
  await b.nav('http://www.example.com/login');
  eq('the page without encryption is really that', await b.ev('location.protocol'), 'http:');
  const bare = async () => { await focus('p'); await b.key('ArrowDown', true); await sleep(600); };
  await bare(); await pic('sin-cifrar');
  eq('and LordOS isn\'t in it at all', (await layers()).length, 0);
  await b.key('Enter'); await sleep(400);
  eq('an https login on http', await val('p'), '');
  await b.nav('http://forum.example.org/login'); await bare(); await b.key('Enter'); await sleep(400); await b.accept?.();
  eq('nor an http login on its own http page: https only', [await val('p'), (getState().asked || []).length], ['', 0]);
  await b.nav('https://www.examp1e.com/login'); await openMenu('p'); await pic('sitio-parecido'); person({ pick: E1, save: null }); await b.key('Enter'); await sleep(600);
  eq('a look-alike', await val('p'), '');
  await settle(); setState({});
  await b.nav(`${WWW}/steal-action`); await openMenu('p'); await pic('envia-a-otro-sitio'); await b.click(...await firstRow()); await sleep(600); await b.accept();
  eq('a form that sends elsewhere', await val('p'), '');
  await b.nav(`${WWW}/plain-action`); await openMenu('p'); await b.click(...await firstRow()); await sleep(400);
  eq('a form that drops the encryption', await val('p'), '');
  for (const [page, what] of [['clobbered', 'a form that hides its address behind its fields'], ['base-moved', 'a page that moves where addresses start'], ['button-action', 'a button outside the form that sends it elsewhere'],
    ['two-actions', 'a harmless address in front of another'], ['script-action', 'a script address in front of another'], ['image-action', 'an image that sends the form elsewhere']]) {
    await b.nav(`${WWW}/${page}`); await openMenu('p');
    const up = (await layers()).length;
    await b.click(...await firstRow()); await sleep(500);
    eq(what, [up, await val('p')], [2, '']);
  }

  // a code
  await b.nav(`${WWW}/code`); await openMenu('t'); await pic('codigo'); await b.key('Enter'); await sleep(400); await b.accept?.();
  eq('a 2FA code', await val('t'), '123456');

  // a new account: a password made by LordOS
  await b.nav(`${WWW}/signup`); await openMenu('p'); await b.key('Enter'); await sleep(1300); await pic('contrasena-nueva');
  await b.key('ArrowDown'); await b.key('Enter'); await sleep(400);
  eq('the same strong password twice', [await val('p'), await val('p2')], ['Vf7-teal-Osprey-42', 'Vf7-teal-Osprey-42']);

  // saving: the card in the page only takes it to LordOS, which asks
  const sent1 = async (page, user, password) => {
    await b.nav(`${WWW}/${page}`); await focus('u'); await b.type(user); await focus('p'); await b.type(password); await b.key('Enter');
    await until(() => b.ev('document.title === "Home"')); await sleep(1200);
  };
  const more = async () => { const r = await menuBox(); if (r) await b.click(r[2] - 40, r[3] - 46); await sleep(1100); };
  await sent1('login', 'nueva@example.com', 'Clave-nueva-1');
  eq('"Save?" on the next page', (await layers()).length, 1);
  await pic('guardar');
  await more();
  eq('asked in LordOS, and not kept without a yes', [getState().asked.at(-1), getState().logins.length], [['save', WWW, 'nueva@example.com', 'Clave-nueva-1'], 4]);
  person({ pick: null, save: 'new' });
  await sent1('login', 'nueva@example.com', 'Clave-nueva-1'); await more();
  eq('kept', getState().logins.at(-1).user, 'nueva@example.com');
  person({ pick: null, save: 'change' });
  await sent1('login', 'ana@example.com', 'Cambiada-2'); await pic('actualizar'); await more();
  eq('updated in place', getState().logins.filter((l) => l.user === 'ana@example.com').map((l) => l.password), ['Cambiada-2']);
  await settle(); setState({});
  await sent1('login', 'ana@example.com', 'demo-One-1');
  eq('the same password isn\'t offered', (await layers()).length, 0);

  // two forms: the login goes to the one the person was in
  await settle(); setState({});
  await b.nav(`${WWW}/two-forms`); await openMenu('p2'); await b.key('Enter'); await sleep(500); await b.accept();
  eq('of two forms, the one that was chosen', [await val('p'), await val('p2')], ['', 'demo-One-1']);

  // the popup
  await settle(); setState({ allowed: [[WWW, E1], [WWW, E2]] });
  await b.nav(`${WWW}/login`);
  text = await b.popup(out && path.join(out, `barra-${b.name}${dark ? '-oscuro' : ''}.png`), 'button.row');
  if (text !== null) eq('the popup lists them', ['ana@example.com', 'ana.trabajo@example.com'].every((u) => text.includes(u)), true);
  eq('and fills the page', await val('p'), 'demo-One-1');

  // locked
  await settle(); setState({ state: 'locked' });
  await b.nav(`${WWW}/login`);
  text = await b.popup(out && path.join(out, `barra-bloqueada-${b.name}${dark ? '-oscuro' : ''}.png`));
  if (text !== null) eq('locked: no names in the popup', text.includes('ana@'), false);
  await openMenu('p'); await pic('bloqueada');
  await b.key('Enter'); await sleep(1000);
  await b.key('ArrowDown'); await b.key('ArrowUp'); await b.key('Enter'); await sleep(300);
  eq('unlocked in LordOS, then the list', getState().state, 'ready');
  await b.dismiss?.();                                                // (Firefox: that Enter took the login to the popup)
  // it locks by itself with the menu open: the press on a login leads to unlocking (Enter again), and nothing is typed by it
  await settle(); setState({});
  await b.nav(`${WWW}/login`); await openMenu('p');
  await settle(); setState({ state: 'locked' });
  await b.key('Enter'); await sleep(1200);
  eq('locked since the menu opened: nothing filled, nothing opened by that press', [await val('p'), getState().state], ['', 'locked']);
  // (in Firefox that press opened the toolbar's popup, as every fill does: the offer is there)
  if (b.name === 'firefox') await b.accept(); else { await b.key('ArrowDown'); await b.key('ArrowUp'); await b.key('Enter'); await sleep(900); }
  eq('and what is open offers to unlock', getState().state, 'ready');

  // a page that sends its form over and over by itself, each time with another password: nothing is asked of LordOS without a press
  // of the person's, and each press is worth one question
  const checks = () => (getState().log || []).filter((x) => x === 'check').length;
  const SPAM = (ms) => `(async () => { const f = document.getElementById('f'), p = document.getElementById('p'); document.getElementById('u').value = 'ana@example.com';
    if (!f.dataset.still) { f.dataset.still = '1'; f.addEventListener('submit', (e) => e.preventDefault()); }
    let n = 0; f.addEventListener('submit', (e) => { n += e.isTrusted; });
    for (let i = 0; i < 40; i++) { p.value = 'x' + i; f.requestSubmit(); await new Promise((r) => setTimeout(r, ${ms})); } return n; })()`;
  await settle(); setState({});
  await b.nav(`${WWW}/login`);
  const alone = [await b.ev(SPAM(50))]; await settle();
  eq('forty times by itself: the browser takes them for real ones, and nothing is asked', [...alone, checks()], [40, 0]);
  await b.nav(`${WWW}/login`); await b.click(500, 600);
  await b.ev(SPAM(50)); await settle();
  eq('forty times after one click anywhere: one', checks(), 1);
  await settle(); setState({});
  await b.nav(`${WWW}/login`); await b.click(500, 600);
  await b.ev(SPAM(200)); await settle();
  eq('nor many more by taking its time', checks() <= 2, true);
  // and what the person sends is asked, however the site sends it: a "button" that isn't one, and a script some time later
  for (const [what, ms] of [['at once', 0], ['a moment later', 300], ['after checking something first', 6300]]) {
    await settle(); setState({});
    await b.nav(`${WWW}/login`);
    await b.ev(`(() => { const d = document.createElement('div'), f = document.getElementById('f'); d.id = 'go'; d.textContent = 'Go'; d.style.cssText = 'width:200px;height:40px;background:#ddd'; f.addEventListener('submit', (e) => e.preventDefault());
      d.onclick = () => setTimeout(() => f.requestSubmit(), ${ms}); document.body.append(d); return 1; })()`);
    await focus('u'); await b.type('nueva@example.com'); await focus('p'); await b.type('Clave-nueva-1');
    const at = await b.ev(`(() => { const r = document.getElementById('go').getBoundingClientRect(); return [r.left + 20, r.top + 20]; })()`);
    await b.click(...at); await b.ev(`new Promise((r) => setTimeout(r, ${ms + 500}))`); await settle();
    eq(`sent by a script ${what}: asked, once`, checks(), 1);
  }
  // two tries, with Enter: the second password is asked for too
  await settle(); setState({});
  await b.nav(`${WWW}/login`); await b.ev(`(document.getElementById('f').addEventListener('submit', (e) => e.preventDefault()), 1)`);
  await focus('u'); await b.type('nueva@example.com'); await focus('p'); await b.type('Clave-1'); await b.key('Enter'); await b.type('-otra'); await b.key('Enter'); await settle();
  eq('sent twice with Enter, corrected in between: both', checks(), 2);
}

let code = 1;
try { await run(); code = bad ? 1 : 0; } catch (e) { console.log(`✗ stopped: ${e.stack}`); if (out) await b?.shot(path.join(out, `detenido-${which}.png`)).catch(() => {}); }
console.log(`${code ? '✗' : '✓'} pwext-browser ${which}: ${n - bad}/${n}`);
proc?.kill(); tls.close(); plain.close();
await sleep(500);
fs.rmSync(TMP, { recursive: true, force: true, maxRetries: 5, retryDelay: 300 });
process.exit(code);
