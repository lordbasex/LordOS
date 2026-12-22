// androidsharepick.jsx — Files' "Share with an Android app" (S6 of LordBridge's docs/proto/android-share-dnd.md): the
// installed Android apps whose SEND handlers take the selected files (Android's own answer, through lord-server and
// LordOSShare; LordOS's content sniff decides the types), then lord-server copies the files and the app's share screen
// opens. The sheet is the person's only (handsDeny 'never', S7): an AI agent's click or key never picks an app, and
// lord-server refuses lord.android.share to an agent's input anyway.
import { useEffect, useState } from 'react';
import { WindowSheet } from './layers.js';
import { ChoiceDialog } from './controls.jsx';
import { t } from './i18n.js';
import { compareNames } from './collate.js';
import { launcherAppsNow } from './apps.js';
import { shareTargetsWhenUp, shareWith, androidShareAvailable } from './androidshare.js';
import { shareable, targetRows, androidApps, whyKey } from './androidsharemodel.js';
import { refreshAndroidSys, holdAndroidAwake, wakeAndroidForShare } from './androidsys.js';

// Whether Files offers the item for this selection: plain files, and at least one Android app installed
export function canShareWithAndroid(list, apps) {
  return androidShareAvailable() && shareable(list) && androidApps(apps).length > 0;
}

// paths: the selection's; onClose(): the sheet is done (picked, cancelled or nothing to pick)
export function AndroidShareSheet({ paths, onClose }) {
  const [st, setSt] = useState({ busy: true, rows: [], why: '', paused: false, starting: false });
  useEffect(() => {
    let live = true;
    // (QA Round 15, SH-3) the person started a share: Android isn't paused under the open sheet (started from Settings
    // with no window it paused itself seconds after boot, and the pick then did nothing), and a paused one is woken for
    // it. A stopped Android is never started here: the sheet says it is off.
    const release = holdAndroidAwake();
    // Android still starting: the sheet says so and asks again when it is up (QA Round 13 SH-2)
    const starting = () => { if (live) setSt((s) => (s.starting ? s : { ...s, starting: true })); };
    const st0 = refreshAndroidSys() || {};
    (st0.running && st0.frozen ? wakeAndroidForShare() : Promise.resolve(false)).then(() => shareTargetsWhenUp(paths, { starting, live: () => live })).then((r) => {
      if (!live || !r) return;
      // "off" is lord-server's word for stopped and for paused: Android's state is read now to say which
      if (r.why) { setSt({ busy: false, rows: [], why: r.why, paused: r.why === 'off' && !!(refreshAndroidSys() || {}).frozen }); return; }
      const rows = targetRows(r.packages, launcherAppsNow(), compareNames);
      setSt({ busy: false, rows, why: rows.length ? '' : 'none-apps' });
    });
    return () => { live = false; release(); };
  }, [paths.join('\n')]);
  const detail = st.busy ? t(st.starting ? 'files.androidShare.starting' : 'files.androidShare.asking')
    : st.why === 'none-apps' ? t('files.androidShare.noApps')
      : st.why ? t(whyKey(st.why, st.paused), { app: '' })
        : t('files.androidShare.pickDetail');
  return (
    <WindowSheet>{(area) => (
      <ChoiceDialog area={area} handsDeny="never" title={t('files.androidShare.pickTitle')} detail={detail}
        choices={st.rows.map((r) => ({ id: r.pkg, label: r.name }))} dflt="cancel" cancelLabel={t('files.cancel')}
        onChoose={(pkg) => { onClose(); shareWith(pkg, paths); }} onCancel={onClose} />
    )}</WindowSheet>
  );
}
