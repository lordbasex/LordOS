// Recovered.jsx — the drafts that never reached the server (docs/MAIL.md "Drafts never lose text"): when Mail opens,
// the recovery copies no compose window owns (draftstore.js) are offered above the list. Open continues the draft in
// a compose window (which saves it on the server and then drops the copy); Discard asks once more and removes it.
import { View, Text, Button, useTheme, t, formatTime } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { compose } from './actions.js';
import { draftOfEntry } from './draftmodel.js';
import { pendingRecovery, dropRecovery } from './draftstore.js';

export function RecoveredDrafts() {
  const th = useTheme();
  const [offers, setOffers] = useState([]);
  const [sure, setSure] = useState(null);
  useEffect(() => {
    let live = true;
    pendingRecovery().then((o) => { if (live) setOffers(o); }).catch(() => {});
    return () => { live = false; };
  }, []);
  if (!offers.length) return null;
  const gone = (slot) => setOffers((l) => l.filter((x) => x.slot !== slot));
  return (
    <View accessibilityRole="alert" style={{ paddingHorizontal: 12, paddingVertical: 8, gap: 6, backgroundColor: th.sidebarBg, borderBottomWidth: 1, borderBottomColor: th.separator }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.recover.title', { count: offers.length })}</Text>
      {offers.slice(0, 6).map((o) => (
        <View key={o.slot} style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
          <View style={{ flex: 1, minWidth: 0 }}>
            <Text style={{ fontSize: 12, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>
              {`${o.subject || t('mail.noSubject')}${o.to.length ? ` · ${o.to.slice(0, 3).join(', ')}` : ''}${o.at ? ` · ${formatTime(new Date(o.at))}` : ''}`}
            </Text>
            {o.lost ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.recover.lost')}</Text> : null}
          </View>
          <Button small primary label={t('mail.att.open')} onClick={() => { compose(draftOfEntry(o.entry, o.slot)); gone(o.slot); }} />
          <Button small label={sure === o.slot ? t('mail.recover.discardSure') : t('mail.recover.discard')}
            onClick={() => { if (sure !== o.slot) { setSure(o.slot); return; } dropRecovery(o.slot); setSure(null); gone(o.slot); }} />
        </View>
      ))}
    </View>
  );
}
