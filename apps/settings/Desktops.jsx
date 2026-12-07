// Settings → Desktop & Dock: the desktops (sdk/desktops.js, docs/DESKTOPS.md), the same in every theme.
import { View, Text, Button, useSettings, Toggle, useStore, desktopList, desktopNames, renameDesktop, setDesktopCount, themes, typeScale, useTheme, trackpad, TRACKPAD_DEFAULTS, TextInput,
  Segmented, Slider, themeSupports, cubeAvailable, cubeWhyKey, cubeRowsShown, cubePrefs, cubePatch, CUBE_QUALITY } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Section, SettingRow } from './ui.jsx';

const MAX = 9;

export function DesktopsSection({ tr }) {
  const t = useTheme();
  const [s, set] = useSettings();
  // the kept desktops only: a full-screen desktop (full screen in its own desktop) is never counted or named here
  const list = useStore(desktopList);
  const n = list.length;
  const pad = { ...TRACKPAD_DEFAULTS, ...(s.trackpad || {}) };   // swipe4 is off by default
  return (
    <>
      <Section title={tr('settings.dock.desktops.title')} footer={tr('settings.dock.desktops.hint')}>
        <SettingRow label={tr('settings.dock.desktops.count')}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Button small label="−" onClick={() => setDesktopCount(n - 1)} disabled={n <= 1} />
            <Text style={{ minWidth: 20, textAlign: 'center', fontSize: typeScale.body, color: t.text }}>{String(n)}</Text>
            <Button small label="+" onClick={() => setDesktopCount(n + 1)} disabled={n >= MAX} />
          </View>
        </SettingRow>
        {(themes.current() === 'default' || (themes.current() !== 'classic' && !!themes.info()?.desktopArrows)) && (
          <SettingRow label={tr('settings.dock.desktops.arrows')} hint={tr('settings.dock.desktops.arrowsHint')}>
            <Toggle small on={s.desktopArrows === true} onChange={(v) => set({ desktopArrows: v })} />
          </SettingRow>
        )}
        {/* (0.8.10) on by default; a style that hides its bars over it says so (theme.json "supports": "fullscreenDesktops") */}
        {themeSupports(themes.info(), 'fullscreenDesktops') && !themes.info()?.community && (
          <SettingRow label={tr('settings.dock.desktops.fullscreen')} hint={tr('settings.dock.desktops.fullscreenHint')}>
            <Toggle small on={s.fullscreenDesktops !== false} onChange={(v) => set({ fullscreenDesktops: v })} />
          </SettingRow>
        )}
        <SettingRow label={tr('settings.dock.desktops.swipe')}>
          <Toggle small on={!!pad.swipe4} onChange={(v) => trackpad.set({ swipe4: v })} />
        </SettingRow>
      </Section>
      <CubeSection tr={tr} />
      <Section title={tr('settings.dock.desktops.names')} footer={tr('settings.dock.desktops.namesHint')}>
        {list.map((id, i) => <NameRow key={id} id={id} label={tr('shell.desktops.name', { n: i + 1 })} />)}
      </Section>
    </>
  );
}

// The desktop cube (sdk/cube.js, AGENTS.md "The desktop cube"): only for a style that lists "cube" in its theme.json
// "supports" (an official or a community one); every other style shows nothing here. The
// 3D cube needs graphics acceleration: when it can't open now, the reason is under the rows (lord.cube.available().why)
// and switching uses the 2D effect or the slide instead.
function CubeSection({ tr }) {
  const [s, set] = useSettings();
  const info = themes.info();
  if (!info || !themeSupports(info, 'cube')) return null;
  const on = s.desktopEffect === 'cube';
  const p = cubePrefs(s);
  const av = on ? cubeAvailable() : { ok: true, why: '' };
  return (
    <Section title={tr('settings.dock.cube.title')} footer={on ? (av.ok ? tr('settings.dock.cube.hint') : tr(cubeWhyKey(av.why))) : tr('settings.dock.cube.offHint')}>
      <SettingRow label={tr('settings.dock.cube.effect')}>
        <Segmented small appearance="neutral" value={on ? 'cube' : 'slide'} onChange={(v) => set({ desktopEffect: v === 'cube' ? 'cube' : 'slide' })}
          options={[['slide', tr('settings.dock.cube.slide')], ['cube', tr('settings.dock.cube.cube')]]} />
      </SettingRow>
      {/* without graphics acceleration, with the kill switch or turned off as too slow, the 3D rows would change
          nothing: only the effect and the footer saying why (the switch folds in 2D or slides) */}
      {on && cubeRowsShown(av) ? (
        <>
          <SettingRow label={tr('settings.dock.cube.glass')}>
            <Slider value={Math.round(p.glass * 100)} min={50} max={100} width={150} onChange={(v) => set(cubePatch(s, 'glass', Math.round(v) / 100))} />
          </SettingRow>
          <SettingRow label={tr('settings.dock.cube.fish')}>
            <Slider value={p.fish} min={0} max={60} width={150} onChange={(v) => set(cubePatch(s, 'fish', Math.round(v)))} />
          </SettingRow>
          <SettingRow label={tr('settings.dock.cube.quality')}>
            <Segmented small appearance="neutral" value={p.quality} onChange={(v) => set(cubePatch(s, 'quality', v))}
              options={CUBE_QUALITY.map((q) => [q, tr(`settings.dock.cube.q.${q}`)])} />
          </SettingRow>
          <SettingRow label={tr('settings.dock.cube.open')} hint={tr('settings.dock.cube.openHint')}>
            <Text style={{ fontSize: typeScale.body }}>❖⇧↑</Text>
          </SettingRow>
        </>
      ) : null}
    </Section>
  );
}

// A desktop's name (empty: its default, shown as the placeholder). What is typed stays as typed while the
// store keeps it clean; a rename in the Overview shows here.
function NameRow({ id, label }) {
  const stored = useStore(desktopNames, (m) => m[id] || '');
  const [value, setValue] = useState(stored);
  const sent = useRef(stored);
  useEffect(() => { if (stored !== sent.current) { sent.current = stored; setValue(stored); } }, [stored]);
  const change = (v) => { setValue(v); renameDesktop(id, v); sent.current = desktopNames.get()[id] || ''; };
  return (
    <SettingRow label={label}>
      <TextInput value={value} placeholder={label} onChange={change} style={{ width: 200 }} />
    </SettingRow>
  );
}
