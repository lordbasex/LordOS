// Monitor: CPU, memory, network, disk and process usage of this computer, and the network
// connections of each app on a map (see docs/MONITOR.md). It follows TangoOS's Monitor: tabs,
// dark cards with a big number and a live chart, a row of small stats and a footer with the
// sampling rate. lord-server (lord.monitor) reads the metrics only while this window is open,
// four times per second.
import {
  View, Text, Image, ScrollView, Segmented, Toolbar, typeScale, useTheme, useLocale, useStore, useSettings, useAppWindow,
  useMonitor, monitor, monitorSamples, monitorProcesses, formatBytes, formatNumber, LordOSLogo, iconFromFile, getApp, appName,
  Dropdown, useNarrow, useBattery, useDevices, useWindowWidth, useWindowHeight, SkinRegion, useSkinned, commandBar, pickCommand,
} from '@lordos/sdk';
import { registerDockActions } from '@lordos/sdk';
import * as sdk from '@lordos/sdk';
import { useEffect, useMemo, useState } from 'react';
import { Chart } from './Chart.jsx';
import { useOutOfSight, SightScroll } from './sight.js';
import { memTop } from './memtop.js';
import { Glyph, MonitorIcon } from './icons.jsx';
import { NetworkTab } from './Network.jsx';
import { RemoteGlyph } from './RemoteDesktop.jsx';
import { MonitorPrivacy } from './Privacy.jsx';
import { BlocklistsPrivacy } from './Blocklists.jsx';
import { FirewallPrivacy } from './Firewall.jsx';
import { FirewallRulesPrivacy } from './FwRules.jsx';
import { CoolingTab } from './Cooling.jsx';
import { DevicesTab, BatteryTab } from './Devices.jsx';
import { ProcessesTab, ProcessLayers, procScroll, noteSight } from './Processes.jsx';
import { DisksTab } from './DisksTab.jsx';
import { VoltageTab } from './Voltage.jsx';
import { OverviewGpu, OverviewAiVms } from './Gpu.jsx';
import { GpuTab } from './GpuView.jsx';

export function Icon({ size }) { return <MonitorIcon size={size} />; }

// Series colors (TangoOS's)
export const C = { mem: '#8b5cf6', system: '#5b4bc4', cache: '#c4b5fd', rx: '#22c55e', tx: '#f97316', read: '#2f7cf6', write: '#ec4899' };

// Settings → Privacy → Monitor (the page belongs to another module: registered if it exists).
if (typeof sdk.registerPrivacySection === 'function') sdk.registerPrivacySection({ id: 'monitor', order: 10, Component: MonitorPrivacy });
// … and "App network": trusted and restricted apps (lord.fw, docs/FIREWALL.md)
if (typeof sdk.registerPrivacySection === 'function') sdk.registerPrivacySection({ id: 'firewall', order: 11, Component: FirewallPrivacy });
// … and the rules of each app: domains, addresses and networks, with the app's default
if (typeof sdk.registerPrivacySection === 'function') sdk.registerPrivacySection({ id: 'fwrules', order: 12, Component: FirewallRulesPrivacy });
// … and (0.8.5) the subscribed blocklists (docs/FIREWALL.md, "Blocklists")
if (typeof sdk.registerPrivacySection === 'function') sdk.registerPrivacySection({ id: 'blocklists', order: 13, Component: BlocklistsPrivacy });

// ---- formats ----
export const fmt = {
  pct: (tr, v) => tr('monitor.pct', { v: formatNumber(Math.round((v || 0) * 100), 0) }),
  mem: (n) => formatBytes(Math.max(0, n || 0)),
  rate: (tr, n) => tr('monitor.rate', { v: formatBytes(Math.max(0, n || 0)) }),
  load: (v) => formatNumber(v || 0, 2),
};

// Dark card with an icon and a title (tm-card)
export function useCardStyle() {
  const t = useTheme();
  const dark = t.mode === 'dark';
  return {
    bg: dark ? '#26272c' : '#f4f4f6',
    style: { borderRadius: 12, backgroundColor: dark ? '#26272c' : '#f4f4f6', border: `1px solid ${t.separator}`, padding: 16, gap: 12, minWidth: 0 },
  };
}

export function Card({ icon, title, right, children, style }) {
  const t = useTheme();
  const card = useCardStyle();
  return (
    <View style={{ ...card.style, ...style }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        {icon ? <Glyph name={icon} color={t.accent} /> : null}
        <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.textDim, whiteSpace: 'nowrap' }}>{title}</Text>
        <View style={{ flex: 1 }} />
        {right}
      </View>
      {children}
    </View>
  );
}

export function Big({ value, small }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'flex-end', gap: 6 }}>
      <Text style={{ fontSize: 24, fontWeight: 600, color: t.text, lineHeight: 1.05 }}>{value}</Text>
      {small ? <Text style={{ fontSize: 13, fontWeight: 500, color: t.textDim, marginBottom: 2 }}>{small}</Text> : null}
    </View>
  );
}

// Pair of values with a color legend (Received / Sent)
export function Pair({ items }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', gap: 20 }}>
      {items.map((i) => (
        <View key={i.label} style={{ gap: 2 }}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 5 }}>
            {i.color && <View style={{ width: 8, height: 8, borderRadius: 2, backgroundColor: i.color }} />}
            <Text style={{ fontSize: 11, color: t.textDim }}>{i.label}</Text>
          </View>
          <Text style={{ fontSize: typeScale.title, fontWeight: 600, color: t.text }}>{i.value}</Text>
        </View>
      ))}
    </View>
  );
}

// Small stat (tm-stat)
export function Stat({ label, value, unit, icon, children }) {
  const t = useTheme();
  const card = useCardStyle();
  const narrow = useNarrow(TABS_AT);
  return (
    <View style={{ ...(narrow ? { flexGrow: 1, flexShrink: 1, flexBasis: 120 } : { flex: 1 }), minWidth: 120, borderRadius: 10, backgroundColor: card.bg, border: `1px solid ${t.separator}`, paddingHorizontal: 12, paddingVertical: 10, gap: 4 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 5 }}>
        {icon ? <Glyph name={icon} color={t.textDim} size={11} /> : null}
        <Text style={{ fontSize: 11, color: t.textDim, whiteSpace: 'nowrap' }}>{label}</Text>
      </View>
      <View style={{ flexDirection: 'row', alignItems: 'flex-end', gap: 4 }}>
        <Text style={{ fontSize: typeScale.title, fontWeight: 600, color: t.text, whiteSpace: 'nowrap' }}>{value}</Text>
        {unit ? <Text style={{ fontSize: 11, color: t.textDim, marginBottom: 2 }}>{unit}</Text> : null}
      </View>
      {children}
    </View>
  );
}

// A row of Stats; in a small window it wraps onto more lines instead of running past the edge
export function StatRow({ gap = 10, style, children }) {
  const narrow = useNarrow(TABS_AT);
  return <View style={{ flexDirection: 'row', gap, flexWrap: narrow ? 'wrap' : 'nowrap', ...style }}>{children}</View>;
}

// Series derived from the sample history
// The Dock's quick actions: the network map and Cooling (sdk/dock.js).
registerDockActions('monitor', () => [
  { id: 'network', label: 'monitor.network', args: { tab: 'network' } },
  { id: 'cooling', label: 'monitor.tab.cooling', args: { tab: 'cooling' } },
  { id: 'disks', label: 'monitor.disks', args: { tab: 'disks' } },
  { id: 'gpu', label: 'monitor.gpu.title', args: { tab: 'gpu' } },
]);

function useSeries(samples) {
  return useMemo(() => {
    const pick = (f) => samples.map(f);
    const ncores = samples.length ? samples[samples.length - 1].cores.length : 0;
    return {
      times: pick((m) => m.t),
      cpu: pick((m) => m.cpu),
      mem: pick((m) => m.mem.used),
      cache: pick((m) => m.mem.used + m.mem.cache),
      rx: pick((m) => m.net.rx),
      tx: pick((m) => m.net.tx),
      read: pick((m) => m.disk.read),
      write: pick((m) => m.disk.write),
      cores: Array.from({ length: ncores }, (_, i) => samples.map((m) => m.cores[i] || 0)),
    };
  }, [samples]);
}

// ---- Overview ----

function TempStat({ last }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const temp = last.temp;
  const tone = temp > 80 ? '#ff453a' : temp > 68 ? '#ff9f0a' : '#30d158';
  return (
    <Stat icon="temp" label={tr('monitor.cpuTemp')} value={temp != null ? formatNumber(Math.round(temp), 0) : '—'} unit={temp != null ? '°C' : null}>
      {temp != null && (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 5, marginTop: 4 }}>
          <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: tone }} />
          <Text style={{ fontSize: 11, color: t.textDim }}>{tr(temp > 80 ? 'monitor.tempHigh' : temp > 68 ? 'monitor.tempRaised' : 'monitor.tempNormal')}</Text>
        </View>
      )}
    </Stat>
  );
}

function Overview({ s, last, onTab }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const info = monitor.info();
  const card = useCardStyle();
  // a narrow window (a Workspaces tile): the paired cards go one under the other
  const pairRow = { flexDirection: useNarrow(640) ? 'column' : 'row', gap: 12 };
  return (
    <>
      <View style={pairRow}>
        <Card icon="cpu" title={tr('monitor.cpu')} style={{ flex: 1 }}
          right={<Text style={{ fontSize: 11, color: t.textDim, whiteSpace: 'nowrap' }}>{info ? tr('monitor.cpuModel', { model: info.cpuModel || tr('monitor.cpu'), count: info.cores }) : ''}</Text>}>
          <Big value={fmt.pct(tr, last.cpu)} />
          <Chart series={[{ label: tr('monitor.cpu'), values: s.cpu, color: t.accent }]} max={1} format={(v) => fmt.pct(tr, v)} times={s.times} height={86} bg={card.bg} />
        </Card>
        <Card icon="memory" title={tr('monitor.memory')} style={{ flex: 1 }}>
          <Big value={fmt.mem(last.mem.used)} small={tr('monitor.ofTotal', { total: fmt.mem(last.mem.total) })} />
          <Chart series={[{ label: tr('monitor.used'), values: s.mem, color: C.mem }]} max={last.mem.total} format={fmt.mem} times={s.times} height={86} bg={card.bg} />
        </Card>
      </View>
      <View style={pairRow}>
        <Card icon="network" title={tr('monitor.network')} style={{ flex: 1 }}>
          <Pair items={[{ label: tr('monitor.received'), value: fmt.rate(tr, last.net.rx), color: C.rx }, { label: tr('monitor.sent'), value: fmt.rate(tr, last.net.tx), color: C.tx }]} />
          <Chart series={[{ label: tr('monitor.received'), values: s.rx, color: C.rx }, { label: tr('monitor.sent'), values: s.tx, color: C.tx }]}
            format={(v) => fmt.rate(tr, v)} times={s.times} height={86} bg={card.bg} />
        </Card>
        <Card icon="disk" title={tr('monitor.disk')} style={{ flex: 1 }}>
          <Pair items={[{ label: tr('monitor.read'), value: fmt.rate(tr, last.disk.read), color: C.read }, { label: tr('monitor.write'), value: fmt.rate(tr, last.disk.write), color: C.write }]} />
          <Chart series={[{ label: tr('monitor.read'), values: s.read, color: C.read }, { label: tr('monitor.write'), values: s.write, color: C.write }]}
            format={(v) => fmt.rate(tr, v)} times={s.times} height={86} bg={card.bg} />
        </Card>
      </View>
      {/* (0.8.8.6) the GPU, LordOS's AI and the virtual machines: read once per second while the Overview is on screen */}
      <View style={pairRow}>
        <OverviewGpu onOpen={() => onTab?.('gpu')} style={{ flex: 2 }} />
        <OverviewAiVms style={{ flex: 1, flexDirection: 'column' }} />
      </View>
      <StatRow>
        <TempStat last={last} />
        <Stat icon="fan" label={tr('monitor.fan')} value={last.fan != null ? formatNumber(last.fan, 0) : '—'} unit={last.fan != null ? tr('monitor.rpm') : null} />
        <Stat label={tr('monitor.load1')} value={fmt.load(last.load[0])} />
        <Stat label={tr('monitor.load515')} value={`${fmt.load(last.load[1])} · ${fmt.load(last.load[2])}`} />
        <Stat label={tr('monitor.cached')} value={fmt.mem(last.mem.cache)} />
      </StatRow>
    </>
  );
}

// ---- CPU ----

function CpuTab({ s, last }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const info = monitor.info();
  const card = useCardStyle();
  const cols = useNarrow(640) ? 2 : 4;      // a small window: two cores a row
  const rows = [];
  for (let i = 0; i < s.cores.length; i += cols) rows.push(s.cores.slice(i, i + cols).map((v, k) => [i + k, v]));
  return (
    <>
      <Card icon="cpu" title={tr('monitor.totalUse')} right={<Text style={{ fontSize: 20, fontWeight: 600, color: t.text }}>{fmt.pct(tr, last.cpu)}</Text>}>
        <Chart series={[{ label: tr('monitor.cpu'), values: s.cpu, color: t.accent }]} max={1} format={(v) => fmt.pct(tr, v)} times={s.times} height={160} bg={card.bg} />
      </Card>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text }}>{tr('monitor.perCore')}</Text>
        <Text style={{ fontSize: 12, color: t.textDim }}>{info?.cpuModel || ''}</Text>
      </View>
      {rows.map((row, r) => (
        <View key={r} style={{ flexDirection: 'row', gap: 10 }}>
          {row.map(([i, vals]) => (
            <View key={i} style={{ flex: 1, minWidth: 0, borderRadius: 10, backgroundColor: card.bg, border: `1px solid ${t.separator}`, paddingHorizontal: 12, paddingTop: 10, paddingBottom: 8, gap: 6 }}>
              <View style={{ flexDirection: 'row' }}>
                <Text style={{ flex: 1, fontSize: 11, color: t.textDim }}>{tr('monitor.core', { n: i })}</Text>
                <Text style={{ fontSize: 11, fontWeight: 600, color: t.text }}>{fmt.pct(tr, last.cores[i])}</Text>
              </View>
              <Chart series={[{ label: tr('monitor.core', { n: i }), values: vals, color: t.accent }]} max={1} format={(v) => fmt.pct(tr, v)} times={s.times} height={54} compact bg={card.bg} />
            </View>
          ))}
          {row.length < cols && Array.from({ length: cols - row.length }, (_, k) => <View key={`e${k}`} style={{ flex: 1 }} />)}
        </View>
      ))}
      <StatRow>
        <Stat label={tr('monitor.load1m')} value={fmt.load(last.load[0])} />
        <Stat label={tr('monitor.load5m')} value={fmt.load(last.load[1])} />
        <Stat label={tr('monitor.load15m')} value={fmt.load(last.load[2])} />
        <Stat label={tr('monitor.temperature')} value={last.temp != null ? formatNumber(Math.round(last.temp), 0) : '—'} unit={last.temp != null ? '°C' : null} />
        <Stat label={tr('monitor.tasks')} value={formatNumber(last.tasks.total, 0)} unit={tr('monitor.running', { n: last.tasks.running })} />
      </StatRow>
    </>
  );
}

// ---- Memory ----

function MemTab({ s, last }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const card = useCardStyle();
  const m = last.mem;
  const free = Math.max(0, m.total - m.used - m.cache);
  // in use, split into what apps hold and what the system keeps (a sample without the split: all in use)
  const split = m.apps != null && m.system != null;
  const parts = [
    ...(split
      ? [{ key: 'apps', label: tr('monitor.memApps'), v: m.apps, color: C.mem }, { key: 'system', label: tr('monitor.memSystem'), v: m.system, color: C.system }]
      : [{ key: 'used', label: tr('monitor.memUsed'), v: m.used, color: C.mem }]),
    { key: 'cache', label: tr('monitor.memCache'), v: m.cache, color: C.cache },
    { key: 'free', label: tr('monitor.memFree'), v: free, color: null },
  ];
  return (
    <>
      <Card icon="memory" title={tr('monitor.memUse')} right={<Text style={{ fontSize: 12, color: t.textDim }}>{tr('monitor.inTotal', { total: fmt.mem(m.total) })}</Text>}>
        <View style={{ flexDirection: 'row', height: 22, borderRadius: 6, overflow: 'hidden', backgroundColor: t.control }}>
          {parts.filter((p) => p.color).map((p) => <View key={p.key} style={{ width: `${(p.v / Math.max(1, m.total)) * 100}%`, height: 22, backgroundColor: p.color }} />)}
        </View>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 18 }}>
          {parts.map((p) => (
            <View key={p.key} style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
              <View style={{ width: 8, height: 8, borderRadius: 2, backgroundColor: p.color || t.control }} />
              <Text style={{ fontSize: 12, color: t.textDim }}>{p.label}</Text>
              <Text style={{ fontSize: 12, fontWeight: 600, color: t.text }}>{fmt.mem(p.v)}</Text>
            </View>
          ))}
          {m.swapTotal > 0 && (
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
              <Text style={{ fontSize: 12, color: t.textDim }}>{tr('monitor.swap')}</Text>
              <Text style={{ fontSize: 12, fontWeight: 600, color: t.text }}>{tr('monitor.swapValue', { used: fmt.mem(m.swapUsed), total: fmt.mem(m.swapTotal) })}</Text>
            </View>
          )}
        </View>
      </Card>
      {split && <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.5, maxWidth: 620 }}>{tr('monitor.memSplitHint')}</Text>}
      <MemTop />
      <Card icon="activity" title={tr('monitor.last60')}>
        <Chart series={[{ label: tr('monitor.usedCache'), values: s.cache, color: C.cache }, { label: tr('monitor.used'), values: s.mem, color: C.mem }]}
          max={m.total} format={fmt.mem} times={s.times} height={170} bg={card.bg} />
      </Card>
      <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.5, maxWidth: 620 }}>{tr('monitor.cacheHint')}</Text>
    </>
  );
}

// The apps using the most memory: their processes added up (memtop.js), from the process list the
// Memory tab asks for once per second.
function MemTop() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const procs = useStore(monitorProcesses);
  const top = useMemo(() => memTop(procs?.list, 8), [procs]);
  if (!top.length) return null;
  const label = (p) => (p.app === 'lordos' ? tr('monitor.lordos') : isolatedAppOf(p) ? appName(isolatedAppOf(p)) : componentName(tr, p.app) || p.appName || p.name);
  return (
    <Card icon="memory" title={tr('monitor.memTop')}>
      {top.map((g) => (
        <View key={g.key} style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
          <AppGlyph item={g.item} size={18} />
          <View style={{ flex: 1, minWidth: 0, gap: 4 }}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
              <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: t.text, textAlign: 'start', whiteSpace: 'nowrap', textOverflow: 'ellipsis', overflow: 'hidden' }}>{label(g.item)}</Text>
              {g.count > 1 && <Text style={{ fontSize: 12, color: t.textDim, whiteSpace: 'nowrap' }}>{tr('monitor.memTopCount', { count: g.count })}</Text>}
              <Text style={{ fontSize: 12, fontWeight: 600, color: t.text, whiteSpace: 'nowrap' }}>{fmt.mem(g.mem)}</Text>
            </View>
            <View style={{ height: 6, borderRadius: 3, backgroundColor: t.control }}>
              <View style={{ width: `${(g.mem / top[0].mem) * 100}%`, height: 6, borderRadius: 3, backgroundColor: C.mem }} />
            </View>
          </View>
        </View>
      ))}
      <Text style={{ fontSize: 12, color: t.textDim, lineHeight: 1.5 }}>{tr('monitor.memTopHint')}</Text>
    </Card>
  );
}

// ---- Disks ----

// Table column: the flexible one stretches; fixed-width ones don't shrink.
export const colBox = (c) => (c.flex ? { flex: c.flex, minWidth: 0 } : { width: c.width, flexShrink: 0 });

export function Table({ cols, rows, onSort, sort }) {
  const t = useTheme();
  const card = useCardStyle();
  return (
    <View style={{ borderRadius: 10, border: `1px solid ${t.separator}`, overflow: 'hidden', backgroundColor: t.windowBg }}>
      <View style={{ flexDirection: 'row', height: 28, alignItems: 'center', paddingHorizontal: 10, backgroundColor: card.bg }}>
        {cols.map((c) => (
          <View key={c.key} onClick={onSort && c.sort ? () => onSort(c.key) : undefined} style={{ ...colBox(c), flexDirection: 'row', justifyContent: c.num ? 'flex-end' : 'flex-start', paddingHorizontal: 6 }}>
            <Text style={{ fontSize: 11, fontWeight: 600, color: sort?.key === c.key ? t.text : t.textDim, whiteSpace: 'nowrap' }}>{c.label}{sort?.key === c.key ? (sort.dir > 0 ? ' ▲' : ' ▼') : ''}</Text>
          </View>
        ))}
      </View>
      {rows}
    </View>
  );
}

export function Cell({ col, children, color, bold }) {
  const t = useTheme();
  return (
    <View style={{ ...colBox(col), flexDirection: 'row', alignItems: 'center', gap: 6, justifyContent: col.num ? 'flex-end' : 'flex-start', paddingHorizontal: 6, overflow: 'hidden' }}>
      {typeof children === 'string' || typeof children === 'number'
        ? <Text style={{ fontSize: 12, color: color || t.text, fontWeight: bold ? 600 : 400, whiteSpace: 'nowrap', textAlign: col.num ? 'end' : 'start' }}>{children}</Text>
        : children}
    </View>
  );
}

// ---- Processes ----

// An isolated LordOS app (its own process and scope, "lpk:<id>"): a package or a built-in app such
// as Mail or Passwords; the process is shown with the app's name and icon.
export const isolatedAppOf = (item) => (typeof item?.app === 'string' && item.app.startsWith('lpk:') ? getApp(item.app.slice(4)) : null);
// (0.8.9.6) one of LordOS's components (lordos:terminal, lordos:mail…: the process runs in its lordos-net-<name>.scope)
export const componentName = (tr, app) => {
  const vm = sdk.netModel?.vmIdOf?.(app);
  if (vm) return sdk.netModel.componentLabel(tr, app, monitor.machineNames([vm]));
  const c = sdk.netModel?.COMPONENTS?.[app];
  return c ? tr(c.label) : null;
};

// (0.8.5) LordOS's own components: the built-in app's icon (Mail, Store, Terminal) or a glyph
function ComponentGlyph({ comp, size }) {
  const t = useTheme();
  const a = comp.icon ? getApp(comp.icon) : null;
  if (a?.Icon) return <a.Icon size={size} />;
  return (
    <View style={{ width: size, height: size, borderRadius: size * 0.24, backgroundColor: comp.system ? '#8e8e93' : t.accent, alignItems: 'center', justifyContent: 'center' }}>
      <Glyph name={comp.glyph || 'network'} color="#fff" size={Math.round(size * 0.62)} />
    </View>
  );
}

const letterIcons = new Map();
export function AppGlyph({ item, size = 16 }) {
  if (item.app === 'lordos') return <LordOSLogo size={size} />;
  const comp = sdk.netModel?.componentOf?.(item.app);
  if (comp) return <ComponentGlyph comp={comp} size={size} />;
  if (item.app === 'remote-desktop') return <RemoteGlyph size={size} />;
  const iso = isolatedAppOf(item);
  if (iso?.Icon) return <iso.Icon size={size} />;
  if (item.appIcon) return <Image src={item.appIcon} style={{ width: size, height: size, objectFit: 'contain' }} />;
  // one component per name: a new one on every redraw would draw the letter again (a list of hundreds of processes)
  const name = item.appName || item.name || '?';
  let Ico = letterIcons.get(name);
  if (!Ico) { if (letterIcons.size > 2000) letterIcons.clear(); letterIcons.set(name, (Ico = iconFromFile(null, name))); }
  return <Ico size={size} />;
}

// ---- window ----

let lastTab = 'overview';
// a small window (a Workspaces tile): below TABS_AT the tabs become a pop-up menu and the pages lose some margin
const TABS_AT = 900;
// the GPU tab fits without scrolling from this window size up (GpuView.jsx)
const GPU_FIT_W = 1100, GPU_FIT_H = 600;

// Each tab subscribes to what it shows, at the rate it needs: the chart tabs on every sample (4 per
// second in front, 1 in the background); Processes and Network, once per second. The window itself
// doesn't redraw on every sample.
function Charts({ tab, rate, onTab }) {
  const narrow = useNarrow(TABS_AT);
  const samples = useMonitor({ everyMs: rate, paused: useOutOfSight() });
  const s = useSeries(samples);
  const last = samples[samples.length - 1];
  if (!last) return null;
  return (
    <SightScroll resetKey={tab} style={{ flex: 1 }}>
      <View style={{ paddingHorizontal: narrow ? 12 : 20, paddingTop: narrow ? 12 : 20, paddingBottom: 24, gap: 16 }}>
        {tab === 'overview' && <Overview s={s} last={last} onTab={onTab} />}
        {tab === 'cpu' && <CpuTab s={s} last={last} />}
        {tab === 'memory' && <MemTab s={s} last={last} />}
        {tab === 'disks' && <DisksTab s={s} last={last} />}
      </View>
    </SightScroll>
  );
}

function Network({ prefs }) {
  const samples = useMonitor({ everyMs: 1000, paused: useOutOfSight() });
  const last = samples[samples.length - 1];
  return last ? <NetworkTab last={last} prefs={prefs} /> : null;
}

function Footer() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const card = useCardStyle();
  const samples = useMonitor({ everyMs: 1000, paused: useOutOfSight() });
  const last = samples[samples.length - 1];
  return (
    <View style={{ height: 28, flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 20, backgroundColor: card.bg }}>
      <Glyph name="activity" color={t.textDim} size={11} />
      <Text style={{ fontSize: 11, color: t.textDim, whiteSpace: 'nowrap' }}>{tr('monitor.footer')}</Text>
      <View style={{ flex: 1 }} />
      {last && <Text style={{ fontSize: 11, color: t.textDim, whiteSpace: 'nowrap' }}>{tr('monitor.loadFooter', { load: last.load.map(fmt.load).join(' · ') })}</Text>}
    </View>
  );
}

export default function Monitor() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { args, focused } = useAppWindow() || {};
  const [settings] = useSettings();
  const prefs = settings.monitor || {};
  const narrow = useNarrow(TABS_AT);
  const winW = useWindowWidth(), winH = useWindowHeight();
  const gpuFit = winW >= GPU_FIT_W && winH >= GPU_FIT_H;
  const [tab, setTabState] = useState(lastTab);
  const setTab = (v) => { lastTab = v; setTabState(v); };
  useEffect(() => { if (args?.tab) setTab(args.tab); }, [args?.tab, args?.nonce]);
  const showConns = tab === 'network' && prefs.connections !== false;
  // which lists lord-server builds (without redrawing this window on every sample). (0.8.10) Not the process list
  // while the window is out of sight: grouping it for the rolling statistics (Processes.jsx) ran every second even
  // with the Monitor minimized, as the charts did.
  const hidden = useOutOfSight();
  useMonitor({ procs: !hidden && (tab === 'processes' || tab === 'memory'), conns: showConns, geo: showConns && prefs.geo !== false, everyMs: 0 });
  const ready = useStore(monitorSamples, (l) => l.length > 0);
  // Voltage only exists where the machine reports something (not in a virtual machine, for one)
  const hasVolt = useStore(monitorSamples, (l) => !!l[l.length - 1]?.volt);
  // Battery only on a computer with one; Devices when something connected has a battery (docs/DEVICES.md)
  const hasBattery = !!useBattery()?.hasBattery;
  const hasDevices = useDevices().length > 0;
  const view = (tab === 'voltage' && !hasVolt) || (tab === 'battery' && !hasBattery) || (tab === 'devices' && !hasDevices) ? 'overview' : tab;
  const tabs = [
    ['overview', tr('monitor.tab.overview')], ['cpu', tr('monitor.cpu')], ['memory', tr('monitor.memory')], ['gpu', tr('monitor.gpu.title')],
    ['network', tr('monitor.network')], ['disks', tr('monitor.disks')], ['processes', tr('monitor.processes')], ['cooling', tr('monitor.tab.cooling')],
    ...(hasVolt ? [['voltage', tr('monitor.tab.voltage')]] : []),
    ...(hasBattery ? [['battery', tr('monitor.tab.battery')]] : []),
    ...(hasDevices ? [['devices', tr('monitor.tab.devices')]] : []),
  ];
  // (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → the shared shapes"): the tabs as a command bar; every tab's
  // content, and every action on a process, stay Monitor's
  const skinned = useSkinned('monitor');
  const bar = skinned ? commandBar({ title: tr('monitor.title'), commands: tabs.map(([id, label]) => ({ id, label, active: id === view, group: 'tabs' })) }) : null;
  const vm = bar ? { app: 'monitor', ...bar, actions: { command: (id) => { const c = pickCommand(bar, id); if (c) setTab(c); } } } : null;
  if (!monitor.available()) {
    return <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center' }}><Text style={{ fontSize: 13, color: t.textDim }}>{tr('monitor.unavailable')}</Text></View>;
  }
  return (
    <View style={{ flex: 1 }}>
      <SkinRegion app="monitor" region="toolbar" model={vm}>
      {narrow ? (
        <Toolbar style={{ paddingHorizontal: 12 }}>
          <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{tr('monitor.title')}</Text>
          <Dropdown value={view} onChange={setTab} options={tabs} width={180} />
        </Toolbar>
      ) : (
        <Toolbar style={{ paddingHorizontal: 20 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, width: 110, whiteSpace: 'nowrap' }}>{tr('monitor.title')}</Text>
          <View style={{ flex: 1, alignItems: 'center' }}>
            <Segmented value={view} onChange={setTab} options={tabs} />
          </View>
          <View style={{ width: 110 }} />
        </Toolbar>
      )}
      </SkinRegion>
      {!ready ? (
        <View style={{ flex: 1, padding: 20 }}><Text style={{ fontSize: 13, color: t.textDim }}>{tr('monitor.waiting')}</Text></View>
      ) : view === 'network' ? (
        <Network prefs={prefs} />
      ) : view === 'gpu' ? (
        // (0.8.9.6) at about 1100×600 and up the GPU tab fits the window with no scrolling; smaller, it scrolls
        gpuFit ? (
          <View style={{ flex: 1, minHeight: 0, paddingHorizontal: 16, paddingVertical: 12 }}><GpuTab fit /></View>
        ) : (
          <SightScroll resetKey="gpu" style={{ flex: 1 }}>
            <View style={{ paddingHorizontal: narrow ? 12 : 20, paddingTop: narrow ? 12 : 20, paddingBottom: 24, gap: 16 }}><GpuTab /></View>
          </SightScroll>
        )
      ) : view === 'voltage' ? (
        <SightScroll resetKey="voltage" style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: narrow ? 12 : 20, paddingTop: narrow ? 12 : 20, paddingBottom: 24, gap: 16 }}><VoltageTab /></View>
        </SightScroll>
      ) : view === 'battery' || view === 'devices' ? (
        <SightScroll resetKey={view} style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: narrow ? 12 : 20, paddingTop: narrow ? 12 : 20, paddingBottom: 24, gap: 16 }}>{view === 'battery' ? <BatteryTab /> : <DevicesTab />}</View>
        </SightScroll>
      ) : view === 'cooling' ? (
        <SightScroll resetKey="cooling" style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: narrow ? 12 : 20, paddingTop: narrow ? 12 : 20, paddingBottom: 24, gap: 16 }}><CoolingTab /></View>
        </SightScroll>
      ) : view === 'processes' ? (
        <ScrollView resetKey="processes" style={{ flex: 1 }} scrollRef={procScroll} onScroll={noteSight}>
          <View style={{ paddingHorizontal: narrow ? 12 : 20, paddingTop: narrow ? 12 : 20, paddingBottom: 24, gap: 16 }}><ProcessesTab /></View>
        </ScrollView>
      ) : (
        <Charts tab={view} rate={focused === false ? 1000 : 250} onTab={setTab} />
      )}
      <View style={{ height: 1, backgroundColor: t.separator }} />
      <Footer />
      <ProcessLayers active={tab === 'processes'} />
    </View>
  );
}
