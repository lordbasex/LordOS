// The Windows warnings sheet of the installer (study §c2, "always say it"): W1 BitLocker, W2 Windows may encrypt by
// itself, W3 hibernated / Fast Startup, W4 needs a disk check. Each has its own "I have read this" switch, and the
// whole sheet is handsDeny 'never': no agent, Alma included, can read or tick it. With `summary` it is the red box
// above Install: the same texts, no switches. What applies comes from install-disks (warningsmodel.js).
import { View, Text, Button, Toggle, formatBytes, useTheme, useLocale, typeScale, DenyView, statusText } from '@lordos/sdk';
import { warningsFor, isAcked, toggleAck, efiErased, efiKey, efiAcked, efiElsewhere } from './warningsmodel.js';

const RED = '#ff453a';
const ORANGE = '#ff9f0a';
// product names stay out of the catalogues (tools/brand-check.mjs); the texts take them as variables, as Mail does
const NAMES = { win: 'Windows', ms: 'Microsoft' };
export const MAC = { mac: 'Mac', macos: 'macOS' };
export const ROOM = 20 * 1024 ** 3;       // the free space the text asks for: the installer needs 8 GB, a system in use more

function Warning({ w, disk, acks, onChange, summary }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const part = w.parts.length ? w.parts.join(', ') : disk.name;
  const on = isAcked(acks, disk, w.id);
  // the body's lines are paragraphs or the points of a list ("- " in the catalogue)
  const lines = tr(`installer.warn.${w.key}.body`, { part, count: w.parts.length || 1, ...NAMES }).split('\n').filter((l) => l.trim());
  return (
    <View style={{ gap: 6, paddingVertical: 4 }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text }}>{tr(`installer.warn.${w.key}.title`, NAMES)}</Text>
      {lines.map((l, i) => {
        const point = l.startsWith('- ');
        return (
          <View key={i} style={{ flexDirection: 'row', gap: 6, paddingStart: point ? 8 : 0 }}>
            {point ? <Text style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>•</Text> : null}
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{point ? l.slice(2) : l}</Text>
          </View>
        );
      })}
      {w.unknown ? <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.4 }}>{tr('installer.warn.unknown')}</Text> : null}
      {summary
        ? <Text style={{ fontSize: 12, color: on ? t.textDim : RED }}>{on ? tr('installer.warn.read') : tr('installer.warn.notRead')}</Text>
        : (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Toggle on={on} handsDeny="never" accessibilityLabel={tr(`installer.warn.${w.key}.toggle`, NAMES)}
              onChange={(v) => onChange && onChange(toggleAck(acks, disk, w.id, v))} />
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: t.text, textAlign: 'start' }}>{tr(`installer.warn.${w.key}.toggle`, NAMES)}</Text>
          </View>
        )}
    </View>
  );
}

// disk: install-disks' entry; acks: warningsmodel's state (ackState/syncAcks); onChange(newState).
export function Warnings({ disk, acks, onChange, summary = false }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const list = warningsFor(disk);
  if (!list.length) return null;
  return (
    <DenyView handsDeny="never" style={{ padding: 16, borderRadius: 10, gap: 8, border: `1px solid ${RED}`,
      backgroundColor: t.mode === 'dark' ? 'rgba(255,69,58,0.10)' : 'rgba(255,69,58,0.06)' }}>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 700, color: RED }}>
        {tr(summary ? 'installer.warn.summary' : 'installer.warn.heading', { disk: disk.path || disk.name, ...NAMES })}
      </Text>
      {list.map((w) => <Warning key={w.id} w={w} disk={disk} acks={acks} onChange={onChange} summary={summary} />)}
    </DenyView>
  );
}

// What install-run said the person has to know (diskmodel.js noticeOf), in words: above Install before anything is written,
// and on the last page once it is done. Nothing to tick: the disk stays as the person chose it.
export function Notices({ codes = [] }) {
  const t = useTheme();
  if (!codes.length) return null;
  return (
    <View style={{ padding: 16, borderRadius: 10, gap: 8, border: `1px solid ${ORANGE}`, backgroundColor: 'rgba(255,159,10,0.08)' }}>
      {codes.map((c) => <Text key={c} style={{ fontSize: 12, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{statusText(c)}</Text>)}
    </View>
  );
}

// A MacBook Pro with a T1 chip: the choice erases the EFI partition its Touch Bar, camera and light sensor start from.
// First how to keep them (the free space, one press away when there is some), then a tick of its own, the person's alone.
// On a disk that isn't expected to hold those files (efiElsewhere) nothing is lost: it says where they are, and asks.
// `ack` / onChange(ack): warningsmodel's efiKey; `summary`: the red box above Install, without the tick.
export function AppleEfiWarning({ disk, mode, erased, ack, onChange, onUseFree, summary = false }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const hit = efiErased(disk, mode, erased);
  if (!hit) return null;
  const on = efiAcked(disk, mode, erased, ack);
  const line = { fontSize: 12, color: t.text, lineHeight: 1.4, textAlign: 'start' };
  const other = efiElsewhere(disk);
  const color = other ? ORANGE : RED;
  const toggle = tr(other ? 'installer.t1.otherToggle' : 'installer.t1.toggle', MAC);
  const keep = other ? '' : mode === 'manual' ? tr('installer.t1.keepManual', { part: hit.join(', ') })
    : disk.freeOk ? tr('installer.t1.keepFree', { option: tr('installer.disk.modeFree') })
      : disk.freeWhy === 'install.free.noRoom' ? tr('installer.t1.noFree', { option: tr('installer.disk.modeFree') }) : '';
  return (
    <DenyView handsDeny="never" style={{ padding: 16, borderRadius: 10, gap: 8, border: `1px solid ${color}`,
      backgroundColor: other ? 'rgba(255,159,10,0.08)' : t.mode === 'dark' ? 'rgba(255,69,58,0.10)' : 'rgba(255,69,58,0.06)' }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 700, color: other ? t.text : RED, lineHeight: 1.35, textAlign: 'start' }}>{tr(other ? 'installer.t1.otherTitle' : 'installer.t1.title', MAC)}</Text>
      <Text style={line}>{tr(other ? 'installer.t1.otherWhy' : 'installer.t1.why', MAC)}</Text>
      {other ? null : <Text style={line}>{tr('installer.t1.back', MAC)}</Text>}
      {summary ? <Text style={{ fontSize: 12, color: on ? t.textDim : RED, textAlign: 'start' }}>{on ? tr('installer.warn.read') : tr('installer.warn.notRead')}</Text> : (
        <View style={{ gap: 8 }}>
          {keep ? <Text style={{ ...line, fontWeight: 600 }}>{keep}</Text> : null}
          {!other && mode === 'erase' && disk.freeOk ? <Button small primary label={tr('installer.disk.modeFree')} onClick={onUseFree} style={{ alignSelf: 'flex-start' }} /> : null}
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Toggle on={on} handsDeny="never" accessibilityLabel={toggle}
              onChange={(v) => onChange && onChange(v ? efiKey(disk, mode, erased) : '')} />
            <Text style={{ ...line, flex: 1, minWidth: 0 }}>{toggle}</Text>
          </View>
        </View>
      )}
    </DenyView>
  );
}
