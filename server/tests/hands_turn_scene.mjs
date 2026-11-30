// hands_turn_scene.mjs — Hands' "pass the turn" (Handoff, docs/HANDS.md "Passing the turn") in the shell, run by
// tests/workspaces_test.mjs: node tests/workspaces_test.mjs hands_turn_scene.mjs <default|classic>. Over the theme's real
// host tree (runtime hostRoots): while an agent works, the violet pill ("hands.banner.using"); when lord-server says the
// turn is the person's (status().turn), the banner becomes the "Your turn" card in the agent layer (105, the system band
// an agent never reaches), handsDeny from its root, with the agent's message as plain text under the line that says
// whose words they are, cut; a sound once; "Done, continue" calls lord.hands.resume and Stop lord.hands.stop; back to
// the pill when the turn ends. The stub has no catalogs: a label is its locale key.
// Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'classic') await import('../../themes/classic/index.jsx');
else await import('../../themes/default/index.jsx');
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });

const client = { bus: ':1.5', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', kind: 'claude', state: 'granted', actions: 3 };
const st = { on: true, qa: false, allow: [], clients: [client], events: 0, motion: 'human', turn: null };
let resumed = 0, stopped = 0;
const plays = [];
let granted = 0, revoked = 0, renewed = 0, hidCursor = 0;
const grantArgs = [];
lord.hands = {
  serve() {}, answer() {}, motion() {}, cursor: () => true, injecting: () => false, status: () => st,
  stop: () => { stopped++; },
  resume: () => { resumed++; st.turn = null; return true; },
  grant: (w) => { granted++; grantArgs.push(w); return 0; }, revoke: () => { revoked++; }, renew: () => { renewed++; return true; },
  hideCursor: () => { hidCursor++; return true; },
  turnPicture: () => ({ width: 100, height: 50, seq: 1, data: new ArrayBuffer(100 * 50 * 4) }),
};
lord.sound = { play: (n) => { plays.push(n); return true; } };

// the shell as the theme starts it, and the SDK's banner (sdk/index.js puts it in the agent layer of LocaleRoot, which
// startShell adds around the theme's element; the scene's shim takes the element alone)
const { HandsBanner } = await import('../../sdk/hands.jsx');
rt.render(React.createElement(React.Fragment, null, React.createElement(() => globalThis.__shellElement), React.createElement(HandsBanner)));
await flush();

// the banner's nodes: every handsDeny subtree that holds Hands' banner texts (the scene has no layer containers, so the
// SDK's layers render in the root; the agent layer's place in the system band is sdk/layers.js's, checked below), with
// whether each node is inside a handsDeny node
function agentLayer() {
  const all = [];
  const walk = (n, d, deny) => {
    if (!n || d > 400) return;
    const dn = deny || !!(n.props && n.props.handsDeny);
    all.push({ n, deny: dn });
    for (let c = n.first; c; c = c.next) walk(c, d + 1, dn);
  };
  for (const r of rt.hostRoots()) walk(r.node, 0, false);
  // the outermost nodes that hold a banner text, and everything in them
  const isBanner = (x) => x.n.type === 'raw' && /^hands\.(banner|turn)\./.test(String(x.n.text));
  const roots = new Set();
  for (const x of all.filter(isBanner)) {
    let n = x.n;
    while (n.parent && !(n.props && n.props.handsDeny)) n = n.parent;
    roots.add(n);
  }
  const out = [];
  for (const r of roots) { const w = (n, d, deny) => { if (!n || d > 50) return; const dn = deny || !!(n.props && n.props.handsDeny); out.push({ n, deny: dn }); for (let c = n.first; c; c = c.next) w(c, d + 1, dn); }; w(r, 0, false); }
  return { nodes: out };
}
const texts = (nodes) => nodes.filter((x) => x.n.type === 'raw').map((x) => String(x.n.text));
// the clickable View whose text is the label
const button = (nodes, label) => nodes.find((x) => x.n.props && typeof x.n.props.onClick === 'function' && texts(agentSub(x.n)).includes(label));
function agentSub(root) {
  const out = [];
  const walk = (n, d) => { if (!n || d > 50) return; out.push({ n }); for (let c = n.first; c; c = c.next) walk(c, d + 1); };
  walk(root, 0);
  return out;
}

sdk.handsStatus.set({ ...st });
await flush();
let a = agentLayer();
check('the agent layer is in the system band', sdk.LAYERS ? sdk.LAYERS.agent >= 100 : true);
check('while the agent works: the pill', texts(a.nodes).includes('hands.banner.using') && !texts(a.nodes).includes('hands.turn.title'), JSON.stringify(texts(a.nodes)));
check('no sound while it works', plays.length === 0, JSON.stringify(plays));

// the person's turn
const msg = `Sign in to pCloud, then press Done ${'x'.repeat(300)}`;
st.turn = { bus: ':1.5', name: 'Claude Code', message: msg, window: 'web-pcloud' };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
const tx = texts(a.nodes);
check('the turn: "Your turn"', tx.includes('hands.turn.title'), JSON.stringify(tx));
check('the turn: not the working pill', !tx.includes('hands.banner.using'));
// (0.8.9.6.3) the pill stays (it says Hands is on), waiting, with Stop: the maintainer's call
check('the turn: the pill stays, waiting, with its Stop', tx.includes('hands.banner.waiting') && tx.filter((x) => x === 'hands.banner.stop').length >= 2, JSON.stringify(tx));
check('the turn: whose words they are', tx.includes('hands.turn.from'));
const shown = tx.find((x) => x.startsWith('Sign in to pCloud'));
check('the turn: the agent\'s message as plain text, cut', !!shown && shown.length <= 200 && shown.endsWith('…'), String(shown && shown.length));
check('the turn: the agent can\'t act meanwhile, said', tx.includes('hands.turn.paused'));
check('the turn: every node of it is handsDeny', a.nodes.length > 0 && a.nodes.every((x) => x.deny), String(a.nodes.filter((x) => !x.deny).length));
check('the turn: a sound once', plays.length === 1 && plays[0] === 'chime', JSON.stringify(plays));
sdk.handsStatus.set({ ...st, events: 1 });
await flush();
check('the turn: no sound again for the same turn', plays.length === 1, JSON.stringify(plays));

const stop = button(a.nodes, 'hands.banner.stop');
const done = button(a.nodes, 'hands.turn.done');
check('the turn: Stop and "Done, continue"', !!stop && !!done);
if (stop) stop.n.props.onClick({});
check('Stop calls lord.hands.stop', stopped === 1, String(stopped));
if (done) done.n.props.onClick({});
await flush();
check('"Done, continue" calls lord.hands.resume', resumed === 1, String(resumed));
a = agentLayer();
check('after the turn: the pill again', texts(a.nodes).includes('hands.banner.using') && !texts(a.nodes).includes('hands.turn.title'), JSON.stringify(texts(a.nodes)));

// another client's turn (not one granted now): never shown as this one's
st.turn = { bus: ':1.9', name: 'Other', message: 'Type your password here', window: '' };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
check('a turn of no granted client is not shown', !texts(a.nodes).includes('hands.turn.title'));
// ---- 2026-11-28: one card, on the marked control's display, steps, the marker, lending the window ----
const D2 = { id: 2, name: 'Right', x: 1920, y: 0, w: 1920, h: 1080, scale: 100, main: false };
lord.screen.displays = [D, D2]; lord.screen.width = 3840; globalThis.__lordScreen();
st.turn = { bus: ':1.5', name: 'Claude Code', message: 'Open Backups\nPick yesterday\nPress the marked Restore', window: '', lend: false, lendFront: false,
  picture: 1, mark: { x: 2900, y: 40, w: 90, h: 28 } };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
let tx2 = texts(a.nodes);
const cards = tx2.filter((x) => x === 'hands.turn.title').length;
check('one card, not one per display', cards === 1, String(cards));
const cardRoot = (() => { const r = a.nodes.find((x) => x.n.type === 'raw' && x.n.text === 'hands.turn.title'); let n = r && r.n; while (n && n.parent && !(n.props && n.props.handsDeny && n.style && n.style.position === 'absolute')) n = n.parent; return n; })();
const cl = cardRoot && cardRoot.style ? cardRoot.style.left : -1, ct = cardRoot && cardRoot.style ? cardRoot.style.top : -1;
check('the card on the marked control\'s display', cl >= D2.x && cl < D2.x + D2.w, String(cl));
check('the card never over the marker', !(cl < 2990 + 28 && cl + 520 > 2900 - 28 && ct < 68 + 28 && ct + 200 > 40 - 28), `${cl},${ct}`);
check('steps numbered, as the agent\'s words', tx2.includes('1. Open Backups') && tx2.includes('2. Pick yesterday') && tx2.includes('3. Press the marked Restore'), JSON.stringify(tx2));
check('the marked button asked for as the agent\'s own request', tx2.includes('hands.turn.markedBy') && !tx2.includes('hands.turn.marked'));
const all = [];
const walkAll = (n, d) => { if (!n || d > 400) return; all.push(n); for (let c = n.first; c; c = c.next) walkAll(c, d + 1); };
for (const r of rt.hostRoots()) walkAll(r.node, 0);
const ring = all.find((n) => n.style && n.style.pointerEvents === 'none' && n.style.position === 'absolute' && n.props && n.props.handsDeny &&
  n.style.left <= 2900 && n.style.left + n.style.width >= 2990 && n.style.top <= 40);
check('the marker: a ring around the control, taking no clicks', !!ring);
check('the picture: lord-server\'s, as an image', all.some((n) => n.type === 'image' && n.props && n.props.pixels && n.props.pixels.width === 100));
check('no lend button when not asked', !tx2.includes('hands.turn.grant'));
check('the ring on the control, not on Done yet', !doneRing(), '');
// (0.8.9.6.3) the person's own press landed on the marker (lord-server's turn.pressed): the ring there flashes and goes,
// the same pulsing ring marks Done, the card says so; the turn stays the person's until they press Done
st.turn = { ...st.turn, pressed: true };
sdk.handsStatus.set({ ...st });
await flush();
await new Promise((res) => setTimeout(res, 800));
await flush();
a = agentLayer();
tx2 = texts(a.nodes);
check('pressed: the card says it was pressed, Done to go on', tx2.includes('hands.turn.pressed') && !tx2.includes('hands.turn.markedBy'), JSON.stringify(tx2));
const all2 = [];
for (const r of rt.hostRoots()) { const w = (n, d) => { if (!n || d > 400) return; all2.push(n); for (let c = n.first; c; c = c.next) w(c, d + 1); }; w(r.node, 0); }
check('pressed: no ring left on the control', !all2.some((n) => n.style && n.style.pointerEvents === 'none' && n.style.position === 'absolute' &&
  n.style.left <= 2900 && n.style.left + n.style.width >= 2990 && n.style.top <= 40 && n.style.top >= -40));
check('pressed: the pulsing ring on Done', !!doneRing());
check('pressed: the turn is still the person\'s (only Done ends it)', tx2.includes('hands.turn.title') && resumed === 1, String(resumed));
st.turn = { ...st.turn, pressed: false };
function doneRing() {
  const b = button(agentLayer().nodes, 'hands.turn.done');
  if (!b) return null;
  for (let c = b.n.first; c; c = c.next) if (c.style && c.style.position === 'absolute' && c.style.pointerEvents === 'none' && c.style.left < 0) return c;
  return null;
}
// lending
st.turn = { ...st.turn, message: 'Open Settings, Network\nPress Let Claude prepare this window', lend: true, lendFront: true, mark: null, picture: 0 };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
tx2 = texts(a.nodes);
check('lend: the button, and what it means', tx2.includes('hands.turn.grant') && tx2.includes('hands.turn.grantNoteFront'), JSON.stringify(tx2));
const gb = button(a.nodes, 'hands.turn.grant');
if (gb) gb.n.props.onClick({});
await flush();
check('lend: the person\'s tap calls lord.hands.grant', granted === 1 && grantArgs[0] === undefined, String(granted));
// (ws185 QA) no window named: the card never names the window in front now (the agent's own terminal), only says to
// bring one to the front
check('lend, no window named: the window in front is not named', tx2.includes('hands.turn.grantNoteFront') && !tx2.includes('hands.turn.grantNote'), JSON.stringify(tx2));
// (0.8.9.6.3) app: LordOS opens the person-only app at the person's press and lends that window (grant with its id)
st.turn = { ...st.turn, message: 'Prepare the backup', lend: true, lendFront: false, app: 'backup' };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
tx2 = texts(a.nodes);
check('app: the card says LordOS opens it, its button opens and lends it', tx2.includes('hands.turn.openAppNote') && tx2.includes('hands.turn.openApp') && !tx2.includes('hands.turn.grant'), JSON.stringify(tx2));
const opened = [];
const wmOpen = sdk.wm.open;
sdk.wm.open = (id, o) => { opened.push(id); return 'backup#7'; };
const ob = button(a.nodes, 'hands.turn.openApp');
if (ob) ob.n.props.onClick({});
await new Promise((res) => setTimeout(res, 150));
await flush();
sdk.wm.open = wmOpen;
check('app: the person\'s press opens it and lends exactly that window', opened[0] === 'backup' && grantArgs[grantArgs.length - 1] === 'backup#7', `${JSON.stringify(opened)} ${JSON.stringify(grantArgs)}`);
st.turn = { ...st.turn, app: '' };
check('lend: every node of the card is handsDeny', a.nodes.every((x) => x.deny));
// the lent window in the pill
st.turn = null;
st.grant = { id: 1, left: 840, bus: ':1.5', name: 'Claude Code', window: 'settings' };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
tx2 = texts(a.nodes);
check('the pill says the lent window and its time', tx2.some((x) => x.startsWith('hands.grant.preparing')) && tx2.some((x) => x.includes('hands.grant.left')), JSON.stringify(tx2));
const rv = button(a.nodes, 'hands.grant.revoke'), rn = button(a.nodes, 'hands.grant.renew');
if (rv) rv.n.props.onClick({});
if (rn) rn.n.props.onClick({});
check('Take back and +15 min are the person\'s buttons', revoked === 1 && renewed === 1, `${revoked} ${renewed}`);
// (0.8.9.6.3) the pill's eye: the person hides the agent's idle cursor; crossed out while hidden, not pressable then
st.grant = null;
st.cursor = 'shown';
sdk.handsStatus.set({ ...st });
await flush();
const eyeOf = () => agentLayer().nodes.find((x) => x.n.props && /^hands\.banner\.(hideCursor|cursorHidden)/.test(String(x.n.props.accessibilityLabel || '')));
let eye = eyeOf();
check('eye: in the pill while a cursor shows', !!eye && eye.deny && eye.n.props.accessibilityLabel === 'hands.banner.hideCursor', eye ? eye.n.props.accessibilityLabel : 'none');
if (eye && eye.n.props.onClick) eye.n.props.onClick({});
check('eye: the person\'s press calls lord.hands.hideCursor', hidCursor === 1, String(hidCursor));
st.cursor = 'hidden';
sdk.handsStatus.set({ ...st });
await flush();
eye = eyeOf();
check('eye: crossed out while hidden', !!eye && eye.n.props.accessibilityLabel === 'hands.banner.cursorHidden' && !eye.n.props.onClick);
st.cursor = 'none';
sdk.handsStatus.set({ ...st });
await flush();
check('eye: none while there is no cursor', !eyeOf());
// where the card goes: pure
const { cardPlace, turnSteps } = await import('../../sdk/hands.jsx');
const at = new Map([[2, { x: 2500, y: 600 }]]);
const p1 = cardPlace([D, D2], { mark: { x: 2900, y: 40, w: 90, h: 28 }, h: 220, at });
check('a card the person dragged stays where they put it', p1.x === 2500 && p1.y === 600, JSON.stringify(p1));
const p2 = cardPlace([D, D2], { mark: null, win: { x: 100, y: 100, w: 400, h: 300 }, h: 220, at: new Map() });
check('no marker: the window\'s display, top middle, below the pill', p2.display.id === 1 && p2.y === 48, JSON.stringify(p2));
// (0.8.9.6.3) dragged to any display: three side by side (5760 × 1080), the card goes with the drag and stays on it
const { cardDragTo, displayAt } = await import('../../sdk/hands.jsx');
const T1 = { id: 11, x: 0, y: 0, w: 1920, h: 1080, main: true }, T2 = { id: 12, x: 1920, y: 0, w: 1920, h: 1080 }, T3 = { id: 13, x: 3840, y: 0, w: 1920, h: 1080 };
const drag = new Map();
check('drag: onto the third display', cardDragTo([T1, T2, T3], drag, 4300, 300, 520).id === 13);
const p4 = cardPlace([T1, T2, T3], { mark: { x: 200, y: 400, w: 90, h: 28 }, h: 220, at: drag });
check('drag: the card is placed on the display it was dragged to, not the marker\'s', p4.display.id === 13 && p4.x === 4300 && p4.y === 300, JSON.stringify(p4));
cardDragTo([T1, T2, T3], drag, 5600, 1000, 520);
const p5 = cardPlace([T1, T2, T3], { mark: null, h: 220, at: drag });
check('drag: kept on that display, clamped inside it', p5.display.id === 13 && p5.x + p5.w <= 5760 && p5.y + 220 <= 1080, JSON.stringify(p5));
check('drag: a point in no display goes to the nearest', displayAt([T1, { id: 14, x: 1920, y: 0, w: 1280, h: 720 }], 2500, 900).id === 14);
drag.delete('cur');
const p6 = cardPlace([T1, T2, T3], { mark: { x: 200, y: 400, w: 90, h: 28 }, h: 220, at: drag });
check('drag: a new turn starts on the marker\'s display again', p6.display.id === 11, JSON.stringify(p6));
const p3 = cardPlace([D, D2], { mark: { x: 900, y: 10, w: 100, h: 30 }, h: 220, at: new Map() });
check('a marker at the top middle: the card moves off it', p3.y > 100, JSON.stringify(p3));
check('steps: at most 6, cut, agent\'s own numbers dropped', JSON.stringify(turnSteps('1. a\n2) b\n\nc\nd\ne\nf\ng')) === JSON.stringify(['a', 'b', 'c', 'd', 'e', 'f']));

process.exit(0);
