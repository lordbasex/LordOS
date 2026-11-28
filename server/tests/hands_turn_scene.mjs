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
let granted = 0, revoked = 0, renewed = 0;
lord.hands = {
  serve() {}, answer() {}, motion() {}, cursor: () => true, injecting: () => false, status: () => st,
  stop: () => { stopped++; },
  resume: () => { resumed++; st.turn = null; return true; },
  grant: () => { granted++; return 0; }, revoke: () => { revoked++; }, renew: () => { renewed++; return true; },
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
// lending
st.turn = { ...st.turn, message: 'Open Settings, Network\nPress Let Claude prepare this window', lend: true, lendFront: true, mark: null, picture: 0 };
sdk.handsStatus.set({ ...st });
await flush();
a = agentLayer();
tx2 = texts(a.nodes);
check('lend: the button, and what it means', tx2.includes('hands.turn.grant') && tx2.includes('hands.turn.grantNote'), JSON.stringify(tx2));
const gb = button(a.nodes, 'hands.turn.grant');
if (gb) gb.n.props.onClick({});
await flush();
check('lend: the person\'s tap calls lord.hands.grant', granted === 1, String(granted));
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
// where the card goes: pure
const { cardPlace, turnSteps } = await import('../../sdk/hands.jsx');
const at = new Map([[2, { x: 2500, y: 600 }]]);
const p1 = cardPlace([D, D2], { mark: { x: 2900, y: 40, w: 90, h: 28 }, h: 220, at });
check('a card the person dragged stays where they put it', p1.x === 2500 && p1.y === 600, JSON.stringify(p1));
const p2 = cardPlace([D, D2], { mark: null, win: { x: 100, y: 100, w: 400, h: 300 }, h: 220, at: new Map() });
check('no marker: the window\'s display, top middle', p2.display.id === 1 && p2.y === 6, JSON.stringify(p2));
const p3 = cardPlace([D, D2], { mark: { x: 900, y: 10, w: 100, h: 30 }, h: 220, at: new Map() });
check('a marker at the top middle: the card moves off it', p3.y > 100, JSON.stringify(p3));
check('steps: at most 6, cut, agent\'s own numbers dropped', JSON.stringify(turnSteps('1. a\n2) b\n\nc\nd\ne\nf\ng')) === JSON.stringify(['a', 'b', 'c', 'd', 'e', 'f']));

process.exit(0);
