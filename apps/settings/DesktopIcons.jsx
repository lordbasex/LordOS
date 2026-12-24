// Settings → Desktop & Dock → Desktop icons (docs/DESKTOP-ICONS.md): the switch for the current desktop style
// (its default from theme.json "desktopIcons", sdk/thememeta.js), the icon size, Keep Arranged or arranged by hand,
// the order, previews, which displays, which places, and the apps added to the desktop. Kept in
// settings.desktopIcons (sdk/deskicons.js setDeskIconsPrefs; the rules in sdk/deskiconsmodel.js); every theme reads
// the same choices, except "show" and the places, which are per desktop style.
import { useEffect, useState } from 'react';
import { Button, Toggle, Segmented, useLocale, useDeskIconsPrefs, setDeskIconsPrefs, deskTheme, resolveDeskFolder, screen,
  DESK_ICON_SIZE_ORDER, DESK_ICON_SORT_KEYS, DESK_ICON_PLACES } from '@lordos/sdk';
import { Section, SettingRow, ValueRow, PopUp } from './ui.jsx';

// the Desktop folder, as the desktop would find it now (the path, or why there is none)
function useFolderLine(tr) {
  const [line, setLine] = useState(null);
  useEffect(() => {
    let live = true;
    resolveDeskFolder().then((f) => {
      if (!live) return;
      if (f.dir) setLine({ value: f.dir });
      else if (f.state === 'missing') setLine({ value: f.want || '', hint: tr('settings.deskIcons.folderMissing') });
      else setLine({ value: tr('settings.deskIcons.folderNone'), hint: tr(f.state === 'home' ? 'settings.deskIcons.folderHome' : 'settings.deskIcons.folderRefused') });
    }, () => { if (live) setLine(null); });
    return () => { live = false; };
  }, []);
  return line;
}

export function DesktopIconsSection() {
  const { t: tr } = useLocale();
  const p = useDeskIconsPrefs();
  const theme = deskTheme();
  const folder = useFolderLine(tr);
  const many = (screen.displays || []).length > 1;
  const set = (change) => setDeskIconsPrefs(change, theme.id);
  return (
    <>
      <Section title={tr('settings.deskIcons.title')} footer={tr('settings.deskIcons.footer')}>
        <SettingRow label={tr('settings.deskIcons.show')} hint={tr('settings.deskIcons.showHint')}>
          <Toggle small on={p.on} onChange={(on) => set({ on })} />
        </SettingRow>
        {p.on ? (
          <>
            <SettingRow label={tr('settings.deskIcons.size')}>
              <Segmented small appearance="neutral" value={p.size} onChange={(size) => set({ size })}
                options={DESK_ICON_SIZE_ORDER.map((s) => [s, tr(`shell.deskIcons.size.${s}`)])} />
            </SettingRow>
            <SettingRow label={tr('settings.deskIcons.arrange')}>
              <Segmented small appearance="neutral" value={p.arrange} onChange={(arrange) => set({ arrange })}
                options={[['keep', tr('settings.deskIcons.arrange.keep')], ['manual', tr('settings.deskIcons.arrange.manual')]]} />
            </SettingRow>
            <SettingRow label={tr('files.menu.sortBy')}>
              <PopUp value={p.sortBy} onChange={(sortBy) => set({ sortBy })} options={DESK_ICON_SORT_KEYS.map((k) => [k, tr(`files.sort.${k}`)])} />
            </SettingRow>
            <SettingRow label={tr('settings.deskIcons.previews')} hint={tr('settings.deskIcons.previewsHint')}>
              <Toggle small on={p.previews} onChange={(previews) => set({ previews })} />
            </SettingRow>
            {many ? (
              <SettingRow label={tr('settings.deskIcons.displays')}>
                <Segmented small appearance="neutral" value={p.display} onChange={(display) => set({ display })}
                  options={[['main', tr('settings.deskIcons.displays.main')], ['all', tr('settings.deskIcons.displays.all')]]} />
              </SettingRow>
            ) : null}
            {folder ? (
              <>
                <ValueRow label={tr('settings.deskIcons.folder')} value={folder.value} mono={folder.value.startsWith('/')} />
                {folder.hint ? <SettingRow label="" hint={folder.hint} minHeight={0} /> : null}
              </>
            ) : null}
          </>
        ) : null}
      </Section>
      {p.on ? (
        <Section title={tr('settings.deskIcons.places')}>
          {DESK_ICON_PLACES.map((k) => (
            <SettingRow key={k} label={tr(`settings.deskIcons.place.${k}`)}>
              <Toggle small on={!!p.places[k]} onChange={(v) => set({ places: { drives: p.places.drives, internal: p.places.internal, [k]: v } })} />
            </SettingRow>
          ))}
          <SettingRow label={tr('settings.deskIcons.launchers')} hint={tr('settings.deskIcons.launchersHint')}>
            <Button small label={tr('settings.deskIcons.clearLaunchers')} disabled={!p.launchers.length} onClick={() => set({ launchers: [] })} />
          </SettingRow>
        </Section>
      ) : null}
    </>
  );
}
