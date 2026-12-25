// resize.jsx — Disks' resize (0.8.10, docs/SYSTEM.md "Disks"): the Resize dialog, the pending operations and their
// review, dry run, confirmation, run with a live command log, and the report saved in the home folder.
//
// Nothing is written while the person builds the list: Resize only adds a pending operation (resizemodel.js keeps the
// queue). Apply first runs every operation as a dry run (disk-resize … dry: the root side lists what it would run and
// write, nothing more), shows that list, and asks once more in a destructive, person-only confirmation (handsDeny; an
// AI agent lent this window can build the queue but never press Apply nor answer the confirmation, and lord-server
// refuses disk-resize from an agent's input anyway: hands.c's closed admin list). The root side validates everything
// again: the size, the table tag, BitLocker, hibernation, a dirty NTFS, the battery, the system disk.
import { View, Text, ScrollView, Button, TextInput, Segmented, Slider, ConfirmDialog, useTheme, useLocale, admin, fs, formatBytes, formatNumber, errorText, statusText, spacing, lordosVersion } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { PartGlyph, fsColor } from './icons.jsx';
import { fsName, diskTitle, partTitle } from './index.jsx';
import { parseProbe, fieldBytes, sizeText, fitSize, helpKey, localRefusal, add, undo, clear, kindOf, resizeArg, parseLog, parseDone, report, reportName, fromBase64, MIB } from './resizemodel.js';

const RED = '#ff453a', ORANGE = '#ff9f0a', GREEN = '#30d158';
// disk-resize's phases, in order (api.md §2)
const PHASES = ['check', 'backup', 'fs', 'table', 'kernel', 'grow', 'verify', 'done'];

function Card({ title, children, width = 520 }) {
  const t = useTheme();
  return (
    <View modal style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.35)', alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width, maxWidth: '94%', maxHeight: '92%', borderRadius: 12, backgroundColor: t.windowBg, border: `1px solid ${t.separator}`,
        boxShadow: '0 12px 40px rgba(0,0,0,0.45)', padding: 20, gap: 12 }}>
        <Text style={{ fontSize: 15, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
        {children}
      </View>
    </View>
  );
}

// A refusal: the root side's sentence, then what to do about it (BitLocker, Fast Startup, chkdsk, MBR, battery…).
export function Refusal({ code, params }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const help = helpKey(code);
  // a code of Disks' own (disks.*) is a UI text; the rest are the root side's (errors.json)
  const text = String(code).startsWith('disks.') ? tr(code, params || {}) : errorText({ code, params: params || {} });
  return (
    <View style={{ borderRadius: 8, backgroundColor: 'rgba(255,159,10,0.10)', border: '1px solid rgba(255,159,10,0.35)', padding: 10, gap: 6 }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: t.text, textAlign: 'start', lineHeight: 1.35 }}>{text}</Text>
      {help ? <Text style={{ fontSize: 12, color: t.text, textAlign: 'start', lineHeight: 1.4 }}>{tr(help, { win: 'Windows', ms: 'Microsoft', mac: 'Mac' })}</Text> : null}
    </View>
  );
}

// The partition as a bar: used data (what can't be given back), the new size, the room it can take after it. It
// mirrors in right to left like the slider under it (and the disk's bar), so the two always point the same way.
function SizeBar({ probe, to }) {
  const t = useTheme();
  const span = Math.max(probe.max, probe.size, 1);
  const used = probe.used != null ? Math.min(probe.used, to) : 0;
  return (
    <View style={{ height: 22, borderRadius: 6, backgroundColor: t.control, overflow: 'hidden', flexDirection: 'row', border: `1px solid ${t.separator}` }}>
      {used ? <View style={{ flexGrow: used / span, backgroundColor: fsColor(probe.fs) }} /> : null}
      <View style={{ flexGrow: Math.max(0, to - used) / span, backgroundColor: fsColor(probe.fs), opacity: 0.35 }} />
      <View style={{ width: 2, backgroundColor: t.text }} />
      <View style={{ flexGrow: Math.max(0, span - to) / span }} />
    </View>
  );
}

const decimalMark = () => { const s = formatNumber(1.5, 1); return s.includes(',') ? ',' : '.'; };

export function ResizeDialog({ disk, part, queue, onQueue, onClose }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const local = localRefusal(disk, part);
  const [probe, setProbe] = useState(null);
  const [err, setErr] = useState(null);
  const [text, setText] = useState('');
  const queued = (queue.ops || []).find((o) => o.part === part.name);
  useEffect(() => {
    if (local) return;
    let live = true;
    admin.run('disk-resize-probe', part.name, null, { quiet: true }).then((r) => {
      if (!live) return;
      const p = parseProbe(r);
      if (!p) { setErr({ code: 'disks.resize.badProbe' }); return; }
      setProbe(p);
      setText(sizeText(queued ? queued.to : p.size, decimalMark()));
    }, (e) => live && setErr({ code: e.code || 'disks.resize.badProbe', params: e.params, message: e.message }));
    return () => { live = false; };
  }, [part.name]);
  const refusal = local ? local.code : (err && err.code) || (probe && probe.refuse) || '';
  const refusalParams = local ? local.params : err ? err.params : probe ? probe.refuseParams : {};
  const bytes = probe ? fieldBytes(text, [probe.size, queued ? queued.to : 0], decimalMark()) : null;
  const fit = probe ? fitSize(bytes, probe) : null;
  const ok = probe && !refusal && fit && !fit.why;
  const addIt = () => {
    if (!ok) return;
    onQueue(add(queue, { part: part.name, disk: disk.name, from: probe.size, to: fit.bytes, fs: probe.fs, tag: probe.tag, used: probe.used, min: probe.min, max: probe.max }));
    onClose();
  };
  const maxMib = probe ? Math.floor(probe.max / MIB) : 1, minMib = probe ? Math.ceil(probe.min / MIB) : 0;
  return (
    <Card title={tr('disks.resize.title', { name: partTitle(part, tr) })}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <PartGlyph fstype={part.fstype} size={14} />
        <Text style={{ flex: 1, fontSize: 12, color: t.textDim, textAlign: 'start' }}>{[part.name, fsName(part.fstype) || tr('disks.noFs'), formatBytes(part.size), diskTitle(disk)].filter(Boolean).join(' · ')}</Text>
      </View>
      {refusal ? <Refusal code={refusal} params={refusalParams} /> : !probe ? (
        <Text style={{ fontSize: 12, color: t.textDim, textAlign: 'start' }}>{tr('disks.resize.probing')}</Text>
      ) : (
        <View style={{ gap: 10 }}>
          <SizeBar probe={probe} to={fit && fit.bytes ? fit.bytes : probe.size} />
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.m }}>
            <Text style={{ fontSize: 11, color: t.textDim }}>{tr('disks.resize.now', { size: formatBytes(probe.size) })}</Text>
            {probe.used != null ? <Text style={{ fontSize: 11, color: t.textDim }}>{tr('disks.resize.used', { size: formatBytes(probe.used) })}</Text> : null}
            <Text style={{ fontSize: 11, color: t.textDim }}>{tr('disks.resize.min', { size: formatBytes(probe.min) })}</Text>
            <Text style={{ fontSize: 11, color: t.textDim }}>{tr('disks.resize.max', { size: formatBytes(probe.max) })}</Text>
          </View>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
            <Text style={{ fontSize: 12, color: t.text }}>{tr('disks.resize.newSize')}</Text>
            <TextInput value={text} onChange={setText} style={{ width: 120 }} autoFocus onSubmit={addIt} placeholder={sizeText(probe.size, decimalMark())} />
            <Text style={{ fontSize: 12, color: t.textDim }}>{tr('disks.resize.unitHint')}</Text>
          </View>
          <View style={{ flexDirection: 'row' }}>
            <Slider width={440} min={minMib} max={Math.max(minMib + 1, maxMib)} step={Math.max(1, Math.round((maxMib - minMib) / 200))}
              value={Math.max(minMib, Math.min(maxMib, Math.round((fit && fit.bytes ? fit.bytes : probe.size) / MIB)))}
              accessibilityLabel={tr('disks.resize.newSize')} onChange={(v) => setText(sizeText(Math.round(v) * MIB, decimalMark()))} />
          </View>
          {fit && fit.why ? <Text style={{ fontSize: 11, color: fit.why === 'same' ? t.textDim : ORANGE, textAlign: 'start' }}>
            {tr(`disks.resize.why.${fit.why}`, { min: formatBytes(probe.min), max: formatBytes(probe.max) })}</Text> : (
            <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start', lineHeight: 1.35 }}>
              {tr(bytes < probe.size ? 'disks.resize.willShrink' : 'disks.resize.willGrow', { from: formatBytes(probe.size), to: formatBytes(fit.bytes), freed: formatBytes(Math.abs(probe.size - fit.bytes)) })}</Text>
          )}
          {probe.fs === 'ntfs' ? <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start', lineHeight: 1.35 }}>{tr('disks.resize.ntfsNote', { win: 'Windows' })}</Text> : null}
          {probe.warn.filter((w) => w !== 'disk.resize.windowsChkdsk' || probe.fs !== 'ntfs').map((w) => (
            <Text key={w} style={{ fontSize: 11, color: /battery|plugIn/.test(w) ? ORANGE : t.textDim, textAlign: 'start', lineHeight: 1.35 }}>{statusText(w)}</Text>))}
          {probe.warn.includes('disk.resize.backupFirst') ? null : <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start' }}>{tr('disks.resize.backupFirst')}</Text>}
        </View>
      )}
      <View style={{ flexDirection: 'row', gap: 8, justifyContent: 'flex-end', marginTop: 4 }}>
        <Button label={tr('disks.cancel')} onClick={onClose} />
        {probe && !refusal ? <Button primary final={false} label={queued ? tr('disks.resize.update') : tr('disks.resize.add')} onClick={addIt} disabled={!ok} /> : null}
      </View>
    </Card>
  );
}

// One pending operation as a sentence.
const opText = (tr, op) => tr(kindOf(op) === 'shrink' ? 'disks.queue.shrink' : 'disks.queue.grow', { part: op.part, fs: fsName(op.fs) || '?', from: formatBytes(op.from), to: formatBytes(op.to) });

// The pending list under the usage bar: every queued operation, Undo last, Clear, Apply (the person's final button).
export function QueuePanel({ queue, onQueue, onApply }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const ops = queue.ops || [];
  if (!ops.length) return null;
  return (
    <View style={{ borderRadius: 10, border: `1px solid ${t.separator}`, backgroundColor: t.control, padding: 12, gap: 8 }}>
      <Text style={{ fontSize: 13, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('disks.queue.title', { n: ops.length })}</Text>
      {ops.map((op, i) => (
        <View key={op.part} style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
          <Text style={{ width: 18, fontSize: 12, color: t.textDim }}>{`${i + 1}.`}</Text>
          <PartGlyph fstype={op.fs} size={10} />
          <Text style={{ flex: 1, fontSize: 12, color: t.text, textAlign: 'start' }}>{opText(tr, op)}</Text>
        </View>
      ))}
      <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start' }}>{tr('disks.queue.nothingYet')}</Text>
      <View style={{ flexDirection: 'row', gap: 8, justifyContent: 'flex-end' }}>
        <Button small label={tr('disks.queue.undo')} onClick={() => onQueue(undo(queue))} />
        <Button small label={tr('disks.queue.clear')} onClick={() => onQueue(clear())} />
        <Button small primary final label={tr('disks.queue.apply')} onClick={onApply} />
      </View>
    </View>
  );
}

// A dry run's or a run's LOG line as the person reads it.
function LogLine({ e }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const x = e.backup ? { kind: 'backup', name: e.backup } : parseLog(e.line);
  let s = e.line, color = t.text, mono = true;
  if (x.kind === 'cmd') s = `$ ${x.text}`;
  else if (x.kind === 'out') { s = x.text; color = t.textDim; }
  else if (x.kind === 'exit') { s = tr('disks.log.exit', { code: x.code }); color = x.code ? RED : t.textDim; mono = false; }
  else if (x.kind === 'backup') { s = tr('disks.log.backup', { name: x.name }); mono = false; }
  else if (x.kind === 'status') { s = statusText(x.text); mono = false; }
  else if (x.kind === 'write') {
    const w = x.w || {};
    s = w.op === 'gpt' ? tr('disks.log.gpt', { entry: w.entry, copy: w.copy === 'backup' ? tr('disks.log.copyBackup') : tr('disks.log.copyPrimary'), from: w.from, to: w.to }) : JSON.stringify(w);
    color = ORANGE; mono = false;
  } else if (x.kind === 'progress') return null;
  return <Text style={{ fontSize: 11, color, fontFamily: mono ? 'monospace' : undefined, textAlign: 'start', direction: mono ? 'ltr' : undefined }}>{s}</Text>;
}

// Apply: dry run of every operation, the list of what will be written, the confirmation, then the run.
export function ApplyDialog({ queue, onQueue, onClose }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  // the list as the person reviewed it: the run takes what worked out of the pending list, this dialog keeps showing all of it
  const [ops] = useState(() => queue.ops || []);
  const [step, setStep] = useState('dry');          // dry → review → confirm → run → done
  const [entries, setEntries] = useState([]);
  const [dryOk, setDryOk] = useState(null);
  const [error, setError] = useState(null);
  const [progress, setProgress] = useState(null);
  const [current, setCurrent] = useState(0);
  const [results, setResults] = useState([]);
  const [saved, setSaved] = useState(null);
  const started = useRef(Date.now());
  const [backups, setBackups] = useState([]);       // the table backups the root side sent: { name, bytes }
  const log = (op, line) => {
    const x = parseLog(line);
    if (x.kind === 'backup') {
      const bytes = fromBase64(x.b64);
      if (bytes) setBackups((bs) => [...bs.filter((b) => b.name !== x.name), { name: x.name, bytes }]);
      setEntries((es) => [...es, { at: Date.now(), op, line: `backup ${x.name} (${bytes ? bytes.length : 0} bytes)`, backup: x.name }].slice(-2000));
      return;
    }
    setEntries((es) => [...es, { at: Date.now(), op, line }].slice(-2000));
  };
  // the dry run: each operation as the root side would do it, nothing written
  useEffect(() => {
    let live = true;
    (async () => {
      for (let i = 0; i < ops.length; i++) {
        try {
          await admin.run('disk-resize', resizeArg(ops[i], true), (line) => live && log(i, line), { quiet: true });
        } catch (e) {
          if (!live) return;
          setError({ op: i, code: e.code, params: e.params, message: e.message });
          setDryOk(false);
          setStep('review');
          return;
        }
      }
      if (live) { setDryOk(true); setStep('review'); }
    })();
    return () => { live = false; };
  }, []);
  const run = async () => {
    setStep('run');
    setEntries([]);
    started.current = Date.now();
    const res = [];
    for (let i = 0; i < ops.length; i++) {
      setCurrent(i);
      setProgress(null);
      let op = ops[i];
      // a later operation on a disk an earlier one changed: its table tag is new; look again, and stop if the partition
      // is not what the person reviewed
      if (ops.slice(0, i).some((o) => o.disk === op.disk)) {
        try {
          const p = parseProbe(await admin.run('disk-resize-probe', op.part, null, { quiet: true }));
          if (!p || p.refuse || p.size !== op.from || op.to < p.min || op.to > p.max) throw Object.assign(new Error(errorText(p && p.refuse ? p.refuse : 'disk.resize.diskChanged')), { code: p && p.refuse ? p.refuse : 'disk.resize.diskChanged', params: p ? p.refuseParams : {} });
          op = { ...op, tag: p.tag };
        } catch (e) { res.push({ ok: false, code: e.code, message: e.message }); log(i, `error ${e.code || e.message}`); break; }
      }
      try {
        const r = await admin.run('disk-resize', resizeArg(op, false), (line) => {
          log(i, line);
          const x = parseLog(line);
          if (x.kind === 'progress') setProgress(x);
        }, { quiet: true });
        res.push({ ok: true, done: parseDone(r) });
      } catch (e) {
        res.push({ ok: false, code: e.code, params: e.params, message: e.message });
        log(i, `error ${e.code || e.message}`);
        break;
      }
      setResults([...res]);
    }
    setResults(res);
    setStep('done');
    // what was done leaves the queue; what failed and what didn't run stay, for the person to look at again
    const doneN = res.filter((r) => r.ok).length;
    onQueue({ ops: ops.slice(doneN) });
  };
  const allOk = results.length === ops.length && results.every((r) => r.ok);
  const failed = results.find((r) => !r.ok);
  const winCheck = ops.some((o, i) => o.fs === 'ntfs' && results[i] && results[i].ok);
  const write = fs.useWrite();
  const save = () => {
    const meta = { when: started.current, version: (() => { try { return lordosVersion().version; } catch (e) { return ''; } })(), dry: step !== 'done', status: step === 'done' ? (allOk ? 'ok' : `failed: ${failed && (failed.code || failed.message)}`) : dryOk ? 'dry run ok' : `dry run refused: ${error && (error.code || error.message)}`, ops };
    const path = `${fs.home()}/${reportName(Date.now())}`;
    write(path, report(entries, meta, formatBytes)).then(() => setSaved({ ok: true, path }), (e) => setSaved({ ok: false, text: e.message }));
  };
  // the partition table as it was before the write (sgdisk --backup's file): on the live USB /run is gone after a restart
  const saveBackups = async () => {
    try {
      for (const b of backups) await write(`${fs.home()}/${b.name}`, b.bytes.buffer.slice(b.bytes.byteOffset, b.bytes.byteOffset + b.bytes.length));
      setSaved({ ok: true, path: backups.map((b) => `${fs.home()}/${b.name}`).join(', ') });
    } catch (e) { setSaved({ ok: false, text: e.message }); }
  };
  const running = step === 'dry' || step === 'run';
  const p = progress;
  // the root side says which phase it is in, not how far: the bar moves by phase, inside the operation's share
  const phaseAt = p && p.phase ? Math.max(0, PHASES.indexOf(p.phase)) : 0;
  const frac = Math.min(1, (current + (phaseAt + 1) / PHASES.length) / Math.max(1, ops.length));
  return (
    <Card width={620} title={step === 'done' ? (allOk ? tr('disks.apply.doneTitle') : tr('disks.apply.failedTitle')) : tr('disks.apply.title', { n: ops.length })}>
      <View style={{ gap: 6 }}>
        {ops.map((op, i) => {
          const r = results[i];
          const mark = r ? (r.ok ? '✓' : '✕') : step === 'run' && i === current ? '…' : '';
          return (
            <View key={op.part} style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
              <Text style={{ width: 18, fontSize: 12, color: r ? (r.ok ? GREEN : RED) : t.textDim }}>{mark || `${i + 1}.`}</Text>
              <Text style={{ flex: 1, fontSize: 12, color: t.text, textAlign: 'start' }}>{opText(tr, op)}</Text>
            </View>
          );
        })}
      </View>
      {step === 'dry' ? <Text style={{ fontSize: 12, color: t.textDim, textAlign: 'start' }}>{tr('disks.apply.dryRunning')}</Text> : null}
      {step === 'review' && dryOk ? <Text style={{ fontSize: 12, color: t.text, textAlign: 'start', lineHeight: 1.35 }}>{tr('disks.apply.dryOk')}</Text> : null}
      {error ? <Refusal code={error.code || ''} params={error.params} /> : null}
      {step === 'run' ? (
        <View style={{ gap: 6 }}>
          <Text style={{ fontSize: 12, color: t.text, textAlign: 'start' }}>{tr('disks.apply.step', { n: current + 1, total: ops.length })}{' · '}{p && p.phase ? tr(`disks.apply.phase.${PHASES.includes(p.phase) ? p.phase : 'other'}`) : tr('disks.working')}</Text>
          <View style={{ direction: 'ltr', height: 8, borderRadius: 4, backgroundColor: t.control, overflow: 'hidden', flexDirection: 'row' }}>
            {[<View key="a" style={{ flexGrow: frac, backgroundColor: t.accent }} />, <View key="b" style={{ flexGrow: 1 - frac }} />]}
          </View>
          <Text style={{ fontSize: 11, color: ORANGE, textAlign: 'start' }}>{tr('disks.apply.dontTurnOff')}</Text>
        </View>
      ) : null}
      {step === 'done' && failed ? <Refusal code={failed.code || ''} params={failed.params} /> : null}
      {step === 'done' && winCheck ? (
        <View style={{ borderRadius: 8, backgroundColor: 'rgba(48,209,88,0.10)', border: '1px solid rgba(48,209,88,0.35)', padding: 10 }}>
          <Text style={{ fontSize: 12, color: t.text, textAlign: 'start', lineHeight: 1.4 }}>{tr('disks.apply.windowsCheck', { win: 'Windows' })}</Text>
        </View>
      ) : null}
      {step === 'done' && allOk ? <Text style={{ fontSize: 12, color: GREEN, textAlign: 'start' }}>{tr('disks.apply.allDone')}</Text> : null}
      <Text style={{ fontSize: 12, fontWeight: 600, color: t.text, textAlign: 'start' }}>{step === 'run' || step === 'done' ? tr('disks.apply.logTitle') : tr('disks.apply.dryTitle')}</Text>
      <ScrollView style={{ maxHeight: 220, borderRadius: 6, backgroundColor: t.control }}>
        <View style={{ padding: 8, gap: 2 }}>
          {entries.length ? entries.map((e, i) => <LogLine key={i} e={e} />) : <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start' }}>{tr('disks.apply.noLines')}</Text>}
        </View>
      </ScrollView>
      {saved ? <Text style={{ fontSize: 11, color: saved.ok ? GREEN : RED, textAlign: 'start' }}>{saved.ok ? tr('disks.apply.saved', { path: saved.path }) : saved.text}</Text> : null}
      <View style={{ flexDirection: 'row', gap: 8, justifyContent: 'flex-end', marginTop: 4 }}>
        {!running && backups.length ? <Button label={tr('disks.apply.saveBackup')} onClick={saveBackups} /> : null}
        {!running && entries.length ? <Button label={tr('disks.apply.saveReport')} onClick={save} /> : null}
        {step === 'review' || step === 'confirm' ? <Button label={tr('disks.cancel')} onClick={onClose} /> : null}
        {(step === 'review' || step === 'confirm') && dryOk ? <Button primary final destructive label={tr('disks.apply.go')} onClick={() => setStep('confirm')} /> : null}
        {step === 'done' ? <Button primary final={false} label={tr('disks.done')} onClick={onClose} /> : null}
      </View>
      {step === 'confirm' ? (
        <ConfirmDialog destructive handsDeny final title={tr('disks.apply.confirmTitle', { n: ops.length })}
          detail={tr('disks.apply.confirmDetail')} okLabel={tr('disks.apply.go')} cancelLabel={tr('disks.back')}
          onOk={run} onCancel={() => setStep('review')} />
      ) : null}
    </Card>
  );
}
