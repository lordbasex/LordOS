// hands_banner_scene.mjs — Hands' banner in its states (docs/HANDS.md "The banner"; 2026-12-04), run by
// tests/workspaces_test.mjs: node tests/workspaces_test.mjs hands_banner_scene.mjs <default|classic|workspaces>. Over
// the theme's real host tree, with a made-up lord.hands:
//   - while an agent calls: the whole bar, with Stop (which says what it does) and the fold;
//   - lord-server says idle: a small pill, "<client> · connected", with its own Stop, on every display, handsDeny;
//     a pointer on it shows the whole bar while it stays, a click keeps it; whole again when idle ends;
//   - the person's fold while the agent works: the pill says "working"; forgotten when idle changes;
//   - the person's turn, a lent window and an approval never fold;
//   - after a Stop: "Hands is paused" with Resume (lord.hands.unhold) and ×, which leaves a small pill; a click on that
//     pill shows the notice again; a new stop shows it again; never for Hands turned off;
//   - Alma's panel while paused: the same notice and Resume, no order taken (lord.hands.almaAsk never called), what
//     was typed kept; after Resume the order is sent; no model installed, Alma's switch found off, the engine busy and
//     a job that failed each say their own sentence, never "the model could not answer" for an order that was not asked.
// The stub has no catalogs: a label is its locale key. Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'classic') await import('../../themes/classic/index.jsx');
else if (theme === 'workspaces') await import('../../themes/workspaces/index.jsx');
else await import('../../themes/default/index.jsx');
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await sleep(5); for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
const D2 = { id: 2, name: 'Right', x: 1920, y: 0, w: 1920, h: 1080, scale: 100, main: false };
lord.screen.displays = [D, D2]; lord.screen.width = 3840; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });

const client = { bus: ':1.5', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', kind: 'claude', state: 'granted', actions: 3, token: true };
const alma0 = { use: true, level: 'approve', order: false, steps: 0, max: 12, step: null, result: null, card: null };
let st = { hold: false, on: true, idle: false, qa: false, allow: [], clients: [client], events: 0, motion: 'human', cursor: 'none', turn: null, grant: null, approve: null,
  persist: { on: true, lockable: true, levels: { other: 'approve', claude: 'approve', alma: 'approve' }, almaUse: true, pending: null }, alma: { ...alma0 } };
let stops = 0, unholds = 0, serves = 0, asks = 0, refuseUnhold = false, askAnswer = { ok: true, id: 7 };
let lastOrder = '';                    // the order's text as lord.hands.almaAsk got it
let models = [{ id: 'qwen' }], takeAnswer = { ok: true, content: JSON.stringify({ tool: 'done', answer: 'All done.' }) };
const tell = async (patch) => { st = { ...st, ...patch }; sdk.handsStatus.set(st); await flush(); };
lord.hands = {
  serve: () => { serves++; }, answer() {}, motion() {}, cursor: () => true, injecting: () => false, status: () => st,
  stop: () => { stops++; st = { ...st, hold: true, clients: st.clients.map((c) => ({ ...c, state: 'stopped' })) }; globalThis.__lordHandsEvent(JSON.stringify({ t: 'stopped', why: 'stop' })); },
  unhold: () => { if (refuseUnhold) { const e = new Error('refused'); e.code = 'hands.refused'; throw e; } unholds++; st = { ...st, hold: false, clients: [] }; return true; },
  resume: () => true, grant: () => 0, revoke() {}, renew: () => true, hideCursor: () => true, turnPicture: () => null,
  almaAsk: (m, o) => { asks++; lastOrder = o; return askAnswer; }, almaStep: () => ({ ok: false, kind: 'failed', word: 'failed' }), almaApprove: () => true,
};
lord.sentinela = { available: () => true, models: () => models, take: () => takeAnswer };
lord.sound = { play: () => true };

const { HandsBanner } = await import('../../sdk/hands.jsx');
const { AlmaPanel } = await import('../../sdk/almapanel.jsx');
rt.render(React.createElement(React.Fragment, null, React.createElement(() => globalThis.__shellElement), React.createElement(HandsBanner), React.createElement(AlmaPanel)));
await flush();

// every node, with whether it is inside a handsDeny 'never' node
function nodes() {
  const out = [];
  const walk = (n, d, deny, root) => {
    if (!n || d > 400) return;
    const dn = deny || (n.props && n.props.handsDeny === 'never');
    out.push({ n, deny: !!dn });
    for (let c = n.first; c; c = c.next) walk(c, d + 1, dn, root);
  };
  for (const r of rt.hostRoots()) walk(r.node, 0, false);
  return out;
}
const textOf = (n) => { const out = []; const w = (x, d) => { if (!x || d > 60) return; if (x.type === 'raw') out.push(String(x.text)); for (let c = x.first; c; c = c.next) w(c, d + 1); }; w(n, 0); return out; };
const texts = () => nodes().filter((x) => x.n.type === 'raw').map((x) => String(x.n.text));
const count = (label) => texts().filter((x) => x === label).length;
// the outermost handsDeny node that holds a text
const boxOf = (label) => { const all = nodes(); const hit = all.filter((x) => x.n.type === 'raw' && x.n.text === label).map((x) => { let n = x.n; while (n.parent && !(n.props && n.props.handsDeny === 'never')) n = n.parent; return n; }); return hit; };
// the clickable node whose own texts are exactly [label], or whose accessible name starts with it
const button = (label, within) => (within ? [within] : rt.hostRoots().map((r) => r.node)).flatMap((r) => { const out = []; const w = (n, d) => { if (!n || d > 400) return; out.push(n); for (let c = n.first; c; c = c.next) w(c, d + 1); }; w(r, 0); return out; })
  .find((n) => n.props && typeof n.props.onClick === 'function' && (textOf(n).join('|') === label || String(n.props.accessibilityLabel || '').startsWith(label)));
// (a disabled button has no handler: pressing it does nothing)
const press = async (n) => { if (n && n.props && typeof n.props.onClick === 'function') n.props.onClick({ x: 0, y: 0 }); await flush(); };

// ---- the agent calls: the whole bar ----
await tell({});
check('working: the whole bar on every display', count('hands.banner.using') === 2 && count('hands.banner.connected') === 0, JSON.stringify(texts().filter((x) => x.startsWith('hands.'))));
check('working: Stop says what it does', !!button('hands.banner.stop') && String(button('hands.banner.stop').props.accessibilityLabel).includes('hands.banner.stopHint'));
{
  const stopBtn = button('hands.banner.stop');
  stopBtn.props.onMouseEnter({});
  await flush();
  check('working: the pointer on Stop shows the hint', texts().includes('hands.banner.stopHint'));
  stopBtn.props.onMouseLeave({});
  await flush();
  check('working: and it goes with the pointer', !texts().includes('hands.banner.stopHint'));
}
check('working: the bar can be made smaller', !!button('hands.banner.collapse'));
check('working: every node of the bar is handsDeny', boxOf('hands.banner.using').length === 2 && boxOf('hands.banner.using').every((n) => n.props && n.props.handsDeny === 'never'));

// ---- idle: the pill ----
await tell({ idle: true });
check('idle: the pill on every display, not the bar', count('hands.banner.connected') === 2 && count('hands.banner.using') === 0, JSON.stringify(texts().filter((x) => x.startsWith('hands.'))));
{
  const pills = boxOf('hands.banner.connected');
  check('idle: the pill is handsDeny and small, at the top middle of each display', pills.length === 2 && pills.every((n) => n.props.handsDeny === 'never' && n.style.width <= 260 && n.style.height <= 26)
    && pills[0].style.top <= 8 && Math.abs(pills[0].style.left + pills[0].style.width / 2 - 960) <= 1 && Math.abs(pills[1].style.left + pills[1].style.width / 2 - 2880) <= 1,
  JSON.stringify(pills.map((n) => [n.style.left, n.style.top, n.style.width, n.style.height])));
  check('idle: no Ctrl+Alt+Esc text, no eye, no fold in the pill', !texts().includes('hands.banner.panic') && !button('hands.banner.collapse'));
  const ps = button('hands.banner.stop', pills[0]);
  check('idle: the pill has its own Stop, one press away, named for what it does', !!ps && String(ps.props.accessibilityLabel).includes('hands.banner.stopHint'));
  // a pointer on the pill: the whole bar while it stays
  pills[0].props.onMouseEnter({});
  await flush();
  check('idle: a pointer on the pill shows the whole bar', count('hands.banner.using') === 2 && count('hands.banner.connected') === 0);
  const bar = boxOf('hands.banner.using')[0];
  bar.props.onMouseEnter({});
  bar.props.onMouseLeave({});
  await sleep(900);
  await flush();
  check('idle: and the pill again a moment after it leaves', count('hands.banner.connected') === 2 && count('hands.banner.using') === 0);
  // a click keeps it whole
  await press(button('hands.banner.using', boxOf('hands.banner.connected')[0]));
  check('idle: a click on the pill keeps the whole bar', count('hands.banner.using') === 2);
  await press(button('hands.banner.collapse'));
  check('idle: the fold makes it the pill again', count('hands.banner.connected') === 2 && count('hands.banner.using') === 0);
}
// the agent calls again: lord-server's word ends idle, and the bar is whole whatever the person wished before
await tell({ idle: false });
check('the agent calls again: the whole bar', count('hands.banner.using') === 2 && count('hands.banner.connected') === 0 && count('hands.banner.working') === 0);
await press(button('hands.banner.collapse'));
check('folded by the person while the agent works: the pill says working', count('hands.banner.working') === 2 && count('hands.banner.using') === 0 && !!button('hands.banner.stop'));
await tell({ idle: true });
await tell({ idle: false });
check('a silent agent that calls again shows the whole bar, also after a fold', count('hands.banner.using') === 2);
// never folded: the person's turn, a lent window, an approval
await tell({ idle: true, turn: { bus: ':1.5', name: 'Claude Code', message: 'Sign in', window: '' } });
check('the person\'s turn never folds', count('hands.banner.waiting') === 2 && count('hands.banner.connected') === 0 && !button('hands.banner.collapse'));
await tell({ turn: null, grant: { id: 1, left: 600, bus: ':1.5', name: 'Claude Code', window: 'w1', key: 'k' } });
check('a lent window never folds', count('hands.banner.using') === 2 && count('hands.banner.connected') === 0);
await tell({ grant: null, approve: { id: 3, bus: ':1.5', name: 'Claude Code', app: 'terminal', text: 'ls', call: 'type', action: '' } });
check('an approval that waits never folds', count('hands.banner.using') === 2 && count('hands.banner.connected') === 0);
await tell({ approve: null });
check('and the pill again once it is over', count('hands.banner.connected') === 2);
// an older lord-server (nothing said of idle): the bar as it was
await tell({ idle: undefined });
check('a lord-server that says nothing of idle: the whole bar, no fold', count('hands.banner.using') === 2 && !button('hands.banner.collapse'), JSON.stringify([texts().filter((x) => x.startsWith('hands.')), !!button('hands.banner.collapse')]));

// ---- Stop from the pill: paused ----
await tell({ idle: true });
await press(button('hands.banner.stop', boxOf('hands.banner.connected')[1]));
sdk.handsStatus.set(st);
await flush();
check('the pill\'s Stop calls lord.hands.stop', stops === 1, String(stops));
check('paused: the notice on every display, no bar', count('hands.paused.title') === 2 && count('hands.paused.detail') === 2 && count('hands.banner.using') + count('hands.banner.connected') === 0, JSON.stringify(texts().filter((x) => x.startsWith('hands.'))));
check('paused: the notice is handsDeny', boxOf('hands.paused.title').length === 2 && boxOf('hands.paused.title').every((n) => n.props.handsDeny === 'never'));
check('paused: Resume and a way to hide it', !!button('hands.paused.resume') && !!button('hands.paused.dismiss'));
await press(button('hands.paused.dismiss'));
check('hidden: a small pill still says paused, on every display', count('hands.paused.title') === 2 && count('hands.paused.detail') === 0 && !button('hands.paused.resume'));
check('hidden: nothing was resumed', unholds === 0 && st.hold === true);
await press(button('hands.paused.title'));
check('a click on the small pill shows the notice again', count('hands.paused.detail') === 2 && !!button('hands.paused.resume'));
await press(button('hands.paused.dismiss'));
globalThis.__lordHandsEvent(JSON.stringify({ t: 'stopped', why: 'panic' }));
await flush();
check('a new stop shows the notice again', count('hands.paused.detail') === 2);
// Resume refused (an agent's input came last): nothing changes
refuseUnhold = true;
await press(button('hands.paused.resume'));
check('Resume refused by lord-server: still paused, said', unholds === 0 && count('hands.paused.title') === 2);
refuseUnhold = false;
const serves0 = serves;
await press(button('hands.paused.resume'));
sdk.handsStatus.set(st);
await flush();
check('Resume calls lord.hands.unhold and serves', unholds === 1 && serves > serves0, `${unholds} ${serves - serves0}`);
check('resumed: no notice', count('hands.paused.title') === 0);
// Hands turned off is not paused
await tell({ on: false, hold: true, clients: [], persist: { ...st.persist, on: false } });
check('Hands turned off: no notice', count('hands.paused.title') === 0);
await tell({ on: true, hold: false, persist: { ...st.persist, on: true } });

// ---- Alma's panel ----
sdk.openAlmaPanel();
await flush();
const panel = () => boxOf('hands.alma.title')[0];
const field = () => { let f = null; const w = (n, d) => { if (!n || d > 80 || f) return; if (n.props && typeof n.props.handsSetValue === 'function') f = n; for (let c = n.first; c; c = c.next) w(c, d + 1); }; w(panel(), 0); return f; };
const typeIn = async (s) => { field().props.handsSetValue(s); await flush(); };
const sendBtn = () => button('hands.alma.send', panel()) || button('hands.alma.new', panel());
check('Alma: the panel is open, with its field and Send', !!panel() && !!field() && textOf(panel()).includes('hands.alma.send'));
await tell({ hold: true });
check('Alma paused: the notice with Resume in the panel', textOf(panel()).includes('hands.paused.title') && !!button('hands.paused.resume', panel()), JSON.stringify(textOf(panel())));
check('Alma paused: not the old line', !textOf(panel()).includes('hands.alma.held'));
await typeIn('open notes');
check('Alma paused: Send is disabled', !sendBtn());
await press(sendBtn());
if (field().props.onSubmit) { field().props.onSubmit(); await flush(); }
await sleep(200);
await flush();
check('Alma paused: no order is taken, the model is never asked', asks === 0 && !textOf(panel()).includes('hands.alma.you') && !textOf(panel()).includes('hands.alma.end.model'), `${asks} ${JSON.stringify(textOf(panel()))}`);
check('Alma paused: what was typed is kept', textOf(panel()).includes('open notes') || JSON.stringify(field().props).includes('open notes'), JSON.stringify(textOf(panel())));
await press(button('hands.paused.resume', panel()));
sdk.handsStatus.set(st);
await flush();
check('Alma: Resume in the panel is the same unhold', unholds === 2 && !textOf(panel()).includes('hands.paused.title'), String(unholds));
check('Alma resumed: the text is still there', textOf(panel()).includes('open notes') || JSON.stringify(field().props).includes('open notes'));
await press(sendBtn());
await sleep(400);
await flush();
check('Alma resumed: the order is sent and answered', asks === 1 && textOf(panel()).includes('hands.alma.you') && textOf(panel()).includes('All done.'), `${asks} ${JSON.stringify(textOf(panel()))}`);
// each failure its own sentence
const order = async (text) => { await typeIn(text); await press(sendBtn()); await sleep(400); await flush(); return textOf(panel()); };
askAnswer = { ok: false, kind: 'denied', word: 'denied' };
let tx = await order('one');
check('Alma: the switch found off says so, not the model', tx.includes('hands.alma.end.almaOff') && !tx.includes('hands.alma.end.model'), JSON.stringify(tx));
askAnswer = { ok: false, kind: 'stopped', word: 'stopped' };
tx = await order('two');
check('Alma: an ask refused because Hands is held says paused, not the model', tx.includes('hands.paused.title') && !tx.includes('hands.alma.end.model'), JSON.stringify(tx));
askAnswer = { ok: false, kind: 'failed', word: 'failed', error: 'llm.busy' };
tx = await order('three');
check('Alma: the engine busy says so', tx.includes('hands.alma.end.busy') && !tx.includes('hands.alma.end.model'), JSON.stringify(tx));
askAnswer = { ok: false, kind: 'person-only', word: 'never' };
tx = await order('four');
check('Alma: an order that is not the person\'s own says so', tx.includes('hands.alma.end.notYours'), JSON.stringify(tx));
askAnswer = { ok: true, id: 8 };
takeAnswer = { ok: false, error: 'llm.noEngine' };
tx = await order('five');
check('Alma: the engine that did not start says where to look', tx.includes('hands.alma.end.engine'), JSON.stringify(tx));
takeAnswer = { ok: false, error: 'llm.failed' };
tx = await order('six');
check('Alma: a model job that failed is the model\'s', tx.includes('hands.alma.end.model'), JSON.stringify(tx));
takeAnswer = { ok: true, content: 'Sure, I will do that.' };
tx = await order('seven');
check('Alma: answers that are no step say that', tx.includes('hands.alma.end.error') && !tx.includes('hands.alma.end.model'), JSON.stringify(tx));
// (2026-12-04) an order that lacks a detail ends with Alma's question: shown as a question, the field for the answer,
// and what is sent then is served as that order with the answer after it
takeAnswer = { ok: true, content: JSON.stringify({ tool: 'done', ask: 'At what time?' }) };
tx = await order('set an alarm');
check('Alma asks: the question is shown as Alma\'s question, not as an answer or a failure', tx.includes('hands.alma.end.asks') && tx.includes('At what time?') && !tx.includes('hands.alma.end.answer') && !tx.includes('hands.alma.end.model'), JSON.stringify(tx));
check('Alma asks: the field is for the answer and has the keys', field().props.placeholder === 'hands.alma.answer' || JSON.stringify(textOf(panel())).includes('hands.alma.answer'), JSON.stringify(Object.keys(field().props)));
await typeIn('at seven');
check('Alma asks: Reply, and New order beside it', !!button('hands.alma.reply', panel()) && !!button('hands.alma.new', panel()) && !button('hands.alma.send', panel()));
takeAnswer = { ok: true, content: JSON.stringify({ tool: 'done', ask: 'In the morning?' }) };
await press(button('hands.alma.reply', panel()));
await sleep(400);
await flush();
tx = textOf(panel());
check('Alma asks: the answer is served as the order that lacked the detail with the answer after it', lastOrder === 'set an alarm at seven', lastOrder);
check('Alma asks: the panel shows what the person typed', tx.includes('at seven') && !tx.includes('set an alarm at seven'), JSON.stringify(tx));
check('Alma asks: a second question in a row is said as what is still missing, and is no question to answer', tx.includes('hands.alma.end.missing') && tx.includes('In the morning?') && !button('hands.alma.reply', panel()), JSON.stringify(tx));
tx = await order('set an alarm');
check('Alma asks: asked again for a new order', tx.includes('hands.alma.end.asks') && lastOrder === 'set an alarm', `${lastOrder} ${JSON.stringify(tx)}`);
await typeIn('open notes');
await press(button('hands.alma.new', panel()));
await flush();
check('Alma asks: New order drops the question (Reply is gone, what was typed stays)', !button('hands.alma.reply', panel()) && !!sendBtn(), JSON.stringify(textOf(panel())));
takeAnswer = { ok: true, content: JSON.stringify({ tool: 'done', answer: 'All done.' }) };
await press(sendBtn());
await sleep(400);
await flush();
check('Alma asks: and the next text is an order of its own', lastOrder === 'open notes', lastOrder);
// no model installed: said before anything is asked
models = [];
const asks0 = asks;
await typeIn('eight');
await flush();
check('Alma: Send is disabled without a model', !sendBtn());
tx = textOf(panel());
check('Alma: no model installed says where to get one', tx.includes('hands.settings.almaNeedsModel'), JSON.stringify(tx));
await press(sendBtn());
await sleep(200);
check('Alma: and nothing is asked', asks === asks0, `${asks - asks0}`);
check('Alma: the panel is handsDeny', panel().props.handsDeny === 'never');
process.exit(0);
