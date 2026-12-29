// Install LordOS: a wizard that installs the live system (ISO) on the disk.
// It only shows up in the live session ("live": true in the manifest). What needs root is done by
// the administration helper with closed actions (server/src/install): install-disks, install-run
// (validates everything again on the root side) and install-reboot. See docs/ISO.md.
// On the OVA image's first boot the same wizard, without the disk, makes the person's account on the
// running system (install-account): lord.system.info().firstAccount.
import {
  View, Text, Button, TextInput, PasswordField, usePassword, samePasswords, ScrollView, Toggle, Segmented, SearchField, Hairline, GroupBox, FormRow, MenuButton, Dropdown, Slider, ConfirmDialog, useTheme, useLocale, useStore, createStore,
  admin, keyboard, languages, setLanguage, formatBytes, locale, regionOf, localeOf, regionCountry, localeLanguage, regionOfLanguage, tOptional, uiLanguageName, wm, useAppWindow, useSystemInfo, typeScale, statusText, errorText, Alma,
  useSidebar, SidebarToggle, SidebarOverlay, SkinHeader, appName, getApp, LanguagePicker, macWifiAsked,
} from '@lordos/sdk';
import { useEffect, useState } from 'react';
import {
  emptyManual, mountsFor, mountsForNew, canKeep, setPart, addPartition, editAdded, removeAdded, resizeAdded, maxMibOf, placeIn, parseSize, fsChoices, fixedFs, firmwareOf,
  rows as manualRows, review as manualReview, planFields, typedAll, BIOS_GRUB,
} from './manualmodel.js';
import { TEMPLATES, spaces as tplSpaces, applyTemplate } from './templates.js';
import { diskCollector, dryCollector, dryMessage, busyReason } from './diskmodel.js';
// Windows / BitLocker warnings (agent C: warnings.jsx + warningsmodel.js, /var/tmp/lordos-install/winprobe.md): one
// "I have read this" switch each, person-only; Next and Install stay off until every one is ticked.
import { Warnings, AppleEfiWarning, MAC, ROOM } from './warnings.jsx';
import { ackState, syncAcks, allAcked, acksForPlan, efiAcked, efiField, macRoom } from './warningsmodel.js';
import { compareNames } from '../../sdk/collate.js';

export function Icon({ size: s }) {
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(180deg, #5eead4, #0f766e)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, alignItems: 'center' }}>
      {/* down arrow */}
      <View style={{ position: 'absolute', top: s * 0.14, left: s * 0.44, width: s * 0.12, height: s * 0.3, borderRadius: s * 0.03, backgroundColor: '#fff' }} />
      <View style={{ position: 'absolute', top: s * 0.38, left: s * 0.35, width: s * 0.3, height: s * 0.09, borderRadius: s * 0.045, backgroundColor: '#fff' }} />
      <View style={{ position: 'absolute', top: s * 0.45, left: s * 0.42, width: s * 0.16, height: s * 0.07, borderRadius: s * 0.035, backgroundColor: '#fff' }} />
      {/* the disk */}
      <View style={{ position: 'absolute', bottom: s * 0.14, left: s * 0.16, right: s * 0.16, height: s * 0.22, borderRadius: s * 0.06, backgroundColor: '#fff' }}>
        <View style={{ position: 'absolute', right: s * 0.07, top: s * 0.08, width: s * 0.06, height: s * 0.06, borderRadius: s * 0.03, backgroundColor: '#22c55e' }} />
        <View style={{ position: 'absolute', left: s * 0.07, top: s * 0.095, width: s * 0.3, height: s * 0.03, borderRadius: s * 0.015, backgroundColor: '#99f6e4' }} />
      </View>
    </View>
  );
}

// Wizard state: it survives the UI remounting when the language changes.
const wiz = createStore({
  step: 0, lang: '', region: '', zone: '', kb: null, disk: null, mode: 'erase', confirmDisk: '', confirmBox: false, confirmFree: false, swap: 2048,
  manual: emptyManual(), confirmManual: false, typed: {}, tpl: '', space: '', acks: null, efiAck: '', dry: null, asking: false, passAgain: false,
  fullname: '', user: '', userEdited: false, host: '', hostEdited: false,
  progress: null, log: [], error: null, done: false,
});
const set = (p) => wiz.set((s) => ({ ...s, ...p }));

const RE_USER = /^[a-z_][a-z0-9_-]{0,31}$/;
const RE_HOST = /^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$/;
const RESERVED = ['root', 'daemon', 'bin', 'sys', 'sync', 'games', 'man', 'lp', 'mail', 'news', 'uucp', 'proxy', 'www-data',
  'backup', 'list', 'irc', 'nobody', 'systemd-network', 'messagebus', 'pipewire', 'sudo', 'admin'];
const ascii = (s) => s.normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase();
const suggestUser = (full) => (ascii(full).split(/\s+/)[0] || '').replace(/[^a-z0-9_-]/g, '').slice(0, 32);

const FIRST_ACCOUNT = (() => { try { return !!lord.system.info().firstAccount; } catch (e) { return false; } })();
const STEPS = ['welcome', 'language', 'keyboard', ...(FIRST_ACCOUNT ? [] : ['disk']), 'user', 'summary', 'install'];

function Card({ children, style }) {
  const t = useTheme();
  return <View style={[{ padding: 16, borderRadius: 10, backgroundColor: t.hover, border: `1px solid ${t.separator}`, gap: 8 }, style]}>{children}</View>;
}

function Field({ label, children, hint, error }) {
  const t = useTheme();
  return (
    <View style={{ gap: 6, marginBottom: 16 }}>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{label}</Text>
      {children}
      {error ? <Text style={{ fontSize: typeScale.caption, color: '#ff453a', lineHeight: 1.35 }}>{error}</Text>
        : hint ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35 }}>{hint}</Text> : null}
    </View>
  );
}

// A list with search (regions, zones, layouts).
function Pick({ items, value, onPick, placeholder, height = 170, limit = 300 }) {
  const t = useTheme();
  const [q, setQ] = useState('');
  const n = q.trim().toLowerCase();
  const shown = (n ? items.filter(([id, label]) => `${id} ${label}`.toLowerCase().includes(n)) : items).slice(0, limit);
  return (
    <View style={{ gap: 6 }}>
      <SearchField value={q} onChange={setQ} placeholder={placeholder} />
      <View style={{ height, borderRadius: 8, border: `1px solid ${t.separator}`, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.02)' }}>
        <ScrollView style={{ padding: 4 }}>
          {shown.map(([id, label]) => (
            <View key={id} onClick={() => onPick(id)} style={{ height: 24, justifyContent: 'center', paddingHorizontal: 8, borderRadius: 5,
              backgroundColor: id === value ? t.accent : 'transparent' }}>
              <Text style={{ fontSize: typeScale.callout, color: id === value ? '#fff' : t.text, whiteSpace: 'nowrap' }}>{label}</Text>
            </View>
          ))}
        </ScrollView>
      </View>
    </View>
  );
}

// ---- steps ----

function Welcome() {
  const t = useTheme();
  const { t: tr } = useLocale();
  return (
    <View style={{ alignItems: 'center', gap: 12, paddingTop: 32 }}>
      <Alma pose="wave" size={128} />
      <Text style={{ fontSize: 26, fontWeight: 600, color: t.text, marginTop: 8 }}>{tr('installer.welcome.title')}</Text>
      <Text style={{ fontSize: 13, color: t.textDim, textAlign: 'center', maxWidth: 480, lineHeight: 1.45 }}>{tr(FIRST_ACCOUNT ? 'installer.account.welcome' : 'installer.welcome.text')}</Text>
      {!admin.available() && <Text style={{ fontSize: 12, color: '#ff453a' }}>{tr('installer.needAdmin')}</Text>}
    </View>
  );
}

function Language() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const langs = languages();
  const [locales] = useState(() => [...new Set(lord.locale.available().map((l) => regionOf(l.name)))]);
  const [zones] = useState(() => lord.time.zones().sort((a, b) => (a === 'UTC' ? -1 : b === 'UTC' ? 1 : a.localeCompare(b))));
  const lang = s.lang || locale.get().lang;
  // "United Kingdom · en_GB": found by the country's name too (#53); zh-Hans and zh-Hant list the zh_ regions
  const regions = locales.filter((r) => r.startsWith(`${localeLanguage(lang)}_`))
    .map((r) => { const cc = regionCountry(r), name = cc ? tOptional(`countries.${cc}`) : ''; return [r, name ? `${name} · ${r}` : r]; })
    .sort((a, b) => compareNames(a[1], b[1]));
  return (
    <View>
      <Field label={tr('installer.language.language')}>
        {/* the SDK's language list (sdk/langpicker.jsx, as on the login screen and in Settings): found by its own name, its
            English one, its name in the language shown and its code; ↑ ↓ and Enter; the chosen one is highlighted */}
        <LanguagePicker groups={[{ key: 'all', items: langs.map((l) => ({ id: l.id, name: l.name, english: l.english, local: uiLanguageName(l.id, tOptional) })) }]}
          value={lang} uiLang={lang} height={112} rowHeight={26} checkMarks={false} placeholder={tr('installer.language.search')} emptyText={tr('installer.language.none')}
          listStyle={{ borderRadius: 8, border: `1px solid ${t.separator}`, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.02)' }}
          onPick={(id) => { set({ lang: id, region: '' }); setLanguage(id); }} />
      </Field>
      <View style={{ flexDirection: 'row', gap: 16 }}>
        <View style={{ flex: 1, minWidth: 0 }}>
          <Field label={tr('installer.language.region')} hint={tr('installer.language.regionHint')}>
            <Pick items={regions} value={s.region} onPick={(region) => set({ region })} placeholder={tr('installer.search')} height={116} />
          </Field>
        </View>
        <View style={{ flex: 1, minWidth: 0 }}>
          <Field label={tr('installer.language.zone')}>
            <Pick items={zones.map((z) => [z, z.replace(/_/g, ' ')])} value={s.zone} onPick={(zone) => set({ zone })} placeholder={tr('installer.search')} height={116}
              limit={zones.length} />
          </Field>
        </View>
      </View>
    </View>
  );
}

function Keyboard() {
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const [sample, setSample] = useState('');
  const all = keyboard.list();
  const cur = s.kb || keyboard.active() || { layout: 'us', variant: '' };
  const id = cur.variant ? `${cur.layout}(${cur.variant})` : cur.layout;
  const all2 = all.flatMap((l) => [[l.id, l.name], ...l.variants.map((v) => [`${l.id}(${v.id})`, `${l.name} — ${v.name}`])]);
  const items = [...all2.filter(([k]) => k === id), ...all2.filter(([k]) => k !== id)];   // the current one first
  const pick = (v) => {
    const m = /^([\w-]+)(?:\(([\w-]+)\))?$/.exec(v);
    if (!m) return;
    const kb = { layout: m[1], variant: m[2] || '' };
    set({ kb });
    keyboard.set([kb]);                  // also in the live session, to try it
  };
  return (
    <View>
      <Field label={tr('installer.keyboard.layout')}>
        <Pick items={items} value={id} onPick={pick} placeholder={tr('installer.search')} height={230} />
      </Field>
      <Field label={tr('installer.keyboard.test')}>
        <TextInput value={sample} onChange={setSample} placeholder={tr('installer.keyboard.testHint')} />
      </Field>
    </View>
  );
}

// ---- what is on a partition, in words (install-disks: fs, label, the Windows probe's `win`, an `os` name when the root side reads one) ----

const MIB_B = 1024 * 1024;
const fsName = (fs) => (fs === 'vfat' ? 'FAT32' : fs || '');
const mountName = (m, tr) => (m === 'swap' ? tr('installer.mount.swap') : m === BIOS_GRUB ? tr('installer.mount.biosGrub') : m);
const MOUNT_KEY = { '/': 'root', '/home': 'home', '/boot': 'boot', '/boot/efi': 'efi', '/var': 'var', '/var/lib': 'varlib', '/var/log': 'varlog', '/srv': 'srv', '/opt': 'opt', swap: 'swap', [BIOS_GRUB]: 'bios' };
const ROLE_MOUNT = { root: '/', boot: '/boot', esp: '/boot/efi', home: '/home', var: '/var', varlib: '/var/lib', varlog: '/var/log', srv: '/srv', opt: '/opt', swap: 'swap', bios: BIOS_GRUB };
function osOf(p, tr) {
  if (p.os) return p.os;
  // the system's name is passed in, never in the catalogues (tools/brand-check.mjs; warnings.jsx does the same)
  if (p.win) return tr(`installer.os.${{ windows: 'windows', recovery: 'recovery', encrypted: 'bitlocker', data: 'windowsData' }[p.win] || 'windowsData'}`, { win: 'Windows' });
  if (p.fstype === 'BitLocker') return tr('installer.os.bitlocker');
  if (p.biosboot) return tr('installer.os.biosGrub');
  if (p.esp) return tr('installer.os.esp');
  return '';
}
const partBytes = (d, p) => (p.start != null && d.lsec ? (p.end - p.start + 1) * d.lsec : p.size);
// "sda3 · 93 GB · ext4 · Zorin OS 17"
const partText = (d, p, tr) => [...new Set([p.name, formatBytes(partBytes(d, p)), fsName(p.fs || p.fstype), p.label, osOf(p, tr)].filter(Boolean))].join(' · ');
// a validation problem: the root side's own code (errors.json) or the editor's sentence (installer.check.*)
// a refused mode's reason; "in use" names the partition and what holds it when install-disks says (#333)
const whyText = (d, why, tr) => { const b = busyReason(d, why); return b ? tr(b.key, b.vars) : errorText(why); };
const checkText = (e, tr) => (e.code.startsWith('install.') ? errorText(e.code)
  : tr(`installer.${e.code}`, { ...e.vars, ...(e.vars.min != null ? { min: formatBytes(e.vars.min) } : {}), ...(e.vars.mount ? { mount: mountName(e.vars.mount, tr) } : {}) }));

// Every write of a manual plan, as the person reads it, in order (the disk step and the summary).
export function manualChanges(d, m, tr) {
  return manualReview(d, m, 0).changes.map((c) => {
    if (c.kind === 'delete') return tr('installer.manual.ch.delete', { part: partText(d, c.part, tr) });
    if (c.kind === 'create') return c.mount === BIOS_GRUB ? tr('installer.ch.createBios')
      : tr('installer.ch.create', { size: formatBytes(c.bytes), mount: mountName(c.mount, tr), fs: fsName(c.fs) });
    if (c.kind === 'format') return tr('installer.ch.format', { part: partText(d, c.part, tr), mount: mountName(c.mount, tr), fs: fsName(c.fs) });
    if (c.kind === 'reuse') return tr('installer.ch.reuse', { part: partText(d, c.part, tr), mount: mountName(c.mount, tr) });
    if (c.kind === 'newTable') return tr('installer.ch.newTable', { disk: d.path });
    if (c.kind === 'bootcode') return tr('installer.ch.bootcode', { disk: d.path });
    // a 32-bit EFI (install-disks: efi32) gets no entry in the boot order, so none is promised
    return d.efi32 === true ? tr('installer.dry.efi', { folder: 'EFI/LordOS, EFI/BOOT', dev: mountName('/boot/efi', tr) }) : tr('installer.ch.efi');
  });
}

// Making room with Disks (maintainer, 2026-12-05): Disks runs on the live system too; the person changes a partition's
// size there and comes back. Refresh reads the disks again (a changed table starts a new plan: what was planned
// may no longer fit). The installer stays person-only; Disks is its own window.
let reloadDisks = () => {};
function RoomHelp({ textKey, disk }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const app = appName(getApp('disks'));
  const text = tr(textKey, { app, refresh: tr('installer.adv.refresh') });
  return (
    <View style={{ gap: 6 }}>
      <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.35 }}>{text}</Text>
      <View style={{ flexDirection: 'row', gap: 8 }}>
        <Button small label={tr('installer.adv.openDisks', { app })} onClick={() => wm.open('disks', disk ? { args: { disk, nonce: Date.now() } } : undefined)} />
        <Button small label={tr('installer.adv.refresh')} onClick={() => reloadDisks()} />
      </View>
    </View>
  );
}

function DiskStep() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const [disks, setDisks] = useState(null);
  const [err, setErr] = useState(null);
  const [unreadable, setUnreadable] = useState(0);
  const fresh = (d) => ({ disk: d, mode: d?.freeOk ? 'free' : 'erase', confirmDisk: '', confirmBox: false, confirmFree: false, manual: emptyManual(), confirmManual: false, swap: 2048,
    typed: {}, tpl: '', space: '', acks: d ? ackState(d) : null, efiAck: '', dry: null });
  const load = () => {
    const list = diskCollector();
    setDisks(null);
    setErr(null);
    setUnreadable(0);
    admin.run('install-disks', '', list.add, { quiet: true })
      .then(() => {
        const { disks: found, unreadable: bad } = list.result();
        setDisks(found);
        setUnreadable(bad);
        // a new look at the disk asks for a new confirmation: what was confirmed may have changed
        // (the same table, as when coming back from a later step: the plan stays, only the confirmations are asked again)
        const was = wiz.get().disk;
        const now = was && found.find((d) => d.name === was.name);
        if (was && now && now.usable && now.tableTag && now.tableTag === was.tableTag && wiz.get().mode !== 'erase') {
          set({ disk: now, confirmDisk: '', confirmBox: false, confirmFree: false, confirmManual: false, efiAck: '', typed: {}, dry: null });
        } else if (was) set(fresh(now && now.usable ? now : null));
      }, (e) => { setErr(e.message); setDisks([]); });
  };
  useEffect(load, []);
  reloadDisks = load;
  const pickMode = (mode) => set({ mode, confirmDisk: '', confirmBox: false, confirmFree: false, confirmManual: false, efiAck: '', dry: null });
  const content = (d) => (d.parts.length ? d.parts.map((p) => partText(d, p, tr)).join('  ·  ') : tr('installer.disk.empty'));
  const bios = s.disk && firmwareOf(s.disk) === 'bios' && !!s.disk.firmware;
  const mbr = s.disk && (s.disk.ptable === 'dos' || s.disk.ptable === 'hybrid');
  return (
    <View style={{ gap: 12 }}>
      {err && <Text style={{ fontSize: 12, color: '#ff453a' }}>{err}</Text>}
      {disks === null && <Text style={{ fontSize: 12, color: t.textDim }}>{tr('installer.disk.loading')}</Text>}
      {unreadable > 0 && <Text style={{ fontSize: 12, color: '#ff453a' }}>{tr('installer.disk.unreadable')}</Text>}
      {disks && disks.length === 0 && !err && !unreadable && <Text style={{ fontSize: 13, color: t.text }}>{tr('installer.disk.none')}</Text>}
      {(disks || []).map((d) => (
        <View key={d.name} onClick={() => d.usable && s.disk?.name !== d.name && set(fresh(d))}
          style={{ padding: 14, borderRadius: 10, gap: 4, opacity: d.usable ? 1 : 0.5,
            border: `2px solid ${s.disk?.name === d.name ? t.accent : t.separator}`, backgroundColor: t.hover }}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Text style={{ flex: 1, fontSize: typeScale.body, fontWeight: 600, color: t.text }}>{[d.vendor, d.model].filter(Boolean).join(' ') || d.name}</Text>
            <Text style={{ fontSize: 13, fontWeight: 600, color: t.text }}>{formatBytes(d.size)}</Text>
          </View>
          <Text style={{ fontSize: 11, color: t.textDim }}>{`${d.path} · ${d.transport.toUpperCase()}${d.removable ? ` · ${tr('installer.disk.removable')}` : ''}`}</Text>
          <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.4 }}>{content(d)}</Text>
          {!d.usable && <Text style={{ fontSize: 11, color: '#ff9f0a' }}>{d.listWhy ? errorText(d.listWhy) : tr('installer.disk.small')}</Text>}
        </View>
      ))}
      {bios && <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4 }}>{tr('installer.disk.biosNote')}</Text>}
      {mbr && <Text style={{ fontSize: typeScale.caption, color: '#ff9f0a', lineHeight: 1.4 }}>{tr('installer.disk.mbrHonest', { disk: s.disk.path })}</Text>}
      {/* the warnings sheet, one "I have read this" switch each (person-only), before Next */}
      {s.disk && <Warnings disk={s.disk} acks={syncAcks(s.acks, s.disk)} onChange={(acks) => set({ acks, dry: null })} />}
      {/* a MacBook Pro with a T1 chip and no room beside its own system: one text, with what to do there */}
      {macRoom(s.disk) && <Text style={{ fontSize: typeScale.caption, color: t.text, lineHeight: 1.4 }}>{tr('installer.t1.room', { size: formatBytes(ROOM), ...MAC })}</Text>}
      {s.disk && !mbr && !s.disk.freeOk && s.disk.freeWhy && s.disk.ptable !== 'none' && !macRoom(s.disk) && (
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35 }}>{tr('installer.disk.freeNo', { why: whyText(s.disk, s.disk.freeWhy, tr) })}</Text>
      )}
      {s.disk && !mbr && s.disk.freeWhy === 'install.free.noRoom' && s.disk.parts.length > 0 && !macRoom(s.disk) && <RoomHelp textKey="installer.disk.makeRoom" disk={s.disk.name} />}
      {s.disk && !mbr && !s.disk.manualOk && s.disk.manualWhy && (
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35 }}>{tr('installer.manual.none', { why: whyText(s.disk, s.disk.manualWhy, tr) })}</Text>
      )}
      {s.disk && (s.disk.freeOk || s.disk.manualOk) && (
        <Field label={tr('installer.disk.modeLabel')}>
          <Segmented value={s.mode} onChange={pickMode}
            options={[...(s.disk.freeOk ? [['free', tr('installer.disk.modeFree')]] : []), ...(s.disk.manualOk ? [['manual', tr('installer.disk.modeAdvanced')]] : []),
              ['erase', tr('installer.disk.modeErase')]]} />
        </Field>
      )}
      {s.disk && s.mode === 'manual' && <ManualPanel />}
      {s.disk && s.mode === 'free' && (
        <Card style={{ borderColor: t.accent }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text }}>{tr('installer.disk.freeTitle', { disk: s.disk.path })}</Text>
          <Text style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{tr('installer.disk.freeText', { size: formatBytes(s.disk.freeBytes) })}</Text>
          {bios && s.disk.biosNeeded && <Text style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{tr('installer.disk.freeBiosNew')}</Text>}
          <Text style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{bios ? tr('installer.disk.freeKeepBios', { parts: content(s.disk) }) : tr('installer.disk.freeKeep', { parts: content(s.disk), esp: s.disk.espPart })}</Text>
          {(bios || s.disk.efi32 !== true) && <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.4 }}>{bios ? tr('installer.disk.freeBootBios', { disk: s.disk.path }) : tr('installer.disk.freeBoot')}</Text>}
          {/* (0.8.10, rc1 dual-boot test) beside Windows: it may take the boot order back, and its clock is in local time */}
          {!bios && (s.disk.parts || []).some((p) => p.win) && <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.4 }}>{tr('installer.disk.freeBootWindows', { win: 'Windows' })}</Text>}
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Toggle on={s.confirmFree} onChange={(confirmFree) => set({ confirmFree })} />
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: t.text }}>{tr('installer.disk.freeUnderstand')}</Text>
          </View>
          <SwapField />
        </Card>
      )}
      {/* a MacBook Pro with a T1 chip: what erasing its EFI partition turns off, and the free space offered first */}
      {s.disk && s.mode === 'erase' && <AppleEfiWarning disk={s.disk} mode="erase" ack={s.efiAck} onChange={(efiAck) => set({ efiAck, dry: null })} onUseFree={() => pickMode('free')} />}
      {s.disk && s.mode === 'erase' && (
        <Card style={{ borderColor: '#ff453a' }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: '#ff453a' }}>{tr('installer.disk.eraseTitle', { disk: s.disk.path })}</Text>
          <Text style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{tr('installer.disk.eraseText')}</Text>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Toggle on={s.confirmBox} onChange={(confirmBox) => set({ confirmBox })} />
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: t.text }}>{tr('installer.disk.understand')}</Text>
          </View>
          <Field label={tr('installer.disk.typeName', { name: s.disk.name })}>
            <TextInput value={s.confirmDisk} onChange={(confirmDisk) => set({ confirmDisk: confirmDisk.trim() })} placeholder={s.disk.name} />
          </Field>
          <SwapField />
        </Card>
      )}
      <Button label={tr('installer.disk.reload')} onClick={load} style={{ alignSelf: 'flex-start' }} />
    </View>
  );
}

// The swap file's size (a template may have chosen one that isn't among the usual four).
function SwapField() {
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const opts = [['0', tr('installer.disk.swapNone')], ...[2048, 4096, 8192, ...(![0, 2048, 4096, 8192].includes(s.swap) ? [s.swap] : [])]
    .sort((a, b) => a - b).map((v) => [String(v), formatBytes(v * MIB_B)])];
  return (
    <Field label={tr('installer.disk.swap')} hint={tr('installer.disk.swapHint')}>
      <Segmented value={String(s.swap)} onChange={(v) => set({ swap: Number(v) })} options={opts} />
    </Field>
  );
}

// ---- the advanced editor (docs/ISO.md, "Manual partitioning"; the model is manualmodel.js, the templates templates.js) ----

const SEG_COLOR = { '/': '#0a84ff', '/home': '#30d158', swap: '#bf5af2', '/boot/efi': '#ff9f0a', [BIOS_GRUB]: '#ff9f0a', '/boot': '#64d2ff',
  '/var': '#5e5ce6', '/var/lib': '#5e5ce6', '/var/log': '#7d7aff', '/srv': '#ffd60a', '/opt': '#ffd60a' };

// The disk to scale, the way Disks' usage bar draws it: before the plan and after it.
function LayoutBar({ d, m }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const total = (d.last - d.first + 1) * d.lsec || 1;
  const segsOf = (plan, after) => manualRows(d, plan).filter((r) => r.kind !== 'part' || r.ch.act !== 'delete').map((r) => {
    if (r.kind === 'free') return { key: `f${r.start}`, bytes: r.bytes, color: null };
    if (r.kind === 'new') return { key: `n${r.start}`, bytes: r.bytes, color: SEG_COLOR[r.a.mount], label: `${mountName(r.a.mount, tr)} ${formatBytes(r.bytes)}` };
    const used = after && r.ch.act === 'use';
    return { key: `p${r.start}`, bytes: r.bytes, color: used ? SEG_COLOR[r.ch.mount] : r.p.esp || r.p.biosboot ? '#c69026' : t.mode === 'dark' ? '#8e8e93' : '#aeaeb2',
      label: used ? `${r.p.name} → ${mountName(r.ch.mount, tr)}` : `${r.p.name}${osOf(r.p, tr) ? ` ${osOf(r.p, tr)}` : ''}` };
  });
  const bar = (segs) => (
    <View style={{ height: 16, borderRadius: 8, backgroundColor: t.control, overflow: 'hidden', flexDirection: 'row', gap: 1, direction: 'ltr' }}>
      {segs.map((g) => <View key={g.key} style={{ flexGrow: Math.max(g.bytes / total, 0.004), backgroundColor: g.color || 'transparent' }} />)}
    </View>
  );
  const after = segsOf(m, true);
  return (
    <View style={{ gap: 6 }}>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr('installer.adv.layoutNow')}</Text>
      {bar(segsOf(emptyManual(), false))}
      <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr('installer.adv.layoutAfter')}</Text>
      {bar(after)}
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 12 }}>
        {after.filter((g) => g.color).map((g) => (
          <View key={g.key} style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
            <View style={{ width: 8, height: 8, borderRadius: 2, backgroundColor: g.color }} />
            <Text style={{ fontSize: typeScale.caption, color: t.text, whiteSpace: 'nowrap' }}>{g.label}</Text>
          </View>
        ))}
      </View>
    </View>
  );
}

const pill = (t, bg, fg, text) => (
  <View style={{ height: 24, paddingHorizontal: 10, borderRadius: 6, justifyContent: 'center', backgroundColor: bg }}>
    <Text style={{ fontSize: 12, color: fg, whiteSpace: 'nowrap' }}>{`${text} ▾`}</Text>
  </View>
);

// The file system of a formatted partition (ext4, xfs, btrfs: what the image can make); `hint` adds its one-line note.
function FsPick({ d, mount, value, onChange, hint }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const choices = fsChoices(d, mount);
  if (choices.length < 2) return null;
  const pick = <Dropdown small width={96} value={value} options={choices.map((f) => [f, f])} onChange={onChange} />;
  if (!hint) return pick;
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexShrink: 1, minWidth: 0 }}>
      <Text style={{ fontSize: 12, color: t.text }}>{tr('installer.adv.fsLabel')}</Text>
      {pick}
      <Text style={{ flexShrink: 1, minWidth: 0, fontSize: 11, color: t.textDim, lineHeight: 1.35 }}>{tr(`installer.fs.${value}`)}</Text>
    </View>
  );
}

function ManualRow({ d, row, m }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [sizing, setSizing] = useState(false);
  const line = { flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 8, paddingHorizontal: 12 };
  const bios = firmwareOf(d) === 'bios';
  const change = (next) => set({ manual: next, confirmManual: false, tpl: wiz.get().tpl ? 'edited' : '' });
  if (row.kind === 'part') {
    const p = row.p, ch = row.ch;
    const erased = ch.act === 'delete' || (ch.act === 'use' && ch.format);
    const status = ch.act === 'delete' ? tr('installer.adv.status.erased')
      : ch.act === 'use' ? (ch.format ? `${tr('installer.adv.status.format', { mount: mountName(ch.mount, tr), fs: fsName(ch.fs) })}${fsChoices(d, ch.mount).length > 1 ? ` · ${tr(`installer.fs.${ch.fs}`)}` : ''}` : tr('installer.adv.status.reuse', { mount: mountName(ch.mount, tr) }))
        : bios && p.esp ? tr('installer.adv.status.espBios') : bios && p.biosboot ? tr('installer.adv.status.biosGrub') : tr('installer.adv.status.keep');
    const mounts = mountsFor(d, p);
    const items = [
      { label: tr('installer.manual.act.keep'), checked: ch.act === 'keep', onClick: () => change(setPart(d, wiz.get().manual, p.num, { act: 'keep' })) },
      ...(mounts.length ? ['-'] : []),
      ...mounts.flatMap((mt) => [
        ...(canKeep(p, mt) ? [{ label: tr('installer.adv.act.reuse', { mount: mountName(mt, tr) }), checked: ch.act === 'use' && ch.mount === mt && !ch.format,
          onClick: () => change(setPart(d, wiz.get().manual, p.num, { act: 'use', mount: mt, format: false })) }] : []),
        { label: tr('installer.adv.act.format', { mount: mountName(mt, tr) }), detail: tr(`installer.mount.desc.${MOUNT_KEY[mt]}`), checked: ch.act === 'use' && ch.mount === mt && ch.format,
          onClick: () => change(setPart(d, wiz.get().manual, p.num, { act: 'use', mount: mt, format: true, fs: ch.fs })) },
      ]),
      '-',
      { label: tr('installer.manual.act.delete'), destructive: true, checked: ch.act === 'delete', onClick: () => change(setPart(d, wiz.get().manual, p.num, { act: 'delete' })) },
    ];
    const label = ch.act === 'keep' ? tr('installer.manual.act.keep') : ch.act === 'delete' ? tr('installer.manual.act.delete') : mountName(ch.mount, tr);
    return (
      <View style={line}>
        <View style={{ flex: 1, minWidth: 0, gap: 2, opacity: ch.act === 'delete' ? 0.6 : 1 }}>
          <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>{partText(d, p, tr)}</Text>
          <Text style={{ fontSize: 11, color: erased ? '#ff453a' : t.textDim, whiteSpace: 'nowrap', overflow: 'hidden' }}>
            {[status, p.loaders?.length ? tr('installer.manual.loaders', { list: p.loaders.join(', ') }) : null].filter(Boolean).join(' · ')}</Text>
        </View>
        {ch.act === 'use' && ch.format && <FsPick d={d} mount={ch.mount} value={ch.fs} onChange={(fs) => change(setPart(d, wiz.get().manual, p.num, { ...ch, fs }))} />}
        <MenuButton trigger={() => pill(t, ch.act === 'keep' ? t.control : ch.act === 'delete' ? '#ff453a' : t.accent, ch.act === 'keep' ? t.text : '#fff', label)} minWidth={280} items={items} />
      </View>
    );
  }
  if (row.kind === 'new') {
    const a = row.a;
    return (
      <View style={{ backgroundColor: t.mode === 'dark' ? 'rgba(48,209,88,0.10)' : 'rgba(48,209,88,0.08)' }}>
      {/* the title keeps room for itself; the controls go to the next line when the window is narrow */}
      <View style={{ ...line, flexWrap: 'wrap' }}>
        <View style={{ flexGrow: 1, flexShrink: 1, flexBasis: 260, minWidth: 0 }}>
          <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>
            {[tr('installer.manual.new'), formatBytes(row.bytes), mountName(a.mount, tr), fsName(a.fs)].filter(Boolean).join(' · ')}</Text>
        </View>
        <FsPick d={d} mount={a.mount} value={a.fs} onChange={(fs) => change(editAdded(d, wiz.get().manual, row.index, a.mount, fs))} />
        <MenuButton trigger={() => pill(t, t.accent, '#fff', mountName(a.mount, tr))} minWidth={280} items={mountsForNew(d).map((mt) => ({
          label: mountName(mt, tr), detail: tr(`installer.mount.desc.${MOUNT_KEY[mt]}`), checked: mt === a.mount,
          onClick: () => change(editAdded(d, wiz.get().manual, row.index, mt, a.fs)),
        }))} />
        {a.mount !== BIOS_GRUB && <Button small label={tr('installer.adv.resize')} onClick={() => setSizing(!sizing)} />}
        <Button small label={tr('installer.manual.remove')} onClick={() => change(removeAdded(wiz.get().manual, row.index))} />
      </View>
      {sizing && <SizeEdit d={d} m={m} index={row.index} bytes={row.bytes} onDone={(next) => { if (next) change(next); setSizing(false); }} />}
      </View>
    );
  }
  return <FreeRow d={d} row={row} m={m} change={change} />;
}

// A new partition's size, changed in place: typed or with the slider, up to the free space right after it.
function SizeEdit({ d, m, index, bytes, onDone }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const max = maxMibOf(d, m, index);
  const [size, setSize] = useState(String(Math.round(bytes / MIB_B / 102.4) / 10));
  const [bad, setBad] = useState(false);
  const mib = parseSize(size);
  const apply = () => {
    const next = resizeAdded(d, m, index, mib);
    if (next === m && Math.round(mib) !== Math.round(bytes / MIB_B)) { setBad(true); return; }
    onDone(next);
  };
  return (
    <View style={{ gap: 6, paddingHorizontal: 12, paddingBottom: 8 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
        <Text style={{ fontSize: 12, color: t.text }}>{tr('installer.manual.size')}</Text>
        <TextInput value={size} onChange={(v) => { setSize(v); setBad(false); }} style={{ width: 110 }} />
        <Slider width={200} min={1} max={Math.max(1, max)} step={1} value={Number.isFinite(mib) && mib > 0 ? Math.min(mib, max) : max}
          accessibilityLabel={tr('installer.manual.size')}
          onChange={(v) => { const n = Math.round(v); setSize(n >= 1024 ? String(Math.round(n / 102.4) / 10) : `${n} MiB`); setBad(false); }} />
        <Button small primary label={tr('installer.adv.apply')} onClick={apply} />
        <Button small label={tr('installer.manual.cancel')} onClick={() => onDone(null)} />
      </View>
      <Text style={{ fontSize: 11, color: bad ? '#ff9f0a' : t.textDim, lineHeight: 1.35 }}>
        {bad ? tr('installer.adv.sizeBad', { max: formatBytes(max * MIB_B) }) : tr('installer.adv.sizeUpTo', { max: formatBytes(max * MIB_B) })}</Text>
    </View>
  );
}

// Free space: a new partition in it, with an exact size (typed, or with the slider) and any mount point of the list.
function FreeRow({ d, row, m, change }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [adding, setAdding] = useState(false);
  const [mount, setMount] = useState('/');
  const [fs, setFs] = useState('ext4');
  const [size, setSize] = useState('');
  const [bad, setBad] = useState(false);
  const maxMib = Math.floor(row.bytes / MIB_B);
  const used = new Set(Object.values(m.parts).filter((c) => c.act === 'use').map((c) => c.mount).concat(m.adds.map((a) => a.mount)));
  const firstFree = () => (firmwareOf(d) === 'bios' ? ['/', 'swap', '/home'] : ['/', '/boot/efi', 'swap', '/home']).find((x) => !used.has(x)) || '/home';
  const mib = mount === BIOS_GRUB ? 1 : size.trim() ? parseSize(size) : 0;
  const create = () => {
    if (!Number.isFinite(mib) || mib < 0 || mib > maxMib) { setBad(true); return; }
    const at = placeIn(d, row.gap, mib);
    change(addPartition(d, m, mount, at.start, at.end, fs));
    setAdding(false); setSize(''); setBad(false);
  };
  return (
    <View style={{ gap: 8, paddingVertical: 8, paddingHorizontal: 12 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ flex: 1, fontSize: typeScale.callout, color: t.textDim }}>{`${tr('installer.manual.free')} · ${formatBytes(row.bytes)}`}</Text>
        {!adding && <Button small label={tr('installer.manual.add')} onClick={() => { setMount(firstFree()); setAdding(true); }} />}
      </View>
      {adding && (
        <View style={{ gap: 8 }}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
            <Text style={{ fontSize: 12, color: t.text }}>{tr('installer.adv.mountLabel')}</Text>
            <Dropdown small width={220} value={mount} onChange={setMount}
              options={mountsForNew(d).map((mt) => [mt, `${mountName(mt, tr)} — ${tr(`installer.mount.desc.${MOUNT_KEY[mt]}`)}`])} />
            <FsPick d={d} mount={mount} value={fs} onChange={setFs} hint />
          </View>
          {mount !== BIOS_GRUB && (
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
              <Text style={{ fontSize: 12, color: t.text }}>{tr('installer.manual.size')}</Text>
              <TextInput value={size} onChange={(v) => { setSize(v); setBad(false); }} placeholder={formatBytes(row.bytes)} style={{ width: 110 }} />
              <Slider width={200} min={1} max={Math.max(1, maxMib)} step={1} value={Number.isFinite(mib) && mib > 0 ? Math.min(mib, maxMib) : maxMib}
                accessibilityLabel={tr('installer.manual.size')}
                onChange={(v) => { const n = Math.round(v); setSize(n >= 1024 ? String(Math.round(n / 102.4) / 10) : `${n} MiB`); setBad(false); }} />
            </View>
          )}
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Button small primary label={tr('installer.manual.create')} onClick={create} />
            <Button small label={tr('installer.manual.cancel')} onClick={() => { setAdding(false); setBad(false); }} />
          </View>
          <Text style={{ fontSize: 11, color: bad ? '#ff9f0a' : t.textDim, lineHeight: 1.35 }}>
            {bad ? tr('installer.adv.sizeBad', { max: formatBytes(row.bytes) }) : tr('installer.manual.sizeHint', { max: formatBytes(row.bytes) })}</Text>
          <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.35 }}>{tr('installer.adv.mountHint')}</Text>
        </View>
      )}
    </View>
  );
}

// "Start from": the space LordOS gets and a template that fills the editor below, or nothing at all.
function TemplatePicker({ d }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const ram = (useSystemInfo(60000).memTotalKB || 0) * 1024;
  const sp = tplSpaces(d);
  const space = sp.find((x) => x.key === s.space) || sp.find((x) => x.kind === 'free') || sp[0];
  const spaceLabel = (x) => (x.kind === 'free' ? tr('installer.adv.spaceFree', { size: formatBytes(x.bytes) })
    : x.kind === 'part' ? tr('installer.adv.spacePart', { part: partText(d, x.part, tr), size: formatBytes(x.bytes) })
      : tr('installer.adv.spaceDisk', { size: formatBytes(x.bytes) }));
  const choose = (id) => {
    if (id === 'scratch') { set({ manual: emptyManual(), tpl: 'scratch', typed: {}, confirmManual: false }); return; }
    const r = applyTemplate(d, space, id, ram);
    if (r.ok) set({ manual: r.manual, tpl: id, ...(r.swapFile ? { swap: r.swapFile } : {}), typed: {}, confirmManual: false });   // a swap partition: the file is dropped anyway
  };
  const card = (id, title, text, r) => {
    const on = s.tpl === id, can = !r || r.ok;
    const sizes = r?.ok ? [...r.manual.adds.filter((a) => a.mount !== BIOS_GRUB && a.mount !== '/boot/efi').map((a) => `${mountName(a.mount, tr)} ${formatBytes((a.end - a.start + 1) * d.lsec)}`),
      ...(r.swapFile ? [tr('installer.adv.swapFile', { size: formatBytes(r.swapFile * MIB_B) })] : [])].join(' · ') : '';
    return (
      <View key={id} onClick={() => can && choose(id)} style={{ flexGrow: 1, flexBasis: 200, minWidth: 180, padding: 10, borderRadius: 8, gap: 4, opacity: can ? 1 : 0.55,
        border: `2px solid ${on ? t.accent : t.separator}`, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.02)' }}>
        <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{title}</Text>
        <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.35 }}>{text}</Text>
        {sizes ? <Text style={{ fontSize: 11, color: t.text, lineHeight: 1.35 }}>{sizes}</Text> : null}
        {r && !r.ok && r.why?.code === 'tpl.tooSmall' ? <Text style={{ fontSize: 11, color: '#ff9f0a', lineHeight: 1.35 }}>
          {tr('installer.adv.tpl.tooSmall', { min: formatBytes(r.why.vars.min), size: formatBytes(r.why.vars.size) })}</Text> : null}
      </View>
    );
  };
  return (
    <View style={{ gap: 8 }}>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{tr('installer.adv.startFrom')}</Text>
      {space && (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
          <Text style={{ fontSize: 12, color: t.text }}>{tr('installer.adv.space')}</Text>
          <Dropdown small width={380} value={space.key} options={sp.map((x) => [x.key, spaceLabel(x)])} onChange={(key) => set({ space: key })} />
        </View>
      )}
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
        {space && TEMPLATES.map((id) => card(id, tr(`installer.adv.tpl.${id}`), tr(`installer.adv.tpl.${id}Text`), applyTemplate(d, space, id, ram)))}
        {card('scratch', tr('installer.adv.tpl.scratch'), tr('installer.adv.tpl.scratchText'), null)}
      </View>
      {s.tpl && s.tpl !== 'scratch' && <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.35 }}>
        {tr(s.tpl === 'edited' ? 'installer.adv.tpl.edited' : 'installer.adv.tpl.applied')}</Text>}
    </View>
  );
}

function ManualPanel() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const d = s.disk, m = s.manual;
  const r = manualReview(d, m, 0);        // a swap partition drops the swap file (startInstall)
  const list = manualRows(d, m);
  const changes = manualChanges(d, m, tr);
  const anything = Object.keys(m.parts).length || m.adds.length;
  return (
    <Card style={{ borderColor: t.accent, gap: 10 }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text }}>{tr('installer.manual.title', { disk: d.path })}</Text>
      <Text style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{tr('installer.adv.intro')}</Text>
      <TemplatePicker d={d} />
      <LayoutBar d={d} m={m} />
      <View style={{ borderRadius: 8, border: `1px solid ${t.separator}` }}>
        {list.map((row, i) => (
          <View key={`${row.kind}-${row.start}-${i}`}>
            {i > 0 && <View style={{ height: 1, backgroundColor: t.separator }} />}
            <ManualRow d={d} row={row} m={m} />
          </View>
        ))}
      </View>
      {fsChoices(d, '/').length < 2 && <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.35 }}>{tr('installer.adv.ext4Only')}</Text>}
      <RoomHelp textKey="installer.adv.noResize" disk={d.name} />
      {r.at.swap ? <Text style={{ fontSize: 12, color: t.textDim }}>{tr('installer.manual.swapByPart')}</Text> : <SwapField />}
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{tr('installer.manual.changes')}</Text>
      {anything ? changes.map((c, i) => <Text key={i} style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{`${i + 1}. ${c}`}</Text>)
        : <Text style={{ fontSize: 12, color: t.textDim }}>{tr('installer.manual.noChanges')}</Text>}
      <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.4 }}>{tr('installer.ch.rest')}</Text>
      {r.errors.map((e) => <Text key={`${e.code}${JSON.stringify(e.vars)}`} style={{ fontSize: 12, color: '#ff9f0a', lineHeight: 1.4 }}>{`⚠ ${checkText(e, tr)}`}</Text>)}
      {!r.errors.length && (
        <View style={{ gap: 10 }}>
          {r.typed.map((name) => (
            <Field key={name} label={tr('installer.adv.typeName', { name })}>
              <TextInput spellCheck={false} value={s.typed[name] || ''} placeholder={name}
                onChange={(v) => set({ typed: { ...wiz.get().typed, [name]: v.trim() } })} />
            </Field>
          ))}
          <AppleEfiWarning disk={d} mode="manual" erased={r.typed} ack={s.efiAck} onChange={(efiAck) => set({ efiAck, dry: null })} />
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Toggle on={s.confirmManual} onChange={(confirmManual) => set({ confirmManual })} />
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: t.text }}>{tr('installer.manual.understand')}</Text>
          </View>
        </View>
      )}
    </Card>
  );
}

// The account's password and its repeat: typed into secret fields when they can be (PasswordField,
// docs/TEXT-INPUT-SECRET.md), so they are never in JavaScript: lord-server adds the password to the job. The fields are
// the wizard's (InstallerMain), not the step's: they keep what was typed from the account's step to Install. lord-server
// wipes a secret field five minutes after it was opened; Install then goes back to the account's step to type it again.
const pw = { pass: null, pass2: null };
const passFilled = () => !!(pw.pass && pw.pass.filled);
const passSame = () => !!(pw.pass && pw.pass2 && samePasswords(pw.pass, pw.pass2));
const userErrors = (s, tr) => ({
  fullname: !s.fullname.trim() ? tr('installer.user.errFull') : /[:,\n]/.test(s.fullname) ? tr('installer.user.errFullChars') : null,
  user: !RE_USER.test(s.user) ? tr('installer.user.errUser') : RESERVED.includes(s.user) || (FIRST_ACCOUNT && s.user === 'lordos') ? tr('installer.user.errReserved') : null,
  pass: !passFilled() ? tr('installer.user.errPass') : null,
  pass2: !passSame() ? tr('installer.user.errPass2') : null,
  host: !RE_HOST.test(s.host) ? tr('installer.user.errHost') : null,
});

function UserStep() {
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const e = userErrors(s, tr);
  const typed = { pass: passFilled(), pass2: passFilled() || !!(pw.pass2 && pw.pass2.filled) };
  const show = (k) => ((k in typed ? typed[k] : s[k]) ? e[k] : null);
  return (
    <View>
      {s.passAgain && <Text style={{ fontSize: typeScale.callout, color: '#ff453a', lineHeight: 1.4, marginBottom: 12 }}>{tr('installer.user.passAgain')}</Text>}
      <Field label={tr('installer.user.fullname')} error={show('fullname')}>
        <TextInput value={s.fullname} onChange={(fullname) => {
          const user = s.userEdited ? s.user : suggestUser(fullname);
          set({ fullname, user, host: s.hostEdited ? s.host : (user ? `${user}-pc` : '') });
        }} placeholder={tr('installer.user.fullnameHint')} />
      </Field>
      <Field label={tr('installer.user.user')} hint={tr('installer.user.userHint')} error={show('user')}>
        <TextInput spellCheck={false} value={s.user} onChange={(user) => set({ user: user.toLowerCase(), userEdited: true })} />
      </Field>
      <View style={{ flexDirection: 'row', gap: 12 }}>
        <View style={{ flex: 1 }}>
          <Field label={tr('installer.user.pass')} error={show('pass')}>
            <PasswordField field={pw.pass} />
          </Field>
        </View>
        <View style={{ flex: 1 }}>
          <Field label={tr('installer.user.pass2')} error={show('pass2')}>
            <PasswordField field={pw.pass2} />
          </Field>
        </View>
      </View>
      <Field label={tr('installer.user.host')} hint={tr('installer.user.hostHint')} error={show('host')}>
        <TextInput spellCheck={false} value={s.host} onChange={(host) => set({ host: host.toLowerCase(), hostEdited: true })} />
      </Field>
    </View>
  );
}

// Layout name for the summary ("Spanish (Latin American)"), as xkb gives it.
const kbName = (kb) => {
  const l = keyboard.list().find((x) => x.id === kb.layout);
  const v = l?.variants.find((x) => x.id === kb.variant);
  return v ? `${l.name} — ${v.name}` : l ? l.name : kb.layout;
};

const plan = (s) => {
  const lang = s.lang || locale.get().lang;
  // the live system's region only when it means this very language: es_AR isn't Spanish (Spain)'s, nor es_ES the
  // Argentine one's (a new account and the login screen take their language from it)
  const region = s.region || regionOfLanguage(locale.get().region, lang, languages().map((l) => l.id));
  const kb = s.kb || keyboard.active() || { layout: 'us', variant: '' };
  return {
    // without a choice: the language's own region (its meta.json: lt → lt_LT, es → es_AR, es-ES → es_ES, #405), not en_US
    lang, region: region || ({ en: 'en_US', pt: 'pt_BR', fr: 'fr_FR', it: 'it_IT' }[lang] || languages().find((l) => l.id === lang)?.region || 'en_US'),
    zone: s.zone || lord.time.zone() || 'UTC', kb,
  };
};

function Summary() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const p = plan(s);
  const arm64 = useSystemInfo(60000).arch === 'aarch64';     // UEFI only: no BIOS boot partition (install.c)
  const beside = s.mode === 'free', manual = s.mode === 'manual';
  const bios = !!s.disk?.firmware && firmwareOf(s.disk) === 'bios';
  const mr = manual && s.disk ? manualReview(s.disk, s.manual, 0) : null;
  // every install is checked by the root side first, with nothing written: the preview below (contract §5)
  useEffect(() => { if (!FIRST_ACCOUNT) runDry(); }, []);
  const rows = [
    ...(FIRST_ACCOUNT ? [] : [
      [tr('installer.summary.disk'), `${s.disk?.path} (${formatBytes(s.disk?.size || 0)}) — ${tr(beside ? 'installer.summary.kept' : manual ? 'installer.summary.manual' : 'installer.summary.erased')}`],
      [tr('installer.summary.layout'), manual ? [...manualChanges(s.disk, s.manual, tr).map((c, i) => `${i + 1}. ${c}`), tr('installer.ch.rest')]
        : beside ? tr(bios ? 'installer.summary.layoutFreeBios' : 'installer.summary.layoutFree', { size: formatBytes(s.disk?.freeBytes || 0) })
          : tr(arm64 ? 'installer.summary.layoutValueEfi' : 'installer.summary.layoutValue')],
      [tr('installer.summary.swap'), mr?.at.swap ? tr('installer.summary.swapPart') : s.swap ? formatBytes(s.swap * MIB_B) : tr('installer.disk.swapNone')],
    ]),
    [tr('installer.summary.lang'), `${p.lang} · ${localeOf(p.region)} · ${p.zone}`],
    [tr('installer.summary.keyboard'), kbName(p.kb)],
    [tr('installer.summary.user'), `${s.fullname} · ${s.user} · ${tr('installer.summary.admin')}`],
    [tr('installer.summary.host'), s.host],
  ];
  return (
    <View style={{ gap: 12 }}>
      {/* the warnings repeated in a red box above Install (read-only) */}
      {!FIRST_ACCOUNT && s.disk && <Warnings disk={s.disk} acks={s.acks} summary />}
      {!FIRST_ACCOUNT && s.disk && <AppleEfiWarning disk={s.disk} mode={s.mode} erased={erasedBy(s)} ack={s.efiAck} summary />}
      <GroupBox>
        {rows.map(([k, v]) => (
          <FormRow key={k} label={k} labelWidth={140} minHeight={34}>
            {Array.isArray(v) ? <View style={{ flex: 1, gap: 3, paddingVertical: 6 }}>{v.map((x, i) => <Text key={i} style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.35 }}>{x}</Text>)}</View>
              : <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.35 }}>{v}</Text>}
          </FormRow>
        ))}
      </GroupBox>
      {!FIRST_ACCOUNT && <DryRun />}
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, paddingHorizontal: 8 }}>{tr('installer.summary.login')}</Text>
    </View>
  );
}

// One write of the dry run, in words (diskmodel.js dryMessage); the partition table's own command as it will run.
function dryText(w, tr) {
  const m = dryMessage(w, { fs: fsName, mount: (x) => mountName(x, tr), role: (r) => mountName(ROLE_MOUNT[r] || r, tr), bytes: (n) => formatBytes(Number(n) || 0) });
  return m ? tr(m.key, m.vars) : tr('installer.dry.unreadable');
}

// install-run with "dryRun": every check of a real run, nothing written; the answer is the exact list of writes.
function runDry() {
  const s = wiz.get();
  if (!s.disk) return;
  const c = dryCollector();
  set({ dry: { busy: true } });
  admin.run('install-run', JSON.stringify(jobOf(s, true)), c.add, { quiet: true }).then(() => {
    const r = c.result();
    set({ dry: { ok: r.unreadable === 0 && r.writes.length > 0, writes: r.writes, unreadable: r.unreadable } });
  }, (e) => set({ dry: { ok: false, error: e.message, writes: c.result().writes } }));
}

function DryRun() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const d = useStore(wiz).dry;
  return (
    <GroupBox title={tr('installer.dry.title')}>
      <View style={{ padding: 12, gap: 4 }}>
        {(!d || d.busy) && <Text style={{ fontSize: 12, color: t.textDim }}>{tr('installer.dry.running')}</Text>}
        {d && !d.busy && (d.writes || []).map((w, i) => <Text key={i} style={{ fontSize: 12, color: t.text, lineHeight: 1.4 }}>{`${i + 1}. ${dryText(w, tr)}`}</Text>)}
        {d && d.unreadable > 0 && <Text style={{ fontSize: 12, color: '#ff453a', lineHeight: 1.4 }}>{tr('installer.dry.unreadable')}</Text>}
        {d && d.error && <Text style={{ fontSize: 12, color: '#ff453a', lineHeight: 1.4 }}>{tr('installer.dry.failed', { why: d.error })}</Text>}
        {d && !d.busy && d.ok && <Text style={{ fontSize: 11, color: t.textDim, lineHeight: 1.4 }}>{tr('installer.dry.nothingYet')}</Text>}
        {d && !d.busy && !d.ok && <Button small label={tr('installer.dry.retry')} onClick={runDry} style={{ alignSelf: 'flex-start', marginTop: 4 }} />}
      </View>
    </GroupBox>
  );
}

const PHASES = [['partition', 0.05], ['copy', 0.7], ['configure', 0.15], ['bootloader', 0.1]];
const overall = (pr) => {
  if (!pr) return 0;
  let base = 0;
  for (const [ph, w] of PHASES) {
    if (ph === pr.phase) return base + w * (pr.total ? pr.done / pr.total : 0);
    base += w;
  }
  return base;
};

function Install() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const s = useStore(wiz);
  const f = s.done ? 1 : overall(s.progress);
  return (
    <View style={{ gap: 14, paddingTop: 32, alignItems: 'center' }}>
      <Icon size={72} />
      <Text style={{ fontSize: typeScale.largeTitle, fontWeight: 600, color: t.text }}>
        {s.done ? tr(FIRST_ACCOUNT ? 'installer.account.doneTitle' : 'installer.done.title') : s.error ? tr('installer.error.title') : tr(FIRST_ACCOUNT ? 'installer.account.working' : 'installer.install.title')}</Text>
      {!s.error && (
        <View style={{ width: 460, maxWidth: '100%', gap: 6 }}>
          <View style={{ height: 8, borderRadius: 4, backgroundColor: t.control, direction: 'ltr' }}>
            <View style={{ width: `${Math.round(f * 100)}%`, height: 8, borderRadius: 4, backgroundColor: s.done ? '#30d158' : t.accent }} />
          </View>
          <Text style={{ fontSize: 12, color: t.textDim, textAlign: 'center' }}>
            {s.done ? tr('installer.done.text') : `${s.progress ? tr(`installer.phase.${s.progress.phase}`) : tr('installer.phase.start')} · ${Math.round(f * 100)} %`}</Text>
        </View>
      )}
      {s.error && <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'center', maxWidth: 480 }}>{s.error}</Text>}
      <View style={{ width: 520, maxWidth: '100%', gap: 2 }}>
        {s.log.slice(-4).map((l, i) => <Text key={i} style={{ fontSize: 11, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden' }}>{statusText(l)}</Text>)}
      </View>
      {s.done && <Text style={{ fontSize: 12, color: t.text, maxWidth: 480, textAlign: 'center' }}>{tr(FIRST_ACCOUNT ? 'installer.account.doneText' : 'installer.done.usb')}</Text>}
    </View>
  );
}

// The names of the partitions a manual plan erases (none in the other modes): what the T1 warning looks at.
const erasedBy = (s) => (s.mode === 'manual' && s.disk ? manualReview(s.disk, s.manual, 0).typed : []);

// install-run's plan (/var/tmp/lordos-install/contract.md): the same for the dry run and the real one. Never the
// password: the real run gets it from the secret field (lord.install.start) or, from an ordinary field, in startInstall;
// a dry run writes nothing and needs none.
function jobOf(s, dryRun) {
  const p = plan(s);
  const manual = s.mode === 'manual';
  return {
    mode: s.mode, ...(s.mode === 'free' ? { freeStart: s.disk.freeStart, freeEnd: s.disk.freeEnd } : {}),
    ...(s.disk.firmware ? { boot: s.disk.firmware } : {}),
    ...(manual ? planFields(s.disk, s.manual, s.typed) : {}),
    dryRun: !!dryRun, acks: acksForPlan(s.disk, s.acks) || [], ...efiField(s.disk, s.mode, erasedBy(s), s.efiAck),
    disk: s.disk.name, user: s.user, fullname: s.fullname.trim(), hostname: s.host,
    lang: p.lang, locale: localeOf(p.region), timezone: p.zone, kblayout: p.kb.layout, kbvariant: p.kb.variant || '',
    swap: manual && manualReview(s.disk, s.manual, 0).at.swap ? 0 : s.swap,
    ...(macWifiAsked() ? { macWifiAsked: true } : {}),       // "Not Now" about Broadcom's driver isn't asked again
  };
}

function startInstall() {
  const s = wiz.get();
  const p = plan(s);
  // nothing to send without the password (lord-server's time limit wiped it, or an attempt already used it): typed again
  // (0.8.10.2) the confirmation closes too, or it stayed on top of the account's step and Install seemed to do nothing,
  // and the step says why the fields are empty
  if (!passFilled() || !passSame()) { set({ step: STEPS.indexOf('user'), error: null, asking: false, passAgain: true }); return; }
  set({ step: STEPS.indexOf('install'), progress: null, log: [], error: null, done: false, asking: false });
  const job = FIRST_ACCOUNT ? {
    user: s.user, fullname: s.fullname.trim(), hostname: s.host,
    lang: p.lang, locale: localeOf(p.region), timezone: p.zone, kblayout: p.kb.layout, kbvariant: p.kb.variant || '',
  } : jobOf(s, false);
  const action = FIRST_ACCOUNT ? 'install-account' : 'install-run';
  const onLog = (line) => {
    const m = /^progress (\w+) (\d+) (\d+)$/.exec(line);
    if (m) set({ progress: { phase: m[1], done: Number(m[2]), total: Number(m[3]) } });
    else wiz.set((st) => ({ ...st, log: [...st.log, line].slice(-30) }));
  };
  let req;
  if (pw.pass.native) {
    // the job without the password: lord-server adds it from the field's buffer and compares the repeat again
    req = admin.sent(lord.install.start(action, JSON.stringify(job), pw.pass.take(), pw.pass2.take()), action, onLog);
  } else {
    // an ordinary field (nobody at this computer's keyboard, the on-screen keyboard): the text, as before. Quiet: the
    // request carries the password, so it is not kept as "in progress" for Settings to show
    const text = JSON.stringify({ ...job, password: pw.pass.text });
    pw.pass.clear(); pw.pass2.clear();       // the password doesn't stay in the UI
    req = admin.run(action, text, onLog, { quiet: true });
  }
  req.then(() => set({ done: true }), (e) => set({ error: e.message }));
}

// The manual plan has no problems left, was confirmed, and every erased partition's name was typed.
const manualReady = (s) => {
  const r = manualReview(s.disk, s.manual, 0);
  return !r.errors.length && s.confirmManual && typedAll(s.disk, s.manual, s.typed);
};

// (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → the shared shapes"): a header a theme may add above the app
export default function Installer() { return <SkinHeader app="installer" title={appName(getApp('installer'))}><InstallerMain /></SkinHeader>; }

function InstallerMain() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { id } = useAppWindow();
  const s = useStore(wiz);
  pw.pass = usePassword();
  pw.pass2 = usePassword();
  const name = STEPS[s.step];
  // the first boot isn't over until the account exists: without it there is nothing to log in with
  useEffect(() => wm.setCloseGuard(id, () => (FIRST_ACCOUNT ? s.done : !(name === 'install' && !s.done && !s.error))), [id, name, s.done, s.error]);
  useEffect(() => { if (FIRST_ACCOUNT) wm.setTitle(id, tr('installer.account.title')); }, [id, tr]);
  const e = userErrors(s, tr);
  const canNext = {
    welcome: admin.available(), language: true, keyboard: true,
    disk: !!s.disk && allAcked(s.disk, s.acks) && efiAcked(s.disk, s.mode, erasedBy(s), s.efiAck) && (s.mode === 'free' ? !!s.disk.freeOk && s.confirmFree
      : s.mode === 'manual' ? !!s.disk.manualOk && manualReady(s)
        : s.confirmBox && s.confirmDisk === s.disk.name),
    user: !Object.values(e).some(Boolean), summary: true,
  }[name];
  const Body = { welcome: Welcome, language: Language, keyboard: Keyboard, disk: DiskStep, user: UserStep, summary: Summary, install: Install }[name];
  const steps = STEPS.slice(1, -1);
  // a small window: the list of steps hides behind a button in the footer and opens over the step
  const side = useSidebar(640, 'installer');
  const list = (
    <View style={{ width: 200, ...(side.narrow ? { flex: 1 } : null), backgroundColor: t.sidebarBg, paddingHorizontal: 16, paddingTop: 20, gap: 4 }}>
      <Hairline edge="end" />
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, marginBottom: 12, paddingHorizontal: 4 }}>{tr(FIRST_ACCOUNT ? 'installer.account.title' : 'installer.title')}</Text>
      {steps.map((st) => {
        const i = STEPS.indexOf(st);
        const cur = i === s.step, past = i < s.step;
        return (
          <View key={st} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, height: 30, paddingHorizontal: 4, borderRadius: 6,
            backgroundColor: cur ? t.hover : 'transparent' }}>
            <View style={{ width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center',
              backgroundColor: cur ? t.accent : past ? '#30d158' : t.control }}>
              <Text style={{ fontSize: 11, fontWeight: 600, color: cur || past ? '#fff' : t.textDim }}>{past ? '✓' : String(i)}</Text>
            </View>
            <Text style={{ flex: 1, fontSize: typeScale.body, fontWeight: cur ? 600 : 400, color: cur ? t.text : t.textDim, whiteSpace: 'nowrap', overflow: 'hidden' }}>{tr(`installer.step.${st}`)}</Text>
          </View>
        );
      })}
    </View>
  );
  return (
    <View style={{ flex: 1, flexDirection: 'row' }}>
      {side.narrow ? null : list}
      <View style={{ flex: 1, minWidth: 0 }}>
        <ScrollView style={{ flex: 1, paddingHorizontal: side.narrow ? 16 : 24, paddingTop: 20 }}>
          {name !== 'welcome' && name !== 'install' && <Text style={{ fontSize: typeScale.largeTitle, fontWeight: 600, color: t.text, marginBottom: 16 }}>{tr(`installer.step.${name}`)}</Text>}
          <Body />
        </ScrollView>
        <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8, paddingHorizontal: 16, paddingVertical: 14 }}>
          <Hairline edge="top" />
          {side.narrow ? <SidebarToggle shown={side.shown} onClick={side.toggle} /> : null}
          {side.narrow ? <View style={{ flex: 1 }} /> : null}
          {name !== 'install' && s.step > 0 && <Button label={tr('installer.back')} onClick={() => set({ step: s.step - 1, dry: null })} />}
          {name === 'summary' && <Button primary disabled={!FIRST_ACCOUNT && !s.dry?.ok} label={tr(FIRST_ACCOUNT ? 'installer.account.create' : 'installer.summary.install')}
            onClick={() => (FIRST_ACCOUNT ? startInstall() : s.dry?.ok && set({ asking: true }))} />}
          {name !== 'summary' && name !== 'install' && <Button primary disabled={!canNext} label={tr('installer.next')} onClick={() => canNext && set({ step: s.step + 1, passAgain: false })} />}
          {name === 'install' && s.error && <Button label={tr('installer.back')} onClick={() => set({ step: STEPS.indexOf('summary'), error: null })} />}
          {name === 'install' && s.done && <Button primary label={s.rebooting ? tr('installer.done.rebooting') : tr('installer.done.reboot')}
            onClick={() => { if (!s.rebooting) { set({ rebooting: true }); admin.run('install-reboot').catch((e) => set({ rebooting: false, error: e.message })); } }} />}
        </View>
      </View>
      {side.narrow && side.shown ? <SidebarOverlay width={200} onClose={side.close}>{list}</SidebarOverlay> : null}
      {/* the final button is the person's alone: an AI agent can never answer it (Hands; the installer is person-only too) */}
      {s.asking && <ConfirmDialog destructive handsDeny title={tr('installer.confirm.title')} detail={tr('installer.confirm.detail', { disk: s.disk?.path || '' })}
        okLabel={tr('installer.summary.install')} cancelLabel={tr('installer.manual.cancel')} onCancel={() => set({ asking: false })} onOk={startInstall} />}
    </View>
  );
}
