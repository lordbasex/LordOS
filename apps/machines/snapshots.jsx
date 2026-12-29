// Snapshots (the approved mock "Snapshots"): a machine's timeline, each snapshot with its picture, name, when and what
// it holds, then Now; the selected one can be gone back to or deleted. lord-vm does the work (6.2): qcow2 internal
// snapshots of the system disk and the UEFI variables together, with the memory when the machine runs, under
// operation.json, the entry in snapshots.json written last. Going back to a snapshot with memory on a machine that's
// off starts it from there. Each snapshot also keeps the machine's settings as they were (lord-vm puts its hardware back
// when going back to it) and a note of the person's own (snapshots/<tag>.note, lord.vm.snapNote).
import { View, Text, Image, TextInput, TextArea, ScrollView, Toggle, useAppWindow, useWindowHeight, wm, fs, formatDate, formatTime, t as tr } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { stateView, snapName, snapSize, snapEndKey, snapProgress, thumbSrc } from './model.js';
import { usePal, has, bytes, Btn, Sheet, markColors } from './ui.jsx';
import { readMeta } from './meta.js';
import { openMachine } from './library.jsx';
import { CloneSheet } from './clone.jsx';
import { Sym, Pill } from './kit.jsx';

const when = (iso) => { const d = new Date(iso); return Number.isNaN(d.getTime()) ? '' : `${formatDate(d)}, ${formatTime(d)}`; };
const errOf = (out) => (out || '').trim().split('\n').filter((l) => l.startsWith('lord-vm:')).pop()?.replace(/^lord-vm:\s*/, '') || (out || '').trim();

// the node on the timeline, over the line that joins one snapshot to the next
function Node({ on, last }) {
  const p = usePal();
  return (
    <View style={{ height: 25, marginTop: 6 }}>
      <View style={{ position: 'absolute', left: 14, right: last ? undefined : -12, width: last ? 0 : undefined, top: 11, height: 3, backgroundColor: p.track }} />
      <View style={{ position: 'absolute', left: 14, top: 6, width: 13, height: 13, borderRadius: 7, backgroundColor: on ? p.accent : '#8a8a94', border: `2px solid ${p.dark ? '#1f1f23' : '#ffffff'}` }} />
    </View>
  );
}

function Pic({ src, colors, on }) {
  const p = usePal();
  return (
    <View style={{ height: 130, borderRadius: 12, overflow: 'hidden', background: `linear-gradient(135deg, ${colors[0]}, ${colors[1]})`,
      border: `2px solid ${on ? p.accent : 'transparent'}`, boxShadow: on ? 'none' : '0 4px 14px rgba(0,0,0,0.25)' }}>
      {src ? <Image src={src} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, objectFit: 'cover' }} /> : null}
    </View>
  );
}

const rowsOf = (items, n) => { const out = []; for (let i = 0; i < items.length; i += n) out.push(items.slice(i, i + n)); return out; };

export function Snapshots({ dir, name: name0 }) {
  const p = usePal();
  const { id: winId } = useAppWindow();
  const [m, setM] = useState(null);
  const [list, setList] = useState([]);
  const [lim, setLim] = useState({ max: 64, warn: 20 });
  const [sel, setSel] = useState(null);
  // a short window (a Workspaces tile): the timeline gives way to the selected snapshot's panel and scrolls
  const short = (useWindowHeight() || 900) < 560;
  const [taking, setTaking] = useState(null);       // the name being typed, or null
  const [goBack, setGoBack] = useState(null);       // the snapshot asked about
  const [first, setFirst] = useState(true);
  const [del, setDel] = useState(null);
  const [busy, setBusy] = useState(null);           // { job, what, then }
  const [slow, setSlow] = useState(null);           // what a job that takes long says of itself (snapProgress)
  const [msg, setMsg] = useState(null);
  const [cloning, setCloning] = useState(null);
  const [noting, setNoting] = useState(null);       // { tag, text }: a note being written
  const [takeNote, setTakeNote] = useState('');     // the note typed with a new snapshot
  const thumb = useRef(0);
  const load = () => {
    if (!has()) return;
    const x = lord.vm.list().find((y) => y.dir === dir) || null;
    setM(x);
    const s = lord.vm.snaps(dir);
    if (s) { setList(s.list); setLim({ max: s.max, warn: s.warn }); }
    try { thumb.current = fs.stat(`${dir}/thumb.png`)?.mtime || 0; } catch (e) { thumb.current = 0; }
  };
  useEffect(() => { load(); const timer = setInterval(load, 2000); return () => clearInterval(timer); }, []);
  useEffect(() => { wm.setTitle(winId, tr('machines.snap.title', { name: m?.name || name0 })); }, [m?.name]);
  // the job lord-vm runs; `then` follows a success (a snapshot before going back, then going back)
  useEffect(() => {
    if (!busy) return undefined;
    const timer = setInterval(() => {
      const r = lord.vm.job(busy.job);
      if (!r) return;
      if (!r.done) { const w = snapProgress(r.out); setSlow((x) => (x?.key === w?.key && x?.s === w?.s ? x : w)); return; }
      const b = busy;
      setSlow(null);
      setBusy(null);
      load();
      if (r.ok) {
        if (b.what === 'take' && b.note && b.tag && !lord.vm.snapNote(dir, b.tag, b.note)) { setMsg({ ok: false, text: tr('machines.snap.noteFailed') }); if (b.then) b.then(); return; }
        setMsg({ ok: true, text: tr(`machines.snap.done.${b.what}`) }); if (b.then) b.then(); return;
      }
      // a snapshot with memory, and the machine off: it starts from there instead
      if (b.what === 'revert' && r.exit === 4) { openMachine({ ...m, dir }, { loadvm: b.tag }); setMsg({ ok: true, text: tr('machines.snap.startingFrom') }); return; }
      const how = snapEndKey(r.exit, b.what);
      setMsg({ ok: false, text: how ? tr(how) : errOf(r.out) || tr('machines.cfg.refused') });
    }, 400);
    return () => clearInterval(timer);
  }, [busy]);

  // how many cards a row takes: the grid's width, looked at twice a second (the window can be resized)
  const gridRef = useRef(null);
  const [cols, setCols] = useState(5);
  useEffect(() => {
    const timer = setInterval(() => {
      const n = gridRef.current;
      if (!n) return;
      const w = lord.getLayout(n.id)[2];
      const c = Math.max(1, Math.floor((w + 12) / 208));
      if (w > 0) setCols((x) => (x === c ? x : c));
    }, 500);
    return () => clearInterval(timer);
  }, []);
  if (!m) return <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', backgroundColor: p.bg }}><Text style={{ color: p.dim }}>{tr('machines.win.gone')}</Text></View>;
  const v = stateView(m.state, m.reason);
  const meta = readMeta(dir);
  const colors = markColors(meta.os || 'other');
  const total = list.reduce((a, s) => a + (s.vmstate || 0), 0);
  const cur = list.find((s) => s.tag === sel) || null;
  const run = (job, what, extra = {}) => { if (!job) { setMsg({ ok: false, text: tr('machines.cfg.refused') }); return false; } setMsg(null); setBusy({ job, what, ...extra }); return true; };
  const take = (name, then, note = '') => {
    const r = lord.vm.snapTake(dir, name);
    if (!r) { setMsg({ ok: false, text: tr('machines.cfg.refused') }); return; }
    run(r.job, 'take', { then, tag: r.tag, note: note.trim() });
  };
  const saveNote = (n) => {
    setNoting(null);
    if (!lord.vm.snapNote(dir, n.tag, n.text.trim())) setMsg({ ok: false, text: tr('machines.snap.noteFailed') }); else { setMsg(null); load(); }
  };
  const revert = (s) => run(lord.vm.snapRevert(dir, s.tag), 'revert', { tag: s.tag });
  const full = list.length >= lim.max;

  return (
    <View style={{ flex: 1, padding: short ? 12 : 22, gap: short ? 10 : 16, backgroundColor: p.bg }}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 12 }}>
        <Sym name="snapshot" size={short ? 22 : 28} color={p.text} />
        <View style={{ flex: 1, minWidth: 160 }}>
          <Text style={{ fontSize: short ? 16 : 20, fontWeight: 700, color: p.text, textAlign: 'start' }}>{tr('machines.snap.title', { name: m.name })}</Text>
          <Text style={{ fontSize: 12, color: list.length >= lim.warn ? '#ffc56e' : p.dim, textAlign: 'start' }}>{tr('machines.snap.count', { n: list.length, warn: lim.warn, size: bytes(total) })}</Text>
        </View>
        <Pill primary icon="plus" label={busy?.what === 'take' ? tr('machines.snap.taking') : tr('machines.snap.take')} disabled={!!busy || full || m.suspended}
          onClick={() => { setTakeNote(''); setTaking(snapName(list, tr('machines.snap.defaultName'))); }} />
      </View>
      {/* the timeline in rows of as many cards as the window's width takes, in the window's free height (no spacer beside
          it: it got half of that), scrolling when there are more rows than fit */}
      <ScrollView style={{ flex: 1, minHeight: short ? 90 : 262 }}>
        <View ref={gridRef} style={{ gap: 12, paddingBottom: 6 }}>
          {rowsOf([...list.map((s) => (
            <View key={s.tag} onClick={() => setSel(s.tag)} style={{ width: 196, height: 250 }}>
              <Pic src={s.picture} colors={colors} on={sel === s.tag} />
              <Node on={sel === s.tag} />
              <Text style={{ marginTop: 4, fontSize: 13, fontWeight: 600, color: p.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{s.name}</Text>
              <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{when(s.created)}</Text>
              <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{snapSize(s) ? tr('machines.snap.withMemory', { size: bytes(s.vmstate) }) : tr('machines.snap.diskOnly')}</Text>
            </View>
          )),
          <View key="now" style={{ width: 196, height: 250 }}>
            <Pic src={thumbSrc(dir, thumb.current)} colors={colors} on={false} />
            <Node on={false} last />
            <Text style={{ marginTop: 4, fontSize: 13, fontWeight: 600, color: p.text, textAlign: 'start' }}>{tr('machines.snap.now')}</Text>
            <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr(`machines.state.${v.key}`)}</Text>
            <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('machines.snap.current')}</Text>
          </View>], cols).map((row, i) => <View key={i} style={{ flexDirection: 'row', gap: 12, height: 250 }}>{row}</View>)}
        </View>
      </ScrollView>
      {!list.length ? <Text style={{ fontSize: 13, color: p.dim, textAlign: 'start' }}>{tr('machines.snap.none')}</Text> : null}
      {cur ? (
        <View style={{ padding: 14, borderRadius: 14, flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 10,
          backgroundColor: p.dark ? 'rgba(255,255,255,0.05)' : '#ffffff', border: `1px solid ${p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.08)'}` }}>
          <View style={{ flex: 1, minWidth: 200 }}>
            <Text style={{ fontSize: 14, fontWeight: 700, color: p.text, textAlign: 'start' }}>{cur.name}</Text>
            <Text style={{ marginTop: 2, fontSize: 13, color: p.dim, textAlign: 'start', lineHeight: 1.4 }}>{tr(cur.memory ? 'machines.snap.aboutMemory' : 'machines.snap.aboutDisk')}</Text>
            {cur.settings ? <Text style={{ marginTop: 2, fontSize: 12, color: p.dim, textAlign: 'start', lineHeight: 1.4 }}>
              {tr('machines.snap.settingsThen', { vcpus: cur.settings.vcpus, memory: bytes(cur.settings.memoryMb * 1048576) })}</Text> : null}
            {cur.note ? <Text style={{ marginTop: 6, fontSize: 13, color: p.text, textAlign: 'start', lineHeight: 1.4, whiteSpace: 'pre-wrap' }}>{cur.note}</Text> : null}
          </View>
          <Pill label={tr(cur.note ? 'machines.snap.editNote' : 'machines.snap.addNote')} disabled={!!busy} onClick={() => setNoting({ tag: cur.tag, text: cur.note || '' })} />
          <Pill icon="copy" label={tr('machines.snap.cloneHere')} disabled={!!busy || v.active} onClick={() => setCloning(cur)} />
          <Pill danger final icon="trash" label={tr('machines.snap.delete')} disabled={!!busy} onClick={() => setDel(cur)} />
          <Pill primary label={tr('machines.snap.goBack')} disabled={!!busy || (!cur.memory && v.active)} onClick={() => { setFirst(!full); setGoBack(cur); }} />
        </View>
      ) : null}
      {cur && !cur.memory && v.active ? <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('machines.snap.offOnly')}</Text> : null}
      {msg ? <Text style={{ fontSize: 13, color: msg.ok ? p.dim : '#ff453a', textAlign: 'start' }}>{msg.text}</Text> : null}
      {busy ? <Text style={{ fontSize: 13, color: p.dim, textAlign: 'start' }}>{tr(`machines.snap.busy.${busy.what}`)}{slow ? ` ${tr(slow.key, { s: slow.s })}` : ''}</Text> : null}
      <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{list.length >= lim.warn ? tr('machines.snap.many', { n: lim.warn }) : tr('machines.snap.notBackup')}</Text>

      {taking !== null ? (
        <Sheet title={tr('machines.snap.take')} onCancel={() => setTaking(null)} actions={[
          <Btn key="c" label={tr('machines.cancel')} onClick={() => setTaking(null)} />,
          <Btn key="t" primary label={tr('machines.snap.takeOk')} disabled={!taking.trim() || takeNote.length > 1000} onClick={() => { const n = taking.trim(); setTaking(null); take(n, null, takeNote); }} />,
        ]}>
          <TextInput value={taking} onChange={setTaking} autoFocus />
          <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('machines.snap.noteLabel')}</Text>
          <TextArea value={takeNote} onChange={setTakeNote} placeholder={tr('machines.snap.notePlaceholder')} minRows={2} />
          <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start', lineHeight: 1.4 }}>{tr(v.active ? 'machines.snap.takeRunning' : 'machines.snap.takeOff')}</Text>
        </Sheet>
      ) : null}
      {goBack ? (
        <Sheet title={tr('machines.snap.goBackTitle', { name: goBack.name })} onCancel={() => setGoBack(null)} actions={[
          <Btn key="c" label={tr('machines.cancel')} onClick={() => setGoBack(null)} />,
          <Btn key="g" primary label={tr('machines.snap.goBack')} onClick={() => {
            const s = goBack;
            setGoBack(null);
            if (first) take(tr('machines.snap.beforeGoingBack', { name: s.name }), () => revert(s)); else revert(s);
          }} />,
        ]}>
          <Text style={{ fontSize: 13, color: p.dim, textAlign: 'start', lineHeight: 1.5 }}>{tr(goBack.memory ? 'machines.snap.goBackMemory' : 'machines.snap.goBackDisk')}</Text>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, opacity: full ? 0.45 : 1 }}>
            <Toggle on={first && !full} onChange={(x) => setFirst(x && !full)} />
            <Text style={{ fontSize: 13, color: p.text }}>{tr('machines.snap.takeFirst')}</Text>
          </View>
        </Sheet>
      ) : null}
      {noting ? (
        <Sheet title={tr('machines.snap.noteTitle')} onCancel={() => setNoting(null)} actions={[
          <Btn key="c" label={tr('machines.cancel')} onClick={() => setNoting(null)} />,
          <Btn key="s" primary label={tr('machines.snap.noteSave')} disabled={noting.text.length > 1000} onClick={() => saveNote(noting)} />,
        ]}>
          <TextArea value={noting.text} onChange={(x) => setNoting({ ...noting, text: x })} placeholder={tr('machines.snap.notePlaceholder')} minRows={4} />
        </Sheet>
      ) : null}
      {cloning ? <CloneSheet m={m} fromSnapshot={cloning} running={v.active} onClose={() => setCloning(null)}
        onDone={() => { setCloning(null); setMsg({ ok: true, text: tr('machines.clone.done') }); }} /> : null}
      {del ? (
        <Sheet title={tr('machines.snap.deleteTitle', { name: del.name })} onCancel={() => setDel(null)} actions={[
          <Btn key="c" label={tr('machines.cancel')} onClick={() => setDel(null)} />,
          <Btn key="d" danger final label={tr('machines.snap.delete')} onClick={() => { const s = del; setDel(null); if (run(lord.vm.snapDelete(dir, s.tag), 'delete')) setSel(null); }} />,
        ]}>
          <Text style={{ fontSize: 13, color: p.dim, textAlign: 'start', lineHeight: 1.5 }}>{tr('machines.snap.deleteText')}</Text>
        </Sheet>
      ) : null}
    </View>
  );
}
