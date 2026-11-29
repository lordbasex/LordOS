// Settings → Appearance → Window options: three personal choices about every window, in every theme (GitHub #151, #219). Each
// default is how LordOS always was, so nothing changes for anyone who doesn't choose them; saved in settings.json (new
// keys, no migration) and applied live to the open windows.
//   Window buttons      Normal (the default, each theme's own size) / Large / Extra large: the title bar, its buttons,
//                       their glyphs and their hit areas (sdk/windowbuttons.js), with a small live preview
//   Move and resize with  Off (the default) / ❖ + drag / Alt + drag anywhere in a window (sdk/moddrag.js)
//   Show tiling options in the window menu   on by default (sdk/windowmenu.js, each theme's title bar menu)
// (0.8.9.6.3) size and tiling: false leaves that row out, for a style that doesn't follow it (theme.json "supports",
// Appearance.jsx's Windows tab); ❖ + drag is lord-server's and works in every style.
// (0.8.9.6.3) Window buttons Left / Right, for the style whose page this is (`theme`, a gallery entry), remembered per
// style (sdk/windowbuttons.js windowButtonsFor, settings.windowButtonsByTheme) and shown only when its theme.json
// "supports" lists windowButtonSide; its default is theme.json "windowButtonsDefault". Desktop & Dock → Title bars shows
// the same row for the style in use (WindowSideRow).
import {
  View, Text, useTheme, useLocale, useSettings, Toggle, Segmented, spacing, direction, themeSupports,
  WINDOW_BUTTON_SIZES, windowButtonSizePref, scaledBar, DRAG_MODIFIERS, dragModifierPref, windowMenuTiling,
  WINDOW_BUTTON_SCREEN_SIDES, windowButtonsFor, windowButtonsShown, windowButtonsSidePatch,
} from '@lordos/sdk';
import { Section, SettingRow } from './ui.jsx';

// close, minimize, maximize on the left; minimize, maximize, close on the right (sdk/windowbuttons.js buttonOrder)
const LIGHTS = ['#ff5f57', '#febc2e', '#28c840'];

// A title bar's buttons at the chosen size and on the chosen side of the screen: three round buttons and a title line,
// drawn the way the title bar grows (always left to right: it is a picture of the screen).
function ButtonsPreview({ size, side = 'left' }) {
  const t = useTheme();
  const px = (n) => scaledBar(n, size);
  const lights = (side === 'right' ? [LIGHTS[1], LIGHTS[2], LIGHTS[0]] : LIGHTS)
    .map((c) => <View key={c} style={{ width: px(12), height: px(12), borderRadius: px(12) / 2, backgroundColor: c }} />);
  return (
    <View style={{ alignItems: 'center', paddingVertical: spacing.m }}>
      <View style={{ width: 220, height: px(28), borderRadius: 8, flexDirection: 'row', alignItems: 'center', gap: px(6), paddingHorizontal: 10,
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

export function WindowPrefs({ size: showSize = true, tiling: showTiling = true, theme = null }) {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const size = windowButtonSizePref(s);
  const side = useButtonSide(theme);
  return (
    <Section title={tr('settings.windows.title')} footer={tr('settings.dock.drag.footer')}>
      <WindowSideRow theme={theme} hint={tr('settings.dock.windows.sideHint')} />
      {showSize ? (
        <SettingRow label={tr('settings.dock.windows.size')}>
          <Segmented small appearance="neutral" value={size} onChange={(windowButtonSize) => set({ windowButtonSize })}
            options={WINDOW_BUTTON_SIZES.map((v) => [v, tr(`settings.dock.windows.sizes.${v}`)])} />
        </SettingRow>
      ) : null}
      {showSize || side ? <ButtonsPreview size={showSize ? size : 'normal'} side={side || 'left'} /> : null}
      <SettingRow label={tr('settings.dock.drag.label')}>
        <Segmented small appearance="neutral" value={dragModifierPref(s)} onChange={(windowDragModifier) => set({ windowDragModifier })}
          options={DRAG_MODIFIERS.map((v) => [v, tr(`settings.dock.drag.${v}`)])} />
      </SettingRow>
      {showTiling ? (
        <SettingRow label={tr('settings.dock.tiling.label')} hint={tr('settings.dock.tiling.footer')}>
          <Toggle small on={windowMenuTiling(s)} onChange={(windowMenuTiling) => set({ windowMenuTiling })} />
        </SettingRow>
      ) : null}
    </Section>
  );
}
