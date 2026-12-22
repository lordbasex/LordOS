// Pieces the Machines windows share: the state dot, the system marks, the three lights, bars, a context menu and the
// surfaces of the Control Center (docs/VIRTUALIZATION.md, "The app"; the approved mocks, Main and Toolbar).
import { View, Text, Image, Overlay, ScrollView, screen, addListener, useTheme, errorText, admin, useSettings, useStore, createStore, fs, useAppWindow, LordOSLogo, rowFinal, t as tr } from '@lordos/sdk';
import { logoFor } from './logos.js';
import { storeRev } from './store.js';
import { readMeta, writeMeta } from './meta.js';
import { COLOR_HEX } from './systems.js';
import { ensureKey } from './keyflow.js';
import { bridgeArg, soundDevChoices, gvtGpu, gvtType, gvtArg, memlockFits, windowMachineId, followDir } from './model.js';
import { useEffect, useRef, useState } from 'react';

export const TONE = { run: '#30d158', pause: '#ff9f0a', off: '#8e8e93', busy: '#0a84ff', bad: '#ff453a' };
export const has = () => typeof lord !== 'undefined' && !!lord.vm;
// why lord.vm refused a start or a change (it returned 0), or the fallback text: a writable shared folder that holds a
// protected file (vm.shareProtected) is said as such
export const vmRefusal = (fallback) => { const r = lord.vm.refusal ? lord.vm.refusal() : null; return r ? errorText(r) : fallback; };
// a machine renamed with its folder (6.26): old folder → new, set by the window that renamed it, so its other windows
// (its own, Snapshots, Logs, Configure) follow at once; a rename from elsewhere (the machines command) is found by the
// machine's id within a few seconds (useMachineDir)
export const movedDirs = createStore({});
export const noteMoved = (from, to) => { if (from && to && from !== to) movedDirs.set((x) => ({ ...x, [from]: to })); };
const movedTo = (map, dir) => { let d = dir; for (let i = 0; i < 8 && map[d]; i++) d = map[d]; return d; };
// the folder a Machines window shows: its args' folder, or where that machine is now
export function useMachineDir(dir) {
  const { id: winId } = useAppWindow();
  const moved = useStore(movedDirs);
  const [found, setFound] = useState(null);
  const want = movedTo(moved, dir);
  useEffect(() => {
    const mid = dir ? windowMachineId(winId) : null;
    if (!mid || !has()) return undefined;
    const look = () => {
      try { fs.stat(`${want}/machine.json`); return; } catch (e) { /* gone: renamed? */ }
      try { const d = followDir(want, mid, lord.vm.list()); setFound(d !== want ? d : null); } catch (e) { /* the list isn't there */ }
    };
    const timer = setInterval(look, 3000);
    return () => clearInterval(timer);
  }, [want, winId]);
  return found || want;
}
export const gb = (mb) => (mb == null || !Number.isFinite(+mb) ? '—' : mb >= 1024 ? `${Math.round((mb / 1024) * 10) / 10} GB` : `${mb} MB`);
export const bytes = (b) => (b == null || !Number.isFinite(+b) ? '—' : b >= 1e12 ? `${Math.round(b / 1e11) / 10} TB` : b >= 1e9 ? `${Math.round(b / 1e8) / 10} GB` : `${Math.round(b / 1e6)} MB`);
export const gib = (b) => `${Math.round((b / 1073741824) * 10) / 10}`;

// surfaces: dark like the mocks, light from the theme
// a color as rrggbb for a tinted glyph ('#rgb', '#rrggbb[aa]', 'rgb(…)'); white when it isn't one
export function hexOf(c) {
  const s = String(c || '').trim().toLowerCase();
  let m = /^#([0-9a-f]{3})$/.exec(s);
  if (m) return m[1].split('').map((d) => d + d).join('');
  m = /^#([0-9a-f]{6})/.exec(s);
  if (m) return m[1];
  m = /^rgba?\(\s*(\d+(?:\.\d+)?)\s*,\s*(\d+(?:\.\d+)?)\s*,\s*(\d+(?:\.\d+)?)/.exec(s);
  if (m) return m.slice(1, 4).map((v) => Math.max(0, Math.min(255, Math.round(+v))).toString(16).padStart(2, '0')).join('');
  return 'ffffff';
}

export function usePal() {
  const t = useTheme();
  const dark = t.mode === 'dark';
  return {
    t, dark,
    bg: dark ? '#1f1f23' : t.windowBg,
    card: dark ? '#2b2b31' : '#ffffff',
    raised: dark ? '#26262b' : 'rgba(0,0,0,0.035)',
    track: dark ? '#44444c' : 'rgba(0,0,0,0.12)',
    line: dark ? '#3b3b43' : t.separator,
    btn: dark ? '#3b3b43' : 'rgba(0,0,0,0.07)',
    hover: dark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.08)',
    text: t.text, dim: t.textDim,
    // the accent the person chose (Settings → Appearance): selections, buttons and Machines' glyphs follow it
    accent: t.accent || '#0a84ff', cpu: '#6cb6ff', mem: '#c79bff', disk: '#ffb340', ok: '#30d158', warn: '#ffc56e', bad: '#ff9a9a',
    warnBg: dark ? '#4a3512' : '#fff1d6', badBg: dark ? '#4a2028' : '#ffe1e4',
  };
}

export function StateDot({ tone, size = 8 }) { return <View style={{ width: size, height: size, borderRadius: size / 2, backgroundColor: TONE[tone] || TONE.off }} />; }

// Our own marks for the systems we recognize: a colored rounded tile with a letter. LordOS ships no system's logo
// (docs/TRADEMARKS.md): with "Official logos of the systems" on (Machines settings → General, off by default) a system
// whose owner's policy allows it shows the logo the person downloaded (logos.js), on a light tile; any other time ours.
const MARKS = {
  lordos: ['#5aa9ff', '#1f5fbf', 'L'], debian: ['#e0668c', '#8c2146', 'D'], ubuntu: ['#f28a55', '#a83a1a', 'U'], fedora: ['#6a8fd8', '#2b4478', 'F'],
  mint: ['#8bd17c', '#3c7a32', 'M'], arch: ['#5fb4e0', '#1d6a91', 'A'], alpine: ['#4fa3c7', '#1a4f6a', 'A'], opensuse: ['#7fcf6a', '#2f6b25', 'S'],
  kali: ['#5b7fd6', '#22305a', 'K'], rocky: ['#4fc6a0', '#1f6a52', 'R'], alma: ['#e2b04a', '#8a5a14', 'A'], centos: ['#b07ad6', '#5a2d7a', 'C'],
  windows: ['#4aa3f0', '#1a56a8', 'W'], freebsd: ['#e05a5a', '#7a1f1f', 'B'], raspios: ['#d6567a', '#7a1f3a', 'P'],
  android: ['#5cc98a', '#1f6b45', 'A'], other: ['#8a93a6', '#3b4252', '▣'],
};
// Machines' own marks for systems whose makers don't let their logos be shown (Canonical asks for written permission;
// Microsoft allows no use of its logos or of designs like them): drawn for LordOS, nothing like either logo
const DRAWN = { ubuntu: 'ubuntu', windows: 'windows' };

// id: a system's; color and letter: a system the person added (systems.js COLOR_HEX)
export function OsMark({ id, size = 40, color, letter }) {
  const [s0] = useSettings();
  useStore(storeRev);
  const logo = s0.machinesDefaults?.logos === true && !color ? logoFor(id) : '';
  if (logo) {
    return (
      <View style={{ width: size, height: size, borderRadius: size * 0.22, alignItems: 'center', justifyContent: 'center', backgroundColor: '#ffffff', border: '1px solid rgba(0,0,0,0.08)' }}>
        <Image src={logo} style={{ width: size * 0.74, height: size * 0.74, objectFit: 'contain' }} />
      </View>
    );
  }
  // LordOS is ours: its own icon (the brand's crown on its tile)
  if (id === 'lordos' && !color) return <LordOSLogo size={size} />;
  // Machines' own drawn marks (assets/machines/marks): a whole tile, colors included
  if (DRAWN[id] && !color) {
    const px = Math.max(32, Math.min(256, Math.ceil(size * 2)));
    return <Image src={`svg:${px}:-:asset:machines/marks/${DRAWN[id]}.svg`} style={{ width: size, height: size }} />;
  }
  const [a, b, ch] = color && COLOR_HEX[color] ? [COLOR_HEX[color][1], COLOR_HEX[color][0], (letter || '▣').slice(0, 1).toUpperCase()] : MARKS[id] || MARKS.other;
  return (
    <View style={{ width: size, height: size, borderRadius: size * 0.22, alignItems: 'center', justifyContent: 'center', background: `linear-gradient(180deg, ${a}, ${b})` }}>
      <Text style={{ fontSize: size * 0.5, fontWeight: 700, color: '#fff' }}>{ch}</Text>
    </View>
  );
}
// the card picture's colors when there's no picture yet
export const markColors = (id) => (MARKS[id] || MARKS.other).slice(0, 2);

// power, agent, disk activity
export function Lights({ power, agent, disk }) {
  const dot = (on, color, label) => <View key={label} title={label} style={{ width: 9, height: 9, borderRadius: 5, backgroundColor: on ? color : '#5a5a63' }} />;
  return (
    <View style={{ flexDirection: 'row', gap: 6, paddingHorizontal: 8, height: 20, alignItems: 'center', borderRadius: 10, backgroundColor: 'rgba(0,0,0,0.62)' }}>
      {dot(power, '#30d158', tr(power ? 'machines.light.powerOn' : 'machines.light.powerOff'))}
      {dot(agent, '#6cb6ff', tr(agent ? 'machines.light.agentOn' : 'machines.light.agentOff'))}
      {dot(disk, '#ffb340', tr(disk ? 'machines.light.diskActive' : 'machines.light.diskIdle'))}
    </View>
  );
}

export function Bar({ frac, color, height = 6 }) {
  const p = usePal();
  const f = Math.max(0, Math.min(1, frac || 0));
  return (
    <View style={{ height, borderRadius: height / 2, backgroundColor: p.track, overflow: 'hidden' }}>
      <View style={{ width: `${Math.round(f * 1000) / 10}%`, height, borderRadius: height / 2, backgroundColor: color }} />
    </View>
  );
}

// A button in the mocks' style: filled (accent), plain (gray) or a text link; a pill, as hypervisaur's (kit.jsx)
// final: a delete-type action the person presses (Hands, docs/HANDS.md)
export function Btn({ label, onClick, primary, disabled, big, link, danger, style, final }) {
  const p = usePal();
  const [hover, setHover] = useState(false);
  const bg = link ? 'transparent' : primary ? (danger ? '#e5483f' : p.accent) : p.dark ? 'rgba(255,255,255,0.1)' : 'rgba(0,0,0,0.06)';
  const h = big ? 44 : 32;
  return (
    <View onClick={disabled ? undefined : onClick} handsFinal={final || undefined} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ height: h, paddingHorizontal: big ? 22 : 16, borderRadius: h / 2, alignItems: 'center', justifyContent: 'center',
        backgroundColor: bg, opacity: disabled ? 0.45 : hover && !link ? 0.86 : 1,
        border: link || primary ? 'none' : `1px solid ${p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.08)'}`, ...style }}>
      <Text style={{ fontSize: big ? 14 : 13, fontWeight: primary || big ? 700 : 600, whiteSpace: 'nowrap',
        color: link ? p.accent : primary ? '#fff' : danger ? '#ff453a' : p.text }}>{label}</Text>
    </View>
  );
}

// A toolbar button with a glyph (or a drawn icon) and its name as the tooltip (the mock "Session": agent, shell, logs,
// screenshot, record, pause, power)
// sym: a glyph of assets/machines/symbols (kit.jsx's Sym), tinted like the text
export function IconBtn({ glyph, icon, sym, label, onClick, disabled, on, danger, color, size = 14, badge, dot }) {
  const p = usePal();
  const [hover, setHover] = useState(false);
  const fg = on || danger ? '#fff' : color || p.text;
  const hex = hexOf(fg);
  return (
    <View onClick={disabled ? undefined : onClick} title={label} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: 36, height: 30, borderRadius: 15, alignItems: 'center', justifyContent: 'center', opacity: disabled ? 0.4 : 1,
        backgroundColor: danger ? '#8f1f2c' : on ? p.accent : hover && !disabled ? p.hover : 'transparent' }}>
      {sym ? <Image src={`svg:40:${hex}:asset:machines/symbols/${sym}-symbolic.svg`} style={{ width: 18, height: 18 }} />
        : icon ? icon(fg) : <Text style={{ fontSize: size, fontWeight: 700, color: fg }}>{glyph}</Text>}
      {badge ? <View style={{ position: 'absolute', right: 7, bottom: 4, width: 8, height: 8, borderRadius: 4, backgroundColor: badge,
        border: `1.5px solid ${p.dark ? '#2b2b31' : '#f2f2f4'}` }} /> : null}
      {/* something to do here (the agent's: newer LordOS tools to install), at the top corner */}
      {dot ? <View style={{ position: 'absolute', right: 6, top: 3, width: 7, height: 7, borderRadius: 4, backgroundColor: dot,
        border: `1.5px solid ${p.dark ? '#2b2b31' : '#f2f2f4'}` }} /> : null}
    </View>
  );
}

// A row of bar buttons on one pill, and the space between pills (5.3: grouped, icons with tooltips)
export function BarGroup({ children }) {
  const p = usePal();
  return <View style={{ flexDirection: 'row', alignItems: 'center', gap: 2, padding: 3, borderRadius: 20, backgroundColor: p.btn,
    border: `1px solid ${p.dark ? 'rgba(255,255,255,0.07)' : 'rgba(0,0,0,0.06)'}` }}>{children}</View>;
}
export function BarSep() { return <View style={{ width: 6 }} />; }

// An icon button that opens a menu under itself (resolution, devices, clipboard, power)
export function IconMenuBtn({ glyph, icon, sym, label, items, disabled, on, color, size }) {
  const [open, setOpen] = useState(false);
  const [end, setEnd] = useState(false);
  const ref = useRef(null);
  const show = () => {
    if (!ref.current) return;
    const [x] = lord.getLayout(ref.current.id);
    setEnd(x > screen.width / 2);
    setOpen(true);
  };
  return (
    <View ref={ref}>
      <IconBtn glyph={glyph} icon={icon} sym={sym} label={label} disabled={disabled} on={on || open} color={color} size={size} onClick={() => (open ? setOpen(false) : show())} />
      {open ? (
        <Overlay panel anchor={ref}>
          <View style={{ position: 'absolute', top: 32, width: 260, ...(end ? { right: 0 } : { left: 0 }) }}>
            <PopMenu x={0} y={0} width={260} items={items} onClose={() => setOpen(false)} />
          </View>
        </Overlay>
      ) : null}
    </View>
  );
}

// Small icons drawn from boxes, for what no symbol in the system fonts shows well: a folder, a clipboard, app windows
const box = (style) => <View style={{ position: 'absolute', ...style }} />;
export const icons = {
  folder: (c) => (
    <View style={{ width: 16, height: 13 }}>
      {box({ left: 0, top: 0, width: 7, height: 4, borderTopLeftRadius: 2, borderTopRightRadius: 2, backgroundColor: c })}
      {box({ left: 0, top: 2, width: 16, height: 11, borderRadius: 2, border: `1.6px solid ${c}` })}
    </View>
  ),
  clipboard: (c) => (
    <View style={{ width: 13, height: 16 }}>
      {box({ left: 0, top: 2, width: 13, height: 14, borderRadius: 2, border: `1.6px solid ${c}` })}
      {box({ left: 3.5, top: 0, width: 6, height: 4, borderRadius: 1.5, backgroundColor: c })}
      {box({ left: 3, top: 8, width: 7, height: 1.6, backgroundColor: c })}
      {box({ left: 3, top: 11, width: 5, height: 1.6, backgroundColor: c })}
    </View>
  ),
  // the media and power symbols too: the fonts draw ⏸ and ⏺ as color emoji, and some have no ⏻
  pause: (c) => (
    <View style={{ width: 12, height: 13 }}>
      {box({ left: 1, top: 0, width: 3.5, height: 13, borderRadius: 1, backgroundColor: c })}
      {box({ left: 7.5, top: 0, width: 3.5, height: 13, borderRadius: 1, backgroundColor: c })}
    </View>
  ),
  record: (c) => <View style={{ width: 12, height: 12, borderRadius: 6, backgroundColor: c }} />,
  stop: (c) => <View style={{ width: 11, height: 11, borderRadius: 2, backgroundColor: c }} />,
  power: (c) => (
    <View style={{ width: 16, height: 16 }}>
      {box({ left: 0, top: 1, width: 16, height: 16, borderRadius: 8, border: `1.8px solid ${c}`, borderTopColor: 'transparent' })}
      {box({ left: 7.1, top: -1, width: 1.8, height: 9, borderRadius: 1, backgroundColor: c })}
    </View>
  ),
  apps: (c) => (
    <View style={{ width: 17, height: 14 }}>
      {box({ left: 5, top: 0, width: 12, height: 9, borderRadius: 2, border: `1.6px solid ${c}` })}
      {box({ left: 0, top: 4, width: 12, height: 10, borderRadius: 2, border: `1.6px solid ${c}`, backgroundColor: 'transparent' })}
      {box({ left: 1, top: 5, width: 10, height: 2, backgroundColor: c })}
    </View>
  ),
};

// A menu at a point of the window (right-click on a card) or under a button; items as MenuButton's, plus { note: true,
// label } for a line of information that wraps
// How many menus are open: while one is, a machine's window keeps the keyboard for the menu (Esc closes it and never
// reaches the guest).
export const menus = { open: 0 };
export function PopMenu({ x, y, items, onClose, width = 220 }) {
  const p = usePal();
  const ref = useRef(null);
  useEffect(() => { menus.open++; return () => { menus.open--; }; }, []);
  useEffect(() => {
    const a = addListener('pointerdown', (e) => {
      const n = ref.current;
      if (!n) return;
      const [lx, ly, w, h] = lord.getLayout(n.id);
      if (e.x < lx || e.x > lx + w || e.y < ly || e.y > ly + h) onClose();
    });
    const b = addListener('keydown', (e) => { if (e.key === 'Escape') onClose(); });
    return () => { a(); b(); };
  }, []);
  return (
    <View ref={ref} style={{ position: 'absolute', left: x, top: y, width, padding: 6, borderRadius: 12, backgroundColor: p.dark ? '#34343c' : '#fbfbfd',
      border: `1px solid ${p.dark ? 'rgba(255,255,255,0.14)' : 'rgba(0,0,0,0.12)'}`, boxShadow: '0 18px 44px rgba(0,0,0,0.45)' }}>
      {items.filter(Boolean).map((it, i) => (it === '-' ? <View key={`s${i}`} style={{ height: 1, marginVertical: 5, marginHorizontal: 10, backgroundColor: p.dark ? 'rgba(255,255,255,0.1)' : 'rgba(0,0,0,0.08)' }} />
        : <MenuItem key={`${i}${it.label}`} it={it} onClose={onClose} />))}
    </View>
  );
}
function MenuItem({ it, onClose }) {
  const p = usePal();
  const [hover, setHover] = useState(false);
  // an information row (note: true): wrapped over as many lines as it needs, under the items' text column, never a
  // target; long words of any language and right-to-left text keep to the menu's width
  if (it.note) {
    return (
      <View style={{ paddingVertical: 4, paddingHorizontal: 10, flexDirection: 'row', gap: 6 }}>
        <View style={{ width: 12 }} />
        <Text style={{ flex: 1, fontSize: 12, lineHeight: 16, textAlign: 'start', color: p.dim }}>{it.label}</Text>
      </View>
    );
  }
  const lit = hover && !it.disabled;
  // (QA Round 11, HF-1 review) a row's Hands marks, as LordOS's own menus put them (sdk/menunav.js): final (Force Off,
  // Reset, Delete) rows are refused to an AI agent's click
  return (
    <View onClick={() => { if (it.disabled) return; onClose(); it.onClick?.(); }} handsFinal={rowFinal(it)} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ minHeight: 30, paddingHorizontal: 10, borderRadius: 8, flexDirection: 'row', alignItems: 'center', gap: 6, backgroundColor: lit ? p.accent : 'transparent', opacity: it.disabled ? 0.4 : 1 }}>
      <Text style={{ width: 12, fontSize: 11, color: lit ? '#fff' : p.text }}>{it.checked ? '✓' : ''}</Text>
      <Text style={{ flex: 1, fontSize: 13, paddingVertical: 6, textAlign: 'start', color: lit ? '#fff' : it.destructive ? '#ff453a' : p.text }}>{it.label}</Text>
      {it.hint ? <Text style={{ fontSize: 11, color: lit ? '#e6f1ff' : p.dim }}>{it.hint}</Text> : null}
    </View>
  );
}

// a toolbar button that opens a PopMenu under itself (in the window's overlay layer, so nothing after it covers it)
export function MenuBtn({ label, items, primary, disabled }) {
  const [open, setOpen] = useState(false);
  const [end, setEnd] = useState(false);
  const ref = useRef(null);
  const show = () => {
    if (!ref.current) return;
    const [x] = lord.getLayout(ref.current.id);
    setEnd(x > screen.width / 2);
    setOpen(true);
  };
  return (
    <View ref={ref}>
      <Btn label={`${label} ▾`} primary={primary} disabled={disabled} onClick={() => (open ? setOpen(false) : show())} style={{ height: 30 }} />
      {open ? (
        <Overlay panel anchor={ref}>
          <View style={{ position: 'absolute', top: 34, width: 240, ...(end ? { right: 0 } : { left: 0 }) }}>
            <PopMenu x={0} y={0} width={240} items={items} onClose={() => setOpen(false)} />
          </View>
        </Overlay>
      ) : null}
    </View>
  );
}

// The sound's output or input (6.9): an entry of soundDevChoices as text, and a menu's items for one of them (list:
// lord.sound's sinks, or its microphones; pick(name) with '' for the system's default). short: the default without the
// device it is now (a button's label, which mustn't grow past its pane)
export const soundDevText = (x, short) => (!x ? '' : x.isDefault ? (x.current && !short ? tr('machines.cfg.soundDefaultNow', { name: x.current }) : tr('machines.cfg.soundDefault'))
  : x.missing ? tr('machines.cfg.soundMissing', { name: x.label }) : x.label);
export const soundDevItems = (list, chosen, pick) => soundDevChoices(list, chosen).map((x) => ({ label: soundDevText(x), checked: x.checked, onClick: () => pick(x.name) }));

// the window's content root, for a menu at a pointer position (PopMenu takes coordinates inside it)
export const overlayRoot = { current: null };

// A dialog over the window (the mocks' Clone and the snapshot sheets): title, body, actions on the right. Esc cancels.
// An alert in hypervisaur's look (kit.jsx): the window dimmed behind, a rounded card with a hairline edge. It is never
// taller than the window (the Control Center's first size is 760×500): the title and the buttons stay, and the body
// between them scrolls when it doesn't fit. over: what covers the whole window above the sheet (the file picker of
// Export… and Bring In), never squeezed inside its card.
export function Sheet({ title, children, actions, width = 560, onCancel, over }) {
  const p = usePal();
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape') onCancel?.(); }), [onCancel]);
  return (
    // modal: Tab stays in the sheet (or in `over`, a sheet over it), nothing behind it takes Space or Enter (sdk/focus.js)
    <View modal style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, alignItems: 'center', justifyContent: 'center', padding: 16,
      backgroundColor: p.dark ? 'rgba(0,0,0,0.5)' : 'rgba(30,30,40,0.28)' }}>
      <View style={{ width, maxWidth: '100%', maxHeight: '100%', padding: 22, gap: 14, borderRadius: 16, backgroundColor: p.dark ? '#26262f' : '#f6f6f8',
        border: `1px solid ${p.dark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.12)'}`, boxShadow: '0 24px 64px rgba(0,0,0,0.55)' }}>
        <Text style={{ fontSize: 16, fontWeight: 700, color: p.text, textAlign: 'start' }}>{title}</Text>
        <ScrollView style={{ flex: -1 }} contentStyle={{ gap: 14 }}>{children}</ScrollView>
        {actions?.length ? <View style={{ flexDirection: 'row', justifyContent: 'flex-end', alignItems: 'center', gap: 8, marginTop: 4 }}>{actions}</View> : null}
      </View>
      {over || null}
    </View>
  );
}

// A bridged machine's network (6.5) is made just before it starts: the admin helper's vm-net-bridge puts a macvtap on its
// wired card and gives this user its device, which lord-vm opens. Resolves at once for the other modes; rejects with the
// translated reason (Wi-Fi card, no administrator...).
export async function bridgeUp(m) {
  if (m?.network !== 'bridged') return;
  const arg = bridgeArg(m);
  if (!arg) throw new Error(tr('machines.win.noBridgeCard'));
  await admin.run('vm-net-bridge', arg, undefined, { quiet: true });
}

// A machine with a graphics card (docs/MACHINES-GPU.md, Mode A) gets its share of the Intel iGPU just before it starts:
// the admin helper's vm-gvt-create makes the mdev with the machine's UUID and gives this user its /dev/vfio group, which
// lord-vm opens. lord-server removes it when the machine stops. Resolves at once without one; rejects with the reason.
export async function gvtUp(m) {
  if (!m?.gpu) return;
  const r = typeof lord.vm?.gpus === 'function' ? lord.vm.gpus() : null;
  const gpu = gvtGpu(r);
  if (!gpu) throw new Error(tr('machines.win.gvtOff'));
  // its memory is locked while it runs: it must fit "Memory machines may lock" (lord-server's vm-memlock checks again)
  if (!memlockFits(m, r.memlock)) throw new Error(tr('machines.win.gvtMemlock', { mem: gb(m.memoryMb), cap: gb(r.memlock.capMb) }));
  // with none free, the type anyway: the machine's own vGPU may still be there (a restart takes it again, which
  // vm-gvt-create allows); anyone else's is refused by the helper
  const type = gvtType(gpu, m.gpu, m.resolution, true) || gvtType(gpu, m.gpu, m.resolution, false);
  if (!type) throw new Error(tr('machines.win.gvtNone'));
  await admin.run('vm-gvt-create', gvtArg(m, type), undefined, { quiet: true });
}

// The vCPUs chosen from the recommendation while the machine ran (app.json nextVcpus, Configure's "Use N"): written
// with lord-vm --set (a job) just before it starts. A suspended machine keeps them for the start after its next shutdown
// (lord-vm refuses to change a saved machine's vCPUs); a refusal only leaves the count it had
export async function vcpusUp(m) {
  const want = m?.dir ? readMeta(m.dir).nextVcpus : 0;
  if (!want || m.suspended) return;
  if (want !== m.vcpus && typeof lord !== 'undefined' && lord.vm?.set) {
    const id = lord.vm.set(m.dir, { vcpus: want });
    if (id) await new Promise((done) => { const tick = () => { const r = lord.vm.job(id); if (!r || r.done) done(); else setTimeout(tick, 100); }; tick(); });
  }
  writeMeta(m.dir, { nextVcpus: undefined });
}

// Everything a start needs from the admin helper, in order: the vCPUs chosen while it ran, the bridged network, then the
// graphics card. Rejects with the translated message to show
export async function startPrep(m) {
  // an encrypted machine's key first (docs/VIRTUALIZATION.md 8): from the keyring, unlocked by the person if it's locked
  if (m?.encrypted) await ensureKey(m.dir, { id: m.keyId, name: m.name });
  await vcpusUp(m);
  await bridgeUp(m).catch((e) => { throw new Error(tr('machines.win.bridgeFailed', { why: e.message })); });
  await gvtUp(m).catch((e) => { throw new Error(tr('machines.win.gvtFailed', { why: e.message })); });
}
// whether a start goes through startPrep first
export const needsPrep = (m) => !!m?.encrypted || m?.network === 'bridged' || !!m?.gpu || (!!m?.dir && !m.suspended && !!readMeta(m.dir).nextVcpus);
