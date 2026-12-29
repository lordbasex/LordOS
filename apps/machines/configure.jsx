// Configure (the approved mock "Configure"): a sidebar of sections with a one-line summary each, and the section's
// pane. What lord-vm can change (name, CPU, memory, network, disk size, the ISO) goes through `lord-vm --set`, only
// while the machine is off; what the app keeps (system, notes) is saved at once. The name is the exception (6.26): while
// the machine runs it changes alone (`lord-vm --rename`), and its folders follow it once it's off.
import { View, Text, TextInput, Stepper, Segmented, Toggle, Slider, FilePicker, ScrollView, ConfirmDialog, useAppWindow, wm, revealPath, openFolder, clipboard, t as tr, useSidebar, SidebarToggle, SidebarOverlay, screen, useSound, microphones, settings, formatNumber, firewall, netModel, DenyView } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { changedSections, sectionsMatching, atLoginToggle, stateView, memLimit, systemOf, closeChoice, CLOSE_CHOICES, shareTag, mountCommand, NET_MODES, PORTS_MAX, PORT_HOST_MIN, usesPorts, portRule, withPortNotes, portNotesOf, cleanPortNote,
  portProblems, isolationGaps, newPortRule, portsForMode, portInput, ownerIdOk, ownerIdInput, defaultCard, netSummary, renameNote, folderOffer, renameOutcome, folderOf, no3dReason, gfxFor, soundOf, soundSummary, soundDevs, soundDevChosen, bootList, bootMove, bootSummary, resolutions, gvtGpu, gvtSpare, gvtType, gpuIds, memlockNeed, memlockFits, memlockMaxMemory, toolsAutoOn, vcpuAdvice, parseTags, TAGS_MAX, usbAutoRows, guestChannels, channelSet, kbootBlocked } from './model.js';
import { usePal, has, gb, bytes, Bar, Btn, MenuBtn, OsMark, vmRefusal, soundDevText, soundDevItems, noteMoved } from './ui.jsx';
import { readMeta, writeMeta, readCpuUse } from './meta.js';
import { refreshGuestLauncher } from './guestlaunch.js';
import { COLOR_HEX } from './systems.js';
import { defaultsOf } from './store.js';
import { SideRow, PaneHeader, Pill, Section, Sym } from './kit.jsx';
import { BUILTIN, builtinProfile, onHost } from './profiles.js';
import { LOCKED_ROWS, sessionCapMb } from './group.js';
import { disposableOf, disposableAllowed, disposableCapMb, encryptionNote } from './storagemodel.js';
import { ExportSheet } from './vmkey.jsx';

const SECTIONS = ['general', 'startup', 'cpu', 'display', 'network', 'sound', 'disks', 'sharing', 'agent', 'boot', 'security'];
// each section's glyph (assets/machines/symbols)
const ICONS = { general: 'general', startup: 'startup', cpu: 'cpu', display: 'display', network: 'network', sound: 'sound', disks: 'disks',
  sharing: 'sharing', agent: 'agent', boot: 'boot', security: 'security', group: 'security' };
// a machine group's member (docs/VIRTUALIZATION.md 19.8): the Group section first; its sharing, guest tools and network
// are the anonymity profile's, shown off and locked with a short reason
const GROUP_SECTIONS = ['group', 'general', 'cpu', 'display', 'network', 'disks', 'sharing', 'agent', 'security'];
const LOCKED_SECTIONS = { sharing: ['clipboard', 'transfer', 'shares'], agent: ['agent', 'identity'], network: ['ports', 'uplink'] };

// a locked row: its name, "Off" with a lock, and why (machines.group.lock.<k>, machines.group.why.<k>)
function LockedRows({ keys }) {
  const p = usePal();
  return <Group>{keys.map((k, i) => (
    <Row key={k} label={tr(`machines.group.lock.${k}`)} last={i === keys.length - 1} note={tr(`machines.group.why.${k}`)}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, opacity: 0.7 }}>
        <Text style={{ fontSize: 13, color: p.dim }}>{tr('machines.group.lockedOff')}</Text>
        <Sym name="security" size={14} color={p.dim} />
      </View>
    </Row>
  ))}</Group>;
}

// the Group section: the member switcher, the disposable session, the order, the release, the locks
function GroupPane({ group, m, onMember }) {
  const p = usePal();
  const [g, setG] = useState(null);
  const [job, setJob] = useState(0);
  const read = () => { try { setG((lord.vm.groups() || []).find((x) => x.dir === group) || null); } catch (e) { setG(null); } };
  useEffect(() => { read(); const t = setInterval(read, 2000); return () => clearInterval(t); }, []);
  useEffect(() => {
    if (!job) return undefined;
    const t = setInterval(() => { const r = lord.vm.job(job); if (!r || r.done) { setJob(0); read(); } }, 300);
    return () => clearInterval(t);
  }, [job]);
  if (!g) return null;
  const members = g.members || [];
  const roleName = (r) => tr(`machines.group.role.${r}`);
  const order = (k) => [...members].sort((a, b) => a[k] - b[k]).map((x) => roleName(x.role)).join(' → ');
  return <>
    <Group title={tr('machines.group.cfg.members')}>
      <Row label={tr('machines.group.cfg.member')} last note={tr('machines.group.cfg.memberNote')}>
        <Segmented value={m.role} options={members.map((x) => [x.role, roleName(x.role)])}
          onChange={(r) => { const x = members.find((y) => y.role === r); if (x && x.dir !== m.dir) onMember?.(x.dir); }} />
      </Row>
    </Group>
    <Group title={tr('machines.group.cfg.session')}>
      <Row label={tr('machines.group.cfg.disposable')} last note={tr('machines.group.cfg.disposableNote', { cap: gb(sessionCapMb(m.role === 'workstation' ? m : { memoryMb: 2048 })) })}>
        <Toggle on={!!g.disposable} busy={!!job} onChange={(on) => setJob(lord.vm.groupSet(g.dir, { disposable: on }))} />
      </Row>
    </Group>
    <Group title={tr('machines.group.cfg.about')}>
      <Row label={tr('machines.group.cfg.startOrder')} value={order('start')} />
      <Row label={tr('machines.group.cfg.stopOrder')} value={order('stop')} />
      <Row label={tr('machines.group.cfg.release')} value={g.release || '—'} last note={tr('machines.group.cfg.releaseNote')} />
    </Group>
    <Text style={{ fontSize: 12, fontWeight: 700, color: p.dim, textAlign: 'start' }}>{tr('machines.group.cfg.locked')}</Text>
    <LockedRows keys={LOCKED_ROWS} />
  </>;
}

// a group of rows on a rounded card, with a title above it when it has one
function Group({ children, title }) { return <Section title={title}>{children}</Section>; }

// "Guest can see" (docs/VIRTUALIZATION.md 8, 16): every channel between the machine and this computer in one list, each
// with its state now and its switch (or a button to the section that holds it); model.js guestChannels
function GuestCanSee({ rows, running, onSet, onShow }) {
  const p = usePal();
  return <Group title={tr('machines.cfg.see.title')}>
    <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start', paddingHorizontal: 14, paddingTop: 10 }}>{tr('machines.cfg.see.note')}</Text>
    {rows.map((r, i) => {
      const state = r.live ? tr(`machines.cfg.see.live.${r.live}`) : tr(r.on ? 'machines.cfg.on' : 'machines.cfg.off');
      const detail = r.id === 'network'
        ? [tr('machines.cfg.see.network', { mode: r.vars.mode === 'link' ? tr('machines.cfg.see.netLink') : tr(`machines.cfg.net.${r.vars.mode}`) }), r.vars.ports ? tr('machines.cfg.see.ports', { n: r.vars.ports }) : ''].filter(Boolean).join(' ')
        : r.id === 'display' ? tr(`machines.cfg.see.display.${r.vars.kind}`) : r.id === 'folders' && r.vars.n ? tr('machines.cfg.see.folders', r.vars) : null;
      return <Row key={r.id} label={tr(`machines.cfg.see.row.${r.id}`)} last={i === rows.length - 1} note={detail}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
          <Text style={{ fontSize: 12, color: r.live === 'next' ? '#ffc56e' : p.dim }}>{state}</Text>
          {r.key ? <Off off={running || !!r.locked}><Toggle on={r.on} onChange={(x) => onSet(r.id, x)} /></Off>
            : r.section ? <Btn label={tr('machines.cfg.see.show')} onClick={() => onShow(r.section)} style={{ height: 28 }} /> : null}
        </View>
      </Row>;
    })}
  </Group>;
}
function Row({ label, value, children, last, note }) {
  const p = usePal();
  return (
    <View style={{ paddingHorizontal: 14, paddingVertical: 12, gap: 8, borderBottomWidth: last ? 0 : 1, borderColor: p.line }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ flex: 1, fontSize: 13, color: p.text, textAlign: 'start' }}>{label}</Text>
        {value != null ? <Text style={{ fontSize: 13, fontWeight: 700, color: p.text, direction: 'ltr' }}>{value}</Text> : null}
      </View>
      {children}
      {note ? <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start', lineHeight: 1.4 }}>{note}</Text> : null}
    </View>
  );
}
// a control that can't change now (the machine runs): dimmed and not clickable
const Off = ({ off, children }) => <View style={{ opacity: off ? 0.45 : 1, pointerEvents: off ? 'none' : 'auto' }}>{children}</View>;

// Configure → Network (6.5): the mode, the wired card of a bridged machine, the forwarded ports of a shared or host-only
// one. Everything here needs the machine off; lord-vm checks it all again (machine.c, vm_ports_check).
function NetworkPane({ m, cur, set, running, offNote, host, issues, onNewMac }) {
  const p = usePal();
  const cards = host?.cards || [];
  const mode = (x) => {
    const patch = { network: x, ports: portsForMode(cur.ports, x) };
    if (x === 'bridged' && !cur.bridge) patch.bridge = defaultCard(cards, '');
    set(patch);
  };
  const setRule = (i, patch) => set({ ports: cur.ports.map((r, k) => (k === i ? { ...r, ...patch } : r)) });
  const problem = (i) => issues.find((x) => x.i === i);
  const card = cards.find((c) => c.name === cur.bridge);
  const cardLabel = (c) => (c.kind === 'wifi' ? tr('machines.cfg.bridgeWifi', { name: c.name }) : c.up ? c.name : tr('machines.cfg.bridgeCardDown', { name: c.name }));
  const lan = cur.network === 'shared' && cur.ports.some((r) => r.open === 'lan');
  const tooMany = issues.find((x) => x.i === -1);
  return <>
    <Group>
      <Row label={tr('machines.cfg.netMode')} note={tr(`machines.cfg.netNote.${cur.network}`) + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Segmented small value={cur.network} onChange={mode} options={NET_MODES.map((k) => [k, tr(`machines.cfg.net.${k}`)])} /></Off>
      </Row>
      {cur.network === 'bridged' ? (
        <Row label={tr('machines.cfg.bridgeCard')} note={cards.some((c) => c.kind === 'wired') ? tr('machines.cfg.bridgeNote') : tr('machines.cfg.bridgeNoCards')}>
          <Off off={running}><View style={{ alignSelf: 'flex-start' }}>
            <MenuBtn label={card ? cardLabel(card) : cur.bridge || tr('machines.cfg.bridgePick')}
              items={cards.map((c) => ({ label: cardLabel(c), disabled: c.kind !== 'wired', onClick: () => set({ bridge: c.name }) }))} />
          </View></Off>
        </Row>
      ) : null}
      {/* a new address (5.5): lord-vm makes a random one of QEMU's 52:54:00 range, while the machine is off */}
      <Row label={tr('machines.cfg.mac')} value={m.mac || '—'} note={tr('machines.cfg.macNote') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><View style={{ alignSelf: 'flex-start' }}><Btn label={tr('machines.cfg.macNew')} disabled={running || !!m.suspended} onClick={onNewMac} /></View></Off>
      </Row>
      <Row label={tr('machines.cfg.firewall')} last note={tr(m.role === 'gateway' ? 'machines.cfg.firewallGateway'
        : cur.network === 'bridged' ? 'machines.cfg.firewallBridged' : 'machines.cfg.firewallNote')}>
        <View style={{ alignSelf: 'flex-start' }}>
          <Btn label={tr('machines.cfg.firewallRules')} disabled={!firewallAppOf(m)} onClick={() => openFirewallRules(firewallAppOf(m))} />
        </View>
      </Row>
    </Group>
    {usesPorts(cur.network) ? (
      <Group title={tr('machines.cfg.ports')}>
        {cur.ports.length ? cur.ports.map((r, i) => {
          const bad = problem(i);
          return (
            <Row key={i} label={tr('machines.cfg.portRule', { n: i + 1 })} note={bad ? tr(`machines.cfg.portProblem.${bad.code}`, { min: PORT_HOST_MIN }) : null}>
              <Off off={running}><View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 8, direction: 'ltr' }}>
                <Segmented small value={r.proto} onChange={(x) => setRule(i, { proto: x })} options={[['tcp', 'TCP'], ['udp', 'UDP']]} />
                <Text style={{ fontSize: 12, color: p.dim }}>{tr('machines.cfg.portHost')}</Text>
                <TextInput spellCheck={false} value={r.host ? String(r.host) : ''} onChange={(x) => setRule(i, { host: portInput(x) })} style={{ width: 64 }} />
                <Text style={{ fontSize: 12, color: p.dim }}>→ {tr('machines.cfg.portGuest')}</Text>
                <TextInput spellCheck={false} value={r.guest ? String(r.guest) : ''} onChange={(x) => setRule(i, { guest: portInput(x) })} style={{ width: 64 }} />
                {cur.network === 'shared' ? <Segmented small value={r.open} onChange={(x) => setRule(i, { open: x })}
                  options={[['this-computer', tr('machines.cfg.portOpen.local')], ['lan', tr('machines.cfg.portOpen.lan')]]} /> : null}
                <Btn label={tr('machines.cfg.portRemove')} onClick={() => set({ ports: cur.ports.filter((_, k) => k !== i) })} />
              </View>
              {/* the rule's comment (#488): the person's own words, kept in app.json, never sent to lord-vm */}
              <TextInput value={r.note || ''} placeholder={tr('machines.cfg.portNotePlaceholder')}
                onChange={(x) => setRule(i, { note: cleanPortNote(x) })} style={{ marginTop: 6, maxWidth: 360 }} /></Off>
            </Row>
          );
        }) : <Row label={tr('machines.cfg.portsNone')} />}
        <Row label="" last note={tooMany ? tr('machines.cfg.portProblem.tooMany', { n: PORTS_MAX }) : tr(cur.network === 'hostonly' ? 'machines.cfg.portsNoteHostOnly' : 'machines.cfg.portsNote')}>
          <Off off={running}><View style={{ alignSelf: 'flex-start' }}>
            <Btn label={tr('machines.cfg.portsAdd')} disabled={running || cur.ports.length >= PORTS_MAX} onClick={() => set({ ports: [...cur.ports, newPortRule(cur.ports)] })} />
          </View></Off>
        </Row>
      </Group>
    ) : null}
    {lan ? <View style={{ padding: 12, borderRadius: 10, backgroundColor: p.warnBg }}><Text style={{ fontSize: 13, color: p.text, textAlign: 'start', lineHeight: 1.5 }}>{tr('machines.cfg.portsLanWarn')}</Text></View> : null}
  </>;
}

// (Machines to 100 %) the machine's own row in LordOS's firewall (fw/rules.h): "lordos:vm-<id>", the Machines rules
// deciding for it too; a group's Tor gateway is "lordos:tor-gateway". Opens Settings → Privacy on its rules.
const firewallAppOf = (m) => (m?.role === 'gateway' ? 'lordos:tor-gateway' : netModel.vmAppOf(m?.id));
function openFirewallRules(app) {
  if (!app) return;
  firewall.focus.set(() => app);
  wm.open('settings', { args: { section: 'privacy', page: 'rules', nonce: Date.now() } });
}

// onClose: shown as a sheet over the library or the machine's window (kit.jsx), with Cancel and Done; without it, a
// window of its own (args.configure) as before
// what a rename's job said, kept for the Configure that opens on the machine's new folder (this one goes with the old)
let carried = null;
// lord-vm's problem ('name-taken') as Configure's text key
const PROBLEMS = { 'name-taken': 'nameTaken', 'folder-taken': 'folderTaken', 'transfer-taken': 'transferTaken' };
const problemKey = (pr) => `machines.cfg.rn.${PROBLEMS[pr] || 'badName'}`;

// The vCPU recommendation (docs/VIRTUALIZATION.md, "vCPU recommendation"): what the machine's vCPUs used over its runs
// (lord-vm's cpu-usage.json) and the count suggested from it, with the reason. "Use N" writes it now when the machine is
// off, or for its next start while it runs or is suspended (app.json nextVcpus, applied by startPrep); never by itself.
function VcpuAdvice({ m, host, meta, later, busy, use, keep }) {
  const p = usePal();
  const adv = vcpuAdvice(readCpuUse(m.dir), m.vcpus, host);
  const next = meta.nextVcpus && meta.nextVcpus !== m.vcpus ? meta.nextVcpus : 0;
  if (!adv && !next) return null;
  return (
    <View style={{ gap: 8, alignItems: 'flex-start', padding: 14, borderRadius: 12, backgroundColor: p.card, border: `1px solid ${p.line}` }}>
      {adv ? <>
        <Text style={{ fontSize: 13, fontWeight: 600, color: p.text, textAlign: 'start' }}>{tr(`machines.cfg.vcpu.${adv.kind}`, { n: adv.n })}</Text>
        <Text style={{ fontSize: 12, lineHeight: 1.5, color: p.dim, textAlign: 'start' }}>
          {tr('machines.cfg.vcpu.why', { avg: formatNumber(adv.avg, 1), total: adv.vcpus, hours: formatNumber(Math.round(adv.hours)), peak: formatNumber(adv.peak, 1) })}
          {' '}{tr(`machines.cfg.vcpu.${adv.kind}Note`)}</Text>
      </> : null}
      {next ? <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ fontSize: 12, color: p.text, textAlign: 'start' }}>{tr('machines.cfg.vcpu.pending', { n: next })}</Text>
        <Btn label={tr('machines.cfg.vcpu.keep', { n: m.vcpus })} onClick={keep} />
      </View> : <Btn primary label={tr('machines.cfg.vcpu.use', { n: adv.n })} disabled={busy} onClick={() => use(adv.n)} />}
      {!next && later ? <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('machines.cfg.vcpu.later')}</Text> : null}
    </View>
  );
}

export function Configure({ dir, group, onMember, section: section0, onClose }) {
  const p = usePal();
  const { id: winId } = useAppWindow();
  const [m, setM] = useState(null);
  const [host] = useState(() => (has() ? lord.vm.host() : null));
  // the computer's graphics cards (lord.vm.gpus): a spare Intel iGPU shared with machines (docs/MACHINES-GPU.md, Mode A)
  const [gpus, setGpus] = useState(null);
  const SECS = group ? GROUP_SECTIONS : SECTIONS;
  const [sec, setSec] = useState(SECS.includes(section0) ? section0 : group ? 'group' : 'general');
  const [draft, setDraft] = useState({});
  const [meta, setMeta] = useState(() => readMeta(dir));
  const [tagText, setTagText] = useState(() => (readMeta(dir).tags || []).join(', '));
  const [newDiskGb, setNewDiskGb] = useState(32);
  const [job, setJob] = useState(0);
  const [msg, setMsg] = useState(() => { const c = carried && carried.dir === dir ? carried.msg : null; carried = null; return c; });
  const [picking, setPicking] = useState(false);
  const [askAuto, setAskAuto] = useState(false);
  const [pickShare, setPickShare] = useState(false);
  const [pickKernel, setPickKernel] = useState('');      // 'kernel' | 'initrd' while Start Linux directly's file picker is open
  const [exporting, setExporting] = useState(false);
  const [disk, setDisk] = useState(null);
  const [sndDraft, setSndDraft] = useState({});
  // may the machine write into its transfer folder (#292, lord.vm.transferWrite): 'ask' (never answered: read-only),
  // 'read', 'write'. The person's own answer (handsDeny; the native refuses an agent's input), from the next start
  const [xw, setXw] = useState(() => { try { return (has() && lord.vm.transferWrite && lord.vm.transferWrite(dir)) || 'ask'; } catch (e) { return 'ask'; } });
  const setTransferWrite = (x) => {
    let ok = false;
    try { ok = !!lord.vm.setTransferWrite(dir, x); } catch (e) { ok = false; }
    if (ok) setXw(x); else setMsg({ ok: false, text: tr('machines.cfg.refused') });
  };
  const sndSt = useSound();                          // the outputs and inputs, as Settings → Sound lists them
  const volTimer = useRef(0);
  useEffect(() => () => clearTimeout(volTimer.current), []);
  // a small window: the sections hide behind a button beside the title and open over the pane
  const side = useSidebar(640, 'machines-configure');
  const load = () => {
    const x = has() ? lord.vm.list().find((y) => y.dir === dir) : null;
    setM(x || null);
    if (x) { const s = lord.vm.stats(dir); setDisk(s?.diskBytes ?? null); }
    // its shares' free instances change as other machines start and stop
    if (x && typeof lord.vm?.gpus === 'function') { try { setGpus(lord.vm.gpus()); } catch (e) { setGpus(null); } }
  };
  useEffect(() => { load(); const timer = setInterval(load, 2000); return () => clearInterval(timer); }, []);
  useEffect(() => { if (m && !onClose) wm.setTitle(winId, tr('machines.cfg.title', { name: m.name })); }, [m?.name]);
  const [closing, setClosing] = useState(false);     // Done pressed: close once the save is through
  const pendingNotes = useRef(null);                  // the ports' comments to write once lord-vm saved their rules (#488)
  useEffect(() => {
    if (!job) return undefined;
    const timer = setInterval(() => {
      const r = lord.vm.job(job);
      if (!r || !r.done) return;
      setJob(0);
      setSndDraft({});
      const notes = pendingNotes.current;          // a ports job's comments (#488): written only if it saved, never kept for a later job
      pendingNotes.current = null;
      // a new name (6.26): where its folder went, or why it stayed
      const out = renameOutcome(r.out);
      if (r.ok) {
        // the comments of the rules lord-vm just saved (#488), in the machine's folder where a rename moved it
        if (notes) { const to = out.folder === 'moved' && out.dir ? out.dir : dir; writeMeta(to, { portNotes: notes }); if (to === dir) setMeta(readMeta(dir)); }
        setDraft({});
        const text = out.folder === 'moved' ? tr('machines.cfg.rn.moved', { folder: folderOf(out.dir) }) + (out.why ? ` ${tr('machines.cfg.rn.note', { why: out.why })}` : '')
          : out.folder === 'kept' ? tr('machines.cfg.rn.kept', { why: out.why || '' })
          : out.folder === 'later' ? tr('machines.cfg.rn.later', { folder: out.to || '' }) : tr('machines.cfg.saved');
        setMsg({ ok: out.folder !== 'kept', text });
        if (closing && onClose) onClose();
        if (out.folder === 'moved' && out.dir && out.dir !== dir) { carried = { dir: out.dir, msg: { ok: true, text } }; noteMoved(dir, out.dir); return; }
      } else if (out.problem) { setClosing(false); setMsg({ ok: false, text: tr(problemKey(out.problem), { name: out.other || out.name || '', folder: out.folder || '' }) }); }
      else { setClosing(false); setMsg({ ok: false, text: r.out.trim().split('\n').filter((l) => l.startsWith('lord-vm:')).pop()?.replace(/^lord-vm:\s*/, '') || r.out.trim() }); }
      load();
    }, 300);
    return () => clearInterval(timer);
  }, [job]);
  const [find, setFind] = useState('');        // the sidebar's search (a hook: before the return below)
  if (!m) return <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', backgroundColor: p.bg }}><Text style={{ color: p.dim }}>{tr('machines.win.gone')}</Text></View>;

  const running = stateView(m.state).active;
  const cur = { name: m.name, vcpus: m.vcpus, memoryMb: m.memoryMb, diskGb: m.diskGb, network: m.network, bridge: m.bridge || '', ports: withPortNotes(m.ports, meta.portNotes),
    agent: !!m.agent, clipboard: m.clipboard || 'off', clipboardAsk: !!m.clipboardAsk, shares: m.shares || [], transfer: !!m.transfer,
    graphics: m.graphics || '2d', resolution: m.resolution || 'follow', bootOrder: m.bootOrder || 'auto', bootMenu: !!m.bootMenu,
    pointer: m.pointer || 'lordos', gpu: m.gpu || '', captureFullscreen: !!m.captureFullscreen, perfProfile: !!m.perfProfile, cpuPin: m.cpuPin || 'off', cpuModel: m.cpuModel || 'host',
    guestLinks: !!m.guestLinks, guestNotify: !!m.guestNotify, automation: !!m.automation, guestFiles: m.guestFiles !== false, vulkan: !!m.vulkan,
    kernelBoot: !!m.kernelBoot, cmdline: m.kernelCmdline || '', shareOwnerUid: m.shareOwnerUid || 1000, shareOwnerGid: m.shareOwnerGid || 1000, ...draft };
  const set = (patch) => { setMsg(null); setDraft((d) => ({ ...d, ...patch })); };
  // the shares list is compared by value
  const differs = (k, val) => (Array.isArray(val) ? JSON.stringify(val) !== JSON.stringify(k === 'ports' ? withPortNotes(m.ports, meta.portNotes) : m[k] || [])
    : val !== (k === 'bridge' ? m.bridge || '' : k === 'bootOrder' ? m.bootOrder || 'auto' : k === 'bootMenu' ? !!m.bootMenu : k === 'pointer' ? m.pointer || 'lordos' : k === 'gpu' ? m.gpu || '' : k === 'captureFullscreen' ? !!m.captureFullscreen : k === 'perfProfile' ? !!m.perfProfile : k === 'guestLinks' ? !!m.guestLinks : k === 'guestNotify' ? !!m.guestNotify : k === 'automation' ? !!m.automation : k === 'guestFiles' ? m.guestFiles !== false : k === 'cpuPin' ? m.cpuPin || 'off' : k === 'cpuModel' ? m.cpuModel || 'host' : k === 'kernelBoot' ? !!m.kernelBoot : k === 'cmdline' ? m.kernelCmdline || '' : k === 'shareOwnerUid' ? m.shareOwnerUid || 1000 : k === 'shareOwnerGid' ? m.shareOwnerGid || 1000 : m[k]));
  // the network's rules are checked as lord-vm checks them: Save waits until they are right
  const portIssues = portProblems(cur.ports, cur.network);
  // (and the folders' owner's ids, #498: Save waits for them too)
  const netBad = (usesPorts(cur.network) && portIssues.length > 0) || (cur.network === 'bridged' && !cur.bridge)
    || !ownerIdOk(cur.shareOwnerUid) || !ownerIdOk(cur.shareOwnerGid);
  const dirty = Object.keys(draft).some((k) => differs(k, draft[k]));
  // the sidebar: a dot on each section with a change not saved yet, and its search
  const changed = changedSections(draft, differs);
  const secTitle = (k) => tr(k === 'group' ? 'machines.group.cfg.title' : `machines.cfg.sec.title.${k}`);
  // the name (6.26): what the draft's name would do (lord.vm.renamePlan reads the library), and while it's off whether
  // its folder still says another name
  const plan = has() && typeof lord.vm.renamePlan === 'function' && cur.name !== m.name ? lord.vm.renamePlan(dir, cur.name) : null;
  const rn = renameNote(plan, { name: cur.name, current: m.name, running });
  const offer = !running && !dirty && has() && typeof lord.vm.renamePlan === 'function' ? folderOffer(lord.vm.renamePlan(dir, m.name), running) : null;
  // while it runs only the name may change, alone
  const onlyName = Object.keys(draft).every((k) => k === 'name' || !differs(k, draft[k]));
  // what it did: 'job' (lord-vm saves it), 'done' (nothing left for lord-vm: only the ports' comments changed), or false
  const save = (patch) => {
    const change = patch || Object.fromEntries(Object.entries(draft).filter(([k, val]) => differs(k, val)));
    if (!Object.keys(change).length) return false;
    // the folders' owner goes as a pair (lord-vm --share-owner UID:GID)
    if ('shareOwnerUid' in change || 'shareOwnerGid' in change) Object.assign(change, { shareOwnerUid: cur.shareOwnerUid, shareOwnerGid: cur.shareOwnerGid });
    if (!rn.ok && 'name' in change) { setMsg({ ok: false, text: tr(rn.note.key, rn.note.vars) }); return false; }
    // the ports' comments go to app.json (#488), the rules alone to lord-vm; comments alone are written here and now
    if (change.ports) {
      const notes = portNotesOf(change.ports), rules = change.ports.map(portRule);
      if (JSON.stringify(rules) === JSON.stringify((m.ports || []).map(portRule))) {
        delete change.ports;
        writeMeta(dir, { portNotes: notes });
        setMeta(readMeta(dir));
        setDraft((d) => { const { ports, ...rest } = d; return rest; });
        if (!Object.keys(change).length) { setMsg({ ok: true, text: tr('machines.cfg.saved') }); return 'done'; }
      } else { change.ports = rules; pendingNotes.current = notes; }
    }
    const id = running && 'name' in change ? lord.vm.rename(dir, change.name) : lord.vm.set(dir, change);
    if (!id) { pendingNotes.current = null; setMsg({ ok: false, text: vmRefusal(tr('machines.cfg.refused')) }); return false; }
    setJob(id); setMsg({ ok: true, text: tr('machines.cfg.saving') });
    return 'job';
  };
  // sound (6.9): lord.vm.sound applies it to a running machine now, or writes it with lord-vm --set (a job) when it's off
  const setSound = (patch) => {
    setSndDraft((d) => ({ ...d, ...patch }));
    const r = has() ? lord.vm.sound(dir, patch) : null;
    if (!r) { setSndDraft({}); setMsg({ ok: false, text: tr('machines.cfg.soundFailed') }); return; }
    if (r.job) setJob(r.job); else { setSndDraft({}); load(); }
  };
  // the slider: shown as it moves, applied once it rests for a quarter second
  const volumeTo = (v) => {
    setSndDraft((d) => ({ ...d, volume: v }));
    clearTimeout(volTimer.current);
    volTimer.current = setTimeout(() => setSound({ volume: v }), 250);
  };
  const emulated = m.accel === 'tcg';
  // the profile it was made with, while its CPU, memory and network are still that profile's here
  const profFor = (k) => onHost(builtinProfile(k, host), host, { gpuReady: true, no3d: no3dReason(host, m.windowsDevices, m.arch) });
  const prof = (() => { const k = meta.profile, x = { ...m, ...draft }; if (!BUILTIN.includes(k)) return ''; const s = profFor(k); return s.vcpus === x.vcpus && s.memoryMb === x.memoryMb && s.network === x.network ? k : ''; })();
  const summary = {
    general: [meta.osName || systemOf(m.name).name, m.arch, prof ? tr(`machines.as.profile.${prof}`) : null].filter(Boolean).join(', '),
    startup: tr(`machines.cfg.close.${closeChoice(meta)}`) + (m.suspended ? `, ${tr('machines.doing.suspended')}` : ''),
    cpu: tr('machines.cfg.sum.cpu', { n: m.vcpus, mem: gb(m.memoryMb) }),
    display: m.display === 'window' ? (m.resolution && m.resolution !== 'follow' ? m.resolution.replace('x', ' × ') : tr('machines.cfg.sum.display')) + (m.graphics === '3d' ? `, ${tr('machines.cfg.graphics3d')}` : '') + (m.gpu ? `, ${tr('machines.cfg.sum.gpu')}` : '') : tr('machines.cfg.sum.noDisplay'),
    network: (() => {
      // a group's member (19.5): the workstation's private link, the gateway's Tor-only way out
      if (m.role === 'workstation' && m.groupDir) return tr('machines.whonix.d.link');
      if (m.role === 'gateway' && m.groupDir) return tr('machines.whonix.d.internetSub');
      const ns = netSummary(m);
      return [tr(`machines.cfg.net.${ns.mode}`), ns.card || null, ns.ports ? tr('machines.cfg.sum.ports', { n: ns.ports }) : null].filter(Boolean).join(', ');
    })(),
    sound: (() => {
      const x = soundSummary(m), out = soundDevs(m).output;
      return [tr(x.key, { volume: x.volume }), tr(x.mic), out ? soundDevText(soundDevChosen(sndSt.sinks, out), true) : null].filter(Boolean).join(', ');
    })(),
    disks: tr('machines.cfg.sum.disks', { n: m.diskGb }) + (m.dataDisks ? ` + ${m.dataDisks}` : '') + (m.devices === 'compat' ? `, ${tr('machines.cfg.devCompatShort')}` : '') + (m.iso ? `, ${tr('machines.isoAttached')}` : ''),
    // "Nothing shared" only when neither the clipboard nor a folder is
    sharing: m.shares?.length || m.transfer ? [m.transfer ? tr('machines.cfg.transfer') : null, m.clipboard && m.clipboard !== 'off' ? tr(`machines.cfg.clipSum.${m.clipboard}`) : null,
      m.shares?.length === 1 ? tr('machines.cfg.shareSum1') : m.shares?.length ? tr('machines.cfg.shareSum', { n: m.shares.length }) : null].filter(Boolean).join(', ')
      : tr(`machines.cfg.clipSum.${m.clipboard || 'off'}`),
    agent: m.agent ? (m.agentState === 'connected' ? tr('machines.agent.connected') : tr('machines.cfg.agentOn')) : tr('machines.cfg.agentOffSum'),
    boot: [m.firmware === 'uefi' ? 'UEFI' : 'BIOS', bootSummary(m.bootOrder) ? tr(bootSummary(m.bootOrder)) : null, m.tpm ? tr('machines.cfg.tpm') : null,
      m.firmware === 'uefi' && m.secureBoot ? tr('machines.cfg.secureBoot') : null].filter(Boolean).join(', '),
    security: tr('machines.cfg.sum.security'),
  };
  const offNote = running ? tr('machines.cfg.needsOff') : null;

  let pane = null;
  // the anonymity profile (19.5): these sections are locked, shown as such
  const locked = m.profileLock === 'anonymity';
  // this computer's USB devices, for the names of the auto-connect rules (6.6)
  const usbDevs = sec === 'sound' && typeof lord.vm?.usbDevices === 'function' ? lord.vm.usbDevices() : [];
  summary.group = tr('machines.group.cfg.summary', { role: tr(`machines.group.role.${m.role || 'workstation'}`) });
  if (locked && LOCKED_SECTIONS[sec]) pane = <LockedRows keys={LOCKED_SECTIONS[sec]} />;
  else if (sec === 'group') pane = <GroupPane group={group} m={m} onMember={onMember} />;
  else if (sec === 'general') pane = <>
    <Group>
      <Row label={tr('machines.new.name')}>
        <TextInput value={cur.name} onChange={(x) => set({ name: x })} />
        {rn.note ? <Text style={{ fontSize: 12, color: rn.note.tone === 'bad' ? '#ff453a' : p.dim, textAlign: 'start', lineHeight: 1.4 }}>{tr(rn.note.key, rn.note.vars)}</Text> : null}
      </Row>
      <Row label={tr('machines.cfg.system')}>
        <View style={{ flexDirection: 'row', gap: 10, alignItems: 'center' }}>
          <OsMark id={meta.os || systemOf(meta.osName, m.name).id} size={32} />
          <View style={{ flex: 1 }}><TextInput value={meta.osName || ''} placeholder={tr('machines.cfg.systemPlaceholder')}
            onChange={(x) => { writeMeta(dir, { osName: x }); setMeta(readMeta(dir)); }} /></View>
        </View>
      </Row>
      {/* the card's icon: the system's mark, or a color of its own with the name's first letter (app.json color) */}
      <Row label={tr('machines.cfg.icon')} note={tr('machines.cfg.iconNote')}>
        <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center', flexWrap: 'wrap' }}>
          <View title={tr('machines.cfg.iconSystem')} onClick={() => { writeMeta(dir, { color: undefined }); setMeta(readMeta(dir)); }}
            style={{ borderRadius: 9, padding: 2, border: `2px solid ${!meta.color ? p.accent : 'transparent'}` }}>
            <OsMark id={meta.os || systemOf(meta.osName, m.name).id} size={28} />
          </View>
          {Object.keys(COLOR_HEX).map((c) => (
            <View key={c} title={tr(`machines.set.color.${c}`)} onClick={() => { writeMeta(dir, { color: c }); setMeta(readMeta(dir)); }}
              style={{ borderRadius: 9, padding: 2, border: `2px solid ${meta.color === c ? p.accent : 'transparent'}` }}>
              <OsMark id="other" color={c} letter={m.name} size={28} />
            </View>
          ))}
        </View>
      </Row>
      <Row label={tr('machines.cfg.tags')} note={tr('machines.cfg.tagsNote', { n: TAGS_MAX })}>
        <TextInput value={tagText} placeholder={tr('machines.cfg.tagsPlaceholder')}
          onChange={(x) => { setTagText(x); writeMeta(dir, { tags: parseTags(x) }); setMeta(readMeta(dir)); }} />
      </Row>
      <Row label={tr('machines.cfg.profile')} note={tr('machines.cfg.profileNote') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><View style={{ alignSelf: 'flex-start' }}><MenuBtn label={prof ? tr(`machines.as.profile.${prof}`) : tr('machines.cfg.profileCustom')}
          items={BUILTIN.map((k) => { const s = profFor(k); const gfx = builtinProfile(k, host).resources.graphics; return { label: tr(`machines.as.profile.${k}`), checked: prof === k,
            hint: tr('machines.as.spec', { cpus: s.vcpus, mem: gb(s.memoryMb), gfx: tr(`machines.as.gfx.${gfx}`) }),
            onClick: () => { const g = gfxFor(gfx, host, m.windowsDevices, m.arch); set({ vcpus: s.vcpus, memoryMb: s.memoryMb, network: s.network, graphics: g, ...(g === '3d' ? { gpu: '' } : {}) }); writeMeta(dir, { profile: k }); setMeta(readMeta(dir)); } }; })} /></View></Off>
      </Row>
      <Row label={tr('machines.cfg.arch')} value={emulated ? `${m.arch}, ${tr('machines.emulatedLower')}` : m.arch} />
      <Row label={tr('machines.cfg.created')} value={(m.created || '').replace('T', ' ').replace('Z', ' UTC')} />
      {m.imported ? <Row label={tr('machines.cfg.importedFrom')} note={tr('machines.cfg.importedNote')}>
        <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start', direction: 'ltr', whiteSpace: 'nowrap', overflow: 'hidden' }}>{meta.importedFrom || '—'}</Text>
      </Row> : null}
      <Row label={tr('machines.cfg.folder')} last note={offer ? tr('machines.cfg.rn.offer', { folder: offer.folder }) : null}>
        <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center' }}>
          <Text style={{ flex: 1, fontSize: 12, color: p.dim, textAlign: 'start', direction: 'ltr', whiteSpace: 'nowrap', overflow: 'hidden' }}>{dir}</Text>
          {offer ? <Btn label={tr('machines.cfg.rn.renameFolder')} disabled={!!job} onClick={() => save({ name: m.name })} /> : null}
          <Btn label={tr('machines.cmd.showInFiles')} onClick={() => revealPath(dir)} />
        </View>
      </Row>
    </Group>
    <Group><Row label={tr('machines.cfg.notes')} last>
      <TextInput value={meta.notes || ''} placeholder={tr('machines.cfg.notesPlaceholder')} onChange={(x) => { writeMeta(dir, { notes: x }); setMeta(readMeta(dir)); }} />
    </Row></Group>
  </>;
  else if (sec === 'startup') pane = <>
    <Group>
      <Row label={tr('machines.cfg.onClose')} note={tr('machines.cfg.onCloseNote')}>
        <Segmented small value={closeChoice(meta)} onChange={(x) => { writeMeta(dir, { onClose: x }); setMeta(readMeta(dir)); }}
          options={CLOSE_CHOICES.map((k) => [k, tr(`machines.cfg.close.${k}`)])} />
      </Row>
      <Row label={tr('machines.cfg.closeOnStop')} note={tr('machines.cfg.closeOnStopNote')}>
        <Toggle on={meta.closeOnStop === true} onChange={(x) => { writeMeta(dir, { closeOnStop: x }); setMeta(readMeta(dir)); }} />
      </Row>
      <Row label={tr('machines.cfg.keepAwake')} note={tr('machines.cfg.keepAwakeNote')}>
        <Toggle on={meta.keepAwake !== false} onChange={(x) => { writeMeta(dir, { keepAwake: x }); setMeta(readMeta(dir)); }} />
      </Row>
      {/* 6.14: in settings.json (apps can't write it), by the machine's id; a group's members start with their group */}
      {m.groupDir ? null : <Row label={tr('machines.cfg.atLogin')} note={tr('machines.cfg.atLoginNote')}>
        <Toggle on={(settings.get().machinesAtLogin || []).includes(m.id)} onChange={(x) => { settings.set({ machinesAtLogin: atLoginToggle(settings.get().machinesAtLogin, m.id, x) }); setMeta(readMeta(dir)); }} />
      </Row>}
      <Row label={tr('machines.cfg.autoPause')} last={!meta.guestApps?.length} note={tr('machines.cfg.autoPauseNote')}>
        <Toggle on={meta.autoPause === true} onChange={(x) => { writeMeta(dir, { autoPause: x }); setMeta(readMeta(dir)); }} />
      </Row>
      {/* the guest's apps in the launcher while the machine is off (6.12, guestlaunch.js): once apps mode listed them */}
      {meta.guestApps?.length ? <Row label={tr('machines.cfg.launcherApps')} last note={tr('machines.cfg.launcherAppsNote', { count: meta.guestApps.length })}>
        <Toggle on={meta.launcherApps === true} onChange={(x) => { writeMeta(dir, { launcherApps: x }); setMeta(readMeta(dir)); refreshGuestLauncher(); }} />
      </Row> : null}
    </Group>
    {m.suspended ? <Group><Row label={tr('machines.cfg.saved')} value={bytes(m.stateBytes || 0)} last note={tr('machines.cfg.savedNote')} /></Group> : null}
  </>;
  else if (sec === 'cpu') {
    const memMax0 = host?.memMaxMb || m.memoryMb;
    // a machine with a graphics card has its memory locked while it runs, within "Memory machines may lock" (Settings →
    // Graphics cards): the slider stops where memory + 512 MB reaches that cap (a machine already over it keeps its value)
    const memlock = cur.gpu ? gpus?.memlock || null : null;
    const lockMax = memlock ? memlockMaxMemory(memlock) : Infinity;
    const cpus = host?.cpus || m.vcpus, memMax = Math.max(Math.min(memMax0, lockMax), Math.min(m.memoryMb, memMax0), 256);
    const lockOver = memlock && !memlockFits({ memoryMb: cur.memoryMb }, memlock);
    pane = <>
      <Group>
        <Row label={tr('machines.cfg.cores')} value={tr('machines.cfg.ofN', { a: cur.vcpus, b: cpus })}>
          <Off off={running}><View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
            <View style={{ flex: 1 }}><Slider value={cur.vcpus} min={1} max={cpus} step={1} width={340} onChange={(x) => set({ vcpus: Math.round(x) })} /></View>
            <Stepper value={cur.vcpus} min={1} max={cpus} onChange={(x) => set({ vcpus: x })} />
          </View></Off>
        </Row>
        <Row label={tr('machines.cfg.memory')} value={tr('machines.cfg.ofN', { a: gb(cur.memoryMb), b: gb(host?.ramMb || memMax) })} last>
          <Off off={running}><View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
            <View style={{ flex: 1 }}><Slider value={cur.memoryMb} min={256} max={memMax} step={256} width={340} onChange={(x) => set({ memoryMb: Math.round(x / 256) * 256 })} /></View>
            <Stepper value={cur.memoryMb} min={256} max={memMax} step={256} width={80} format={(x) => `${x} MB`} onChange={(x) => set({ memoryMb: x })} />
          </View></Off>
        </Row>
      </Group>
      {/* vCPU pinning (machine.json cpu_pin, docs/VIRTUALIZATION.md 3.7.1): lord-vm gives each vCPU a core of its own,
          away from the desktop's; a machine without a choice shows what this computer gives it */}
      <Group>
        <Row label={tr('machines.cfg.pin')} note={[tr('machines.cfg.pinNote'), offNote].filter(Boolean).join(' ')}>
          <Off off={running}><Segmented small value={cur.cpuPin} onChange={(x) => set({ cpuPin: x })}
            options={[['off', tr('machines.cfg.off')], ['auto', tr('machines.cfg.pinAuto')]]} /></Off>
        </Row>
        {/* the processor the guest sees (machine.json cpu_model, schema 16): this computer's, or a fixed x86-64-v2 one that is
            the same on every amd64 computer (KVM machines on amd64 only) */}
        {m.arch === 'amd64' && !emulated ? <Row label={tr('machines.cfg.cpuModel')} note={[tr(`machines.cfg.cpuModelNote.${cur.cpuModel}`), offNote].filter(Boolean).join(' ')}>
          <Off off={running}><Segmented small value={cur.cpuModel} onChange={(x) => set({ cpuModel: x })}
            options={[['host', tr('machines.cfg.cpuHost')], ['compatible', tr('machines.cfg.cpuCompat')]]} /></Off>
        </Row> : null}
        {/* huge pages are lord-vm's own choice, never a switch (3.7.2): said here */}
        <Row label={tr('machines.cfg.hugePages')} value={tr('machines.cfg.hugePagesAuto')} last note={tr('machines.cfg.hugePagesNote')} />
      </Group>
      <Text style={{ fontSize: 12, lineHeight: 1.5, color: p.dim, textAlign: 'start' }}>
        {tr('machines.cfg.cpuNote', { limit: gb(memLimit({ ...m, ...cur })), max: gb(memMax0) })}{offNote ? ` ${offNote}` : ''}</Text>
      {memlock ? <View style={{ gap: 8, alignItems: 'flex-start' }}>
        <Text style={{ fontSize: 12, lineHeight: 1.5, color: lockOver ? '#ff9f0a' : p.dim, textAlign: 'start' }}>
          {tr(lockOver ? 'machines.cfg.memlockOver' : 'machines.cfg.memlockNote', { n: gb(memlockNeed({ memoryMb: cur.memoryMb })), cap: gb(memlock.capMb) })}</Text>
        <Btn label={tr('machines.cfg.memlockChange')} onClick={() => wm.open('settings', { args: { section: 'gpus', nonce: Date.now() } })} />
      </View> : null}
      {cur.vcpus > (host?.vcpusRecommended || 99) ? <Text style={{ fontSize: 12, color: '#ff9f0a', textAlign: 'start' }}>{tr('machines.new.warn.vcpus', { n: host.vcpusRecommended })}</Text> : null}
      <VcpuAdvice m={m} host={host} meta={meta} later={running || !!m.suspended} busy={!!job}
        use={(n) => { if (running || m.suspended) { writeMeta(dir, { nextVcpus: n }); setMeta(readMeta(dir)); } else { setDraft((d) => { const { vcpus, ...rest } = d; return rest; }); save({ vcpus: n }); } }}
        keep={() => { writeMeta(dir, { nextVcpus: undefined }); setMeta(readMeta(dir)); }} />
    </>;
  } else if (sec === 'display') {
    // 3D (6.10): Linux machines on a computer that can give it; a machine that has it can always go back to 2D
    const why3d = no3dReason(host, m.windowsDevices, m.arch);
    // a graphics card (Mode A, Intel GVT-g): amd64 UEFI machines, when a spare Intel iGPU is shared with machines; a vGPU
    // and 3D are exclusive, so choosing one sets the other back
    const igpu = gvtGpu(gpus), spare = igpu ? null : gvtSpare(gpus);
    const offerGpu = m.arch === 'amd64' && m.firmware === 'uefi' && (igpu || spare || cur.gpu);
    let gpuRow = null;
    if (offerGpu) {
      const card = igpu || spare;
      const gname = card ? tr('machines.cfg.gpuName', { id: gpuIds(card) }) : tr('machines.cfg.gpuMissing');
      const typeOf = (c) => (igpu ? gvtType(igpu, c, cur.resolution) : null);
      const freeText = (t) => (!t ? tr('machines.cfg.gpuFreeNone') : (t.available | 0) > 0 ? tr('machines.cfg.gpuFree', { n: t.available | 0 }) : tr('machines.cfg.gpuFreeNone'));
      // a share with no free instance can't be chosen, unless it's already this machine's
      const full = (c) => !igpu || (!(typeOf(c)?.available > 0) && (m.gpu || '') !== c);
      const pick = (x) => set(x && cur.graphics === '3d' ? { gpu: x, graphics: '2d' } : { gpu: x });
      const gnote = [tr('machines.cfg.gpuNote'), m.windowsDevices ? tr('machines.win.gpuDriverNote') : null,
        igpu ? tr('machines.cfg.gpuFreeLine', { whole: freeText(typeOf('intel-whole')), shared: freeText(typeOf('intel-shared')) }) : null,
        !igpu ? tr(spare ? 'machines.cfg.gpuTurnOn' : 'machines.cfg.gpuGone') : null, offNote].filter(Boolean).join(' ');
      gpuRow = <Row label={tr('machines.cfg.gpu')} value={gname} last={!m.windowsDevices || !!cur.gpu} note={gnote}>
        <Off off={running || (!igpu && !cur.gpu)}><Segmented small value={cur.gpu} onChange={pick}
          options={[['', tr('machines.cfg.gpuNone')], ['intel-whole', tr('machines.cfg.gpuWhole'), full('intel-whole')],
            ['intel-shared', tr('machines.cfg.gpuShared'), full('intel-shared')]]} /></Off>
        {spare && !igpu ? <View style={{ alignSelf: 'flex-start' }}>
          <Btn label={tr('machines.cfg.gpuOpenSettings')} onClick={() => wm.open('settings', { args: { section: 'gpus', nonce: Date.now() } })} />
        </View> : null}
      </Row>;
    }
    const note = [cur.graphics === '3d' ? tr('machines.cfg.graphics3dNote') : tr('machines.cfg.graphics2dNote'), why3d ? tr(`machines.cfg.no3d.${why3d}`) : null, offNote]
      .filter(Boolean).join(' ');
    pane = <>
    <Group>
      {/* the size the machine starts with (its EDID's preferred mode): every guest takes it at boot, also those whose
          drivers don't follow the window while they run */}
      <Row label={tr('machines.cfg.resolution')} note={[tr(cur.resolution === 'follow' ? 'machines.cfg.resolutionFollowNote' : 'machines.cfg.resolutionFixedNote'), offNote].filter(Boolean).join(' ')}>
        <Off off={running}><MenuBtn label={cur.resolution === 'follow' ? tr('machines.cfg.followsWindow') : cur.resolution.replace('x', ' × ')}
          items={[{ label: tr('machines.cfg.followsWindow'), checked: cur.resolution === 'follow', onClick: () => set({ resolution: 'follow' }) }, '-',
            ...resolutions(screen.width, screen.height, null).map(([w, h]) => ({ label: `${w} × ${h}`, checked: cur.resolution === `${w}x${h}`, onClick: () => set({ resolution: `${w}x${h}` }) }))]} /></Off>
      </Row>
      <Row label={tr('machines.cfg.graphics')} last={!m.windowsDevices && !gpuRow} note={note}>
        <Off off={running || (why3d && cur.graphics !== '3d')}><Segmented small value={cur.graphics} onChange={(x) => set(x === '3d' ? { graphics: x, gpu: '' } : { graphics: x, vulkan: false })}
          options={[['2d', tr('machines.cfg.graphics2d')], ['3d', tr('machines.cfg.graphics3d'), !!why3d && cur.graphics !== '3d']]} /></Off>
      </Row>
      {/* Vulkan through venus (6.10, machine.json "vulkan"): with 3D only; lord-vm gives it when this computer can and says
          why not in the machine's log */}
      {cur.graphics === '3d' ? <Row label={tr('machines.cfg.vulkan')} note={[tr('machines.cfg.vulkanNote'), offNote].filter(Boolean).join(' ')}>
        <Off off={running}><Toggle on={!!cur.vulkan} onChange={(x) => set({ vulkan: x })} /></Off>
      </Row> : null}
      {/* who draws a Windows guest's pointer (7.1.2): LordOS, from the shape the guest hands over (no round trip through
          the guest for each move), or its display driver, into the picture; applied by the guest tools at the next start.
          Not with an Intel graphics card: HWCursor is the virtio driver's, and Intel's puts the pointer on the vGPU's cursor
          plane, which LordOS always draws */}
      {gpuRow}
      {m.windowsDevices && !cur.gpu ? <Row label={tr('machines.cfg.pointerDraw')} last note={[tr('machines.cfg.pointerDrawNote'), offNote].filter(Boolean).join(' ')}>
        <Off off={running}><Segmented small value={cur.pointer} onChange={(x) => set({ pointer: x })}
          options={[['lordos', tr('machines.cfg.pointerLordos')], ['guest', tr('machines.cfg.pointerGuest')]]} /></Off>
      </Row> : null}
    </Group>
    {/* the input: "Capture mouse" on entering full screen (machine.json capture_fullscreen, 6.25) */}
    <Group>
      <Row label={tr('machines.cfg.captureFs')} last note={[tr('machines.cfg.captureFsNote'), offNote].filter(Boolean).join(' ')}>
        <Off off={running}><Toggle on={cur.captureFullscreen} onChange={(x) => set({ captureFullscreen: x })} /></Off>
      </Row>
    </Group>
  </>;
  }
  else if (sec === 'network') pane = <NetworkPane m={m} cur={cur} set={set} running={running} offNote={offNote} host={host} issues={portIssues} onNewMac={() => { if (!job) save({ newMac: true }); }} />;
  else if (sec === 'sound') {
    // host-side choices (6.9): saved at once, and a running machine's window applies them at once too
    const snd = { ...soundOf(m), ...soundDevs(m), ...sndDraft };
    // the output and input (schema 8): every device Settings → Sound lists, by its name there; applied at once
    const sinks = sndSt.sinks, mics = microphones(sndSt);
    pane = <>
      <Group>
        <Row label={tr('machines.cfg.sound')} note={tr('machines.cfg.soundNote')}>
          <Toggle on={snd.sound} onChange={(x) => setSound({ sound: x })} />
        </Row>
        <Row label={tr('machines.cfg.volume')} value={`${snd.volume}%`}>
          <Off off={!snd.sound}><Slider value={snd.volume} min={0} max={100} step={5} width={340}
            onChange={(x) => volumeTo(Math.round(x / 5) * 5)} /></Off>
        </Row>
        <Row label={tr('machines.cfg.soundOutput')} last note={tr('machines.cfg.soundOutputNote')}>
          <View style={{ alignSelf: 'flex-start' }}>
            <MenuBtn label={soundDevText(soundDevChosen(sinks, snd.output), true)} items={soundDevItems(sinks, snd.output, (x) => setSound({ output: x }))} />
          </View>
        </Row>
      </Group>
      <Group>
        <Row label={tr('machines.cfg.microphone')} note={tr('machines.cfg.microphoneNote')}>
          <Toggle on={snd.microphone} onChange={(x) => setSound({ microphone: x })} />
        </Row>
        <Row label={tr('machines.cfg.soundInput')} last note={tr('machines.cfg.soundInputNote')}>
          <View style={{ alignSelf: 'flex-start' }}>
            <MenuBtn label={soundDevText(soundDevChosen(mics, snd.input), true)} items={soundDevItems(mics, snd.input, (x) => setSound({ input: x }))} />
          </View>
        </Row>
      </Group>
      <Group>
        <Row label={tr('machines.cfg.keyboard')} value={tr('machines.cfg.keyboardValue')} />
        <Row label={tr('machines.cfg.pointer')} value={tr('machines.cfg.pointerValue')} last note={tr('machines.cfg.pointerNote')} />
      </Group>
      {/* host USB devices (6.6): the machine's USB controller (a device of the guest: with it off) and the devices that
          connect by themselves; never for a machine locked for anonymity */}
      {locked ? null : <Group>
        <Row label={tr('machines.usb.controller')} note={tr('machines.usb.controllerNote') + (offNote ? ` ${offNote}` : '')} last={!(m.usbAuto || []).length}>
          <Off off={running}><Toggle on={!!m.usb} onChange={(x) => { if (!running && !job) save({ usb: x }); }} /></Off>
        </Row>
        {usbAutoRows(m.usbAuto, usbDevs).map((r, i, all) => (
          <Row key={r.rule} label={tr('machines.usb.autoRow', { name: r.name })} last={i === all.length - 1} note={i === all.length - 1 ? tr('machines.usb.autoNote') + (offNote ? ` ${offNote}` : '') : null}>
            <Off off={running}><View style={{ alignSelf: 'flex-start' }}><Btn label={tr('machines.usb.autoRemove')} disabled={running || !!job}
              onClick={() => save({ usbAuto: (m.usbAuto || []).filter((x) => x !== r.rule) })} /></View></Off>
          </Row>
        ))}
      </Group>}
    </>;
  }
  else if (sec === 'disks') pane = <>
    <Group>
      <Row label={tr('machines.cfg.systemDisk')} value={tr('machines.disk', { n: cur.diskGb })} note={tr('machines.cfg.diskNote', { used: disk != null ? bytes(disk) : '—' }) + (offNote ? ` ${offNote}` : '')} last>
        <Off off={running}><Stepper value={cur.diskGb} min={m.diskGb} max={2048} width={72} format={(x) => `${x} GB`} onChange={(x) => set({ diskGb: x })} /></Off>
      </Row>
    </Group>
    {/* data disks: one more, empty (lord-vm --add-disk), while the machine is off and has no snapshot to go back to */}
    <Group><Row label={tr('machines.cfg.dataDisks')} value={String(m.dataDisks || 0)} last note={tr('machines.cfg.addDiskNote', { n: 4 }) + (offNote ? ` ${offNote}` : '')}>
      <Off off={running}><View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Stepper value={newDiskGb} min={1} max={2048} width={72} format={(x) => `${x} GB`} onChange={setNewDiskGb} />
        <Btn label={tr('machines.cfg.addDisk')} disabled={running || !!m.suspended || !!job || (m.dataDisks || 0) >= 4 || !!m.base} onClick={() => save({ addDiskGb: newDiskGb })} />
      </View></Off>
    </Row></Group>
    {m.imported || m.devices === 'compat' ? <Group>
      {/* an imported machine starts on devices every system has drivers for; the fast ones need the guest's drivers first */}
      <Row label={tr('machines.cfg.devices')} value={m.devices === 'compat' ? tr(m.arch === 'arm64' ? 'machines.cfg.devCompatArm' : 'machines.cfg.devCompat', { nic: m.nicModel }) : tr('machines.cfg.devFast')} last
        note={(m.devices === 'compat' ? tr('machines.cfg.devCompatNote') : tr('machines.cfg.devFastNote')) + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><View style={{ alignSelf: 'flex-start' }}><Btn label={m.devices === 'compat' ? tr('machines.cfg.devToFast') : tr('machines.cfg.devToCompat')} disabled={running || !!job}
          onClick={() => save(m.devices === 'compat' ? { devices: 'virtio', nicModel: 'virtio' } : { devices: 'compat', nicModel: 'e1000e' })} /></View></Off>
      </Row>
    </Group> : null}
    {/* storage (docs/VIRTUALIZATION.md 6.2, 6.4, 3.6): the disks' format, a disposable session, Backups, Export */}
    <Group>
      <Row label={tr('machines.cfg.st.format')} value={m.diskFormat === 'raw' ? tr('machines.cfg.st.raw') : tr('machines.cfg.st.qcow2')}
        note={tr(m.diskFormat === 'raw' ? 'machines.cfg.st.rawNote' : 'machines.cfg.st.qcow2Note')} />
      {disposableAllowed(m) ? (
        <Row label={tr('machines.cfg.st.disposable')} note={tr(`machines.cfg.st.disposableNote.${disposableOf(m)}`, { mem: gb(disposableCapMb(m)) }) + (offNote ? ` ${offNote}` : '')}>
          <Off off={running}><Segmented options={[['off', tr('machines.cfg.st.dispOff')], ['memory', tr('machines.cfg.st.dispMemory')], ['disk', tr('machines.cfg.st.dispDisk')]]}
            value={disposableOf(m)} onChange={(x) => { if (!running && !job && x !== disposableOf(m)) save({ disposable: x }); }} /></Off>
        </Row>
      ) : null}
      <Row label={tr('machines.cfg.st.backup')} note={tr(m.backup === false ? 'machines.cfg.st.backupOffNote' : 'machines.cfg.st.backupNote')}>
        <Off off={running}><Toggle on={m.backup !== false} onChange={(x) => { if (!job && !running) save({ backup: x }); }} /></Off>
      </Row>
      <Row label={tr('machines.cfg.st.export')} note={tr('machines.cfg.st.exportNote')} last>
        <View style={{ alignSelf: 'flex-start' }}><Btn label={tr('machines.cfg.st.exportBtn')} disabled={running || !!job || !!m.group} onClick={() => setExporting(true)} /></View>
      </Row>
    </Group>
    {m.firmwareChanged ? <Group>
      <Row label={tr('machines.cfg.st.firmware')} note={tr('machines.cfg.st.firmwareNote')} last>
        <View style={{ alignSelf: 'flex-start' }}><Btn label={tr('machines.cfg.st.firmwareUse')} disabled={running || !!job} onClick={() => save({ firmwareUpdate: true })} /></View>
      </Row>
    </Group> : null}
    <Group>
      <Row label={tr('machines.cfg.cd')} value={m.iso ? m.iso.split('/').pop() : tr('machines.cfg.cdEmpty')} last note={running ? tr('machines.cfg.cdRunning') : null}>
        <View style={{ flexDirection: 'row', gap: 8 }}>
          <Btn label={tr('machines.cfg.cdAttach')} disabled={running || !!job} onClick={() => setPicking(true)} />
          <Btn label={tr('machines.eject')} disabled={running || !m.iso || !!job} onClick={() => save({ iso: 'none' })} />
        </View>
      </Row>
    </Group>
  </>;
  else if (sec === 'sharing') pane = <>
    {/* the transfer folder (6.7.1): on for new machines; a device of the machine, so it changes with the machine off */}
    <Group>
      {/* it needs the guest agent (#498): on, it turns the agent on too; the agent's switch off turns it off (model.js channelSet) */}
      <Row label={tr('machines.cfg.transfer')} note={tr('machines.cfg.transferNote') + (m.windowsDevices ? ` ${tr('machines.win.transferNote')}` : ` ${tr('machines.cfg.transferNeedsAgent')}`) + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Toggle on={!!cur.transfer} onChange={(x) => set(channelSet('transfer', x, cur, m))} /></Off>
      </Row>
      <Row label={tr('machines.cfg.transferWrite')} note={tr('machines.cfg.transferWriteNote')}>
        <DenyView handsDeny="never">
          <Segmented small value={xw} onChange={setTransferWrite} options={['ask', 'read', 'write'].map((k) => [k, tr(`machines.cfg.xferw.${k}`)])} />
        </DenyView>
      </Row>
      {/* who owns what the machine writes here and in the shared folders (machine.json share_owner_uid/gid, schema 24,
          #498): a user of the guest by its ids; this computer keeps everything as the person's own */}
      <Row label={tr('machines.cfg.shareOwner')} note={tr('machines.cfg.shareOwnerNote') + (ownerIdOk(cur.shareOwnerUid) && cur.shareOwnerUid !== 1000 ? ` ${tr('machines.cfg.shareOwnerWarn', { uid: cur.shareOwnerUid })}` : '') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, direction: 'ltr' }}>
            <Text style={{ fontSize: 12, color: p.dim }}>{tr('machines.cfg.shareOwnerUid')}</Text>
            <TextInput spellCheck={false} value={cur.shareOwnerUid ? String(cur.shareOwnerUid) : ''} onChange={(x) => set({ shareOwnerUid: ownerIdInput(x) })} style={{ width: 72 }} />
            <Text style={{ fontSize: 12, color: p.dim }}>{tr('machines.cfg.shareOwnerGid')}</Text>
            <TextInput spellCheck={false} value={cur.shareOwnerGid ? String(cur.shareOwnerGid) : ''} onChange={(x) => set({ shareOwnerGid: ownerIdInput(x) })} style={{ width: 72 }} />
          </View>
        </Off>
      </Row>
      <Row label={tr('machines.cfg.transferWhere')} last>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
          <Text style={{ flex: 1, fontSize: 12, color: p.dim, textAlign: 'start', direction: 'ltr', whiteSpace: 'nowrap', overflow: 'hidden' }}>{m.transferPath || ''}</Text>
          <Btn label={tr('machines.tb.transferOpen')} disabled={!m.transfer} onClick={() => { const x = lord.vm.transferFolder(dir); if (x) openFolder(x); }} style={{ height: 28 }} />
        </View>
      </Row>
    </Group>
    <Group>
      <Row label={tr('machines.cfg.clipboard')} note={tr('machines.cfg.clipboardNote') + (offNote ? ` ${offNote}` : '')} last={cur.clipboard === 'off'}>
        <Off off={running}><Segmented small value={cur.clipboard} onChange={(x) => set({ clipboard: x, ...(x !== 'off' ? { agent: true } : {}) })}
          options={['off', 'to-guest', 'from-guest', 'both'].map((k) => [k, tr(`machines.cfg.clip.${k}`)])} /></Off>
      </Row>
      {/* how far the machine is trusted with it (6.8, machine.json clipboard_ask): on demand while in use, or asked each time */}
      {cur.clipboard !== 'off' ? (
        <Row label={tr('machines.cfg.clipTrust')} note={tr('machines.cfg.clipTrustNote') + (offNote ? ` ${offNote}` : '')} last>
          <Off off={running}><Segmented small value={cur.clipboardAsk ? 'ask' : 'trusted'} onChange={(x) => set({ clipboardAsk: x === 'ask' })}
            options={['trusted', 'ask'].map((k) => [k, tr(`machines.cfg.clipTrust.${k}`)])} /></Off>
        </Row>
      ) : null}
    </Group>
    {/* links and notifications from the guest (6.12, machine.json guest_links, guest_notify): off unless turned on here;
        a link opens only when the person clicks Open in the bar, a notification shows as from the machine */}
    <Group>
      <Row label={tr('machines.cfg.guestLinks')} note={tr('machines.cfg.guestLinksNote') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Toggle on={cur.guestLinks} onChange={(x) => set({ guestLinks: x, ...(x ? { agent: true } : {}) })} /></Off>
      </Row>
      <Row label={tr('machines.cfg.guestNotify')} note={tr('machines.cfg.guestNotifyNote') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Toggle on={cur.guestNotify} onChange={(x) => set({ guestNotify: x, ...(x ? { agent: true } : {}) })} /></Off>
      </Row>
      {/* files the machine sends (6.21, machine.json guest_files): on unless turned off here; they land in its quarantine
          folder (<library>/Received/<machine>), marked as from it, never runnable */}
      <Row label={tr('machines.cfg.guestFiles')} note={tr('machines.cfg.guestFilesNote') + (offNote ? ` ${offNote}` : '')} last>
        <Off off={running}><Toggle on={cur.guestFiles} onChange={(x) => set({ guestFiles: x })} /></Off>
      </Row>
    </Group>
    <Group>
      <Row label={tr('machines.cfg.shares')} note={tr('machines.cfg.sharesNote') + (offNote ? ` ${offNote}` : '')} last={!cur.shares.length}>
        <Off off={running}><View style={{ alignSelf: 'flex-start' }}><Btn label={tr('machines.cfg.shareAdd')} disabled={running || !!job || cur.shares.length >= 4} onClick={() => setPickShare(true)} /></View></Off>
      </Row>
      {cur.shares.map((x, i) => (
        <Row key={x.tag} label={x.path.split('/').pop()} last={i === cur.shares.length - 1}
          note={tr('machines.cfg.shareMount', { cmd: mountCommand(x.tag) })}>
          <Off off={running}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
              <Text style={{ flex: 1, fontSize: 12, color: p.dim, textAlign: 'start', direction: 'ltr', whiteSpace: 'nowrap', overflow: 'hidden' }}>{x.path}</Text>
              <Text style={{ fontSize: 12, color: p.text }}>{tr('machines.cfg.shareWritable')}</Text>
              <Toggle on={!!x.writable} onChange={(w) => set({ shares: cur.shares.map((y, k) => (k === i ? { ...y, writable: w } : y)) })} />
              <Btn label={tr('machines.cfg.shareCopy')} onClick={() => clipboard.set(mountCommand(x.tag))} style={{ height: 28 }} />
              <Btn label={tr('machines.cfg.shareRemove')} danger onClick={() => set({ shares: cur.shares.filter((_, k) => k !== i) })} style={{ height: 28 }} />
            </View>
          </Off>
        </Row>
      ))}
    </Group>
    {/* printers (5.5): the guest prints to the network's printers with its own driver-free IPP; this computer's printing
        service is never opened to a guest (no machine network reaches this computer's services) */}
    <Group><Row label={tr('machines.cfg.printers')} value={tr('machines.cfg.printersValue')} last note={tr('machines.cfg.printersNote')} /></Group>
  </>;
  else if (sec === 'agent') pane = <>
    <Group>
      <Row label={tr('machines.cfg.agent')} note={tr('machines.cfg.agentNote') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Toggle on={!!cur.agent} onChange={(x) => set({ ...channelSet('agent', x, cur, m), ...(!x ? { clipboard: 'off' } : {}) })} /></Off>
      </Row>
      <Row label={tr('machines.cfg.agentInstall')} note={tr('machines.cfg.agentInstallNote')} />
      {/* the guest's performance profile (7.1.4, machine.json perf_profile): applied by the LordOS tools for Windows (w11;
          Windows Search through lord-vm's fixed script) or the Linux clipboard helper (7) while the machine runs, put
          back after; off by default */}
      <Row label={tr('machines.cfg.perfProfile')} note={[tr(m.windowsDevices ? 'machines.win.perfProfileNote' : 'machines.cfg.perfProfileNote'), offNote].filter(Boolean).join(' ')}>
        <Off off={running}><Toggle on={cur.perfProfile} onChange={(x) => set({ perfProfile: x })} /></Off>
      </Row>
      {/* automation (6.15, machine.json automation): `machines exec`, `machines cp` and the MCP server may run programs in
          the guest as its signed-in person, through qemu-guest-agent; off by default, asked before it goes on, never for
          the anonymity profile (that section is locked) */}
      <Row label={tr('machines.cfg.automation')} note={[tr('machines.cfg.automationNote'), offNote].filter(Boolean).join(' ')}>
        <Off off={running || !cur.agent}><Toggle on={!!cur.automation} onChange={(x) => (x ? setAskAuto(true) : set({ automation: false }))} /></Off>
      </Row>
      {askAuto ? <ConfirmDialog handsDeny="never" title={tr('machines.cfg.automationAsk')} detail={tr('machines.cfg.automationAskDetail', { name: m.name })} okLabel={tr('machines.cfg.automationAllow')}
        cancelLabel={tr('machines.cancel')} onOk={() => { setAskAuto(false); set({ automation: true }); }} onCancel={() => setAskAuto(false)} /> : null}
      {/* the LordOS tools brought up to date by themselves (model.js toolsAutoStep): app.json, at once, also while it runs */}
      <Row label={tr('machines.cfg.toolsAuto')} last note={tr('machines.cfg.toolsAutoNote')}>
        <Toggle on={toolsAutoOn(meta, defaultsOf(settings.get().machinesDefaults))} onChange={(x) => { writeMeta(dir, { toolsAuto: x }); setMeta(readMeta(dir)); }} />
      </Row>
    </Group>
  </>;
  else if (sec === 'boot') pane = <>
    <Group>
      <Row label={tr('machines.cfg.firmware')} value={m.firmware === 'uefi' ? 'UEFI' : 'BIOS'} />
      {/* TPM 2.0 (swtpm) and Secure Boot: machine.json's tpm and secure_boot, set when the machine is made */}
      <Row label={tr('machines.cfg.tpm')} value={tr(m.tpm ? 'machines.cfg.on' : 'machines.cfg.off')} note={tr('machines.cfg.setAtCreate')} />
      {m.firmware === 'uefi' ? <Row label={tr('machines.cfg.secureBoot')} value={tr(m.secureBoot ? 'machines.cfg.on' : 'machines.cfg.off')} note={tr('machines.cfg.setAtCreate')} /> : null}
    </Group>
    {/* where it starts from (machine.json's boot_order): automatic, or the devices in the order the firmware tries them */}
    <Group>
      <Row label={tr('machines.cfg.bootOrder')} last={cur.bootOrder === 'auto'}
        value={cur.bootOrder === 'auto' ? (m.iso ? tr('machines.cfg.bootDiskThenCd') : tr('machines.cfg.bootDisk')) : null}
        note={(cur.bootOrder === 'auto' ? tr('machines.cfg.bootNote') : tr('machines.cfg.bootCustomNote')) + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Segmented small value={cur.bootOrder === 'auto' ? 'auto' : 'custom'}
          onChange={(x) => set({ bootOrder: x === 'auto' ? 'auto' : bootList(m.bootOrder !== 'auto' && m.bootOrder ? m.bootOrder : 'auto').join(',') })}
          options={[['auto', tr('machines.cfg.bootAuto')], ['custom', tr('machines.cfg.bootCustom')]]} /></Off>
      </Row>
      {cur.bootOrder === 'auto' ? null : bootList(cur.bootOrder).map((d, i, a) => (
        <Row key={d} label={`${i + 1}. ${tr(`machines.cfg.bootDev.${d}`)}`} last={i === a.length - 1}
          note={d === 'network' && m.network === 'isolated' ? tr('machines.cfg.bootNetNone') : null}>
          <Off off={running}><View style={{ flexDirection: 'row', gap: 8 }}>
            <Btn label={tr('machines.cfg.bootUp')} disabled={running || i === 0} onClick={() => set({ bootOrder: bootMove(a, i, -1).join(',') })} style={{ height: 28 }} />
            <Btn label={tr('machines.cfg.bootDown')} disabled={running || i === a.length - 1} onClick={() => set({ bootOrder: bootMove(a, i, 1).join(',') })} style={{ height: 28 }} />
          </View></Off>
        </Row>
      ))}
    </Group>
    <Group>
      <Row label={tr('machines.cfg.bootMenu')} last note={tr('machines.cfg.bootMenuNote') + (offNote ? ` ${offNote}` : '')}>
        <Off off={running}><Toggle on={cur.bootMenu} onChange={(x) => set({ bootMenu: x })} /></Off>
      </Row>
    </Group>
    {/* Start Linux directly (6.1, machine.json kernel_boot, schema 23): the kernel, initrd and command line kept in the
        machine's disks/boot (lord-vm copies the chosen files in) instead of the boot loader on its disk; refused with
        Secure Boot, the virtio-win devices, encryption and for a group's member (model.js kbootBlocked) */}
    {(() => {
      const why = kbootBlocked(m);
      const ready = !!m.kernelFile && !!String(cur.cmdline || '').trim();
      return <Group title={tr('machines.cfg.kboot.title')}>
        <Row label={tr('machines.cfg.kboot.on')} note={[tr(why ? `machines.cfg.kboot.no.${why}` : 'machines.cfg.kboot.note'), offNote].filter(Boolean).join(' ')}>
          <Off off={running || !!why || (!ready && !cur.kernelBoot)}><Toggle on={cur.kernelBoot} onChange={(x) => set({ kernelBoot: x })} /></Off>
        </Row>
        {why ? null : <>
          <Row label={tr('machines.cfg.kboot.kernel')} value={tr(m.kernelFile ? 'machines.cfg.kboot.kept' : 'machines.cfg.kboot.none')}>
            <View style={{ flexDirection: 'row' }}><Btn label={tr('machines.cfg.kboot.choose')} disabled={!!job} onClick={() => setPickKernel('kernel')} style={{ height: 28 }} /></View>
          </Row>
          <Row label={tr('machines.cfg.kboot.initrd')} value={tr(m.initrdFile ? 'machines.cfg.kboot.kept' : 'machines.cfg.kboot.none')}>
            <View style={{ flexDirection: 'row', gap: 8 }}>
              <Btn label={tr('machines.cfg.kboot.choose')} disabled={!!job} onClick={() => setPickKernel('initrd')} style={{ height: 28 }} />
              {m.initrdFile ? <Btn label={tr('machines.cfg.kboot.remove')} disabled={!!job} onClick={() => save({ initrd: 'none' })} style={{ height: 28 }} /> : null}
            </View>
          </Row>
          <Row label={tr('machines.cfg.kboot.cmdline')} last note={tr('machines.cfg.kboot.how', { name: m.name })}>
            <View style={{ flex: 1, minWidth: 200 }}><TextInput value={cur.cmdline} placeholder="root=/dev/vda1 ro quiet" onChange={(x) => set({ cmdline: x.slice(0, 1023) })} /></View>
          </Row>
        </>}
      </Group>;
    })()}
  </>;
  else if (sec === 'security') pane = <><GuestCanSee rows={guestChannels(cur, m, { running, agentState: m.agentState })} running={running} cur={cur}
    onSet={(id, on) => (id === 'automation' && on ? setAskAuto(true) : set(channelSet(id, on, cur, m)))} onShow={setSec} />
  {askAuto ? <ConfirmDialog handsDeny="never" title={tr('machines.cfg.automationAsk')} detail={tr('machines.cfg.automationAskDetail', { name: m.name })} okLabel={tr('machines.cfg.automationAllow')}
    cancelLabel={tr('machines.cancel')} onOk={() => { setAskAuto(false); set({ automation: true }); }} onCancel={() => setAskAuto(false)} /> : null}
  <Group>
    {/* encrypted machines (8): whole (disks, UEFI variables, TPM, snapshots' memory), the key in Passwords; host swap */}
    <Row label={tr('machines.cfg.sec.encryption')} value={tr(m.encrypted ? 'machines.cfg.sec.encYes' : 'machines.cfg.sec.encNo')}
      note={tr(`machines.cfg.secNote.enc.${encryptionNote(m)}`, { name: m.name })} />
    <Row label={tr('machines.cfg.sec.swap')} note={tr('machines.cfg.secNote.swap')} last />
  </Group><Group>
    {['sandbox', 'files', 'network', 'limits', 'display', 'secrets'].map((k, i, a) => {
      // the network's line follows the mode: passt listening on the forwarded ports, or the bridged card's device
      // the sandbox's line says what this kernel can't give ("Weaker isolation on this kernel", 3.3)
      const note = k === 'sandbox' ? (isolationGaps(host, null).includes('landlock') ? 'sandboxWeak' : k)
        : k !== 'network' ? k : m.network === 'bridged' ? 'networkBridged' : usesPorts(m.network) && m.ports?.length ? 'networkPorts' : k;
      // a guest on passt is decided by LordOS's firewall as its own app, with the Machines rules too
      const fw = k === 'network' && m.network !== 'bridged' && m.network !== 'isolated' ? ` ${tr('machines.cfg.secNote.firewall')}` : '';
      return <Row key={k} label={tr(`machines.cfg.sec.${k}`)} last={i === a.length - 1} note={tr(`machines.cfg.secNote.${note}`, { limit: gb(memLimit(m)) }) + fw} />;
    })}
  </Group></>;

  const savable = ['general', 'cpu', 'display', 'network', 'disks', 'sharing', 'agent', 'boot', 'security'].includes(sec);
  const list = (
    <View style={{ width: 250, ...(side.narrow ? { flex: 1 } : null), paddingHorizontal: 10, paddingVertical: 12, gap: 2,
      backgroundColor: p.dark ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.025)', borderEndWidth: 1, borderColor: p.line }}>
      <Text style={{ marginHorizontal: 10, marginBottom: 6, fontSize: 12, fontWeight: 700, color: p.dim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{m.name}</Text>
      {/* the sidebar's search (5.5): sections whose title or summary has every word */}
      <TextInput value={find} onChange={setFind} placeholder={tr('machines.cfg.search')} onCancel={() => setFind('')} style={{ marginHorizontal: 4, marginBottom: 6 }} />
      <ScrollView style={{ flex: 1 }} contentStyle={{ gap: 2 }}>
        {sectionsMatching(SECS, find, (k) => `${secTitle(k)} ${summary[k] || ''}`).map((k) => <SideRow key={k} icon={ICONS[k]} title={secTitle(k)} detail={summary[k]} selected={sec === k}
          dot={changed.has(k) ? tr('machines.cfg.unsaved') : ''} onClick={() => { setSec(k); if (side.narrow) side.close(); }} />)}
      </ScrollView>
    </View>
  );
  // Done keeps every change made in any section: the draft holds only fields lord-vm --set writes, whichever pane is
  // showing when Done is pressed (it used to close without saving unless the pane itself was a saving one)
  const done = () => {
    if (!dirty) { onClose(); return; }
    if (netBad) return;
    if (running && !onlyName) { setMsg({ ok: false, text: tr('machines.cfg.runningBanner') }); return; }
    if (!rn.ok) { setMsg({ ok: false, text: tr(rn.note.key, rn.note.vars) }); return; }
    setClosing(true);
    if (save() === 'done') { setClosing(false); onClose(); }
  };
  return (
    <View style={{ flex: 1, flexDirection: 'row', backgroundColor: onClose ? 'transparent' : p.bg }}>
      {side.narrow ? null : list}
      <View style={{ flex: 1, minWidth: 0, padding: side.narrow ? 16 : 22, gap: 16 }}>
        {side.narrow ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <SidebarToggle shown={side.shown} onClick={side.toggle} />
            <View style={{ flex: 1, minWidth: 0 }}><PaneHeader icon={ICONS[sec]} title={tr(sec === 'group' ? 'machines.group.cfg.title' : `machines.cfg.sec.title.${sec}`)} detail={summary[sec]} /></View>
          </View>
        ) : <PaneHeader icon={ICONS[sec]} title={tr(sec === 'group' ? 'machines.group.cfg.title' : `machines.cfg.sec.title.${sec}`)} detail={summary[sec]} />}
        {running ? <View style={{ padding: 10, borderRadius: 10, backgroundColor: p.warnBg }}><Text style={{ fontSize: 13, color: p.text, textAlign: 'start' }}>{tr('machines.cfg.runningBanner')}</Text></View> : null}
        <ScrollView resetKey={sec} style={{ flex: 1 }} contentStyle={{ gap: 14 }}>{pane}</ScrollView>
        {msg ? <Text style={{ fontSize: 13, color: msg.ok ? p.dim : '#ff453a', textAlign: 'start' }}>{msg.text}</Text> : null}
        {onClose ? (
          <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 10 }}>
            <Pill label={tr('machines.cancel')} disabled={!!job} onClick={() => { setDraft({}); setMsg(null); onClose(); }} />
            <Pill primary label={tr('machines.cfg.done')} disabled={!!job || (dirty && (netBad || !rn.ok))} onClick={done} />
          </View>
        ) : savable || dirty ? (
          <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 10 }}>
            <Pill label={tr('machines.cancel')} disabled={!dirty || !!job} onClick={() => { setDraft({}); setMsg(null); }} />
            <Pill primary label={tr('machines.cfg.save')} disabled={!dirty || (running && !onlyName) || !!job || netBad || !rn.ok} onClick={() => save()} />
          </View>
        ) : null}
      </View>
      {pickShare ? <FilePicker mode="folder" title={tr('machines.cfg.shareAdd')} onClose={() => setPickShare(false)}
        onPick={(x) => {
          setPickShare(false);
          const path = Array.isArray(x) ? x[0] : x;
          if (!path || cur.shares.some((y) => y.path === path)) return;
          set({ shares: [...cur.shares, { tag: shareTag(path.split('/').pop(), [...cur.shares.map((y) => y.tag), 'LordOS']), path, writable: false }] });
        }} /> : null}
      {exporting ? <ExportSheet m={m} running={running} onClose={() => setExporting(false)} /> : null}
      {pickKernel ? <FilePicker title={tr(`machines.cfg.kboot.${pickKernel}`)} onClose={() => setPickKernel('')}
        onPick={(x) => { const f = Array.isArray(x) ? x[0] : x; const k = pickKernel; setPickKernel(''); if (f) save({ [k]: f }); }} /> : null}
      {picking ? <FilePicker title={tr('machines.new.pickIso')} filter={/\.iso$/i} onClose={() => setPicking(false)}
        onPick={(x) => { setPicking(false); save({ iso: Array.isArray(x) ? x[0] : x }); }} /> : null}
      {side.narrow && side.shown ? <SidebarOverlay width={260} onClose={side.close}>{list}</SidebarOverlay> : null}
    </View>
  );
}
