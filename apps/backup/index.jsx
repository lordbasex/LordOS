// Backups — scheduled snapshots of the home folder to an external disk or a folder, like Time
// Machine (see docs/SYSTEM.md). The engine lives in lord-server (lord.backup): a lowest-priority
// thread that copies only what changed and hard-links the rest. This app picks the destination,
// schedule and exclusions, shows progress, and lets you browse backups by date and restore a
// file, a folder or everything.
import {
  View, Text, ScrollView, Segmented, Toggle, Button, TextInput, PasswordField, usePassword, samePasswords, useTheme, useBackup, backup, fs, wm, t as tr, errorText,
  formatBytes, formatDate, formatTime, formatNumber, weekdayName, direction,
  Toolbar, ToolbarButton, ToolbarSpacer, MenuButton, SidebarItem, SectionTitle, EmptyState, GroupBox, FormRow, Hairline, spacing, typeScale,
  useSidebar, SidebarToggle, SidebarOverlay, cloudModel, FilePicker, NO_SELECTION, clickSelect, SkinRegion, useSkinned, commandBar, pickCommand,
  useSettings, menuBarPrefs, menuBarPatch,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { exclusionFor, addExclusion, restoreTarget, baseName, within, destPlace, openSafes, lastDays, wrongFiles, wrongIn } from './model.js';

// ---- icon: a clock with a returning arrow (drawn with View) ----
export function Icon({ size }) {
  const s = size, ring = s * 0.62, bw = Math.max(1.5, s * 0.06);
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, alignItems: 'center', justifyContent: 'center',
      background: 'linear-gradient(180deg, #2e8b57 0%, #1d5c3a 100%)', direction: 'ltr' }}>
      <View style={{ width: ring, height: ring, borderRadius: ring / 2, border: `${bw}px solid #fff`, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ position: 'absolute', left: ring / 2 - bw / 2 - bw, top: ring * 0.16, width: bw, height: ring * 0.36, backgroundColor: '#fff', borderRadius: bw / 2 }} />
        <View style={{ position: 'absolute', left: ring / 2 - bw, top: ring / 2 - bw * 1.5, width: ring * 0.3, height: bw, backgroundColor: '#fff', borderRadius: bw / 2 }} />
      </View>
      {/* the arrow's gap (top left) and its head */}
      <View style={{ position: 'absolute', left: s * 0.13, top: s * 0.17, width: s * 0.2, height: s * 0.2, backgroundColor: '#25744a', borderRadius: s * 0.04 }} />
      <View style={{ position: 'absolute', left: s * 0.16, top: s * 0.3, width: s * 0.17, height: bw * 1.4, backgroundColor: '#fff', borderRadius: bw }} />
      <View style={{ position: 'absolute', left: s * 0.26, top: s * 0.2, width: bw * 1.4, height: s * 0.13, backgroundColor: '#fff', borderRadius: bw }} />
      {/* disk at the bottom */}
      <View style={{ position: 'absolute', left: s * 0.25, bottom: s * 0.08, width: s * 0.5, height: s * 0.07, borderRadius: s * 0.03, backgroundColor: 'rgba(255,255,255,0.55)' }} />
    </View>
  );
}

// ---- helpers ----
const when = (sec) => {
  if (!sec) return '';
  const d = new Date(sec * 1000), now = new Date();
  const same = d.toDateString() === now.toDateString();
  return same ? tr('backup.todayAt', { time: formatTime(d) }) : `${formatDate(d, 'short')} ${formatTime(d)}`;
};
const since = (sec) => (lastDays(sec, Date.now() / 1000) ? `${weekdayName(new Date(sec * 1000).getDay(), false)} ${formatTime(new Date(sec * 1000))}` : when(sec));
// a backup's name is its local time: 2026-12-24-101500 → seconds
const idTime = (id) => { const m = /^(\d{4})-(\d\d)-(\d\d)-(\d\d)(\d\d)(\d\d)$/.exec(id); return m ? new Date(+m[1], m[2] - 1, +m[3], +m[4], +m[5], +m[6]).getTime() / 1000 : 0; };
// a name in another script at the start of a line would turn a right-to-left line around: kept apart (Unicode's isolate)
const apart = (name) => (direction() === 'rtl' ? `\u2068${name}\u2069` : name);
// code lines from C (backup.c, errcode.h) → translated text; anything else is shown as is
const errText = (e) => (e ? errorText(e) : '');
const pct = (a, b) => (b > 0 ? Math.min(1, a / b) : 0);
const join = (a, b) => (a ? `${a}/${b}` : b);

function Bar({ value }) {
  const th = useTheme();
  return (
    <View style={{ height: 6, borderRadius: 3, backgroundColor: th.control, overflow: 'hidden', direction: 'ltr' }}>
      <View style={{ width: `${Math.round(value * 1000) / 10}%`, height: 6, borderRadius: 3, backgroundColor: th.accent }} />
    </View>
  );
}

function Row({ children, style }) {
  return <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, ...style }}>{children}</View>;
}

function Label({ children, dim, size = 13, weight = 400, style }) {
  const th = useTheme();
  return <Text style={{ fontSize: size, fontWeight: weight, color: dim ? th.textDim : th.text, textAlign: 'start', ...style }}>{children}</Text>;
}

// Width of a box after layout (re-measured on every render).
function useWidth(ref, initial) {
  const [w, setW] = useState(initial);
  useEffect(() => {
    const id = setTimeout(() => {
      if (!ref.current) return;
      const lw = Math.round(lord.getLayout(ref.current.id)[2]);
      if (lw > 0 && Math.abs(lw - w) > 2) setW(lw);
    }, 20);
    return () => clearTimeout(id);
  });
  return w;
}

// Small drawn glyphs (no icon font): a folder, a document and an external drive.
function FolderGlyph({ color = '#5ea7ff' }) {
  return (
    <View style={{ width: 16, height: 13, justifyContent: 'flex-end' }}>
      <View style={{ position: 'absolute', top: 0, left: 0, width: 7, height: 4, borderRadius: 1.5, backgroundColor: color }} />
      <View style={{ height: 11, borderRadius: 2.5, backgroundColor: color }} />
    </View>
  );
}
// a page with three lines of text: a bare outline read as an empty check box, one that never checked (GitHub #231)
function FileGlyph({ color }) {
  const line = (w) => <View style={{ width: w, height: 1.5, borderRadius: 1, backgroundColor: color }} />;
  return (
    <View style={{ width: 12, height: 15, marginHorizontal: 2, borderRadius: 2.5, border: `1.5px solid ${color}`, paddingHorizontal: 1.5, justifyContent: 'center', gap: 1.5 }}>
      {line(6)}{line(6)}{line(4)}
    </View>
  );
}
function DriveGlyph({ color }) {
  return (
    <View style={{ width: 26, height: 18, borderRadius: 4, backgroundColor: color, justifyContent: 'center', direction: 'ltr' }}>
      <View style={{ position: 'absolute', right: 5, width: 4, height: 4, borderRadius: 2, backgroundColor: '#30d158' }} />
    </View>
  );
}

function Confirm({ title, body, ok, onOk, onCancel, danger }) {
  const th = useTheme();
  return (
    <View modal style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.35)', alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: 420, maxWidth: '94%', padding: spacing.xl, gap: spacing.m, borderRadius: 12, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`, boxShadow: '0 12px 40px rgba(0,0,0,0.45)' }}>
        <Label size={typeScale.headline} weight={600}>{title}</Label>
        <Label dim style={{ lineHeight: 1.4 }}>{body}</Label>
        <Row style={{ justifyContent: 'flex-end', gap: spacing.s, marginTop: spacing.xs }}>
          <Button label={tr('backup.cancel')} onClick={onCancel} />
          <Button label={ok} primary final onClick={onOk} style={danger ? { backgroundColor: '#d9443b' } : null} />
        </Row>
      </View>
    </View>
  );
}

// ---- header: status and buttons ----
function Header({ st }) {
  const th = useTheme();
  const [err, setErr] = useState('');
  const running = st && (st.state === 'running' || st.state === 'paused');
  const p = st?.progress || {};
  const bad = wrongFiles(st?.check);
  let line;
  if (!st) line = tr('backup.unavailable');
  else if (!st.dest) line = tr('backup.noDest');
  else if (st.state === 'running') line = tr('backup.running', { files: formatNumber(p.files || 0, 0), total: formatNumber(p.totalFiles || 0, 0) });
  else if (st.state === 'paused') line = st.battery ? tr('backup.pausedBattery') : tr('backup.paused');
  else if (st.state === 'restoring') line = tr('backup.restoring');
  else if (st.state === 'deleting') line = tr('backup.deleting');
  else if (st.state === 'locked') line = tr('backup.lockedLine');
  else if (st.state === 'unlocking') line = tr('backup.encWorking');
  else if (st.checking) line = tr('backup.checking');       // the disk hasn't answered yet: nothing is known about it
  else if (st.state === 'nodest' || !st.destAvailable) line = tr('backup.destMissing');
  else line = st.lastOk ? tr('backup.lastOk', { when: when(st.lastOk) }) : tr('backup.never');
  const next = st && st.next && !running && st.state !== 'restoring' ? tr('backup.next', { when: when(st.next) }) : '';
  const act = (fn) => { setErr(''); try { fn(); } catch (e) { setErr(String(e.message || e)); } };
  return (
    <View style={{ paddingHorizontal: spacing.xl, paddingTop: spacing.l, paddingBottom: spacing.m, gap: spacing.m }}>
      <Row style={{ gap: spacing.l }}>
        <Icon size={56} />
        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
          <Label size={typeScale.title} weight={600}>{tr('backup.title')}</Label>
          <Label dim size={typeScale.callout}>{line}</Label>
          {next ? <Label dim size={typeScale.callout}>{next}</Label> : null}
          {st && st.last && st.last.ok === 0 && st.last.error && !running ? <Label size={typeScale.callout} style={{ color: '#e5534b' }}>{tr('backup.lastError', { error: errText(st.last.error) })}</Label> : null}
          {/* machines that were running: their disks in that backup are the previous backup's (docs/VIRTUALIZATION.md 6.14) */}
          {st && st.last && st.last.ok !== 0 && st.last.machinesBusy > 0 && !running ? <Label dim size={typeScale.callout}>{tr('backup.machinesBusy', { count: st.last.machinesBusy })}</Label> : null}
          {/* safes that were open: a disk in use isn't copied (docs/ENCRYPTED-DISKS.md section 9) */}
          {!running ? openSafes(st?.last).map((s, i) => (
            <Label key={i} size={typeScale.callout} style={{ color: th.mode === 'dark' ? '#d29922' : '#8a5a00' }}>{tr(s.key, { name: apart(s.name), when: s.copied ? since(s.copied) : '' })}</Label>
          )) : null}
          {/* encrypted backups made wrong before 0.8.10.5 (docs/SYSTEM.md): said, never changed by themselves */}
          {!running && bad ? (bad.running ? <Label dim size={typeScale.callout}>{tr('backup.check.running', { count: formatNumber(bad.count, 0) })}</Label> : (
            <View style={{ gap: 2, paddingTop: spacing.xs }}>
              <Label size={typeScale.callout} weight={600} style={{ color: '#e5534b' }}>{bad.exposed ? tr('backup.check.title') : errText('backup.verifyFailed')}</Label>
              {bad.lines.map((l) => <Label key={l.key} size={typeScale.callout}>{tr(l.key, { count: formatNumber(l.count, 0) })}</Label>)}
              <Label dim size={typeScale.callout} style={{ lineHeight: 1.35 }}>{tr('backup.check.where', { list: bad.ids.slice(0, 6).map((id) => when(idTime(id))).join(' · ') + (bad.ids.length > 6 || bad.more ? ' …' : '') })}</Label>
              {bad.exposed ? <Label dim size={typeScale.callout} style={{ lineHeight: 1.35 }}>{tr('backup.check.what')}</Label> : null}
            </View>
          )) : null}
          {err ? <Label size={typeScale.callout} style={{ color: '#e5534b' }}>{err}</Label> : null}
        </View>
        {running ? (
          <Row style={{ gap: spacing.s }}>
            <Button final label={st.userPause ? tr('backup.resume') : tr('backup.pause')} onClick={() => act(() => backup.pause(!st.userPause))} />
            <Button label={tr('backup.stop')} final onClick={() => act(() => backup.cancel())} />
          </Row>
        ) : (
          <Button label={tr('backup.now')} primary onClick={() => act(() => backup.runNow())} />
        )}
      </Row>
      {running ? (
        <View style={{ gap: spacing.xs }}>
          <Bar value={pct(p.bytes || 0, p.totalBytes || 0)} />
          <Row>
            <Label dim size={typeScale.caption} style={{ flex: 1, whiteSpace: 'nowrap', overflow: 'hidden' }}>{p.file || ''}</Label>
            <Label dim size={typeScale.caption}>{tr('backup.bytes', { done: formatBytes(p.bytes || 0), total: formatBytes(p.totalBytes || 0) })}</Label>
          </Row>
        </View>
      ) : null}
    </View>
  );
}

// ---- Settings ----
function Settings({ st }) {
  const th = useTheme();
  const [cfg, setCfg] = useState(() => backup.config() || { dest: '', interval: 'hourly', pauseOnBattery: true, exclude: [] });
  const [vols, setVols] = useState(() => { try { return fs.volumes(); } catch (e) { return []; } });
  const [folder, setFolder] = useState('');
  const [ex, setEx] = useState('');
  const [err, setErr] = useState('');
  const [destErr, setDestErr] = useState('');      // a destination lord-server refused (backup.destInHome, destCloud, …)
  const [typing, setTyping] = useState(false);     // the typed-path row, hidden until "Type a Path…"
  const [exErr, setExErr] = useState('');
  const [prefs, setPrefs] = useSettings();        // settings.menuBar.backup: the item by the clock (sdk/backupstatus.jsx)
  const [picking, setPicking] = useState(null);   // 'dest' | 'exclude': the system file dialog, in folder mode (#200)
  const home = useMemo(() => { try { return fs.home(); } catch (e) { return ''; } }, []);
  const save = (c, onErr = setErr) => {
    setErr(''); setDestErr('');
    try { backup.configure(c); setCfg(backup.config() || c); return true; } catch (e) { onErr(String(e.message || e)); return false; }
  };
  // a new destination: lord-server checks it without holding the desktop, and says how it went in st.choice. A refusal
  // shows in the Destination box, next to what was chosen; the row to type a path closes when it is taken
  const asked = useRef(false);
  const setDest = (dest) => { asked.current = save({ ...cfg, dest }, setDestErr); return asked.current; };
  const choice = st && st.choice;
  useEffect(() => {
    if (!asked.current || !choice || !choice.done) return;
    asked.current = false;
    if (choice.ok) { setFolder(''); setTyping(false); } else setDestErr(errText(choice.error));
  }, [st]);
  const expand = (p) => (p.startsWith('~') ? home + p.slice(1) : p);
  const short = (p) => (home && p.startsWith(home) ? `~${p.slice(home.length)}` : p);
  useEffect(() => { const id = setInterval(() => { try { setVols(fs.volumes()); } catch (e) { /* no disks */ } }, 5000); return () => clearInterval(id); }, []);
  // the settings changed elsewhere (`lordos-backup dest|interval|exclude|battery`, which pushes a status): show them, so a
  // later change here never puts the old ones back
  useEffect(() => {
    const c = backup.config();
    if (c && JSON.stringify(c) !== JSON.stringify(cfg)) setCfg(c);
  }, [st]);
  // a Cloud account's mount is never offered: lord-server refuses it as a destination (#208, backup.destCloud)
  // a disk plugged in or out: the destination is looked at again
  const mounted = vols.map((v) => v.path).join('\n');
  useEffect(() => { backup.status(); }, [mounted]);
  const removable = vols.filter((v) => v.path !== home && v.path !== '/' && !cloudModel.isCloudVolume(v, home));
  // an exclusion, typed or chosen: a folder inside the home folder, which is what Backups copies (apps/backup/model.js)
  const exclude = (input) => {
    const r = exclusionFor(input, home);
    if (!r) return false;
    if (r.error) { setExErr(tr(r.error)); return false; }
    setExErr('');
    save({ ...cfg, exclude: addExclusion(cfg.exclude, r.rel) });
    return true;
  };
  const addExclude = () => { if (exclude(ex)) setEx(''); };
  const useFolder = () => { if (folder.trim()) setDest(expand(folder.trim())); };
  const picked = (p) => {
    const path = Array.isArray(p) ? p[0] : p;
    const what = picking;
    setPicking(null);
    if (typeof path !== 'string' || !path) return;
    if (what === 'dest') setDest(path); else exclude(path);
  };
  return (
    <View style={{ flex: 1 }}>
      <ScrollView style={{ flex: 1 }}>
        <View style={{ alignItems: 'center', paddingHorizontal: spacing.xl, paddingTop: spacing.l, paddingBottom: spacing.xxl }}>
          <View style={{ width: '100%', maxWidth: 640, gap: spacing.xxl }}>
            <GroupBox title={tr('backup.dest')} footer={tr('backup.destHelp')}>
              {cfg.dest ? (() => {
                // what was chosen, in one row: the disk and the folder inside it, or the short path off every disk
                const at = destPlace(cfg.dest, removable);
                const line = at && at.vol
                  ? (at.rel ? tr('backup.goesTo', { disk: at.vol.name || at.vol.path, path: at.rel }) : tr('backup.current', { path: at.vol.name || at.vol.path }))
                  : tr('backup.current', { path: short(cfg.dest) });
                return (
                  <Row style={{ minHeight: 52, gap: spacing.m, paddingVertical: spacing.s }}>
                    {at && at.vol ? <DriveGlyph color={th.accent} /> : <FolderGlyph color={th.accent} />}
                    <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
                      <Label weight={500} style={{ whiteSpace: 'nowrap', overflow: 'hidden' }}>{line}</Label>
                      {st && st.destAvailable === null ? <Label dim size={typeScale.caption}>{tr('backup.checking')}</Label> : null}
                      {st && st.destTotal > 0 ? <Label dim size={typeScale.caption}>{tr('backup.free', { free: formatBytes(st.destFree), total: formatBytes(st.destTotal) })}</Label> : null}
                    </View>
                    {/* Change… only opens the dialog; the pick in it is the final step */}
                    <Button small label={tr('backup.change')} onClick={() => { setDestErr(''); setPicking('dest'); }} />
                    <Button small final label={tr('backup.stopUsing')} onClick={() => save({ ...cfg, dest: '' }, setDestErr)} />
                  </Row>
                );
              })() : null}
              {removable.map((v) => {
                const on = within(cfg.dest, v.path);
                return (
                  <View key={v.path} handsFinal onClick={() => setDest(v.path)}
                    style={{ minHeight: 48, flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingVertical: spacing.s }}>
                    <DriveGlyph color={th.mode === 'dark' ? '#8e8e93' : '#aeaeb2'} />
                    <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
                      <Label weight={500} style={{ whiteSpace: 'nowrap', overflow: 'hidden' }}>{v.name || v.path}</Label>
                      <Label dim size={typeScale.caption}>{tr('backup.volFree', { free: formatBytes(v.free || 0), total: formatBytes(v.total || 0), fs: v.fs || '' })}</Label>
                      {['vfat', 'exfat', 'msdos', 'ntfs', 'ntfs3', 'fuseblk'].includes(v.fs) ? <Label size={typeScale.caption} style={{ color: '#d29922' }}>{tr('backup.noLinks')}</Label> : null}
                    </View>
                    <Text style={{ width: 18, fontSize: 15, fontWeight: 600, color: th.accent, textAlign: 'center' }}>{on ? '✓' : ''}</Text>
                  </View>
                );
              })}
              {!removable.length ? <View style={{ minHeight: 36, justifyContent: 'center' }}><Label dim size={typeScale.callout}>{tr('backup.noDisks')}</Label></View> : null}
              {!typing ? (
                <Row style={{ minHeight: 44, gap: spacing.s }}>
                  {!cfg.dest ? <Button primary label={tr('backup.chooseFolder')} onClick={() => { setDestErr(''); setPicking('dest'); }} /> : null}
                  <View style={{ flex: 1 }} />
                  {/* only shows the typed-path row */}
                  <Button small plain label={tr('backup.typePath')} onClick={() => setTyping(true)} />
                </Row>
              ) : null}
              {typing ? (
                <Row style={{ minHeight: 44, gap: spacing.s }}>
                  <TextInput value={folder} onChange={(v) => { setFolder(v); setDestErr(''); }} placeholder={tr('backup.folderPlaceholder')} style={{ flex: 1 }} onSubmit={useFolder} />
                  <Button label={tr('backup.useFolder')} final onClick={useFolder} />
                  <Button plain label={tr('backup.cancel')} onClick={() => { setTyping(false); setFolder(''); }} />
                </Row>
              ) : null}
              {/* a refused choice, or a saved destination the engine won't use (backup.destInHome, destCloud, …) */}
              {(() => {
                const le = st && st.last && st.last.ok === 0 && typeof st.last.error === 'string' && st.last.error.startsWith('backup.dest') ? errText(st.last.error) : '';
                const msg = destErr || (cfg.dest ? le : '');
                return msg ? <View style={{ minHeight: 32, justifyContent: 'center' }}><Label size={typeScale.callout} style={{ color: '#e5534b', lineHeight: 1.35 }}>{msg}</Label></View> : null;
              })()}
            </GroupBox>
            <GroupBox title={tr('backup.schedule')} footer={tr('backup.retention')}>
              <Row style={{ minHeight: 44 }}>
                <Segmented appearance="neutral" fill final style={{ flex: 1 }} value={cfg.interval} onChange={(v) => save({ ...cfg, interval: v })}
                  options={[['hourly', tr('backup.hourly')], ['daily', tr('backup.daily')], ['weekly', tr('backup.weekly')], ['manual', tr('backup.manual')]]} />
              </Row>
              <Row style={{ minHeight: 48, gap: spacing.m, paddingVertical: spacing.s }}>
                <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
                  <Label>{tr('backup.battery')}</Label>
                  <Label dim size={typeScale.caption} style={{ lineHeight: 1.35 }}>{tr('backup.priority')}</Label>
                </View>
                <Toggle small on={cfg.pauseOnBattery !== false} onChange={(v) => save({ ...cfg, pauseOnBattery: v })} />
              </Row>
              {/* the item by the clock, like Time Machine's (sdk/backupstatus.jsx); off until turned on; the same key as
                  Settings → Desktop & Dock → Menu Bar */}
              <Row style={{ minHeight: 48, gap: spacing.m, paddingVertical: spacing.s }}>
                <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
                  <Label>{tr('backup.menuBar')}</Label>
                  <Label dim size={typeScale.caption} style={{ lineHeight: 1.35 }}>{tr('backup.menuBarHint')}</Label>
                </View>
                <Toggle small on={menuBarPrefs(prefs).backup} onChange={(v) => setPrefs(menuBarPatch(prefs, 'backup', v))} />
              </Row>
            </GroupBox>
            <GroupBox title={tr('backup.exclude')} footer={tr('backup.excludeHelp')}>
              {(cfg.exclude || []).map((x) => (
                <Row key={x} style={{ minHeight: 36 }}>
                  <FolderGlyph color={th.textDim} />
                  <Label style={{ flex: 1, minWidth: 0, whiteSpace: 'nowrap', overflow: 'hidden' }}>~/{x}</Label>
                  <Button small plain final label={tr('backup.remove')} onClick={() => save({ ...cfg, exclude: cfg.exclude.filter((y) => y !== x) })} />
                </Row>
              ))}
              <Row style={{ minHeight: 44, gap: spacing.s }}>
                <TextInput value={ex} onChange={(v) => { setEx(v); setExErr(''); }} placeholder={tr('backup.excludePlaceholder')} style={{ flex: 1 }} onSubmit={addExclude} />
                <Button label={tr('backup.add')} final onClick={addExclude} />
                <Button label={tr('backup.choose')} onClick={() => { setExErr(''); setPicking('exclude'); }} />
              </Row>
              {exErr ? <View style={{ minHeight: 32, justifyContent: 'center' }}><Label size={typeScale.callout} style={{ color: '#e5534b', lineHeight: 1.35 }}>{exErr}</Label></View> : null}
            </GroupBox>
            <Encryption st={st} cfg={cfg} save={save} />
            {err ? <Label size={typeScale.callout} style={{ color: '#e5534b' }}>{err}</Label> : null}
          </View>
        </View>
      </ScrollView>
      {/* the destination's dialog never offers a Cloud account's folder (#208); the exclusions' one starts in the home folder */}
      {picking ? (
        <View onMouseDown={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.2)' }}>
          {/* choosing saves at once (the destination, an exclusion): final, the person's own pick (Hands) */}
          <FilePicker mode="folder" cloud={false} finalPick title={tr(picking === 'dest' ? 'backup.pickDest' : 'backup.pickExclude')}
            start={picking === 'dest' ? cfg.dest || '' : ''} onClose={() => setPicking(null)} onPick={picked} />
        </View>
      ) : null}
    </View>
  );
}

// ---- Encryption (Monocypher: chunked XChaCha20-Poly1305, key from Argon2id) ----
function Encryption({ st, cfg, save }) {
  const th = useTheme();
  // the passphrase is typed into secret fields when it can be (PasswordField, docs/TEXT-INPUT-SECRET.md): then it never
  // is in JavaScript, and lord.backup.unlockSecret reads it natively from the fields' handles
  const p1 = usePassword();
  const p2 = usePassword();
  const [err, setErr] = useState('');
  const [wantOn, setWantOn] = useState(false);
  const destEnc = !!(st && st.destEncrypted);
  const locked = !!(st && st.locked);
  const busy = st && st.state === 'unlocking';
  const u = st?.unlock;
  useEffect(() => { if (u && u.done && u.ok) { p1.clear(); p2.clear(); setWantOn(false); } }, [u && u.done, u && u.ok]);
  const run = (fn) => { setErr(''); try { fn(); } catch (e) { setErr(String(e.message || e)); } };
  const turnOn = () => {
    if (p1.chars < 8) { setErr(tr('backup.encShort')); return; }
    if (!samePasswords(p1, p2)) { setErr(tr('backup.encMismatch')); return; }
    run(() => {
      if (!cfg.encrypt) save({ ...cfg, encrypt: true });
      if (p1.native) { if (backup.unlockSecret(p1.take(), p2.take(), true) === false) setErr(tr('backup.encMismatch')); } else backup.unlock(p1.text, true);
    });
  };
  const unlock = () => run(() => { if (p1.native) backup.unlockSecret(p1.take(), 0, false); else backup.unlock(p1.text, false); });
  const setup = !destEnc && (wantOn || cfg.encrypt);
  // encryption.json is there and can't be read: nothing is backed up in the clear, and the reason is said
  if (st && st.encryptionUnreadable) {
    return <GroupBox title={tr('backup.encryption')}><Row style={{ minHeight: 48 }}><Label size={typeScale.callout} style={{ flex: 1, lineHeight: 1.35, color: '#e5534b' }}>{errText('backup.encUnreadable')}</Label></Row></GroupBox>;
  }
  // whether the backups there are encrypted isn't known until the disk answers: neither "turn it on" nor "it is off"
  if (st && st.checking && !destEnc && !busy && !wantOn) {
    return <GroupBox title={tr('backup.encryption')}><Row style={{ minHeight: 48 }}><Label dim size={typeScale.callout}>{tr('backup.checking')}</Label></Row></GroupBox>;
  }
  const msg = busy ? tr('backup.encWorking') : u && u.done && !u.ok ? errText(u.error) : err;
  return (
    <GroupBox title={tr('backup.encryption')}>
      {!destEnc && !setup ? (
        <Row style={{ minHeight: 48, gap: spacing.m, paddingVertical: spacing.s }}>
          <Label dim size={typeScale.callout} style={{ flex: 1, lineHeight: 1.35 }}>{tr('backup.encOffHelp')}</Label>
          {/* only opens the passphrase form below; its Turn on button is the final one */}
          <Toggle small final={false} on={false} onChange={() => (cfg.dest ? setWantOn(true) : setErr(tr('backup.noDest')))} />
        </Row>
      ) : null}
      {setup ? (
        <View style={{ gap: spacing.s, paddingVertical: spacing.m }}>
          <Label dim size={typeScale.callout} style={{ lineHeight: 1.35 }}>{tr('backup.encWarn')}</Label>
          <PasswordField field={p1} placeholder={tr('backup.encPass')} />
          <PasswordField field={p2} placeholder={tr('backup.encPass2')} onSubmit={turnOn} />
          <Row style={{ justifyContent: 'flex-end', gap: spacing.s, marginTop: spacing.xs }}>
            <Button label={tr('backup.encNo')} onClick={() => { setWantOn(false); p1.clear(); p2.clear(); if (cfg.encrypt) save({ ...cfg, encrypt: false }); }} />
            <Button label={tr('backup.encTurnOn')} primary onClick={turnOn} />
          </Row>
        </View>
      ) : null}
      {destEnc && locked ? (
        <View style={{ gap: spacing.s, paddingVertical: spacing.m }}>
          <Label dim size={typeScale.callout} style={{ lineHeight: 1.35 }}>{tr('backup.encLocked')}</Label>
          <Row style={{ gap: spacing.s }}>
            <PasswordField field={p1} placeholder={tr('backup.encPass')} style={{ flex: 1 }} onSubmit={unlock} />
            <Button label={tr('backup.encUnlock')} primary onClick={unlock} />
          </Row>
        </View>
      ) : null}
      {destEnc && !locked ? (
        <Row style={{ minHeight: 44 }}>
          <Label style={{ flex: 1 }}>{tr('backup.encOn')}</Label>
          <Button small final label={tr('backup.encLock')} onClick={() => run(() => backup.lock())} />
        </Row>
      ) : null}
      {msg ? <View style={{ minHeight: 32, justifyContent: 'center' }}><Label size={typeScale.callout} style={{ color: busy ? th.textDim : '#e5534b' }}>{msg}</Label></View> : null}
    </GroupBox>
  );
}

// ---- Backups: timeline and browser ----
function Browser({ st }) {
  const th = useTheme();
  const [snaps, setSnaps] = useState(() => backup.list());
  const [sel, setSel] = useState(null);
  const [rel, setRel] = useState('');
  const [items, setItems] = useState([]);
  // the rows picked, as in Files: a click picks one, Shift a range from the last one, Ctrl (or ⌘) adds or takes out (#231)
  const [pick, setPick] = useState(NO_SELECTION);
  const [replace, setReplace] = useState(false);
  const [ask, setAsk] = useState(null);       // 'all' | 'delete'
  const [err, setErr] = useState('');
  const lastWhen = st?.last?.when, stateNow = st?.state, reads = st?.reads;
  useEffect(() => { setSnaps(backup.list()); }, [lastWhen, stateNow, reads]);
  const list = useMemo(() => [...snaps].reverse(), [snaps]);
  useEffect(() => { if (!sel && list.length) setSel(list[0].id); if (sel && !snaps.find((s) => s.id === sel)) setSel(list[0]?.id || null); }, [list]);
  // the folder shown: lord-server reads it from the disk without holding the desktop (null until then; st.reads says when)
  const [slow, setSlow] = useState(false);     // it takes a while: said, instead of an empty folder
  const got = useRef(null);
  useEffect(() => {
    setPick(NO_SELECTION);
    setItems([]);
    setErr('');
    setSlow(false);
    got.current = null;
    if (!sel) return undefined;
    const id = setTimeout(() => { if (got.current === null) setSlow(true); }, 250);
    return () => clearTimeout(id);
  }, [sel, rel]);
  useEffect(() => {
    if (!sel || got.current === `${sel}|${rel}`) return;
    let l = [], bad = '';
    try { l = backup.ls(sel, rel); } catch (e) { bad = String(e.message || e); }
    if (l === null) return;
    got.current = `${sel}|${rel}`;
    setItems(l);
    setErr(bad);
    setSlow(false);
  }, [sel, rel, reads]);
  const busy = st && st.state !== 'idle' && st.state !== 'nodest';
  const lastRestored = useRef('');               // what was asked for: Recover looks in the same (after opening the window again, in everything)
  const restore = (r, recover = false) => {
    if (r == null) return;
    setErr('');
    lastRestored.current = r;
    try { backup.restore(sel, r, recover ? { recover: true } : { replace }); } catch (e) { setErr(String(e.message || e)); }
  };
  const picked = pick.selected;
  const target = restoreTarget(rel, picked);
  // grouped by day
  const groups = [];
  for (const s of list) {
    const d = new Date(s.time * 1000);
    const key = d.toDateString();
    if (!groups.length || groups[groups.length - 1].key !== key) groups.push({ key, date: d, items: [] });
    groups[groups.length - 1].items.push(s);
  }
  const crumbs = rel ? rel.split('/') : [];
  const rr = st?.restore;
  const box = useRef(null);
  const width = useWidth(box, 760);
  const narrow = width < 700;
  // a small window: the list of backups hides behind a toolbar button and opens over the files
  const side = useSidebar(640, 'backup');
  if (!list.length) {
    // "No backups" only when the disk is there and has said so
    if (st?.dest && (st.checking || st.destAvailable === false)) return <EmptyState icon={<Icon size={56} />} title={tr(st.checking ? 'backup.checking' : 'backup.destMissing')} />;
    return <EmptyState icon={<Icon size={56} />} title={tr('backup.emptyTitle')} hint={st?.dest ? tr('backup.emptyBody') : tr('backup.emptyNoDest')} />;
  }
  const whenSel = () => when(snaps.find((s) => s.id === sel)?.time);
  const caption = { fontSize: typeScale.caption, fontWeight: 600, color: th.textDim, whiteSpace: 'nowrap' };
  const restoreLabel = picked.length > 1 ? tr('backup.restoreSelected', { count: Math.min(picked.length, 64) })
    : picked.length ? tr('backup.restoreItem', { name: picked[0] }) : rel ? tr('backup.restoreFolder') : tr('backup.restorePick');
  const keys = items.map((it) => it.name);
  const restoring = st?.state === 'restoring' && rr && rr.id === sel && rr.count > 1;
  const sidebar = (
    <View style={{ width: 220, ...(side.narrow ? { flex: 1 } : null), backgroundColor: th.sidebarBg }}>
      <ScrollView style={{ flex: 1 }}>
        <View style={{ paddingHorizontal: 10, paddingBottom: spacing.m, gap: 2 }}>
          {groups.map((g) => (
            <View key={g.key} style={{ gap: 2 }}>
              <SectionTitle>{formatDate(g.date, 'dayMonth')}</SectionTitle>
              {g.items.map((s) => (
                <SidebarItem key={s.id} label={formatTime(new Date(s.time * 1000))} selected={sel === s.id} onClick={() => { setSel(s.id); setRel(''); if (side.narrow) side.close(); }} />
              ))}
            </View>
          ))}
        </View>
      </ScrollView>
      <View style={{ height: 30, justifyContent: 'center', paddingHorizontal: spacing.l }}>
        <Hairline edge="top" />
        <Label dim size={typeScale.caption}>{tr('backup.count', { count: list.length })}</Label>
      </View>
      <Hairline edge="end" />
    </View>
  );
  return (
    <View style={{ flex: 1, flexDirection: 'row' }}>
      {side.narrow ? null : sidebar}
      <View ref={box} style={{ flex: 1, minWidth: 0 }}>
        <Toolbar>
          {side.narrow ? <SidebarToggle shown={side.shown} onClick={side.toggle} /> : null}
          <View style={{ flex: 1, minWidth: 0, flexDirection: 'row', alignItems: 'center', gap: spacing.xs, overflow: 'hidden' }}>
            <View onClick={() => setRel('')}><Text style={{ fontSize: typeScale.body, fontWeight: 600, color: rel ? th.accent : th.text, whiteSpace: 'nowrap' }}>{tr('backup.home')}</Text></View>
            {crumbs.map((c, i) => (
              <Row key={i} style={{ gap: spacing.xs }}>
                <Text style={{ fontSize: typeScale.body, color: th.textDim }}>{direction() === 'rtl' ? '‹' : '›'}</Text>
                <View onClick={() => setRel(crumbs.slice(0, i + 1).join('/'))}>
                  <Text style={{ fontSize: typeScale.body, color: i === crumbs.length - 1 ? th.text : th.accent, whiteSpace: 'nowrap' }}>{c}</Text>
                </View>
              </Row>
            ))}
          </View>
          <ToolbarButton label={tr('backup.openFiles')} onClick={() => { const p = backup.path(sel); if (p) wm.open('files', { new: true, args: { path: rel ? `${p}/${rel}` : p } }); }} />
        </Toolbar>
        <View style={{ height: 26, flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: spacing.l }}>
          <View style={{ width: 18 }} />
          <Text style={[caption, { flex: 1, textAlign: 'start' }]}>{tr('backup.col.name')}</Text>
          <Text style={[caption, { width: 90, textAlign: 'end' }]}>{tr('backup.col.size')}</Text>
          {!narrow ? <Text style={[caption, { width: 150, textAlign: 'end' }]}>{tr('backup.col.modified')}</Text> : null}
          <Hairline edge="bottom" />
        </View>
        <ScrollView resetKey={`${sel}|${rel}`} style={{ flex: 1 }}>
          <View style={{ paddingVertical: spacing.xs, paddingHorizontal: spacing.s }}>
            {items.map((it, i) => {
              const on = picked.includes(it.name);
              const dimFg = on ? 'rgba(255,255,255,0.85)' : th.textDim;
              return (
                <View key={it.name} onClick={(e) => setPick(clickSelect(pick, keys, it.name, { shift: !!e?.shift, toggle: !!(e?.ctrl || e?.meta), multiple: true }))}
                  onDoubleClick={() => it.dir && setRel(join(rel, it.name))}
                  style={{ flexDirection: 'row', alignItems: 'center', gap: 10, height: 28, paddingHorizontal: spacing.s, borderRadius: 6,
                    backgroundColor: on ? th.accent : i % 2 ? (th.mode === 'dark' ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.03)') : 'transparent' }}>
                  <View style={{ width: 18, alignItems: 'center' }}>
                    {it.dir ? <FolderGlyph color={on ? '#fff' : '#5ea7ff'} /> : it.link ? <Text style={{ fontSize: 13, color: dimFg }}>↪</Text> : <FileGlyph color={dimFg} />}
                  </View>
                  <Text style={{ flex: 1, fontSize: typeScale.body, color: on ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{it.name}</Text>
                  <Text style={{ width: 90, fontSize: typeScale.callout, color: dimFg, whiteSpace: 'nowrap', textAlign: 'end' }}>{it.dir ? '—' : formatBytes(it.size)}</Text>
                  {!narrow ? <Text style={{ width: 150, fontSize: typeScale.callout, color: dimFg, whiteSpace: 'nowrap', textAlign: 'end' }}>{when(it.mtime)}</Text> : null}
                </View>
              );
            })}
            {!items.length ? <EmptyState title={null} hint={err || (got.current !== null ? tr('backup.emptyFolder') : slow ? tr('backup.checking') : '')} /> : null}
          </View>
        </ScrollView>
        <View style={{ paddingHorizontal: spacing.l, paddingVertical: spacing.m, gap: spacing.s }}>
          <Hairline edge="top" />
          {wrongIn(st?.check, sel).map((l) => <Label key={l.key} size={typeScale.callout} style={{ color: '#e5534b' }}>{tr(l.key, { count: formatNumber(l.count, 0) })}</Label>)}
          {/* files that weren't protected in the encrypted backup: never put back by themselves; the person may have them apart */}
          {rr && rr.done && rr.id === sel && rr.emptyKey > 0 ? (
            <Row style={{ gap: spacing.s }}>
              <View style={{ flex: 1, minWidth: 0 }}>
                <Label size={typeScale.callout} style={{ color: '#e5534b' }}>{tr('backup.unprotected', { count: formatNumber(rr.emptyKey, 0) })}</Label>
                <Label dim size={typeScale.caption} style={{ whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{(rr.unprotected || []).join(' · ')}</Label>
              </View>
              {/* only asks: the Confirm's button is the final one */}
              <Button small final={false} label={tr('backup.recover')} disabled={busy} onClick={() => setAsk('recover')} />
            </Row>
          ) : null}
          {/* links of an encrypted backup are never made: the person has the list (docs/SYSTEM.md, "Encryption") */}
          {rr && rr.done && rr.id === sel && rr.links > 0 ? (
            <Row style={{ gap: spacing.s }}>
              <Label dim size={typeScale.callout} style={{ flex: 1, minWidth: 0 }}>{tr('backup.linksLeft', { count: formatNumber(rr.links, 0), file: baseName(rr.linksFile) })}</Label>
              {rr.linksFile ? <Button small label={tr('backup.notify.open')} onClick={() => wm.open('editor', { new: true, args: { path: rr.linksFile } })} /> : null}
            </Row>
          ) : null}
          {rr && rr.done && rr.id === sel && rr.recover && rr.folder ? (
            <Row style={{ gap: spacing.s }}>
              <Label size={typeScale.callout} style={{ flex: 1, minWidth: 0 }}>{tr('backup.recovered', { count: formatNumber(rr.files, 0), folder: baseName(rr.folder) })}</Label>
              <Button small label={tr('backup.openFiles')} onClick={() => wm.open('files', { new: true, args: { path: rr.folder } })} />
            </Row>
          ) : null}
          {restoring ? <Label size={typeScale.callout} dim style={{ whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>
            {tr('backup.restoringItem', { index: rr.index, count: rr.count, name: baseName(rr.current) })}</Label> : null}
          {rr && rr.done && rr.id === sel && !(rr.recover && rr.folder) ? (
            <Label size={typeScale.callout} dim>{rr.ok ? tr('backup.restoredInfo', { count: rr.files, both: rr.keptBoth, replaced: rr.replaced })
              : (rr.failed || []).length ? tr('backup.restoredInfo', { count: rr.files, both: rr.keptBoth, replaced: rr.replaced })
                : tr('backup.restoreFailed', { error: errText(rr.error) || tr('backup.restoreErrors', { count: rr.errors }) })}</Label>
          ) : null}
          {rr && rr.done && rr.id === sel && !rr.ok ? (rr.failed || []).map((f, i) => (
            <Label key={`f${i}`} size={typeScale.callout} style={{ color: '#e5534b', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>
              {tr('backup.restoreItemFailed', { name: baseName(f.rel), error: errText(f.error) })}</Label>
          )) : null}
          {rr && rr.done && rr.id === sel && rr.failedCount > (rr.failed || []).length ? (
            <Label size={typeScale.callout} style={{ color: '#e5534b' }}>{tr('backup.restoreMoreFailed', { count: rr.failedCount - (rr.failed || []).length })}</Label>
          ) : null}
          {err && items.length ? <Label size={typeScale.callout} style={{ color: '#e5534b' }}>{err}</Label> : null}
          {st?.destEncrypted ? <Label dim size={typeScale.caption}>{tr('backup.linksNever')}</Label> : null}
          <Row style={{ gap: spacing.s }}>
            <Toggle small final={false} on={replace} onChange={setReplace} />
            <Label size={typeScale.callout} style={{ whiteSpace: 'nowrap' }}>{tr('backup.replace')}</Label>
            <ToolbarSpacer />
            {narrow ? (
              <MenuButton title={tr('backup.more')} items={[
                { label: tr('backup.restoreAll'), disabled: busy, final: false, onClick: () => setAsk('all') },
                '-',
                // both only open a Confirm, whose OK button is the final one
                { label: tr('backup.delete'), destructive: true, disabled: busy, final: false, onClick: () => setAsk('delete') },
              ]} />
            ) : [
              <Button key="del" label={tr('backup.delete')} disabled={busy} onClick={() => setAsk('delete')} />,
              <Button key="all" label={tr('backup.restoreAll')} disabled={busy} onClick={() => setAsk('all')} />,
            ]}
            <Button label={restoreLabel} primary disabled={busy || target == null} style={{ maxWidth: narrow ? 200 : 260, overflow: 'hidden' }}
              onClick={() => restore(target)} />
          </Row>
        </View>
      </View>
      {ask === 'all' ? (
        <Confirm title={tr('backup.restoreAllTitle')} ok={tr('backup.restoreAll')}
          body={replace ? tr('backup.restoreAllReplace', { when: whenSel() }) : tr('backup.restoreAllKeep', { when: whenSel() })}
          onCancel={() => setAsk(null)} onOk={() => { setAsk(null); restore(''); }} />
      ) : null}
      {ask === 'recover' ? (
        <Confirm title={tr('backup.recoverTitle')} ok={tr('backup.recoverOk')} body={tr('backup.recoverBody')}
          onCancel={() => setAsk(null)} onOk={() => { setAsk(null); restore(lastRestored.current, true); }} />
      ) : null}
      {ask === 'delete' ? (
        <Confirm danger title={tr('backup.deleteTitle')} ok={tr('backup.delete')} body={tr('backup.deleteBody', { when: whenSel() })}
          onCancel={() => setAsk(null)} onOk={() => { setAsk(null); try { backup.remove(sel); } catch (e) { setErr(String(e.message || e)); } }} />
      ) : null}
      {side.narrow && side.shown ? <SidebarOverlay width={220} onClose={side.close}>{sidebar}</SidebarOverlay> : null}
    </View>
  );
}

export default function Backup() {
  const st = useBackup();
  useEffect(() => { backup.status(); }, []);      // somebody looks: lord-server looks at the disk again, and says so if it changed
  const [tab, setTab] = useState(() => (st && st.dest ? 'snapshots' : 'settings'));
  // (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → the shared shapes"): the two tabs as a command bar; the
  // backups, restoring and every setting stay Backup's
  const skinned = useSkinned('backup');
  const bar = skinned ? commandBar({ commands: [['snapshots', 'backup.tabSnapshots'], ['settings', 'backup.tabSettings']].map(([id, k]) => ({ id, label: tr(k), active: tab === id })) }) : null;
  const vm = bar ? { app: 'backup', ...bar, actions: { command: (id) => { const c = pickCommand(bar, id); if (c) setTab(c); } } } : null;
  return (
    <View style={{ flex: 1 }}>
      <Header st={st} />
      <SkinRegion app="backup" region="toolbar" model={vm}>
      <View style={{ height: 44, alignItems: 'center', justifyContent: 'center' }}>
        <Segmented appearance="neutral" value={tab} onChange={setTab} options={[['snapshots', tr('backup.tabSnapshots')], ['settings', tr('backup.tabSettings')]]} />
        <Hairline edge="bottom" />
      </View>
      </SkinRegion>
      {tab === 'snapshots' ? <Browser st={st} /> : <Settings st={st} />}
    </View>
  );
}
