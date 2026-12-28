// settings.jsx — Backups' third page: what is common to every job.
import { View, ScrollView, GroupBox, Toggle, useSettings, menuBarPrefs, menuBarPatch, backup, t as tr } from '@lordos/sdk';
import { useState } from 'react';
import { Row, Label, Problem, thrown } from './parts.jsx';

function Switch({ title, detail, on, onChange }) {
  return (
    <Row style={{ minHeight: 52, gap: 14, paddingVertical: 9 }}>
      <View style={{ flex: 1, minWidth: 0, gap: 2 }}><Label weight={500}>{title}</Label><Label dim size={12}>{detail}</Label></View>
      <Toggle small final accessibilityLabel={title} on={on} onChange={onChange} />
    </Row>
  );
}

export function Settings({ cfg, onSaved }) {
  const [prefs, setPrefs] = useSettings();        // settings.menuBar.backup: the item by the clock (sdk/backupstatus.jsx)
  const [err, setErr] = useState('');
  const battery = (v) => { setErr(''); try { backup.configure({ ...backup.config({ jobs: true }), pauseOnBattery: v }); onSaved(); } catch (e) { setErr(thrown(e)); } };
  return (
    <ScrollView style={{ flex: 1 }}>
      <View style={{ alignItems: 'center', paddingHorizontal: 22, paddingVertical: 22 }}>
        <View style={{ width: '100%', maxWidth: 680, gap: 22 }}>
          <GroupBox title={tr('backup.set.when')}>
            <Switch title={tr('backup.battery')} detail={tr('backup.set.batteryIs')} on={cfg.pauseOnBattery !== false} onChange={battery} />
          </GroupBox>
          {/* the item by the clock; off until turned on; the same key as Settings → Desktop & Dock → Menu Bar */}
          <GroupBox title={tr('backup.set.bar')}>
            <Switch title={tr('backup.menuBar')} detail={tr('backup.menuBarHint')} on={menuBarPrefs(prefs).backup} onChange={(v) => setPrefs(menuBarPatch(prefs, 'backup', v))} />
          </GroupBox>
          <GroupBox title={tr('backup.set.keep')}>
            <Row style={{ paddingVertical: 11 }}><Label dim size={12} style={{ flex: 1 }}>{tr('backup.set.keepIs')}</Label></Row>
          </GroupBox>
          {err ? <Problem>{err}</Problem> : null}
        </View>
      </View>
    </ScrollView>
  );
}
