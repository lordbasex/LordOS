// Settings → General (machine and software details) and Updates (Debian and LordOS).
import {
  View, Text, Button, useTheme, useLocale, useSystemInfo, useServerStats, memUsedKB, lordosVersion, screen, formatBytes, formatDuration, formatNumber,
  admin, wm, availableUpgrades, LordOSLogo, LordOSWordmark, spacing, typeScale, Toggle,
} from '@lordos/sdk';
import { useState, version as reactVersion } from 'react';
import { Stack, Section, ValueRow, Note, Message, Actions, SettingRow } from './ui.jsx';

// Card with "key … value" rows (kept for other pages that list details).
export function Card({ title, rows }) {
  return (
    <Section title={title}>
      {rows.filter(Boolean).map(([k, v]) => <ValueRow key={k} label={k} value={v} />)}
    </Section>
  );
}

// lord-sessiond's memory pressure guard (server/src/sec/memguard.h): off by default; the closed admin action memory-guard
// writes /etc/lordos/memory-guard, lord.power.memoryGuard() reads it back.
function MemoryGuard({ tr }) {
  const has = typeof lord !== 'undefined' && lord.power && typeof lord.power.memoryGuard === 'function';
  const [on, setOn] = useState(() => (has ? lord.power.memoryGuard() : false));
  const [err, setErr] = useState('');
  if (!has) return null;
  const isAdmin = admin.available();
  const set = (v) => {
    setOn(v);
    admin.run('memory-guard', v ? 'on' : 'off').then(() => { setOn(lord.power.memoryGuard()); setErr(''); }, (e) => { setOn(lord.power.memoryGuard()); setErr(e.message); });
  };
  return (
    <Section title={tr('settings.general.memory')} footer={err || (isAdmin ? tr('settings.general.memoryGuardHint') : tr('settings.general.memoryGuardNeedAdmin'))}>
      <SettingRow label={tr('settings.general.memoryGuard')} disabled={!isAdmin}>
        <Toggle small on={on} onChange={(v) => isAdmin && set(v)} />
      </SettingRow>
    </Section>
  );
}

export function General() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const info = useSystemInfo(5000);
  const st = useServerStats(3000);
  const cpu = info.cpu.replace(/\(R\)|\(TM\)|CPU|Processor/g, '').replace(/\s+/g, ' ').trim();
  const ver = lordosVersion(info);
  return (
    <Stack>
      <View style={{ alignItems: 'center', gap: spacing.xs, paddingTop: spacing.xs }}>
        <LordOSLogo size={72} />
        <View style={{ marginTop: spacing.s }}><LordOSWordmark size={typeScale.largeTitle} crown={false} /></View>
        <Text style={{ fontSize: typeScale.callout, color: t.textDim }}>{ver.channel ? tr('about.versionChannel', { v: ver.version, channel: ver.channel }) : tr('about.version', { v: ver.version })}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{`${info.hostname} · ${info.os}`}</Text>
      </View>
      <Card title={tr('settings.general.machine')} rows={[
        [tr('settings.general.name'), info.hostname],
        [tr('about.cpu'), tr('about.cpuValue', { cpu: cpu.slice(0, 44) || tr('about.cpuUnknown'), count: info.cores })],
        [tr('about.memory'), tr('shell.cc.memDetail', { used: formatBytes(memUsedKB(info) * 1024), total: formatBytes(info.memTotalKB * 1024) })],
        info.diskTotal ? [tr('settings.general.storage'), tr('settings.general.storageValue', { free: formatBytes(info.diskFree), total: formatBytes(info.diskTotal) })] : null,
        [tr('about.display'), `${screen.width} × ${screen.height}`],
        [tr('about.uptime'), formatDuration(info.uptime)],
      ]} />
      <Card title={tr('settings.general.software')} rows={[
        ['LordOS', ver.channel ? `${ver.version} ${ver.channel}` : ver.version],
        ver.build ? [tr('about.buildLabel'), ver.build] : null,
        [tr('about.os'), info.os],
        [tr('about.kernel'), `${info.kernel} (${info.arch})`],
        [tr('about.server'), 'lord-server (C · DRM/KMS · evdev · Wayland)'],
        [tr('about.engine'), `QuickJS + React ${reactVersion}`],
        [tr('about.ram'), `${formatNumber(st.rssKB / 1024, 1)} MB (JS ${formatNumber(st.jsKB / 1024, 1)} MB)`],
      ]} />
      <MemoryGuard tr={tr} />
    </Stack>
  );
}

export function Updates() {
  const { t: tr, formatDate } = useLocale();
  const [busy, setBusy] = useState(false);
  const [msg, setMsg] = useState(null);
  const pkg = typeof lord.pkg !== 'undefined' && lord.pkg.available();
  const ups = pkg ? availableUpgrades() : [];
  const at = pkg ? lord.pkg.lastUpdate() : 0;
  const check = () => {
    setBusy(true);
    admin.run('pkg-update').then(() => setMsg({ ok: true, text: tr('settings.updates.checked') }), (e) => setMsg({ ok: false, text: e.message }))
      .finally(() => setBusy(false));
  };
  return (
    <Stack>
      <Section footer={tr('settings.updates.hint')}>
        <ValueRow label={tr('settings.updates.debian')} value={ups.length ? tr('settings.updates.available', { count: ups.length }) : tr('settings.updates.none')} />
        <ValueRow label={tr('settings.updates.last')} value={at ? formatDate(new Date(at * 1000), 'long') : '—'} />
      </Section>
      <Actions>
        <Button label={busy ? tr('settings.updates.checking') : tr('settings.updates.check')} onClick={() => !busy && admin.available() && check()} />
        <Button primary label={tr('settings.updates.open')} onClick={() => wm.open('store', { args: { page: 'updates' } })} />
      </Actions>
      <Message msg={msg} />
      {!admin.available() && <Note tone="warn">{tr('settings.admin.unavailable')}</Note>}
    </Stack>
  );
}
