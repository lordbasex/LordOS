// androidpages.js — the Store's "Android apps" section (LordOS-bridge docs/ANDROID.md §3.1 and §4, mockup 4): a heading,
// the banner with the crown, the catalog as cards with Install / Open / Update (each icon in LordOS's native format with
// the green "A" badge, sdk/androidicon.js) and the line naming the sources and Google's trademark. The catalog, the
// installed apps and the jobs come from the bridge's source (sdk/android.js); the rules from sdk/androidmodel.js. The
// section is listed only when that source is there (androidState.available): LordOS has no native call for it yet
// (hooks X7 and X10, for the maintainer's review), so on a system without it the sidebar keeps "Android apps · Soon".
import { createElement as h } from 'react';
import { View, Text, Image, Button, useTheme, useStore, androidModel as M, androidState, androidInstall, androidLaunch, androidTurnOn, AndroidAppIcon,
  typeScale, spacing, t, direction } from '@lordos/sdk';
import { Card, CardGrid } from './ui.js';

export const useAndroid = () => useStore(androidState);

function Banner() {
  const rtl = direction() === 'rtl';
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.xl, padding: spacing.xxl, borderRadius: 14, minHeight: 150,
    background: `linear-gradient(${rtl ? 270 : 90}deg, #1e7bf2, #6a3fe0)` } },
  h(Image, { src: 'asset:icons/lordos-crown-512.png', style: { width: 86, height: 86, objectFit: 'contain' } }),
  h(View, { style: { flex: 1, minWidth: 0, gap: 6 } },
    h(Text, { style: { fontSize: 20, fontWeight: 700, color: '#ffffff', textAlign: 'start' } }, t('store.android.bannerTitle')),
    h(Text, { style: { fontSize: typeScale.body, color: 'rgba(255,255,255,0.88)', textAlign: 'start' } }, t('store.android.bannerBody'))));
}

function Action({ app, action }) {
  const run = () => {
    if (action.id === 'turn-on') return androidTurnOn();
    if (action.id === 'install' || action.id === 'update') return androidInstall(app);
    if (action.id === 'open') return androidLaunch(app.id);
    return null;
  };
  const busy = action.id === 'busy', off = action.id === 'unavailable';
  return h(Button, { small: true, primary: !off, label: t(action.key), disabled: busy || off, busy, onClick: (e) => { e?.stopPropagation?.(); run(); } });
}

// The section's page: query filters the cards by name, summary or package.
export function AndroidPage({ query = '' }) {
  const th = useTheme();
  const s = useAndroid();
  const cards = M.storeCards(s, query);
  return h(View, { style: { gap: spacing.xl } },
    h(View, { style: { gap: 4 } },
      h(Text, { style: { fontSize: 26, fontWeight: 700, color: th.text, textAlign: 'start' } }, t('store.src.android')),
      h(Text, { style: { fontSize: typeScale.body, color: th.textDim, textAlign: 'start' } }, t('store.android.subtitle'))),
    query.trim() ? null : h(Banner),
    cards.length
      ? h(CardGrid, null, cards.map(({ app, action }) => h(Card, {
        key: `${app.repo}:${app.id}`,
        icon: h(AndroidAppIcon, { size: 52, path: app.iconPath || '', name: app.name || app.id }),
        name: app.name || app.id,
        kind: app.category || '',
        summary: app.summary || '',
        action: h(Action, { app, action }),
      })))
      : h(Text, { style: { fontSize: typeScale.body, color: th.textDim, textAlign: 'start' } }, t('store.android.empty')),
    h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, textAlign: 'start', lineHeight: 1.45 } }, t('store.android.sources')));
}
