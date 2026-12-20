// Recovered.jsx — the drafts that never reached the server (docs/MAIL.md "Drafts never lose text"): when Mail opens,
// the recovery copies no compose window owns (draftstore.js) are offered above the list. Open continues the draft in
// a compose window (which saves it on the server and then drops the copy); Discard asks once more and removes it.
import { View, Text, Button, useTheme, t, formatTime } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { compose } from './actions.js';
import { draftOfEntry } from './draftmodel.js';
import { pendingRecovery, dropRecovery } from './draftstore.js';

export function RecoveredDrafts() {
  const th = useTheme();
  const [offers, setOffers] = useState([]);
  const [sure, setSure] = useState(null);
  // Read when Mail opens and again every few seconds: a compose window closed while the server could not be reached
  // leaves its copy while Mail is open, and it was only offered at the next start (QA ws226). What the person just
  // opened or discarded here is not shown again by a read that was on its way.
  const hidden = useRef(new Map()).current;
  useEffect(() => {
    let live = true;
    const read = () => pendingRecovery().then((o) => {
      if (!live) return;
      const now = Date.now();
      for (const [k, at] of hidden) if (now - at > 60000) hidden.delete(k);
      const list = o.filter((x) => !hidden.has(`${x.slot}|${x.at}`));
      setOffers((old) => (JSON.stringify(old.map((x) => [x.slot, x.at])) === JSON.stringify(list.map((x) => [x.slot, x.at])) ? old : list));
    }).catch(() => {});
    read();
    const id = setInterval(read, 8000);
    return () => { live = false; clearInterval(id); };
  }, []);
  if (!offers.length) return null;
  const gone = (slot) => { const o = offers.find((x) => x.slot === slot); if (o) hidden.set(`${o.slot}|${o.at}`, Date.now()); setOffers((l) => l.filter((x) => x.slot !== slot)); };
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
          {/* final (QA Round 11, HF-1 sweep): dropping a recovered unsent message for good is the person's own press */}
          <Button small final label={sure === o.slot ? t('mail.recover.discardSure') : t('mail.recover.discard')}
            onClick={() => {
              if (sure !== o.slot) { setSure(o.slot); return; }
              setSure(null);
              gone(o.slot);
              // a removal that failed shows the copy again at the next read, never a strip that says it is gone (QA R13 MD-1)
              const key = `${o.slot}|${o.at}`;
              dropRecovery(o.slot).then((ok) => { if (!ok) hidden.delete(key); });
            }} />
        </View>
      ))}
    </View>
  );
}
