// pwext_approval_test.mjs — one rule, tried over random sequences of events: an approval covers exactly what was on the
// screen. A tab, a page and a person who opens the menu and the popup and presses their buttons, some of them late or from a
// drawing that is gone, and who answers LordOS's own questions; meanwhile pages load, forms change, passwords are typed, the
// vault is locked, unlocked and edited from elsewhere, and time goes by. After every event:
//   1. a password reaches a page only by a press: the login that button's screen named, or the one the person chose in
//      LordOS's question that the press brought; always at the address on the screen, in a form that sends nowhere else;
//   2. LordOS is asked something (which login, what to keep) only by a press, about the address, the user and the password of
//      that screen, never of something typed after it was drawn;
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
const HOSTS = [WWW, WWW, WWW, 'https://accounts.example.com', 'https://shop.example.com', 'https://evil.test', 'http://www.example.com', 'https://www.example.com:8443'];
const USERS = ['ana@example.com', 'ana', 'nueva', 'ana_f'];
const shown = (origin) => origin.replace('https://', '');

const seen = { fills: 0, listed: 0, picked: 0, saves: 0, stale: 0, unlocks: 0, late: 0, copies: 0 };
const known = new Set();

for (const firefox of [false, true]) {
  const b = await browser({ firefox, tag: `approval-${firefox}`, clock });
  for (let run = 0; run < RUNS; run++) {
    const at = seed;
    b.closeTab(); if (b.popup.up) b.popup.close();
    b.reset(); clock.now += 1e6;
    const lord = b.lord.state;
    for (const l of lord.logins) if (rnd() < 0.5) lord.allowed.push([WWW, l.id]);
    const trail = [];
    const fail = (what, got, want) => eq(`${what} [seed ${at}, ${firefox ? 'firefox' : 'chromium'}] ${trail.slice(-8).join(' → ')}`, got, want);
    let origin = WWW, actions = [], count = 0;
    let given = [];                                 // passwords that reached the page in this event
    const typed = [];                               // everything typed: { user, origin, password, step }
    const old = [];                                 // sheets that were drawn once
    let menu = null, menuOf = null, offer = null;
    const page = () => b.page(origin);
    const frames = () => { b.frames = [b.frame(0, page(), { actions, got: (r) => { if (!r.error) given.push({ ...r, origin }); } })]; };
    frames();
    let step = 0, drawn = 0;
    const draw = () => { drawn = step; const s = b.popup.screen; if (s?.sheet) old.push(s.sheet); for (const w of [s?.say, s?.ask, ...(s?.notes || []), ...[...(s?.buttons || []), ...(s?.foot || [])].map((x) => [x.text]), ...(s?.list || []).flatMap((g) => [g.head, g.note, g.empty])]) if (w && w[0] !== 'plain') known.add(w[0]); };

    for (step = 1; step <= STEPS; step++) {
      given = [];
      const asked = lord.asked.length, was = structuredClone(lord.logins), copied = lord.copied;
      // how the person will answer LordOS, if it asks
      lord.person = { pick: rnd() < 0.7 ? any(lord.logins).id : null, always: rnd() < 0.3, save: any(['new', 'change', 'never', null, null]) };
      let press = null;                             // the button the person pressed, and what they were looking at
      const ev = any(['type', 'type', 'menu', 'menu', 'pick', 'pick', 'open', 'open', 'press', 'press', 'press', 'press', 'press', 'stale', 'close', 'go', 'form', 'lock', 'unlock', 'unlock', 'edit', 'time', 'offer', 'keep']);
      trail.push(ev);
      if (ev === 'type') {
        const user = any(USERS), password = rnd() < 0.15 ? lord.logins[0].password : `typed-${++count}`;
        typed.push({ user, origin, password, step });
        clock.now++;
        await b.call({ t: 'captured', user, password, actions, press: clock.now }, page());
      } else if (ev === 'menu') {
        menu = await b.call({ t: 'menu', actions }, page()); menuOf = { origin, actions };
      } else if (ev === 'pick' && menu?.sheet) {
        const i = Math.floor(rnd() * (menu.logins.length + 1)), l = menu.logins[i];
        press = { page: true, login: l, where: shown(menuOf.origin), fresh: menuOf.origin === origin && JSON.stringify(menuOf.actions) === JSON.stringify(actions) };
        const r = await b.call({ t: 'fill', sheet: menu.sheet, button: l ? `l${i}` : 'pick', what: 'login', actions }, page());
        if (r.password) given.push({ ...r, origin });
        if (firefox && l) fail('nothing listed from a click in the page in Firefox', r.password, undefined);
        menu = null;
      } else if (ev === 'open' && !b.popup.up) { await b.popup.open(); draw(); } else if (ev === 'close' && b.popup.up) b.popup.close();
      else if (ev === 'press' && b.popup.up) {
        const s = b.popup.screen;
        const buttons = [...(s.buttons || []), ...(s.foot || []), ...(s.list || []).flatMap((g) => g.rows.flatMap((row) => [...(row.button ? [{ button: row.button, text: 'row' }] : []), ...row.tools.filter((t) => t.button)].map((x) => ({ ...x, row, group: g }))))]
          .filter((x) => x.button !== 'close' && (x.text !== 'lock' || rnd() < 0.2));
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
          await b.popup.press(any(['save', 'fill', 'l0-0', 'l0-1', 'c0-0', 'p0', 'unlock', 'later']), sheet);
          draw();
        }
      } else if (ev === 'go') { origin = any(HOSTS); actions = []; menu = rnd() < 0.5 ? null : menu; frames(); } else if (ev === 'form') {
        actions = any([[], ['https://www.example.com/x'], ['https://collector.test/'], [''], ['https://accounts.example.com/', 'https://collector.test/']]); frames();
      } else if (ev === 'lock') { if (rnd() < 0.5) lord.state = 'locked'; } else if (ev === 'unlock') lord.state = 'ready';
      else if (ev === 'edit') {
        const l = any(lord.logins);
        const how = rnd();
        if (how < 0.5) l.password = `elsewhere-${++count}`; else if (how < 0.7) l.user = any(USERS); else if (how < 0.85) l.urls = [any(HOSTS)]; else if (lord.logins.length > 1) lord.logins.splice(lord.logins.indexOf(l), 1);
      } else if (ev === 'time') clock.now += any([5_000, 30_000, 70_000]);
      else if (ev === 'offer') { offer = (await b.call({ t: 'offer' }, page())).offer; if (offer) offer.drawn = step; } else if (ev === 'keep' && offer) {
        press = { screen: { who: [offer.user, offer.host] }, text: 'saveMore', drawn: offer.drawn };
        await b.call({ t: 'keep', id: rnd() < 0.8 ? offer.id : 'x' }, page());
        offer = null;
      }

      // 1. what reached the page
      const questions = lord.asked.slice(asked);
      const picks = questions.filter((q) => q[0] === 'pick'), saves = questions.filter((q) => q[0] === 'save');
      const where = press && (press.page ? press.where : press.group ? press.group.head[1] : press.screen.ask ? press.screen.ask[1] : press.screen.who?.[1]);
      fail('one press, one fill', given.length <= 1, true);
      for (const g of given) {
        seen.fills++;
        fail('a password without a press', !!press, true);
        if (!press) break;
        fail('a form that isn\'t fit', actions.some((a) => !a || a.includes('collector')), false);
        fail('a page without https', g.origin.startsWith('http:'), false);
        fail('the address on the screen', shown(g.origin), where);
        if (press.page) fail('a page that isn\'t what was judged', press.fresh, true);
        if (picks.length) {
          seen.picked++;
          const l = was.find((x) => x.id === lord.person.pick);
          fail('the one the person chose in LordOS', [g.user, g.password], [l.user, l.password]);
        } else {
          seen.listed++;
          const name = press.page ? press.login.user || press.login.title : press.group ? press.row.name : press.screen.who[0];
          const l = was.find((x) => x.password === g.password && x.user === g.user);
          fail('the login on the screen', g.user || l?.title, name);
          fail('and one allowed there', lord.allowed.some(([o, id]) => o === g.origin && id === l?.id), true);
        }
      }
      // 2. what LordOS was asked
      fail('one press, one question', questions.length <= 1, true);
      if (questions.length) fail('a question without a press', !!press, true);
      if (press) {
        for (const q of picks) {
          fail('about the address on the screen', shown(q[1]), where);
          fail('by the button that says so', press.page ? !press.login : press.group ? !!press.row.pick : press.text === 'goOn', true);
        }
        for (const q of saves) {
          seen.saves++;
          fail('what to keep is what the button said', press.text, 'saveMore');
          fail('that user and that address', [q[2], shown(q[1])], press.screen.who);
          fail('typed there, before it was drawn', typed.some((t) => t.password === q[3] && t.user === q[2] && t.origin === q[1] && t.step <= press.drawn), true);
        }
        if (press.text === 'unlock') { seen.unlocks++; fail('unlocking gives nothing and asks nothing else', [given.length, questions.length], [0, 0]); }
        if (press.screen && press.drawn < step - 1) seen.late++;
      }
      if (lord.copied !== copied) { seen.copies++; fail('copied by its button', press?.text, 'copyPassword'); }
      // 3. a sheet that is gone
      if (ev === 'stale') fail('a sheet that isn\'t on the screen', [given.length, questions.length, lord.copied === copied], [0, 0, true]);
    }
  }
}
for (const [what, n] of Object.entries(seen)) eq(`it happened often enough: ${what} (${n})`, n > 20, true);
for (const k of known) eq(`text ${k} exists`, k in TEXTS, true);
console.log(`  ${RUNS * 2} sequences of ${STEPS} events, seed ${seed0}: ${Object.entries(seen).map(([k, v]) => `${k} ${v}`).join(', ')}`);
end('pwext-approval');
