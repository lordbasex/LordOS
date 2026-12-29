// webpwprompt.jsx — LordOS's own questions for the browsers' connector of Passwords (docs/PASSWORDS-BROWSER.md "The
// prompts"; server/src/webpw/webpw.c): the six digits that allow a browser, once; which login a page gets, the first time on
// each site; what to do with a password typed in a page. Drawn by the shell over every window, so no page and no extension can
// draw, read or answer them.
//
// lord-server holds the question (lord.webpw.sheet()) and takes the answer only from a real press on this computer: never an
// AI agent's (handsDeny, and refused there too), a timer's or a remote viewer's. Nothing here is a password: the vault gives
// titles, user names and addresses, and a new password is only ever dots. Protected: not in captures, recordings or the
// remote desktop.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, mainBox, addListener } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { useLocale, direction } from './i18n.js';
import { useTheme, ThemeContext, DEFAULT_TOKENS, shellTokens } from './theme.js';
import { Button, ScrollView } from './components.jsx';
import { LordOSLogo } from './logo.js';
import { launchApp } from './apps.js';
import { wm, windows } from './windows.js';
import { isolatedAppOf, appOfWindow } from './handsmodel.js';
import { oneLine, extraOf, loginRows, catRows, vaultFaces } from './webpwmodel.js';
import { Tile, iconKind } from './vaultglyphs.jsx';

const sheet = createStore(null);         // lord-server's question
const blamed = createStore(null);        // { browser, n }: nothing was given, because an agent used the mouse or the keyboard
const opening = createStore(null);       // { browser, host }: a browser asked to open Passwords, and it is locked

const api = () => (typeof lord !== 'undefined' && lord.webpw && typeof lord.webpw.sheet === 'function' ? lord.webpw : null);
const refresh = () => { let q = null; try { q = api()?.sheet() || null; } catch (e) { q = null; } sheet.set(q); };

let timer = null, blamedTimer = null, asks = 0;
const closeBlamed = () => { clearTimeout(blamedTimer); blamedTimer = null; blamed.set(null); };
const closeOpening = () => { clearTimeout(timer); timer = null; opening.set(null); };

if (typeof globalThis !== 'undefined') {
  globalThis.__lordWebpw = (m) => {
    if (!m || typeof m !== 'object') return;
    if (m.ev === 'sheet') { refresh(); return; }
    if (m.ev === 'agent') {
      blamed.set({ browser: oneLine(m.browser), n: (blamed.get()?.n || 0) + 1 });
      clearTimeout(blamedTimer);
      blamedTimer = setTimeout(closeBlamed, 12000);
      return;
    }
    if (m.ev === 'opened') { opened(); return; }
    if (m.ev !== 'open') return;
    // Passwords' own window, where the vault is opened with the password or the security key: the browser has no part in it
    const from = wm.focused();
    // …at the vault that browser uses, by the number lord-server gives it. The browser says nothing about vaults
    // (here: the person was already in Passwords, maybe about to type: then it is only said there which vault is asked for)
    const at = windows.get().find((w) => w.id === from), here = (isolatedAppOf(at) || appOfWindow(at)) === 'passwords';
    if (m.browser && Number.isInteger(m.vault)) wm.open('passwords', { args: { asked: { no: m.vault, browser: oneLine(m.browser), here, nonce: `${Date.now()}-${++asks}` } } });
    else launchApp('passwords');
    if (!m.browser) return;
    opening.set({ from, browser: oneLine(m.browser), host: oneLine(String(m.origin || '').replace(/^https:\/\//, '')), vaults: m.vaults });
    clearTimeout(timer);
    timer = setTimeout(closeOpening, 170000);
  };
}

// that vault is open: the window it was asked from comes back, unless the person went on to another
function opened() {
  const o = opening.get(), now = windows.get().find((w) => w.id === wm.focused());
  closeOpening();
  if (o?.from != null && (isolatedAppOf(now) || appOfWindow(now)) === 'passwords' && windows.get().some((w) => w.id === o.from)) wm.focus(o.from);
}

const answer = (q, what, more) => { let ok = false; try { ok = api().answer(q.n, what, more || {}); } catch (e) { ok = false; } if (!ok) refresh(); return ok; };

// ---- the pieces ----

function Header({ browser }) {
  const th = useTheme();
  const { t } = useLocale();
  const violet = th.mode === 'dark' ? '#c4b5fd' : '#5b2bb5';
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 16, minHeight: 40, paddingVertical: 8, backgroundColor: th.mode === 'dark' ? 'rgba(139,92,246,0.18)' : 'rgba(124,58,237,0.09)' } },
    h(LordOSLogo, { size: 20 }),
    h(Text, { style: { fontSize: 12, fontWeight: 600, color: violet } }, t('passwords.web.window')),
    h(View, { style: { flex: 1 } }),
    h(Text, { style: { fontSize: 12, fontWeight: 500, color: violet, textAlign: 'end', flexShrink: 1 } }, t('passwords.web.shownBy', { browser })));
}

const boxStyle = (th, width) => ({ width, maxWidth: '94%', maxHeight: '90%', borderRadius: 14, overflow: 'hidden', backgroundColor: th.windowBg, border: `1px solid ${th.separator}`, boxShadow: '0 20px 60px rgba(0,0,0,0.5)' });

// over everything, and nothing under it is pressed. Escape is a no; no key is a yes
// (escape: something open in the question takes that key first: true when it did)
function Modal({ q, browser, escape, children }) {
  const th = useTheme();
  const esc = useRef(null);
  esc.current = escape;
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape' && !esc.current?.()) answer(q, 'cancel'); }), [q.n]);
  return h(View, { handsDeny: 'never', style: { position: 'absolute', ...mainBox(), alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(0,0,0,0.35)', zIndex: 100000 } },
    h(View, { protected: true, style: boxStyle(th, 480) }, h(Header, { browser }), h(View, { style: { padding: 20, gap: 12 } }, children)));
}

// beside the browser, which keeps the keyboard: what is on it is typed there
function Beside({ browser, children }) {
  const th = useTheme();
  const box = mainBox();
  return h(View, { handsDeny: 'never', style: { position: 'absolute', ...box, alignItems: 'flex-end', justifyContent: 'flex-start', padding: 56, pointerEvents: 'box-none', zIndex: 100000 } },
    h(View, { protected: true, style: boxStyle(th, 420) }, h(Header, { browser }), h(View, { style: { padding: 20, gap: 12 } }, children)));
}

function Title({ children, sub }) {
  const th = useTheme();
  return h(View, { style: { gap: 4 } },
    h(Text, { style: { fontSize: 17, fontWeight: 700, color: th.text, textAlign: 'start', lineHeight: 23 } }, children),
    sub ? h(Text, { style: { fontSize: 13, color: th.textDim, textAlign: 'start', lineHeight: 18 } }, sub) : null);
}
const Note = ({ children }) => { const th = useTheme(); return h(Text, { style: { fontSize: 12, color: th.textDim, textAlign: 'start', lineHeight: 17 } }, children); };
const Row = ({ children }) => h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'flex-end', gap: 8, marginTop: 4 } }, children);
const Btn = (p) => h(Button, { handsDeny: 'never', ...p });

function Face({ name }) {
  return h(View, { style: { width: 34, height: 34, borderRadius: 8, alignItems: 'center', justifyContent: 'center', backgroundColor: '#2f6f5b' } },
    h(Text, { style: { fontSize: 15, fontWeight: 700, color: '#fff' } }, ([...String(name || '?')][0] || '?').toUpperCase()));
}

const useVaults = (q) => { const { t } = useLocale(); return vaultFaces(q, t('passwords.vaults.first')); };
const useCats = (q) => { const { t } = useLocale(); return catRows(q.cats, (id) => t(`passwords.cat.${id}`)); };
const CatName = ({ c, bold }) => { const th = useTheme(); return h(Text, { style: { flex: 1, minWidth: 0, fontSize: 13, fontWeight: bold ? 600 : 400, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', textOverflow: 'ellipsis' } }, c.name); };

// The category a new account goes to: "Internet" unless the person opens the list, which is inside the question (LordOS's own
// window, protected). One Tab stop: ↓ ↑ Home End go through it, Enter and Space choose, Escape closes it. Nothing here saves
const CAT_ROW = 32;
function CatPick({ cats, value, onValue, open, onOpen }) {
  const th = useTheme();
  const { t } = useLocale();
  const at = Math.max(0, cats.findIndex((c) => c.id === value));
  const [lit, setLit] = useState(at);
  const scroll = useRef(null), high = CAT_ROW * (Math.max(2, Math.min(6, Math.floor((mainBox().height - 460) / CAT_ROW))) + 0.5);     // half of one more: the list goes on
  const see = (i) => { const sc = scroll.current, y = sc?.offset(); if (sc) sc.scrollTo(i * CAT_ROW < y ? i * CAT_ROW : Math.max(y, (i + 1) * CAT_ROW - high)); };
  useEffect(() => { if (open) { setLit(at); scroll.current?.scrollTo(Math.max(0, at * CAT_ROW - (high - CAT_ROW) / 2)); } }, [open]);
  const pick = (i) => { onOpen(false); if (cats[i]) onValue(cats[i].id); };
  const keys = (e) => {
    const n = cats.length - 1, to = { ArrowDown: open ? lit + 1 : at, ArrowUp: open ? lit - 1 : at, Home: open ? 0 : null, End: open ? n : null }[e.key];
    if (to != null) { const i = Math.max(0, Math.min(n, to)); if (!open) onOpen(true); setLit(i); see(i); return true; }
    if (open && (e.key === 'Enter' || e.key === ' ')) { pick(lit); return true; }
    if (open && e.key === 'Escape') { onOpen(false); return true; }
    return false;
  };
  const cur = cats[at];
  return h(View, { style: { gap: 6 } }, h(Note, null, t('passwords.edit.category')),
    h(View, { style: { borderRadius: 10, backgroundColor: th.control, overflow: 'hidden' } },
      h(View, { onClick: () => onOpen(!open), handsDeny: 'never', focusable: true, focusOnPress: true, onKeyDown: keys, onBlur: () => onOpen(false), accessibilityRole: 'button', accessibilityLabel: `${t('passwords.edit.category')}: ${cur.name}`, accessibilityState: { expanded: open },
        style: { flexDirection: 'row', alignItems: 'center', gap: 10, height: 40, paddingHorizontal: 10 } },
      h(Tile, { kind: iconKind(cur.icon), color: cur.color, size: 22 }), h(CatName, { c: cur, bold: true }), h(Text, { style: { fontSize: 10, color: th.textDim } }, open ? '▲' : '▼')),
      open ? h(ScrollView, { scrollRef: scroll, focusable: false, gutter: true, style: { height: high, borderTopWidth: 1, borderTopColor: th.separator } }, h(View, { accessibilityRole: 'radiogroup' }, cats.map((c, i) => h(View, { key: c.id, onClick: () => pick(i), onMouseEnter: () => setLit(i), handsDeny: 'never', accessibilityRole: 'radio', accessibilityState: { checked: i === at },
        style: { flexDirection: 'row', alignItems: 'center', gap: 10, height: CAT_ROW, paddingInlineStart: 12 + c.depth * 16, paddingInlineEnd: 12, backgroundColor: i === lit ? th.hover : 'transparent' } },
      h(Tile, { kind: iconKind(c.icon), color: c.color, size: 18 }), h(CatName, { c }), i === at ? h(Text, { style: { fontSize: 13, fontWeight: 700, color: th.accent } }, '✓') : null)))) : null));
}

// a login as the person knows it. onClick: one of several. cat: the category it is in, when the question says it
// go: it leads to another question instead of being chosen here
function Login({ l, on, go, onClick, cat }) {
  const th = useTheme();
  const { t } = useLocale();
  return h(View, { onClick, handsDeny: 'never', accessibilityRole: go ? 'button' : onClick ? 'radio' : undefined, accessibilityState: onClick && !go ? { checked: !!on } : undefined, focusable: !!onClick,
    style: { flexDirection: 'row', alignItems: 'center', gap: 12, padding: 10, borderRadius: 10, backgroundColor: th.control, border: `2px solid ${on ? th.accent : 'transparent'}` } },
  onClick && !go ? h(View, { style: { width: 16, height: 16, borderRadius: 8, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? th.accent : 'transparent', border: `1px solid ${on ? th.accent : th.textDim}` } },
    on ? h(View, { style: { width: 6, height: 6, borderRadius: 3, backgroundColor: '#fff' } }) : null) : null,
  h(Face, { name: l.user || l.title }),
  h(View, { style: { flex: 1, minWidth: 0, gap: 1 } },
    h(Text, { style: { fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', textOverflow: 'ellipsis' } }, l.user || t('passwords.web.noUser')),
    h(Text, { style: { fontSize: 12, color: th.textDim, textAlign: 'start', whiteSpace: 'nowrap', textOverflow: 'ellipsis' } }, l.other && !l.title.includes(l.host) ? `${l.title} · ${l.host}` : l.title)),
  cat ? h(View, { accessibilityLabel: `${t('passwords.edit.category')}: ${cat.name}`, style: { flexDirection: 'row', alignItems: 'center', gap: 6, maxWidth: 150 } }, h(Tile, { kind: iconKind(cat.icon), color: cat.color, size: 16 }),
    h(Text, { style: { flexShrink: 1, fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis' } }, cat.name)) : null,
  go ? h(Text, { style: { fontSize: 16, color: th.textDim } }, direction() === 'rtl' ? '‹' : '›') : null);
}

// two addresses, one under the other. extra: the end of the first that makes it another site
function Addresses({ rows }) {
  const th = useTheme();
  return h(View, { style: { borderRadius: 10, backgroundColor: th.control, paddingHorizontal: 14, paddingVertical: 4 } },
    rows.map(([label, host, extra], i) => h(View, { key: label, style: { paddingVertical: 9, gap: 2, borderTopWidth: i ? 1 : 0, borderTopColor: th.separator } },
      h(Text, { style: { fontSize: 12, color: th.textDim, textAlign: 'start' } }, label),
      h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', direction: 'ltr' } },
        h(Text, { style: { fontSize: 14, fontWeight: 600, color: th.text } }, extra ? host.slice(0, -extra.length) : host),
        extra ? h(Text, { style: { fontSize: 14, fontWeight: 700, color: '#ff453a' } }, extra) : null))));
}

// ---- the questions ----

// linking, when the list has more than one vault: which one this browser uses, for good. One that is locked can be chosen: it is opened
// in Passwords' own window before the code is shown. The one that is open, or the last one used, is marked to begin with
function Choose({ q }) {
  const th = useTheme();
  const { t } = useLocale();
  const browser = oneLine(q.browser), name = oneLine(q.name), vaults = useVaults(q);
  const all = Array.isArray(q.vaults) ? q.vaults : [], open = (v) => !!all.find((x) => x.no === v.no)?.open;
  const [no, setNo] = useState(vaults.some((v) => v.no === q.last) ? q.last : vaults[0]?.no);
  const cur = vaults.find((v) => v.no === no);
  return h(Modal, { q, browser },
    h(Title, { sub: t('passwords.web.choose.body') }, t('passwords.web.choose.title', { browser })),
    h(ScrollView, { style: { maxHeight: 300 } }, h(View, { style: { gap: 8 } }, vaults.map((v) => h(View, { key: v.no, onClick: () => setNo(v.no), handsDeny: 'never', focusable: true, accessibilityRole: 'radio', accessibilityState: { checked: v.no === no },
      style: { flexDirection: 'row', alignItems: 'center', gap: 12, padding: 10, borderRadius: 10, backgroundColor: th.control, border: `2px solid ${v.no === no ? th.accent : 'transparent'}` } },
    h(View, { style: { width: 16, height: 16, borderRadius: 8, alignItems: 'center', justifyContent: 'center', backgroundColor: v.no === no ? th.accent : 'transparent', border: `1px solid ${v.no === no ? th.accent : th.textDim}` } },
      v.no === no ? h(View, { style: { width: 6, height: 6, borderRadius: 3, backgroundColor: '#fff' } }) : null),
    h(View, { style: { width: 34, height: 34, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: v.color || '#0a84ff' } }, h(Text, { style: { fontSize: 15, fontWeight: 700, color: '#fff' } }, [...v.name][0].toUpperCase())),
    h(Text, { style: { flex: 1, minWidth: 0, fontSize: 14, fontWeight: 600, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', textOverflow: 'ellipsis' } }, v.name),
    h(Text, { style: { fontSize: 12, fontWeight: 500, color: open(v) ? (th.mode === 'dark' ? '#32d74b' : '#1f8a3a') : th.textDim } }, t(`passwords.vaults.state.${open(v) ? 'open' : 'locked'}`)))))),
    cur && !open(cur) ? h(Note, null, t('passwords.web.choose.locked')) : null,
    h(View, { style: { borderRadius: 10, padding: 12, backgroundColor: th.mode === 'dark' ? 'rgba(255,159,10,0.14)' : 'rgba(255,149,0,0.12)' } },
      h(Text, { style: { fontSize: 13, fontWeight: 500, color: th.text, textAlign: 'start', lineHeight: 18 } }, t('passwords.web.choose.fixed', { browser }))),
    name && name !== browser ? h(Note, null, t('passwords.web.choose.name', { name })) : null,
    h(Row, null, h(Btn, { label: t('passwords.cancel'), onClick: () => answer(q, 'cancel') }), h(Btn, { primary: true, label: t('passwords.web.choose.go'), onClick: () => answer(q, 'vault', { no }) })));
}

function Pair({ q }) {
  const th = useTheme();
  const { t } = useLocale();
  const browser = oneLine(q.browser);
  const [left, setLeft] = useState(q.seconds || 120);
  useEffect(() => { const end = Date.now() + (q.seconds || 120) * 1000; const id = setInterval(() => setLeft(Math.max(0, Math.ceil((end - Date.now()) / 1000))), 500); return () => clearInterval(id); }, [q.n]);
  const at = useVaults(q)[0];
  const digit = (d, i) => h(View, { key: i, style: { width: 38, height: 46, borderRadius: 8, marginInlineStart: i === 3 ? 10 : 0, alignItems: 'center', justifyContent: 'center', backgroundColor: th.windowBg, border: `1px solid ${th.separator}` } },
    h(Text, { style: { fontSize: 24, fontWeight: 700, color: th.text } }, d));
  return h(Beside, { browser },
    h(Title, { sub: t('passwords.web.pair.body', { browser }) }, t('passwords.web.pair.title', { browser })),
    h(View, { style: { direction: 'ltr', flexDirection: 'row', justifyContent: 'center', gap: 6, padding: 14, borderRadius: 10, backgroundColor: th.control } }, [...String(q.code)].map(digit)),
    h(Note, null, t('passwords.web.pair.can')),
    h(Note, null, t('passwords.web.pair.cannot')),
    at ? h(Note, null, t('passwords.web.pair.vault', { vault: at.name })) : null,
    q.name && q.name !== q.browser ? h(Note, null, t('passwords.web.pair.name', { name: oneLine(q.name) })) : null,
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8 } },
      h(View, { style: { flex: 1 } }, h(Note, null, t('passwords.web.pair.left', { time: `${Math.floor(left / 60)}:${String(left % 60).padStart(2, '0')}` }))),
      h(Btn, { label: t('passwords.cancel'), onClick: () => answer(q, 'cancel') })));
}

function Pick({ q }) {
  const { t } = useLocale();
  const browser = oneLine(q.browser), host = oneLine(String(q.origin).replace(/^https:\/\//, ''));
  const code = q.what === 'code';
  const list = loginRows(q), own = list.filter((l) => !l.other), others = list.filter((l) => l.other);
  const [sel, setSel] = useState(own[0]?.id);
  // one of another address of the site is never among the page's own nor chosen beforehand: it is said on its own, with
  // the two addresses
  const [other, setOther] = useState(list.length === 1 ? others[0]?.id : '');
  const cur = others.find((l) => l.id === other);
  const no = (label, more) => h(Btn, { label, ...more, onClick: () => answer(q, 'cancel') });
  if (!list.length && q.near) {
    const near = oneLine(q.near.host);
    return h(Modal, { q, browser },
      h(Title, { sub: t('passwords.web.near.body') }, t('passwords.web.near.title')),
      h(Addresses, { rows: [[t('passwords.web.youAreAt'), host, extraOf(host, near)], [t('passwords.web.near.yours'), near]] }),
      h(Note, null, t('passwords.web.near.hint')),
      h(Row, null, no(t('passwords.close'), { primary: true })));
  }
  if (!list.length) {
    return h(Modal, { q, browser },
      h(Title, { sub: t(code ? 'passwords.web.empty.code' : 'passwords.web.empty.body', { browser }) }, t('passwords.web.empty.title', { host })),
      h(Row, null, h(Btn, { label: t('passwords.web.openPasswords'), onClick: () => { answer(q, 'cancel'); launchApp('passwords'); } }), no(t('passwords.close'), { primary: true })));
  }
  if (cur) {
    return h(Modal, { q, browser },
      h(Title, { sub: t('passwords.web.other.body') }, t('passwords.web.other.title')),
      h(Login, { l: { ...cur, other: false } }),
      h(Addresses, { rows: [[t('passwords.web.other.kept'), oneLine(cur.host)], [t('passwords.web.youAreAt'), host]] }),
      h(Note, null, t('passwords.web.other.hint')),
      h(Row, null, list.length > 1 ? h(Btn, { label: t('passwords.web.back'), onClick: () => setOther('') }) : no(t('passwords.cancel')),
        h(Btn, { label: t('passwords.web.other.always'), final: true, onClick: () => answer(q, 'pick', { id: cur.id, always: true }) }),
        h(Btn, { primary: true, final: true, label: t('passwords.web.other.once'), onClick: () => answer(q, 'pick', { id: cur.id }) })));
  }
  return h(Modal, { q, browser },
    own.length ? h(Title, { sub: own.length > 1 ? t('passwords.web.pick.which') : null }, t(code ? 'passwords.web.pick.code' : 'passwords.web.pick.title', { browser, host }))
      : h(Title, null, t('passwords.web.empty.title', { host })),
    h(ScrollView, { style: { maxHeight: 320 } }, h(View, { style: { gap: 8 } }, own.map((l) => h(Login, { key: l.id, l, on: l.id === sel, onClick: () => setSel(l.id) })),
      others.length ? h(View, { style: { paddingTop: own.length ? 6 : 0 } }, h(Note, null, t('passwords.web.pick.others'))) : null,
      others.map((l) => h(Login, { key: l.id, l, go: true, onClick: () => setOther(l.id) })))),
    own.length ? h(Note, null, t('passwords.web.pick.only', { browser })) : null,
    own.length ? h(Note, null, t(q.each ? 'passwords.web.pick.each' : 'passwords.web.pick.until')) : null,
    h(Row, null, no(t('passwords.web.pick.no')),
      own.length ? h(Btn, { primary: true, final: true, label: t('passwords.web.pick.yes'), onClick: () => answer(q, 'pick', { id: sel }) }) : null));
}

function Save({ q }) {
  const { t } = useLocale();
  const browser = oneLine(q.browser), host = oneLine(String(q.origin).replace(/^https:\/\//, ''));
  const list = loginRows({ logins: q.matches });
  const [sel, setSel] = useState(list.find((l) => !l.other)?.id || '');   // never one of another address by itself
  const cur = list.find((l) => l.id === sel);
  const user = oneLine(q.user), cats = useCats(q);
  const [cat, setCat] = useState('internet'), [open, setOpen] = useState(false);
  const [fresh, setFresh] = useState(false);           // "Save as new" beside one that is there: the first question, for this one
  const escape = () => { if (open) setOpen(false); return open; };
  const where = h(CatPick, { cats, value: cat, onValue: setCat, open, onOpen: setOpen });
  const later = h(Btn, { label: t('passwords.web.save.later'), onClick: () => answer(q, 'cancel') });
  const never = h(Btn, { plain: true, label: t('passwords.web.save.never'), onClick: () => answer(q, 'never') });
  const anew = (primary, others) => h(Btn, { primary, final: true, label: t(others ? 'passwords.web.save.anew' : 'passwords.web.save.save'), onClick: () => answer(q, 'save', { cat }) });
  if (q.status === 'same') {
    return h(Modal, { q, browser }, h(Title, { sub: t('passwords.web.save.sameBody') }, t('passwords.web.save.same')),
      h(Row, null, h(Btn, { primary: true, label: t('passwords.close'), onClick: () => answer(q, 'cancel') })));
  }
  if (!list.length || fresh) {
    return h(Modal, { q, browser, escape },
      h(Title, { sub: t('passwords.web.save.body', { browser }) }, t('passwords.web.save.title')),
      h(Login, { l: { user, title: host } }),
      where,
      h(Row, null, fresh ? h(Btn, { label: t('passwords.web.back'), onClick: () => { setFresh(false); setOpen(false); } }) : never, fresh ? null : later, anew(true)));
  }
  const which = list.length > 1 || list[0].other;
  // the browser isn't told that it is there (not before a yes here): the person is
  const changed = t(which ? 'passwords.web.save.whichBody' : 'passwords.web.save.changeBody', { browser, host });
  // one that is there stays in its category: said in its row, and changed in Passwords
  return h(Modal, { q, browser, escape },
    h(Title, { sub: user && !list[0].other ? `${t('passwords.web.save.have')} ${changed}` : changed }, t(cur ? 'passwords.web.save.change' : 'passwords.web.save.title')),
    h(ScrollView, { style: { maxHeight: 260 } }, h(View, { style: { gap: 8 } }, list.map((l) => h(Login, { key: l.id, l, cat: cats.find((c) => c.id === l.cat), on: which && l.id === sel, onClick: which ? () => setSel(l.id) : undefined })))),
    cur ? h(Note, null, t('passwords.web.save.past')) : user ? where : null,
    h(Row, null, cur ? null : never, later,
      !user ? null : cur ? h(Btn, { label: t('passwords.web.save.anew'), onClick: () => setFresh(true) }) : anew(true, true),
      cur ? h(Btn, { primary: true, final: true, label: t('passwords.web.save.update'), onClick: () => answer(q, 'save', { id: cur.id, rev: cur.rev }) }) : null));
}

// Passwords is opening because a browser asked: which, and for what page, as it says
function Opening({ o }) {
  const { t } = useLocale();
  const at = useVaults(o)[0];
  return h(Beside, { browser: o.browser },
    h(Title, { sub: t('passwords.web.open.body') }, at ? t('passwords.web.open.locked', { browser: o.browser, vault: at.name }) : t(o.host ? 'passwords.web.open.title' : 'passwords.web.open.titlePlain', { browser: o.browser, host: o.host })),
    o.host ? h(Note, null, at ? t('passwords.web.open.for', { browser: o.browser, host: o.host }) : t('passwords.web.open.says', { browser: o.browser })) : null,
    h(Row, null, h(Btn, { label: t('passwords.close'), onClick: closeOpening })));
}

// An agent used this computer a moment ago, so what a browser asked wasn't answered: the person sees why, and how to stop it
function Blamed({ browser }) {
  const { t } = useLocale();
  return h(Beside, { browser },
    h(Title, { sub: t('passwords.web.agent.body') }, t('passwords.web.agent.title', { browser })),
    h(Note, null, t('passwords.web.agent.hint', { stop: t('hands.banner.stop') })),
    h(Row, null, h(Btn, { label: t('passwords.close'), onClick: closeBlamed })));
}

// the shell draws these outside the theme's tree: the colours are the ones it publishes (light or dark)
const Themed = ({ children }) => h(ThemeContext.Provider, { value: useStore(shellTokens) || DEFAULT_TOKENS }, children);

// Mounted in the shell with the other system prompts: the questions
export function WebPwPrompt() {
  const q = useStore(sheet);
  useEffect(() => { refresh(); }, []);
  const K = q ? { choose: Choose, pick: Pick, save: Save }[q.kind] : null;
  return K ? h(Themed, null, h(K, { q, key: q.n })) : null;
}

// Mounted in the `agent` layer: like the others in the system band, but it leaves the keyboard where it is. The code is
// typed in the browser with its window in view, and the vault's password in Passwords'.
export function WebPwCard() {
  const q = useStore(sheet), o = useStore(opening), b = useStore(blamed);
  const card = q ? (q.kind === 'pair' ? h(Pair, { q, key: q.n }) : null) : b ? h(Blamed, { browser: b.browser }) : o ? h(Opening, { o, key: `${o.browser} ${o.host}` }) : null;
  return card ? h(Themed, null, card) : null;
}
