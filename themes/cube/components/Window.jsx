// Cube's window frame: a pane of glass. A thin light edge, a title bar with a faint aqua sheen at its top, the title at the
// start, and three round "pearls" (close in coral red, minimize in sand, maximize in aqua). Derived from Flow's frame
// (same author, same rules for sizes, sides and the window menu). The content is the app
// (the SDK's AppHost); the theme only decides how the frame looks. Moving and resizing (invisible
// borders on all 4 sides and 4 corners, <WindowShell>) is done by lord-server in C
// (docs/WINDOWS.md); the JS drag below is only kept for a maximized window.
// The lights go at the start of the bar (close, minimize, maximize), or at the end (minimize, maximize, close) when
// Settings → Desktop & Dock → Title bars puts the buttons on that side (useWindowButtons, issue #58). Its Size makes the
// bar, the lights, their glyphs and their hit areas larger (px, GitHub #151 and #219); index.jsx's chrome follows it.
// (0.8.9.6.4) Small: a 24 px bar with 11 px lights and a 12 px title; Title bar height sets the bar alone (px(TITLE_H)).
// (0.8.9.6.3, "Linux apps: one menu bar") A right click on the title bar, Alt+Space and a Linux app's own bar open the
// window menu here (w.windowMenu): the same items as the menu bar's Window menu for a Linux app (sdk/windowmenu.js
// systemMenuItems, flavor 'mac').
import { View, Text, addListener, wm, snapZoneAt, AppHost, windowTitle, windowAccent, WindowShell, solidOver, useWindowButtons, SeamCover, systemMenuItems, openWindowMenu, windowButtonName, MaximizeHover } from '@lordos/sdk';
import { memo, useEffect, useRef, useState } from 'react';
import { Menu } from './Menu.jsx';

export const TITLE_H = 40;
const RADIUS = 16;   // at the normal size (px(TITLE_H) is the bar now)
const DRAG_START = 6;      // px the pointer moves before a maximized window is dragged out
const LIGHT = 13;          // a traffic light's diameter
// bars: the glyph shown on hover, as [length, angle] bars crossing the light's center
const LIGHTS = {
  close: { color: '#ff6b6b', bars: [[8, 45], [8, -45]], act: (id) => wm.close(id) },
  minimize: { color: '#ffd166', bars: [[7, 0]], act: (id) => wm.minimize(id) },
  maximize: { color: '#3fd6e0', bars: [[7, 0], [7, 90]], act: (id) => wm.toggleMaximize(id) },
};

// The ×, − and + drawn as bars centered on the light (issue #69: text glyphs sat off-center by their
// font metrics). Solid colors, so where two bars cross the color does not darken twice.
function LightGlyph({ l, px }) {
  const color = solidOver('rgba(0,0,0,0.6)', l.color), w = px(1.5), size = px(LIGHT);
  return l.bars.map(([n, deg], i) => {
    const len = px(n);
    return (
    <View key={i} style={{ position: 'absolute', left: (size - len) / 2, top: (size - w) / 2, width: len, height: w, borderRadius: w / 2,
      backgroundColor: color, pointerEvents: 'none', transform: deg ? `rotate(${deg}deg)` : undefined }} />
    );
  });
}

// The three lights in `order` (useWindowButtons); hovering the group shows every glyph. px: the title bar's size.
// (0.8.9.6.4) Resting on the green one opens the SDK's tiling menu (MaximizeHover); a plain click is unchanged. At the
// Small size (`hit`: the bar's height) each light sits in a box as tall as the bar and half the gap wider on each side,
// which is what takes the click: the circle is 11 px, its target 18 px by the bar.
function Lights({ win, t, focused, order, style, px, hit = 0 }) {
  const [hover, setHover] = useState(false);
  const size = px(LIGHT), gap = px(8);
  const circle = (l, more) => ({ width: size, height: size, borderRadius: size / 2, direction: 'ltr', backgroundColor: focused || hover ? l.color : t.lightOff, ...more });
  if (hit) {
    return (
      <View onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
        style={{ flexDirection: 'row', marginHorizontal: -Math.floor(gap / 2), ...style }}>
        {order.map((key) => {
          const l = LIGHTS[key];
          return (
            <View key={key} {...windowButtonName(key, win)} onMouseDown={(e) => e.stopPropagation()} onClick={() => l.act(win.id)}
              style={{ width: size + gap, height: hit, alignItems: 'center', justifyContent: 'center' }}>
              <View style={circle(l, { pointerEvents: 'none' })}>{hover && <LightGlyph l={l} px={px} />}</View>
              {key === 'maximize' ? <MaximizeHover win={win} /> : null}
            </View>
          );
        })}
      </View>
    );
  }
  return (
    <View onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ flexDirection: 'row', gap, paddingVertical: px(6), ...style }}>
      {order.map((key) => {
        const l = LIGHTS[key];
        return (
          <View key={key} {...windowButtonName(key, win)} onMouseDown={(e) => e.stopPropagation()} onClick={() => l.act(win.id)}
            style={circle(l)}>
            {hover && <LightGlyph l={l} px={px} />}
            {key === 'maximize' ? <MaximizeHover win={win} /> : null}
          </View>
        );
      })}
    </View>
  );
}

// fx: the minimize effect ({ p: 0..1, x, y: where the Dock is}): the frame shrinks towards it.
function fxStyle(fx, geo) {
  if (!fx) return null;
  const e = fx.p * fx.p;                                // ease-in
  const dx = (fx.x - (geo.x + geo.w / 2)) * e, dy = (fx.y - (geo.y + geo.h / 2)) * e;
  return { transform: `translate(${dx}px, ${dy}px) scale(${1 - 0.9 * e})`, opacity: 1 - 0.7 * e, pointerEvents: 'none' };
}

function WindowFrame({ win, app, t, focused, fx }) {
  const drag = useRef(null);
  const { atStart, order, size, px, font } = useWindowButtons(true);
  const bar = px(TITLE_H);
  const hit = size === 'small' ? bar : 0;      // Small: the lights' targets are as tall as the bar
  const geo = wm.frame(win);
  const fxs = fxStyle(fx, geo);
  const wmenu = win.windowMenu;
  const windowMenu = wmenu ? (
    <Menu x={wmenu.x} y={wmenu.y} keys={!!wmenu.keys} width={250} onClose={() => wm.closeWindowMenu(win.id)} items={systemMenuItems(win.id, { flavor: 'mac' })} />
  ) : null;

  // A maximized window is dragged out of its place by JS, but only once the pointer really moved: a
  // click on its bar (to bring it forward) jitters a pixel or two on a trackpad, or half a pixel at
  // 200 %, and that must not restore it to its own size.
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const d = drag.current;
      if (!d) return;
      if (!d.moving) {
        if (Math.abs(e.x - d.x0) + Math.abs(e.y - d.y0) < DRAG_START) return;
        d.moving = true;
        // back to its own size, under the pointer where it was grabbed
        d.dx = Math.round(d.rel * win.w);
        d.dy = Math.min(bar / 2, d.y0 - geo.y);
      }
      wm.move(win.id, e.x - d.dx, e.y - d.dy);
    });
    // dropped at an edge of the screen: it snaps there (snapZoneAt is null with snapping off)
    const offUp = addListener('pointerup', (e) => {
      const d = drag.current;
      drag.current = null;
      if (d && d.moving) { const z = snapZoneAt(e.x, e.y); if (z) wm.snap(win.id, z); }
    });
    return () => { offMove(); offUp(); };
  }, [win.id, win.w, geo.y, bar]);

  // Linux app that draws its own frame (GTK, Chromium and Firefox with their own bar): only the
  // content, with the theme's shadow and the same 12 px corners as the theme's own frames (Chrome with its tabs in the
  // title bar was square; the content is cut to the window's geometry, its shadow is outside it). A right click on its
  // bar asks for the window menu (w.windowMenu): the same items as the menu bar's Window menu.
  if (win.args?.csd || app.ownFrame) {
    return (
      <WindowShell win={win} leaving={!!fx} onMouseDown={() => wm.focus(win.id)}
        style={{ borderRadius: win.fullscreen ? 0 : RADIUS, overflow: 'hidden', boxShadow: focused ? '0 24px 56px rgba(0,0,0,0.5)' : '0 10px 28px rgba(0,0,0,0.3)', ...fxs }}>
        <AppHost id={win.id} focused={focused} />
        {/* an app that draws its own frame (Cleaner) draws its lights at the start; at the end they are the theme's */}
        {app.ownFrame && !atStart ? (
          <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: bar, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 14, pointerEvents: 'box-none' }}>
            <View style={{ flex: 1, pointerEvents: 'none' }} />
            <Lights win={win} t={t} focused={focused} order={order} px={px} hit={hit} />
          </View>
        ) : null}
        {windowMenu}
      </WindowShell>
    );
  }

  return (
    <WindowShell win={win} leaving={!!fx} onMouseDown={() => wm.focus(win.id)} style={{
      borderRadius: win.fullscreen ? 0 : RADIUS, backgroundColor: app.transparent ? 'transparent' : t.windowBg, overflow: 'hidden',
      // a transparent app (the Terminal) has nothing behind its border: the border is drawn opaque
      border: `1px solid ${app.transparent ? solidOver(t.windowBorder, t.titleBg) : t.windowBorder}`,
      boxShadow: focused ? `0 24px 56px rgba(0,8,14,0.55), 0 0 0 1px ${t.mode === 'dark' ? 'rgba(63,214,224,0.18)' : 'rgba(63,214,224,0.28)'}` : '0 10px 28px rgba(0,8,14,0.32)',
      ...fxs,
    }}>
      <View onMouseDown={(e) => { if (!wm.beginMove(win.id)) drag.current = { x0: e.x, y0: e.y, rel: geo.w ? (e.x - geo.x) / geo.w : 0.5, moving: false }; }}
        onDoubleClick={() => wm.toggleMaximize(win.id)} onContextMenu={(e) => openWindowMenu(win.id, { x: e.x, y: e.y })}
        style={{ height: bar, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 14, backgroundColor: t.titleBg }}>
        {/* a transparent app: under the bar, the separator and the app's first row, so their edges let nothing through
            at 125 % or 150 % (GitHub #162) */}
        {app.transparent ? <SeamCover color={t.titleBg} below={2} /> : null}
        {/* the glass's sheen along the top of the bar */}
        <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: Math.round(bar / 2), pointerEvents: 'none',
          background: `linear-gradient(180deg, ${focused ? (t.mode === 'dark' ? 'rgba(63,214,224,0.14)' : 'rgba(63,214,224,0.18)') : 'rgba(63,214,224,0.04)'}, rgba(63,214,224,0))` }} />
        <Text style={{ position: 'absolute', left: 0, right: 0, top: 0, lineHeight: bar, textAlign: 'start',
          fontSize: font(13), fontWeight: 600, color: focused ? t.text : t.textDim, pointerEvents: 'none', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis',
          paddingStart: atStart ? px(96) : px(18), paddingEnd: atStart ? px(18) : px(96) }}>{windowTitle(win)}</Text>
        {atStart ? null : <View style={{ flex: 1 }} />}
        <Lights win={win} t={t} focused={focused} order={order} px={px} hit={hit} />
      </View>
      <View style={{ height: 1, backgroundColor: app.transparent ? solidOver(t.separator, t.titleBg) : t.separator }} />
      <View style={{ flex: 1 }}><AppHost id={win.id} focused={focused} /></View>
      {/* a web app's profile: a thin strip in its color on top of the frame */}
      {windowAccent(win) ? <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 3, backgroundColor: windowAccent(win), pointerEvents: 'none' }} /> : null}
      {windowMenu}
    </WindowShell>
  );
}

// memo: a window draws again for its own changes (win, focused, the tokens, the minimize effect, a maximized one's work
// area: frameKey), never because another window's title or the desktop around it changed (0.8.9.6.2 QA, BUG-9)
export const Window = memo(WindowFrame);
