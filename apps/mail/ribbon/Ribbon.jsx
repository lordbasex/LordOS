// Ribbon.jsx — the compose window's ribbon, over the body in every mode: the commands of ribbon/registry.js drawn in one
// of two layouts the person switches between with the button at its end (the choice is Mail's `ribbon` pref):
//   simple   one floating row: the `simple` commands of the Message tab, and a "…" menu with what doesn't fit and with
//            the tab's other commands;
//   classic  the tabs (Message, Insert, Format text, Draw, Options) over a taller strip of labelled groups, with the
//            `big` commands as an icon over its name and the others in up to three small rows; it scrolls sideways,
//            with an arrow at each end, when the window is narrower than the strip.
// What is shown, what is off and what fits are ribbonmodel.js's rules; this file only draws. A command never gets the
// keyboard away from the text: after it runs the editor takes it back (ctx.focus), unless it says keepFocus.
import { View, Text, useTheme, t, MenuButton, Popover, ToolbarButton, ScrollView, direction } from '@lordos/sdk';
import { createElement, useEffect, useRef, useState } from 'react';
import { RibbonIcon } from '../glyphs.jsx';
import { COMMANDS, TABS, GROUPS } from './registry.js';
import { commandsOf, fitSimple, overflowItems, groupsOf, isDisabled, isActive, isVisible, stripWidth, tabsWith, SIZE } from './ribbonmodel.js';

const BAR_H = 36, STRIP_H = 92, ROW_H = 22;

// the width of a view, measured when it is drawn and again while the window is resized
function useWidth(ref, first = 1000) {
  const [w, setW] = useState(first);
  useEffect(() => {
    const read = () => { if (!ref.current) return; const x = lord.getLayout(ref.current.id)[2]; if (x > 0) setW((o) => (Math.abs(o - x) > 1 ? x : o)); };
    read();
    const id = setInterval(read, 250);
    return () => clearInterval(id);
  }, []);
  return w;
}

const labelOf = (c) => t(c.label);
const hintOf = (c) => t(c.hint || c.label);
const safe = (fn, dflt) => { try { return fn(); } catch (e) { return dflt; } };

// a command's icon: its own drawing, in the color of its state
function CmdIcon({ c, size, color, ctx }) {
  if (typeof c.icon !== 'function') return null;
  return createElement(c.icon, { size, color, ctx });
}

// the small arrow of a command that opens something
const Arrow = ({ color }) => (
  <View style={{ width: 6, height: 6, marginTop: -3, marginStart: 3, borderRightWidth: 1.3, borderBottomWidth: 1.3, borderColor: color, transform: 'rotate(45deg)' }} />
);

// One command. mode: 'icon' (the one-row bar; the classic ribbon's compact ones), 'label' (icon and name) or 'big'.
function Cmd({ c, ctx, mode, layout }) {
  const th = useTheme();
  const ref = useRef(null);
  const [open, setOpen] = useState(false);
  const [hover, setHover] = useState(false);
  if (!isVisible(c, ctx)) return null;
  if (c.kind === 'custom') return <View accessibilityLabel={labelOf(c)} style={{ justifyContent: 'center', height: ROW_H + 4 }}>{safe(() => c.render(ctx, layout), null)}</View>;
  const off = isDisabled(c, ctx), on = isActive(c, ctx) || open;
  const color = off ? th.textDim : on ? th.accent : th.text;
  const opens = c.kind === 'menu' || c.kind === 'popover';
  const back = () => { if (!c.keepFocus) setTimeout(() => safe(() => ctx.focus(), null), 0); };
  const run = () => { if (off) return; safe(() => c.run(ctx), null); back(); };
  const press = c.kind === 'popover' ? () => { if (!off) setOpen((o) => !o); } : opens ? undefined : run;
  const big = mode === 'big';
  const icon = (
    <View style={{ flexDirection: 'row', alignItems: 'center' }}>
      <CmdIcon c={c} size={big ? 24 : 16} color={color} ctx={ctx} />
      {opens && !big ? <Arrow color={color} /> : null}
    </View>
  );
  let face;
  if (big) {
    face = (
      <View onClick={press} title={open ? null : hintOf(c)} focusable={!off && c.kind !== 'menu'} onKeyDown={(e) => { if (press && (e.key === 'Enter' || e.key === ' ')) { press(); return true; } return false; }}
        accessibilityRole="button" accessibilityLabel={labelOf(c)} accessibilityState={{ disabled: off, selected: on }}
        onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
        style={{ minWidth: SIZE.big, height: STRIP_H - 26, paddingHorizontal: 6, borderRadius: th.controlRadiusSmall, alignItems: 'center', justifyContent: 'center', gap: 4, opacity: off ? 0.45 : 1,
          backgroundColor: on ? (th.mode === 'dark' ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.08)') : hover && !off ? th.hover : 'transparent' }}>
        {icon}
        <View style={{ flexDirection: 'row', alignItems: 'center' }}>
          <Text style={{ fontSize: 11, color, textAlign: 'center' }}>{labelOf(c)}</Text>
          {opens ? <Arrow color={color} /> : null}
        </View>
      </View>
    );
  } else {
    face = (
      <ToolbarButton small icon={icon} label={mode === 'label' ? labelOf(c) : undefined} title={open ? null : hintOf(c)} accessibilityLabel={labelOf(c)} active={on} disabled={off}
        onClick={press} focusable={c.kind !== 'menu'} color={color}
        style={{ height: ROW_H + 4, minWidth: SIZE.button, paddingHorizontal: mode === 'label' ? 6 : 3, justifyContent: mode === 'label' ? 'flex-start' : 'center' }} />
    );
  }
  if (c.kind === 'menu' && !off) {
    const items = (safe(() => c.items(ctx), []) || []).map((it) => (it === '-' ? it : { ...it, onClick: () => { safe(() => it.onClick && it.onClick(), null); back(); } }));
    return <MenuButton items={items} title={hintOf(c)} onOpenChange={setOpen} trigger={() => face} />;
  }
  return (
    <View ref={ref}>
      {face}
      {open && c.kind === 'popover' ? (
        <Popover anchor={ref} onClose={() => setOpen(false)} width={c.popoverWidth || 220}>
          {safe(() => c.popover(ctx, () => { setOpen(false); back(); }), null)}
        </Popover>
      ) : null}
    </View>
  );
}

// the button at the ribbon's end: to the other layout
function LayoutButton({ layout, onLayout }) {
  const th = useTheme();
  return (
    <ToolbarButton small icon={<RibbonIcon kind={layout === 'classic' ? 'layoutSimple' : 'layoutClassic'} size={14} color={th.textDim} />}
      title={`${t('mail.ribbon.layout.change')}: ${t(layout === 'classic' ? 'mail.ribbon.layout.simple' : 'mail.ribbon.layout.classic')}`}
      accessibilityLabel={t('mail.ribbon.layout.change')} onClick={() => onLayout(layout === 'classic' ? 'simple' : 'classic')}
      style={{ height: ROW_H + 4, minWidth: SIZE.layoutBtn - 4 }} />
  );
}

// the floating look of both layouts: a rounded surface over the editor, with a hairline and a soft shadow
const surface = (th) => ({ borderRadius: th.groupRadius || 10, backgroundColor: th.mode === 'dark' ? 'rgba(255,255,255,0.05)' : '#ffffff', border: `1px solid ${th.separator}`,
  boxShadow: th.mode === 'dark' ? '0 2px 10px rgba(0,0,0,0.35)' : '0 2px 10px rgba(0,0,0,0.12)' });

function SimpleBar({ ctx, onLayout }) {
  const th = useTheme();
  const box = useRef(null), moreRef = useRef(null);
  const w = useWidth(box);
  const [pop, setPop] = useState(null);                 // a popover command opened from the "…" menu
  const cmds = commandsOf(COMMANDS, 'message', GROUPS).filter((c) => isVisible(c, ctx));
  const { shown, more } = fitSimple(cmds, w);
  const back = () => setTimeout(() => safe(() => ctx.focus(), null), 0);
  const items = overflowItems(more, ctx, { label: labelOf, open: (c) => setPop(c), run: (c) => { safe(() => c.run(ctx), null); if (!c.keepFocus) back(); } })
    .map((it) => (it === '-' || !it.onClick || it.disabled ? it : { ...it, onClick: it.onClick }));
  return (
    <View style={{ paddingHorizontal: 10, paddingVertical: 5 }}>
      <View ref={box} accessibilityRole="toolbar" accessibilityLabel={t('mail.ribbon.layout.simple')}
        style={{ flexDirection: 'row', alignItems: 'center', gap: SIZE.gap, height: BAR_H, paddingHorizontal: SIZE.pad, ...surface(th) }}>
        {shown.map((c, i) => (c === '|' ? <View key={`s${i}`} style={{ width: 1, height: 18, marginHorizontal: (SIZE.sep - 1) / 2, backgroundColor: th.separator }} />
          : <Cmd key={c.id} c={c} ctx={ctx} mode="icon" layout="simple" />))}
        <View style={{ flex: 1 }} />
        {items.length ? (
          <View ref={moreRef}>
            <MenuButton items={items} title={t('mail.ribbon.layout.more')} minWidth={220}
              trigger={(open) => <ToolbarButton small focusable={false} active={open} icon={<RibbonIcon kind="more" size={16} color={th.text} />} accessibilityLabel={t('mail.ribbon.layout.more')}
                style={{ height: ROW_H + 4, minWidth: SIZE.overflow - 4 }} />} />
          </View>
        ) : null}
        <LayoutButton layout="simple" onLayout={onLayout} />
      </View>
      {pop ? (
        <Popover anchor={moreRef} onClose={() => setPop(null)} width={pop.popoverWidth || 220}>
          {safe(() => pop.popover(ctx, () => { setPop(null); back(); }), null)}
        </Popover>
      ) : null}
    </View>
  );
}

function Tabs({ tabs, tab, onTab }) {
  const th = useTheme();
  const step = (by) => { const i = tabs.indexOf(tab); onTab(tabs[(i + by + tabs.length) % tabs.length]); };
  const rtl = direction() === 'rtl';
  return (
    <View accessibilityRole="tablist" style={{ flexDirection: 'row', alignItems: 'flex-end', gap: 2, height: 28, paddingHorizontal: 14 }}>
      {tabs.map((k) => {
        const on = k === tab;
        return (
          <View key={k} onClick={() => onTab(k)} focusable accessibilityRole="tab" accessibilityLabel={t(`mail.ribbon.tab.${k}`)} accessibilityState={{ selected: on }}
            onKeyDown={(e) => {
              if (e.key === 'Enter' || e.key === ' ') { onTab(k); return true; }
              if (e.key === 'ArrowRight' || e.key === 'ArrowLeft') { step((e.key === 'ArrowRight') !== rtl ? 1 : -1); return true; }
              return false;
            }}
            style={{ height: 26, paddingHorizontal: 10, justifyContent: 'center' }}>
            <Text style={{ fontSize: 12.5, fontWeight: on ? 700 : 500, color: on ? th.text : th.textDim }}>{t(`mail.ribbon.tab.${k}`)}</Text>
            <View style={{ position: 'absolute', left: 8, right: 8, bottom: 0, height: 2, borderRadius: 1, backgroundColor: on ? th.accent : 'transparent' }} />
          </View>
        );
      })}
    </View>
  );
}

function Group({ g, ctx }) {
  const th = useTheme();
  const small = (c) => <Cmd key={c.id} c={c} ctx={ctx} mode={c.compact ? 'icon' : 'label'} layout="classic" />;
  return (
    <View accessibilityRole="group" accessibilityLabel={t(`mail.ribbon.group.${g.group}`)} style={{ flexDirection: 'row' }}>
      <View style={{ paddingHorizontal: SIZE.groupPad, alignItems: 'center' }}>
        <View style={{ flex: 1, flexDirection: 'row', alignItems: 'center', gap: SIZE.gap }}>
          {g.big.map((c) => <Cmd key={c.id} c={c} ctx={ctx} mode="big" layout="classic" />)}
          {g.rows ? (
            <View style={{ gap: 1, justifyContent: 'center' }}>
              {g.rows.map((r, i) => <View key={i} style={{ flexDirection: 'row', alignItems: 'center', gap: SIZE.gap, height: ROW_H }}>{r.map(small)}</View>)}
            </View>
          ) : null}
          {g.cols ? g.cols.map((col, i) => <View key={i} style={{ gap: 1, justifyContent: 'center', alignItems: 'flex-start' }}>{col.map(small)}</View>) : null}
        </View>
        <Text style={{ height: 16, fontSize: 10.5, color: th.textDim, textAlign: 'center' }}>{t(`mail.ribbon.group.${g.group}`)}</Text>
      </View>
      <View style={{ width: 1, marginVertical: 8, backgroundColor: th.separator }} />
    </View>
  );
}

function ClassicRibbon({ ctx, tab, onTab, onLayout }) {
  const th = useTheme();
  const box = useRef(null), scroll = useRef(null);
  const w = useWidth(box);
  const tabs = tabsWith(COMMANDS, TABS);
  const cur = tabs.includes(tab) ? tab : tabs[0] || 'message';
  const groups = groupsOf(commandsOf(COMMANDS, cur, GROUPS).filter((c) => isVisible(c, ctx)));
  const need = stripWidth(groups, (c) => labelOf(c).length) > w - 2 * SIZE.layoutBtn;
  const move = (by) => { const s = scroll.current; if (s) s.scrollTo(Math.max(0, s.offset() + by)); };
  const arrow = (kind, by) => (need ? (
    <ToolbarButton small icon={<RibbonIcon kind={kind} size={14} color={th.textDim} />} title={t('mail.ribbon.layout.scroll')} accessibilityLabel={t('mail.ribbon.layout.scroll')}
      onClick={() => move(by)} style={{ height: STRIP_H - 16, minWidth: 18 }} />
  ) : null);
  const rtl = direction() === 'rtl';
  return (
    <View style={{ paddingHorizontal: 10, paddingBottom: 5 }}>
      <Tabs tabs={tabs} tab={cur} onTab={onTab} />
      <View ref={box} accessibilityRole="toolbar" accessibilityLabel={t('mail.ribbon.layout.classic')} style={{ flexDirection: 'row', alignItems: 'center', height: STRIP_H, paddingHorizontal: 4, ...surface(th) }}>
        {arrow(rtl ? 'right' : 'left', -240)}
        <ScrollView horizontal scrollRef={scroll} resetKey={cur} style={{ flex: 1, height: STRIP_H - 2 }} contentStyle={{ flexDirection: 'row', height: STRIP_H - 2 }}>
          {groups.map((g) => <Group key={g.group} g={g} ctx={ctx} />)}
        </ScrollView>
        {arrow(rtl ? 'left' : 'right', 240)}
        <View style={{ height: STRIP_H - 8, justifyContent: 'flex-end' }}><LayoutButton layout="classic" onLayout={onLayout} /></View>
      </View>
    </View>
  );
}

// ctx: what registry.js describes (Compose.jsx makes it); layout, tab: Mail's prefs; onLayout, onTab: they change
export function Ribbon({ ctx, layout, tab, onLayout, onTab }) {
  return layout === 'classic' ? <ClassicRibbon ctx={ctx} tab={tab} onTab={onTab} onLayout={onLayout} /> : <SimpleBar ctx={ctx} onLayout={onLayout} />;
}
