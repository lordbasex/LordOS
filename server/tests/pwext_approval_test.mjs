// pwext_approval_test.mjs — one rule, tried over random sequences of events: an approval covers exactly what was on the
// screen. A tab, a page and a person who opens the menu and the popup and presses their buttons, some of them late or from a
// drawing that is gone; meanwhile pages load, forms change, passwords are typed, the vault is locked, unlocked and edited
// from elsewhere, and time goes by. After every event:
//   1. a password reaches a page only by a press, and is the one of the login, at the address, that button's screen named;
//   2. the vault changes by our doing only by a press, and exactly as that button said: a new entry, that entry's password,
//      an address added, "never here". Never because of an unlock, and never something typed after the screen was drawn;
//   3. a press on a sheet that isn't the one on the screen does nothing.
// PWEXT_SEED and PWEXT_RUNS repeat or lengthen a run.
import { readFileSync } from 'node:fs';
import { browser, eq, end, WWW } from './pwext/mock.mjs';

const seed0 = Number(process.env.PWEXT_SEED || 20261223), RUNS = Number(process.env.PWEXT_RUNS || 400), STEPS = 40;
const TEXTS = JSON.parse(readFileSync(new URL('../../assets/browser/passwords/_locales/en/messages.json', import.meta.url), 'utf8'));
let seed = seed0;
const rnd = () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const any = (l) => l[Math.floor(rnd() * l.length)];

const clock = { now: 1_000_000 };
const HOSTS = [WWW, WWW, 'https://accounts.example.com', 'https://shop.example.com', 'https://evil.test', 'http://www.example.com', 'https://www.example.com:8443'];
const USERS = ['ana@example.com', 'ana', 'nueva', 'ana_f'];
const shown = (origin) => origin.replace('https://', '');
const snap = (l) => structuredClone({ logins: l.logins, never: l.never });
const diff = (a, b) => {
  const out = [];
  for (const l of b.logins) {
    const was = a.logins.find((x) => x.id === l.id);
    if (!was) out.push({ made: l }); else {
      if (was.password !== l.password) out.push({ over: was, by: l.password });
      if (was.urls.length !== l.urls.length) out.push({ also: was, url: l.urls.at(-1) });
      if (was.user !== l.user) out.push({ renamed: was });
    }
  }
  for (const l of a.logins) if (!b.logins.some((x) => x.id === l.id)) out.push({ gone: l });
  for (const o of b.never.slice(a.never.length)) out.push({ never: o });
  return out;
};

const seen = { fills: 0, saves: 0, updates: 0, others: 0, always: 0, nevers: 0, stale: 0, unlocks: 0, late: 0 };
const known = new Set();

for (const firefox of [false, true]) {
  const b = await browser({ firefox, tag: `approval-${firefox}`, clock });
  for (let run = 0; run < RUNS; run++) {
    const at = seed;
    b.closeTab(); if (b.popup.up) b.popup.close();
    b.reset(); clock.now += 1e6;
    const trail = [];
    const fail = (what, got, want) => eq(`${what} [seed ${at}, ${firefox ? 'firefox' : 'chromium'}] ${trail.slice(-8).join(' → ')}`, got, want);
    let origin = WWW, actions = [], count = 0, secret = null;
    let given = [];                                 // passwords that reached the page in this event
    const typed = [];                               // everything typed: { user, origin, password, at }
    const old = [];                                 // sheets that were drawn once
    let menu = null, menuOf = null;
    const page = () => b.page(origin);
    const frames = () => { b.frames = [b.frame(0, page(), { actions, got: (r) => { if (!r.error) given.push({ ...r, origin }); } })]; };
    frames();
    let step = 0, drawn = 0;
    const draw = () => { drawn = step; const s = b.popup.screen; if (s?.sheet) old.push(s.sheet); for (const w of [s?.say, s?.ask, ...(s?.notes || []), ...(s?.buttons || []).map((x) => [x.text])]) if (w && w[0] !== 'plain') known.add(w[0]); };

    for (step = 1; step <= STEPS; step++) {
      const before = snap(b.lord.state);
      given = [];
      let press = null;                             // { screen, button } the person pressed on what they were looking at
      let outside = false;                          // the vault was changed by somebody else in this event
      const ev = any(['type', 'type', 'menu', 'pick', 'pick', 'open', 'open', 'press', 'press', 'press', 'press', 'press', 'stale', 'close', 'go', 'form', 'lock', 'unlock', 'edit', 'time', 'ask']);
      trail.push(ev);
      if (ev === 'type') {
        const user = any(USERS), password = rnd() < 0.15 ? before.logins[0].password : `typed-${++count}`;
        typed.push({ user, origin, password, step });
        await b.call({ t: 'captured', user, password, actions }, page());
      } else if (ev === 'menu') {
        menu = await b.call({ t: 'menu', actions }, page()); menuOf = { origin, actions };
      } else if (ev === 'pick' && menu?.sheet) {
        const i = Math.floor(rnd() * menu.logins.length), l = menu.logins[i];
        const fresh = menuOf.origin === origin && JSON.stringify(menuOf.actions) === JSON.stringify(actions);
        const r = await b.call({ t: 'fill', sheet: menu.sheet, button: `l${i}`, what: 'login', actions }, page());
        if (r.password) { given.push({ ...r, origin }); press = { page: true, login: l, fresh }; }
        if (firefox) fail('nothing from a click in the page in Firefox', r.password, undefined);
        menu = null;
      } else if (ev === 'open' && !b.popup.up) { await b.popup.open(); draw(); } else if (ev === 'close' && b.popup.up) b.popup.close();
      else if (ev === 'press' && b.popup.up) {
        const s = b.popup.screen;
        const buttons = [...(s.buttons || []), ...(s.list || []).flatMap((g) => g.rows.filter((r) => r.button).map((r) => ({ button: r.button, text: 'row', row: r, group: g })))].filter((x) => x.button !== 'close');
        if (buttons.length) {
          press = { screen: s, ...any(buttons), drawn };
          trail.push(press.text);
          // things may have happened between the drawing and the press; the person saw the drawing
          await b.popup.press(press.button);
          if (b.popup.up) draw();
        } else b.popup.close();
      } else if (ev === 'stale' && b.popup.up && old.length > 1) {
        const sheet = any(old.slice(0, -1));
        if (sheet !== b.popup.screen.sheet) {
          seen.stale++;
          await b.popup.press(any(['save', 'update', 'fill', 'always', 'never', 'l0-0', 'l0-1', 'unlock', 'later']), sheet);
          draw();
        }
      } else if (ev === 'go') { origin = any(HOSTS); actions = []; menu = rnd() < 0.5 ? null : menu; frames(); } else if (ev === 'form') {
        actions = any([[], ['https://www.example.com/x'], ['https://collector.test/'], [''], ['https://accounts.example.com/', 'https://collector.test/']]); frames();
      } else if (ev === 'lock') b.lord.state.state = 'locked';
      else if (ev === 'unlock') b.lord.state.state = 'ready';
      else if (ev === 'edit') {
        outside = true;
        const l = any(b.lord.state.logins);
        const how = rnd();
        if (how < 0.5) l.password = `elsewhere-${++count}`; else if (how < 0.7) l.user = any(USERS); else if (how < 0.85) l.urls = [any(HOSTS)]; else if (b.lord.state.logins.length > 1) b.lord.state.logins.splice(b.lord.state.logins.indexOf(l), 1);
      } else if (ev === 'time') clock.now += any([5_000, 30_000, 70_000]);
      else if (ev === 'ask') { const o = await b.call({ t: 'offer' }, page()); if (o.offer && rnd() < 0.5) await b.call({ t: rnd() < 0.5 ? 'review' : 'dismiss', id: rnd() < 0.8 ? o.offer.id : 'x' }, page()); }

      const now = b.lord.state;
      // 1. what reached the page
      for (const g of given) {
        seen.fills++;
        const like = before.logins.filter((l) => l.password === g.password && l.user === g.user), login = like[0];
        fail('a password without a press', !!press, true);
        if (!press) break;
        fail('a form that isn\'t fit', actions.some((a) => !a || a.includes('collector')), false);
        if (press.page) { fail('the page\'s own menu gives what it showed', [g.user, press.login.kind, press.fresh], [press.login.user, 'exact', true]); continue; }
        const who = press.text === 'row' ? press.row.name : press.screen.who[0];
        const where = press.text === 'row' ? press.group.head[1] : press.screen.ask[1];
        fail('the login and the address on the screen', [g.user || login?.title, shown(g.origin)], [who, where]);
        const other = (press.screen.notes || []).find((x) => x[0] === 'otherHost');
        const own = like.map((l) => (l.urls.some((u) => new URL(u.replace(/^(?!http)/, 'https://')).host === new URL(g.origin).host) ? 'own' : 'other'));
        fail('another host\'s login was said to be one', own.includes(other ? 'other' : 'own'), true);
      }
      // 2. what changed in the vault
      if (!outside) {
        const changes = diff(before, now);
        fail('one press, one change', changes.length <= 1, true);
        for (const c of changes) {
          fail('a change without a press', !!press?.screen, true);
          if (!press?.screen) break;
          const { screen, text } = press;
          const was = (password, user, at) => typed.find((t) => t.password === password && t.user === user && shown(t.origin) === at);
          if (c.made) {
            seen.saves++;
            fail('a new entry is what the button said', ['save', 'saveApart'].includes(text), true);
            const t = was(c.made.password, screen.who[0], screen.who[1]);
            fail('as the screen said', [c.made.user, shown(c.made.urls[0])], screen.who);
            fail('with what had been typed when it was drawn', !!t && t.step <= press.drawn && t.user === c.made.user && t.origin === c.made.urls[0], true);
          } else if (c.over) {
            fail('a change of password is what the button said', ['update', 'updateThat'].includes(text), true);
            const t = was(c.by, screen.who[0], screen.who[1]);
            fail('of that user, typed there, before it was drawn', [c.over.user, !!t && t.step <= press.drawn], [screen.who[0], true]);
            const other = screen.notes.find((x) => x[0] === 'otherKept');
            if (!t) break;
            const its = c.over.urls.some((u) => new URL(u.replace(/^(?!http)/, 'https://')).host === new URL(t.origin).host);
            fail('another host\'s entry is named', other ? other[1] : null, its ? null : new URL(c.over.urls[0].replace(/^(?!http)/, 'https://')).hostname);
            if (other) seen.others++; else seen.updates++;
          } else if (c.also) { seen.always++; fail('an address is added only by "Always Here"', [text, shown(c.url)], ['alwaysHere', screen.ask[1]]); } else if (c.never) { seen.nevers++; fail('"never" for the address on the screen', [text, shown(c.never)], ['never', screen.who[1]]); } else fail('no other change', c, null);
        }
        if (press?.text === 'unlock') { seen.unlocks++; fail('unlocking changes nothing', changes, []); }
        if (press?.screen && press.drawn < step - 1) seen.late++;
      }
      // 3. a sheet that is gone
      if (ev === 'stale') fail('a sheet that isn\'t on the screen', [given.length, outside ? 0 : diff(before, now).length], [0, 0]);
    }
  }
}
for (const [what, n] of Object.entries(seen)) eq(`it happened often enough: ${what} (${n})`, n > 20, true);
for (const k of known) eq(`text ${k} exists`, k in TEXTS, true);
console.log(`  ${RUNS * 2} sequences of ${STEPS} events, seed ${seed0}: ${Object.entries(seen).map(([k, v]) => `${k} ${v}`).join(', ')}`);
end('pwext-approval');
