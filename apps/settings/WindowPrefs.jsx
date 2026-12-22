// Settings → Appearance → Window options: three personal choices about every window, in every theme (GitHub #151, #219). Each
// default is how LordOS always was, so nothing changes for anyone who doesn't choose them; saved in settings.json (new
// keys, no migration) and applied live to the open windows.
//   Window buttons      Small (0.8.10: a slim bar, the buttons almost touching its edges) / Normal (the default, each
//                       theme's own size) / Large / Extra large: the title bar, its buttons, their glyphs and their hit
//                       areas (sdk/windowbuttons.js), with a preview of the four sizes side by side and their heights
//   Title bar height    (0.8.10) − and + in pixels for the style in use, with Default: the button size picks the
//                       buttons and the bar's default height, this row sets the height alone, inside the range of that
//                       size (sdk/windowbuttons.js titleBarRange), remembered per style (settings.titleBarHeightByTheme)
//   Tiling menu on the maximize button   (0.8.10) on by default (sdk/maximizemenu.jsx), next to the tiling switch
//   Move and resize with  Off (the default) / ❖ + drag / Alt + drag anywhere in a window (sdk/moddrag.js)
//   Show tiling options in the window menu   on by default (sdk/windowmenu.js, each theme's title bar menu)
//   Accent border on the active window   (0.8.10.3, GitHub #481) off by default, with its width (1–6 px): only for a style
//                       that lists "focusBorder" in its theme.json "supports" (`focusBorder`); drawn by the SDK's WindowShell
//                       (sdk/stylecolorsmodel.js), Linux apps' windows included
//   Menus for GNOME apps in the menu bar   (0.8.10) on by default, only for a style whose window menu opens from a menu
//                       bar (Flow: sdk/gtkmenusmodel.js gtkMenusTheme), GTK apps' menus from LordOS's map (sdk/gtkmenus.js)
// (0.8.9.6.3) size and tiling: false leaves that row out, for a style that doesn't follow it (theme.json "supports",
// Appearance.jsx's Windows tab); ❖ + drag is lord-server's and works in every style.
// (0.8.9.6.3) Window buttons Left / Right, for the style whose page this is (`theme`, a gallery entry), remembered per
// style (sdk/windowbuttons.js windowButtonsFor, settings.windowButtonsByTheme) and shown only when its theme.json
// "supports" lists windowButtonSide; its default is theme.json "windowButtonsDefault". Desktop & Dock → Title bars shows
// the same row for the style in use (WindowSideRow).
import {
  View, Text, useTheme, useLocale, useSettings, Toggle, Segmented, Stepper, Button, spacing, direction, themeSupports,
  WINDOW_BUTTON_SIZES, windowButtonSizePref, scaledBar, DRAG_MODIFIERS, dragModifierPref, windowMenuTiling, maximizeMenuOn,
  titleBarDefault, titleBarRange, titleBarHeight, titleBarHeightPref, titleBarHeightPatch, themeTitleBar, runningTheme, gtkMenusOn,
  WINDOW_BUTTON_SCREEN_SIDES, windowButtonsFor, windowButtonsShown, windowButtonsSidePatch, FOCUS_BORDER_WIDTHS, focusBorderPrefs, focusBorderPatch,
} from '@lordos/sdk';
import { Section, SettingRow } from './ui.jsx';

// close, minimize, maximize on the left; minimize, maximize, close on the right (sdk/windowbuttons.js buttonOrder)
const LIGHTS = ['#ff5f57', '#febc2e', '#28c840'];

// The four button sizes side by side, each a small title bar with its three round buttons and a title line at that
// size, its height in pixels under it; the chosen one is outlined and is as tall as Title bar height says. Drawn the
// way the title bar grows (always left to right: it is a picture of the screen). own: the style's bar at the normal
// size when it is the one in use (its real heights), else a 28 px sample bar.
function ButtonsPreview({ size, side = 'left', own = null, saved = null }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const base = own || 28;
  const one = (v) => {
    const px = (n) => scaledBar(n, v);
    const h = v === size ? titleBarHeight(base, v, saved) : titleBarDefault(base, v);
    const d = Math.min(px(12), Math.max(4, h - 4));
    const lights = (side === 'right' ? [LIGHTS[1], LIGHTS[2], LIGHTS[0]] : LIGHTS)
      .map((c) => <View key={c} style={{ width: d, height: d, borderRadius: d / 2, backgroundColor: c }} />);
    return (
      <View key={v} style={{ alignItems: 'center', gap: 6 }}>
        <View style={{ height: 64, justifyContent: 'flex-end' }}>
          <View style={{ width: 118, height: h, borderRadius: Math.min(8, h / 2), flexDirection: 'row', alignItems: 'center', gap: px(5), paddingHorizontal: 8,
            backgroundColor: t.titleBg || t.panelBg, border: `${v === size ? 2 : 1}px solid ${v === size ? t.accent : t.separator}`, direction: 'ltr' }}>
            {side === 'right' ? null : lights}
            <View style={{ flex: 1, alignItems: 'center' }}>
              <View style={{ width: 34, height: Math.max(3, Math.round(px(6))), borderRadius: 3, backgroundColor: t.separator }} />
            </View>
            {side === 'right' ? lights : null}
          </View>
        </View>
        <Text style={{ fontSize: 11, fontWeight: v === size ? 600 : 400, color: v === size ? t.text : t.textDim, textAlign: 'center' }}>{tr(`settings.dock.windows.sizes.${v}`)}</Text>
        <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'center' }}>{tr('settings.dock.windows.heightPx', { n: h })}</Text>
      </View>
    );
  };
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', gap: 12, paddingVertical: spacing.m, direction: 'ltr' }}>
      {WINDOW_BUTTON_SIZES.map(one)}
    </View>
  );
}

// Title bar height, for the style in use: − and + in pixels inside the button size's range, and Default.
function TitleBarHeightRow({ theme, size, own }) {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const saved = titleBarHeightPref(s, theme.id);
  const r = titleBarRange(own, size), h = titleBarHeight(own, size, saved);
  return (
    <SettingRow label={tr('settings.dock.windows.height')} hint={tr('settings.dock.windows.heightHint', { min: r.min, max: r.max })}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Stepper value={h} min={r.min} max={r.max} step={1} width={124} label={tr('settings.dock.windows.height')}
          format={(v) => (saved == null ? tr('settings.dock.windows.heightDefault', { n: v }) : tr('settings.dock.windows.heightPx', { n: v }))}
          onChange={(v) => set(titleBarHeightPatch(s, theme.id, v))} />
        <Button small disabled={saved == null} label={tr('settings.dock.windows.heightReset')} onClick={() => set(titleBarHeightPatch(s, theme.id, null))} />
      </View>
    </SettingRow>
  );
}

// A style that follows the side but not the size: one bar with its buttons on that side.
function SidePreview({ side }) {
  const t = useTheme();
  const lights = (side === 'right' ? [LIGHTS[1], LIGHTS[2], LIGHTS[0]] : LIGHTS)
    .map((c) => <View key={c} style={{ width: 12, height: 12, borderRadius: 6, backgroundColor: c }} />);
  return (
    <View style={{ alignItems: 'center', paddingVertical: spacing.m }}>
      <View style={{ width: 220, height: 28, borderRadius: 8, flexDirection: 'row', alignItems: 'center', gap: 6, paddingHorizontal: 10,
        backgroundColor: t.titleBg || t.panelBg, border: `1px solid ${t.separator}`, direction: 'ltr' }}>
        {side === 'right' ? null : lights}
        <View style={{ flex: 1, alignItems: 'center' }}>
          <View style={{ width: 70, height: 6, borderRadius: 3, backgroundColor: t.separator }} />
        </View>
        {side === 'right' ? lights : null}
      </View>
    </View>
  );
}

// The side a style's buttons are on now ('left' | 'right'), or null when the style doesn't let the person move them.
export function useButtonSide(theme) {
  const [s] = useSettings();
  if (!theme || !themeSupports(theme, 'windowButtonSide')) return null;
  return windowButtonsShown(windowButtonsFor(s, theme.id), (theme.windowButtonsDefault || 'right') === 'left', direction() === 'rtl');
}

// Window buttons: Left / Right for that style (always in the screen's order, also right to left).
export function WindowSideRow({ theme, hint }) {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const side = useButtonSide(theme);
  if (!side) return null;
  return (
    <SettingRow label={tr('settings.dock.windows.buttons')} hint={hint}>
      <View style={{ direction: 'ltr' }}>
        <Segmented small appearance="neutral" value={side} onChange={(v) => set(windowButtonsSidePatch(s, theme.id, v))}
          options={WINDOW_BUTTON_SCREEN_SIDES.map((v) => [v, tr(`settings.dock.windows.${v}`)])} />
      </View>
    </SettingRow>
  );
}

// The accent border on the active window and, while it is on, its width.
function FocusBorderRows() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const p = focusBorderPrefs(s.focusBorder);
  return (
    <>
      <SettingRow label={tr('settings.appearance.focusBorder')} hint={tr('settings.appearance.focusBorderHint')}>
        <Toggle small on={p.on} onChange={(on) => set(focusBorderPatch(s, { on }))} />
      </SettingRow>
      {p.on ? (
        <SettingRow label={tr('settings.appearance.focusBorderWidth')}>
          <View style={{ direction: 'ltr' }}>
            <Segmented small appearance="neutral" value={p.width} onChange={(width) => set(focusBorderPatch(s, { width }))}
              options={FOCUS_BORDER_WIDTHS.map((v) => [v, tr('settings.appearance.focusBorderPx', { n: v })])} />
          </View>
        </SettingRow>
      ) : null}
    </>
  );
}

export function WindowPrefs({ size: showSize = true, tiling: showTiling = true, gtkMenus: showGtkMenus = false, focusBorder: showBorder = false, theme = null }) {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const size = windowButtonSizePref(s);
  const side = useButtonSide(theme);
  // the height row and the preview's real heights: for the style in use (its bar's own height is its code's)
  const own = showSize && theme && theme.id === runningTheme().id ? themeTitleBar() : null;
  return (
    <Section title={tr('settings.windows.title')} footer={tr('settings.dock.drag.footer')}>
      <WindowSideRow theme={theme} hint={tr('settings.dock.windows.sideHint')} />
      {showSize ? (
        <SettingRow label={tr('settings.dock.windows.size')}>
          <Segmented small appearance="neutral" value={size} onChange={(windowButtonSize) => set({ windowButtonSize })}
            options={WINDOW_BUTTON_SIZES.map((v) => [v, tr(`settings.dock.windows.sizes.${v}`)])} />
        </SettingRow>
      ) : null}
      {showSize && own ? <TitleBarHeightRow theme={theme} size={size} own={own} /> : null}
      {showSize ? <ButtonsPreview size={size} side={side || 'left'} own={own} saved={own ? titleBarHeightPref(s, theme.id) : null} />
        : side ? <SidePreview side={side} /> : null}
      <SettingRow label={tr('settings.dock.drag.label')}>
        <Segmented small appearance="neutral" value={dragModifierPref(s)} onChange={(windowDragModifier) => set({ windowDragModifier })}
          options={DRAG_MODIFIERS.map((v) => [v, tr(`settings.dock.drag.${v}`)])} />
      </SettingRow>
      {showTiling ? (
        <SettingRow label={tr('settings.dock.tiling.label')} hint={tr('settings.dock.tiling.footer')}>
          <Toggle small on={windowMenuTiling(s)} onChange={(windowMenuTiling) => set({ windowMenuTiling })} />
        </SettingRow>
      ) : null}
      {showTiling ? (
        <SettingRow label={tr('settings.dock.maxMenu.label')} hint={tr('settings.dock.maxMenu.footer')}>
          <Toggle small on={maximizeMenuOn(s)} onChange={(windowMaximizeMenu) => set({ windowMaximizeMenu })} />
        </SettingRow>
      ) : null}
      {showBorder ? <FocusBorderRows /> : null}
      {showGtkMenus ? (
        <SettingRow label={tr('settings.dock.gtkMenus.label')} hint={tr('settings.dock.gtkMenus.footer')}>
          <Toggle small on={gtkMenusOn(s)} onChange={(gtkAppMenus) => set({ gtkAppMenus })} />
        </SettingRow>
      ) : null}
    </Section>
  );
}
