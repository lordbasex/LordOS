// almapanel.jsx — Alma's panel on the desktop, "act on this computer" (docs/HANDS.md "Alma as a client"; approved by
// the maintainer on 2026-12-03). Drawn by LordOS in the agent layer (105: the system band, above every layer a theme
// draws in, so nothing of a theme covers it), `handsDeny: 'never'`: no agent, Alma included, reads, clicks or sees it.
// Opened from Settings → Artificial intelligence → Hands while "Let Alma use this computer" is on.
//
// The person types an order. Each step shows as it happens; a look runs by itself; a click, a text, a value or an app
// waits on a card that says what lord-server itself would act on (status().alma.card: the window, the control by its
// name, the text whole) and, apart, Alma's stated reason as its own words. Only the person's press on Approve goes on
// (lord.hands.almaApprove, made in that press); Skip drops it. Stop is Hands' own Stop.
// (2026-12-04) An order that lacks a detail only the person knows ends with Alma's question (end 'asked'): shown as a
// question, the field focused for the answer; what is sent then is the answer ("Reply"), or a new order ("New order").
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, screen, addListener } from '@lordos/runtime';
import { useStore } from './store.js';
import { t, appName } from './i18n.js';
import { getApp } from './windows.js';
import { TextInput } from './components.jsx';
import { handsStatus, HandsPausedBox } from './hands.jsx';
import { pausedNotice } from './handsmodel.js';
import { ALMA_TOOLS, ALMA_ORDER_MAX, cardView, stepLabel } from './almahandsmodel.js';
import { almaHands, startAlmaOrder, answerAlmaCard, stopAlma, closeAlmaPanel, almaHandsModel, almaModelSmall, forgetAlmaQuestion } from './almahands.js';

const W = 400, VIOLET = '#bf5af2', BG = '#241b2e', DIM = 'rgba(255,255,255,0.7)';
let at = null;                          // where the person dragged it (this session)
const cut = (s, n) => (s.length > n ? `${s.slice(0, n - 1)}…` : s);

function Btn({ label, primary, final, onClick, disabled }) {
  return h(View, { onClick: disabled ? undefined : onClick, accessibilityRole: 'button', accessibilityLabel: label, handsFinal: final ? true : undefined,
    style: { paddingHorizontal: 14, height: 28, borderRadius: 14, justifyContent: 'center', opacity: disabled ? 0.5 : 1,
      backgroundColor: primary ? VIOLET : 'rgba(255,255,255,0.12)' } },
  h(Text, { style: { fontSize: 12, fontWeight: 700, color: '#ffffff', whiteSpace: 'nowrap' } }, label));
}
const Line = ({ children, color = '#ffffff', size = 12, bold }) => h(Text, { style: { fontSize: size, fontWeight: bold ? 700 : 400, color, textAlign: 'start', lineHeight: 1.35 } }, children);
// data shown as data: monospace, left to right, in its own box
const Data = ({ children }) => h(View, { style: { borderRadius: 8, paddingVertical: 6, paddingHorizontal: 10, backgroundColor: 'rgba(0,0,0,0.35)' } },
  h(Text, { style: { fontSize: 12, fontFamily: 'monospace', color: '#ffffff', textAlign: 'start', direction: 'ltr', lineHeight: 1.4 } }, children));

const isWrite = (tool) => !!ALMA_TOOLS[tool] && ALMA_TOOLS[tool].risk === 'write';
function stateText(l) {
  if (l.state === 'ok') return t('hands.alma.state.ok');
  if (l.state === 'declined') return t('hands.alma.state.declined');
  if (l.state === 'refused') return t('hands.alma.state.refused', { why: l.kind || 'refused' });
  return t('hands.alma.state.running');
}
// A step's row: what was done and on what, in LordOS's words. The control is named as the tree lord-server gave named
// it (the card's own fields once a card came: sdk/almahands.js), the app by its name in the launcher, a typed text as
// the data it is. Nothing here is the model's wording.
export function stepWhat(l) {
  const p = stepLabel(l);
  const named = p.name ? (p.role ? t('hands.alma.did.named', { name: p.name, role: t(`hands.alma.role.${p.role}`) }) : t('hands.alma.did.name', { name: p.name })) : '';
  if (p.key === 'open_app') { const x = getApp(p.app); return t('hands.alma.did.open_app', { app: cut((x && appName(x)) || p.app, 40) }); }
  if (p.key === 'click') return t('hands.alma.did.click', { what: named });
  if (p.key === 'type') return t('hands.alma.did.type', { text: p.text });
  if (p.key === 'set_value') return t('hands.alma.did.set_value', { text: p.text, what: named });
  if (p.key === 'find') return t('hands.alma.did.find', { text: p.text });
  return isWrite(l.tool) ? t(`hands.alma.card.${l.tool}`) : t(`hands.alma.read.${l.tool}`);
}
function StepRow({ l }) {
  const what = stepWhat(l);
  const color = l.state === 'refused' ? '#ff9f0a' : l.state === 'declined' ? DIM : '#ffffff';
  return h(View, { style: { flexDirection: 'row', gap: 8 } },
    h(Text, { style: { width: 18, fontSize: 12, color: DIM, textAlign: 'end' } }, `${l.n}.`),
    h(Text, { style: { flex: 1, fontSize: 12, color, textAlign: 'start', lineHeight: 1.35 } }, l.state === 'asking' ? what : `${what} · ${stateText(l)}`));
}

// the card: every field but `why` is lord-server's own word about what it would do
function Card({ card }) {
  const control = [card.role, card.name ? `“${cut(card.name, 60)}”` : ''].filter(Boolean).join(' ');
  const win = cut(card.title || card.app || card.win || '—', 60);
  return h(View, { style: { gap: 6, padding: 10, borderRadius: 10, border: `1px solid ${VIOLET}`, backgroundColor: 'rgba(191,90,242,0.12)' } },
    h(Line, { bold: true, color: VIOLET }, t('hands.alma.card.title')),
    h(Line, { bold: true, size: 13 }, t(`hands.alma.card.${card.tool}`)),
    card.tool === 'open_app' ? h(Line, null, t('hands.alma.card.app', { app: cut(card.app || '—', 64) }))
      : card.tool === 'type' ? h(Line, null, t('hands.alma.card.keys', { window: win }))
        : h(Line, null, t('hands.alma.card.window', { window: win })),
    control && card.tool !== 'open_app' && card.tool !== 'type' ? h(Line, null, t('hands.alma.card.control', { control })) : null,
    card.text ? h(Data, null, card.text) : null,
    h(Line, { color: DIM, size: 11 }, t('hands.alma.card.real')),
    card.danger ? h(Line, { color: '#ff9f0a', size: 11 }, t('hands.alma.card.danger')) : null,
    card.why ? h(Line, { color: DIM, size: 11 }, t('hands.alma.card.reason')) : null,
    card.why ? h(Data, null, card.why) : null,
    h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 10, marginTop: 2 } },
      h(Btn, { label: t('hands.alma.card.skip'), onClick: () => answerAlmaCard(false) }),
      h(Btn, { primary: true, final: true, label: t('hands.alma.card.approve'), onClick: () => answerAlmaCard(true) })));
}

// "Settings › AI › Hands" and "Settings › AI › Brain", in the person's language: where a refusal sends them
const settingsPath = (leaf) => { const x = getApp('settings'); return `${x ? appName(x) : 'Settings'} › ${t('settings.section.ai')} › ${leaf}`; };
// Hands' settings are pages of their own (apps/settings/HandsPage.jsx): the switch is in General → Settings, "Let Alma
// use this computer" on Alma's page
const handsWhere = (page) => `${settingsPath(t('hands.name'))} › ${t(page === 'alma' ? 'hands.settings.agentAlma' : 'store.sub.settings')}`;
// lines: the steps of the order (for the list of what was done)
function endText(e, lines = []) {
  if (!e) return '';
  // a small model's bare "Done." says nothing and is often untrue (almahandsmodel.js endSay): what really happened
  if (e.end === 'done' && e.say === 'did') return t('hands.alma.end.did', { list: lines.filter((l) => l.state === 'ok' && isWrite(l.tool)).map(stepWhat).join('; ') });
  if (e.end === 'done' && e.say === 'only-opened') { const x = getApp(e.opened); return t('hands.alma.end.onlyOpened', { app: cut((x && appName(x)) || e.opened || '', 40) }); }
  if (e.end === 'done' && e.say === 'none') return t('hands.alma.end.none');
  // Alma's question, in its own words: the order's end (asked), or after a second question in a row, or after acts
  if (e.end === 'asked' || (e.end === 'done' && (e.say === 'missing' || e.say === 'did-ask'))) return e.answer || '';
  if (e.end === 'done') return e.answer || t('hands.alma.state.ok');
  if (e.end === 'stopped') return t('hands.alma.end.stopped');
  if (e.end === 'step-limit') return t('hands.alma.end.limit', { max: e.steps });
  if (e.end === 'refused') return t('hands.alma.end.refused');
  // the loop's own guards (sdk/almahandsmodel.js): why Alma stopped, said plainly
  if (e.end === 'wandering') return t('hands.alma.end.wandering');
  if (e.end === 'repeating') return t('hands.alma.end.repeating');
  // each way an order can fail says what really happened (almahandsmodel.js askEnd); the model is blamed only when it
  // was asked: an answer that is no step (error), or a job that failed or ran out of time (model)
  if (e.end === 'paused') return t('hands.paused.title');
  if (e.end === 'off') return t('hands.alma.end.off', { where: handsWhere('settings') });
  if (e.end === 'alma-off') return t('hands.alma.end.almaOff', { setting: t('hands.settings.almaUse'), where: handsWhere('alma') });
  if (e.end === 'no-model') return t('hands.settings.almaNeedsModel');
  if (e.end === 'no-engine') return t('hands.alma.end.engine', { where: settingsPath(t('settings.aiStore.cap.brain')) });
  if (e.end === 'busy') return t('hands.alma.end.busy');
  if (e.end === 'person-only') return t('hands.alma.end.notYours');
  if (e.end === 'model-error') return t('hands.alma.end.error');
  return t('hands.alma.end.model');
}

export function AlmaPanel() {
  const s = useStore(almaHands);
  const st = useStore(handsStatus);
  const [text, setText] = useState('');
  const [, moved] = useState(0);
  const drag = useRef(null);
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const g = drag.current;
      if (!g) return;
      at = { x: Math.max(0, Math.min(screen.width - W, g.x + e.x - g.px)), y: Math.max(0, Math.min(screen.height - 60, g.y + e.y - g.py)) };
      moved((n) => n + 1);
    });
    const offUp = addListener('pointerup', () => { drag.current = null; });
    return () => { offMove(); offUp(); };
  }, []);
  const alma = st.alma && typeof st.alma === 'object' ? st.alma : null;
  if (!s.open || !alma || !alma.use) return null;
  const m = screen.displays.find((d) => d.main) || screen.displays[0] || { x: 0, y: 0, w: screen.width, h: screen.height };
  const place = at || { x: m.x + m.w - W - 24, y: m.y + 64 };
  // paused (the person's Stop, the panic key): the notice with Resume, no order taken, what was typed kept; off: said
  const paused = pausedNotice(st) || st.hold === true;
  const held = paused || !st.on;
  const send = () => { if (held) return; if (startAlmaOrder(text)) setText(''); };
  const lines = [...s.lines].sort((a, b) => a.n - b.n).slice(-6);
  // the card is drawn from lord-server's own status, field by field: the loop's copy only says that one is being asked
  const live = s.card ? cardView(alma.card) : null;
  const card = live && live.id === s.card.id ? live : null;
  // the order ended with Alma's question and the next thing sent is the answer to it
  const reply = !s.running && s.reply && !!s.end && s.end.end === 'asked';
  const asks = !!s.end && (s.end.end === 'asked' || (s.end.end === 'done' && (s.end.say === 'missing' || s.end.say === 'did-ask')));
  const noModel = !s.running && !almaHandsModel();
  // the installed model is below what this mode needs: said before the person watches it fail
  const small = !s.running && !noModel ? almaModelSmall() : null;
  return h(View, {
    handsDeny: 'never', keepTextFocus: true,
    style: { position: 'absolute', left: place.x, top: place.y, width: W, paddingVertical: 12, paddingHorizontal: 14, gap: 8, borderRadius: 14,
      backgroundColor: BG, border: `2px solid ${VIOLET}`, boxShadow: '0 10px 30px rgba(0,0,0,0.5)' },
  },
  h(View, { onMouseDown: (e) => { drag.current = { x: place.x, y: place.y, px: e.x, py: e.y }; }, style: { flexDirection: 'row', alignItems: 'center', gap: 8, cursor: 'move' } },
    h(View, { style: { width: 10, height: 10, borderRadius: 5, backgroundColor: VIOLET } }),
    h(Text, { style: { flex: 1, fontSize: 14, fontWeight: 700, color: '#ffffff', textAlign: 'start' } }, t('hands.alma.title')),
    s.running ? h(Text, { style: { fontSize: 11, color: DIM, whiteSpace: 'nowrap' } }, t('hands.alma.steps', { n: Math.min(alma.steps || 0, alma.max || s.max), max: Math.min(alma.max || s.max, s.max) })) : null,
    h(View, { onClick: closeAlmaPanel, accessibilityRole: 'button', accessibilityLabel: t('shell.dialog.cancel'),
      style: { width: 24, height: 24, borderRadius: 12, alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(255,255,255,0.12)' } },
    h(Text, { style: { fontSize: 13, color: '#ffffff' } }, '×'))),
  paused ? h(HandsPausedBox, { style: { padding: 10, borderRadius: 10, border: '1px solid #ffb020', backgroundColor: 'rgba(255,176,32,0.12)' } })
    : held ? h(Line, { color: '#ff9f0a' }, t('hands.alma.end.off', { where: handsWhere('settings') })) : null,
  alma.level === 'readonly' ? h(Line, { color: DIM, size: 11 }, t('hands.alma.readonly')) : null,
  s.order ? h(View, { style: { gap: 3 } }, h(Line, { color: DIM, size: 11 }, t('hands.alma.you')), h(Data, null, cut(s.order, 400))) : null,
  lines.length ? h(View, { style: { gap: 3 } }, ...lines.map((l) => h(StepRow, { key: l.n, l }))) : null,
  card ? h(Card, { card }) : null,
  s.thinking ? h(Line, { color: DIM }, t('hands.alma.thinking')) : null,
  s.end && !((s.end.end === 'paused' && paused) || (s.end.end === 'off' && held && !paused)) ? h(View, { style: { gap: 3 } },
    // Alma's proposals were dropped and nothing ran: said before its last words, which a small model fills with "Done."
    s.end.end === 'done' && !s.end.acts && s.end.dropped ? h(Line, { color: '#ff9f0a' }, t('hands.alma.end.nothing')) : null,
    s.end.end === 'done' && s.end.answer && !s.end.say ? h(Line, { color: DIM, size: 11 }, t('hands.alma.end.answer')) : null,
    // a second question in a row: said as what is still missing; a question after acts: what was done, then the question
    s.end.end === 'done' && s.end.say === 'missing' ? h(Line, { color: '#ff9f0a' }, t('hands.alma.end.missing')) : null,
    s.end.end === 'done' && s.end.say === 'did-ask' ? h(Line, null, endText({ ...s.end, say: 'did' }, lines)) : null,
    asks ? h(Line, { color: VIOLET, size: 11, bold: true }, t('hands.alma.end.asks')) : null,
    h(Line, { color: asks || (s.end.end === 'done' && s.end.say !== 'only-opened' && s.end.say !== 'none') ? '#ffffff' : '#ff9f0a', size: asks ? 13 : 12, bold: asks }, cut(endText(s.end, lines), 1000))) : null,
  s.running ? h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end' } }, h(Btn, { label: t('hands.banner.stop'), onClick: stopAlma }))
    : h(View, { style: { gap: 6 } },
      !s.order ? h(Line, { color: DIM, size: 11 }, t('hands.alma.intro')) : null,
      noModel && !(s.end && s.end.end === 'no-model') ? h(Line, { color: '#ff9f0a', size: 11 }, t('hands.settings.almaNeedsModel')) : null,
      small ? h(Line, { color: '#ff9f0a', size: 11 }, t('hands.alma.smallModel', { model: small.model })) : null,
      // the model measured for longer orders, by its catalog name: to install, or only to choose when it is there
      small && small.better ? h(Line, { color: '#ff9f0a', size: 11 }, t(small.have ? 'hands.alma.smallModelUse' : 'hands.alma.smallModelInstall', { model: small.better })) : null,
      h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8 } },
        h(View, { style: { flex: 1 } },
          h(TextInput, { value: text, onChange: (v) => setText(String(v).slice(0, ALMA_ORDER_MAX)), placeholder: t(reply ? 'hands.alma.answer' : 'hands.alma.placeholder'), onSubmit: send,
            autoFocus: (!s.order || reply) && !held, spellCheck: false, writing: false })),
        // (after a question: what is sent is the answer; "New order" drops the question and takes a fresh order)
        reply ? h(Btn, { label: t('hands.alma.new'), onClick: forgetAlmaQuestion }) : null,
        h(Btn, { primary: true, label: t(reply ? 'hands.alma.reply' : s.order ? 'hands.alma.new' : 'hands.alma.send'), onClick: send, disabled: held || noModel || !text.trim() }))));
}
