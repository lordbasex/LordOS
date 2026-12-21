// Preferences.jsx — the profile editor, configurable shortcuts
// and the profile import from other terminal emulators. Its own window (terminal#prefs), so the terminal stays usable
// beside it: a sidebar with the profiles grouped by tag and a search, and the profile's sections as tabs centred above a
// form with a right-aligned label column that stacks the labels above the controls when the window is narrow.
import {
  View, Text, TextInput, TextArea, Toggle, Segmented, Stepper, Slider, Button, ScrollView, SidebarItem, Hairline, GroupBox, ToolbarButton, ToolbarGroup, SearchField, Overlay,
  useStore, useTheme, fs, spacing, typeScale, FilePicker, revealPath, errorText, formatNumber, DisclosureGlyph, useSidebar, SidebarToggle, SidebarOverlay, t as T,
  ContextMenu, Checkbox,
} from '@lordos/sdk';
import { createContext, useContext, useEffect, useRef, useState } from 'react';
import { PRESETS, DEFAULT_PROFILE, terminalSettings, saveTerminalSettings, schemeOf, allSchemes, newProfileId, profileName, profileGroups } from './profiles.js';
import { reconfigureAll } from './state.js';
import { DEFAULT_BINDINGS, ACTION_IDS, actionLabel, bindings, comboLabel, keyCapture, hint } from './keys.js';
import { importIterm } from './iterm.js';
import { termConfig, chooseLocation, retryTermConfig, parseConfig, serializeConfig } from './config.js';
import { compareNames } from '../../sdk/collate.js';
import { cleanForward } from './forwards.js';
import { TRIGGER_ACTIONS, triggerPreview, previewLine } from './triggers.js';
import { parseTags, tagsText, programExitOf, PROGRAM_EXIT } from './profilefields.js';
import { isExport, readExport, exportDoc, serializeExport, exportName, idsWithTag, cleanProfile, conflictsOf, mergeImport, importGuard, importSummary, profileActs, cleanScheme, activeKey, activeTrigger } from './profilexport.js';
import { commandToForm, applyForm, formErrors, STRICT_VALUES } from './sshform.js';
import { knownKeyAction } from './keydefaults.js';

// Functions (not constants): the texts depend on the language in force when drawing.
const SECTIONS = () => [
  ['general', T('terminal.prefs.sec.general')], ['colors', T('terminal.prefs.sec.colors')], ['text', T('terminal.prefs.sec.text')], ['window', T('terminal.prefs.sec.window')],
  ['terminal', T('terminal.prefs.sec.terminal')], ['keys', T('terminal.prefs.sec.keys')], ['triggers', T('terminal.prefs.sec.triggers')],
  ['ssh', T('terminal.prefs.sec.ssh')], ['file', T('terminal.prefs.sec.file')],
];

const ANSI_NAMES = () => ['black', 'red', 'green', 'yellow', 'blue', 'magenta', 'cyan', 'white'].map((c) => T(`terminal.prefs.ansi.${c}`));

// Width of the form column: under 440 px the labels go above their controls.
const Narrow = createContext(false);
const LABEL_W = 170;

// A form row: the label right-aligned in its column, the control after it and an optional note
// (11 px, dim) under the control.
// What is open over the form (a list, a sheet, the import panel, the file chooser), newest last: Escape in the window
// closes the newest (escapeLayer) and closes the window only when none is open (PrefsWindow in index.jsx).
const layers = [];
function useLayer(open, close) {
  const ref = useRef(close);
  ref.current = close;
  useEffect(() => {
    if (!open) return undefined;
    const me = () => ref.current?.();
    layers.push(me);
    return () => { const i = layers.indexOf(me); if (i >= 0) layers.splice(i, 1); };
  }, [open]);
}
export function escapeLayer() {
  const top = layers[layers.length - 1];
  if (!top) return false;
  top();
  return true;
}

// The tags as one field: what is typed stays as it is while it has commas in progress, and the profile gets the list
function TagsField({ tags, onChange, style }) {
  const [draft, setDraft] = useState(() => tagsText(tags));
  const mine = useRef(tagsText(tags));
  if (tagsText(tags) !== mine.current) { mine.current = tagsText(tags); if (tagsText(parseTags(draft)) !== mine.current) setDraft(mine.current); }
  return <TextInput value={draft} placeholder={T('terminal.prefs.tagsPh')} style={style}
    onChange={(v) => { setDraft(v); const list = parseTags(v); mine.current = tagsText(list); onChange(list); }} />;
}

function Field({ t, label, children, note }) {
  const narrow = useContext(Narrow);
  return (
    <View style={{ flexDirection: narrow ? 'column' : 'row', alignItems: narrow ? 'stretch' : 'flex-start', gap: narrow ? 4 : spacing.m, paddingVertical: 4 }}>
      <Text style={narrow ? { fontSize: typeScale.callout, fontWeight: 500, color: t.text, textAlign: 'start' }
        : { width: LABEL_W, paddingTop: 6, lineHeight: 1.3, fontSize: typeScale.body, color: t.text, textAlign: 'end' }}>{label}</Text>
      <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
        <View style={{ minHeight: 28, flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s }}>{children}</View>
        {note ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{note}</Text> : null}
      </View>
    </View>
  );
}

// A group heading of the form (13/600, sentence case), 20 px above it except at the top.
const Heading = ({ t, children, top = 20 }) => (
  <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, marginTop: top, marginBottom: spacing.s, textAlign: 'start' }}>{children}</Text>
);

// Measures a box after layout (its width), to adapt the form (docs/DESIGN.md, "Media bar").
function useWidth(ref) {
  const [w, setW] = useState(0);
  useEffect(() => {
    const read = () => { try { if (ref.current) { const x = lord.getLayout(ref.current.id)[2]; setW((o) => (Math.abs(o - x) > 1 ? x : o)); } } catch (e) { /* not laid out yet */ } };
    read();
    const id = setInterval(read, 400);
    return () => clearInterval(id);
  }, []);
  return w;
}

const isHex = (v) => /^#[0-9a-fA-F]{6}$/.test(v);

function ColorWell({ t, label, value, onChange }) {
  const [edit, setEdit] = useState(null);
  return (
    <View style={{ width: 150, height: 26, flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
      <View onClick={() => setEdit(value)} style={{ width: 28, height: 18, borderRadius: 5, backgroundColor: value, border: `1px solid ${t.separator}`,
        boxShadow: '0 1px 2px rgba(0,0,0,0.2)' }} />
      {edit != null
        ? <TextInput value={edit} autoFocus onChange={setEdit} style={{ width: 92, height: 22 }}
            onSubmit={(v) => { if (isHex(v)) onChange(v.toLowerCase()); setEdit(null); }} onCancel={() => setEdit(null)} />
        : <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{label}</Text>}
    </View>
  );
}

function SchemeCard({ t, id, scheme, selected, onClick }) {
  return (
    <View onClick={onClick} style={{ padding: 2, borderRadius: 10, border: `2px solid ${selected ? t.accent : 'transparent'}` }}>
      <View style={{ width: 128, height: 62, borderRadius: 7, padding: 8, backgroundColor: scheme.bg, border: `1px solid ${t.separator}`, overflow: 'hidden', direction: 'ltr' }}>
        <Text style={{ fontSize: 11, fontWeight: 600, color: scheme.fg, whiteSpace: 'nowrap', overflow: 'hidden' }}>{scheme.name}</Text>
        <Text style={{ fontSize: 10, color: scheme.ansi[2], marginTop: 2, fontFamily: 'monospace' }}>lord@lordos <Text style={{ color: scheme.ansi[4] }}>~</Text></Text>
        <View style={{ flexDirection: 'row', marginTop: 6, gap: 2 }}>
          {scheme.ansi.slice(0, 8).map((c, i) => <View key={`${id}${i}`} style={{ width: 12, height: 6, borderRadius: 2, backgroundColor: c }} />)}
        </View>
      </View>
    </View>
  );
}

// Drop-down list: it floats over the form (an Overlay against the button), scrolls past ten rows, and a click outside or
// Escape closes it.
function Picker({ t, value, options, onChange, width = 240, placeholder = '—' }) {
  const [open, setOpen] = useState(false);
  const btn = useRef(null);
  useLayer(open, () => setOpen(false));
  const cur = options.find(([v]) => v === value);
  return (
    <View ref={btn} style={{ width, maxWidth: '100%' }}>
      <View onClick={() => setOpen(!open)} style={{ height: 24, borderRadius: 6, paddingLeft: 9, paddingRight: 4, flexDirection: 'row', alignItems: 'center', gap: 6,
        backgroundColor: t.control, boxShadow: '0 1px 1px rgba(0,0,0,0.12)' }}>
        <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{cur ? cur[1] : placeholder}</Text>
        <View style={{ width: 16, height: 18, borderRadius: 4, backgroundColor: t.accent, alignItems: 'center', justifyContent: 'center' }}>
          <Text style={{ fontSize: 8, color: '#fff', lineHeight: 8 }}>▲</Text>
          <Text style={{ fontSize: 8, color: '#fff', lineHeight: 8 }}>▼</Text>
        </View>
      </View>
      {open && (
        <Overlay panel anchor={btn} onClose={() => setOpen(false)}>
        <View style={{ position: 'absolute', top: 28, left: 0, right: 0, height: Math.min(250, options.length * 24 + 10), borderRadius: 8, border: `1px solid ${t.separator}`,
          backgroundColor: t.mode === 'dark' ? '#2c2c31' : '#ffffff', boxShadow: '0 6px 18px rgba(0,0,0,0.25)' }}>
          <ScrollView style={{ padding: 4 }}>
            {options.map(([v, label]) => (
              <View key={String(v)} onClick={() => { onChange(v); setOpen(false); }}
                style={{ height: 24, justifyContent: 'center', paddingHorizontal: spacing.s, borderRadius: 5, backgroundColor: v === value ? t.accent : 'transparent' }}>
                <Text style={{ fontSize: typeScale.callout, color: v === value ? '#fff' : t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{label}</Text>
              </View>
            ))}
          </ScrollView>
        </View>
        </Overlay>
      )}
    </View>
  );
}

// Button that waits for the next key combination.
function ComboButton({ t, combo, onChange, width = 120 }) {
  const waiting = useStore(keyCapture);
  const [mine, setMine] = useState(false);
  const active = mine && waiting;
  return (
    <View onClick={() => { setMine(true); keyCapture.set({ onCombo: (c) => { setMine(false); onChange(c); } }); }}
      style={{ width, height: 24, borderRadius: 6, alignItems: 'center', justifyContent: 'center', paddingHorizontal: 6,
        border: `1px solid ${active ? t.accent : t.separator}`, backgroundColor: active ? 'rgba(10,132,255,0.15)' : t.control }}>
      <Text style={{ fontSize: typeScale.callout, color: active ? t.accent : t.text, whiteSpace: 'nowrap', direction: 'ltr' }}>{active ? T('terminal.prefs.combo.press') : combo ? comboLabel(combo) : T('terminal.prefs.combo.choose')}</Text>
    </View>
  );
}

const ACTION_OPTIONS = () => ACTION_IDS.map((a) => [a, actionLabel(a)]).sort((a, b) => compareNames(a[1], b[1]));
const KIND = () => [['text', T('terminal.prefs.sec.text')], ['escape', 'Esc+'], ['hex', 'Hex'], ['ignore', T('terminal.prefs.kind.ignore')], ['action', T('terminal.prefs.kind.action')]];
const kindOf = (m) => (['text', 'escape', 'hex', 'ignore'].includes(m.action) ? m.action : 'action');

function KeyMapEditor({ t, list, onChange }) {
  const upd = (i, patch) => onChange(list.map((m, j) => (j === i ? { ...m, ...patch } : m)));
  return (
    <View style={{ gap: spacing.s }}>
      {list.length > 0 && (
      <GroupBox>
      {list.map((m, i) => (
        <View key={i} style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s, paddingVertical: spacing.s }}>
          <ComboButton t={t} combo={m.combo} width={96} onChange={(c) => upd(i, { combo: c })} />
          <Segmented small value={kindOf(m)} options={KIND()}
            onChange={(k) => upd(i, k === 'action' ? { action: 'newTab', param: '' } : { action: k, param: k === 'hex' ? '0x1b' : '' })} />
          {kindOf(m) === 'action'
            ? <Picker t={t} width={150} value={m.action} options={ACTION_OPTIONS()} onChange={(v) => upd(i, { action: v })} />
            : m.action !== 'ignore' && (
              <TextInput value={m.param || ''} style={{ width: 150 }} onChange={(v) => upd(i, { param: v })}
                placeholder={m.action === 'hex' ? '0x1b 0x5b 0x41' : m.action === 'escape' ? T('terminal.prefs.escPh') : 'git status\\n'} />
            )}
          <View style={{ flex: 1 }} />
          <Button small label="−" onClick={() => onChange(list.filter((_, j) => j !== i))} />
        </View>
      ))}
      </GroupBox>
      )}
      <Button small label={T('terminal.prefs.keys.add')} style={{ alignSelf: 'flex-start' }} onClick={() => onChange([...list, { combo: '', action: 'text', param: '' }])} />
    </View>
  );
}

// ---- import from other terminal emulators ----

function fontsApi() {
  const list = lord.fonts.list();
  const flat = (s) => s.replace(/[\s-]/g, '').toLowerCase();
  return {
    byPs(name) {
      const n = String(name || '');
      const exact = list.find((f) => f.ps && f.ps.toLowerCase() === n.toLowerCase());
      if (exact) return exact;
      const fam = flat(n.split('-')[0]);
      return list.find((f) => flat(f.family) === fam) || null;
    },
  };
}

const IMPORT_DIRS = ['Descargas', 'Downloads', 'Documentos', 'Escritorio', '.'];
const IMPORT_EXT = /\.(json|itermcolors|plist)$/i;

function candidates() {
  const out = [];
  for (const d of IMPORT_DIRS) {
    try {
      for (const e of fs.list(d, { hidden: false })) if (!e.dir && IMPORT_EXT.test(e.name)) out.push(d === '.' ? e.name : `${d}/${e.name}`);
    } catch (e) { /* the folder does not exist */ }
  }
  return out;
}

function readImport(path) {
  const rel = path.replace(/^~\/?/, '');
  const bytes = fs.read(rel, { binary: true });
  const head = String.fromCharCode(...new Uint8Array(bytes.slice(0, 8)));
  if (head === 'bplist00') return importIterm(bytes, path, fontsApi());
  const text = fs.read(rel);
  // a LordTerminal export (or a terminal.json): its profiles, schemes and key mappings as they are
  if (/^\s*\{/.test(text)) {
    let raw = null;
    try { raw = JSON.parse(text); } catch (e) { raw = null; }
    // an export of profiles (profilexport.js): refused whole when it is not one, too big or from a newer version
    if (isExport(raw)) {
      const r = readExport(text);
      return { kind: 'lordos', profiles: r.profiles, schemes: r.schemes, keyMap: [], warnings: [], defaultGuid: null };
    }
    let data = null;
    try { data = parseConfig(text); } catch (e) { data = null; }
    // a whole terminal.json: its profiles through the same checks as an export's, its schemes and key mappings
    if (data && Array.isArray(data.profiles)) {
      return { kind: 'lordos', profiles: data.profiles.filter((x) => x && x.id).map(cleanProfile).filter(Boolean),
        schemes: Object.entries(data.schemes && typeof data.schemes === 'object' ? data.schemes : {}).slice(0, 200)
          .map(([id, sc]) => { const c = /^[A-Za-z0-9_-]{1,64}$/.test(id) ? cleanScheme(sc) : null; return c ? { ...c, id } : null; }).filter(Boolean),
        keyMap: (Array.isArray(data.keyMap) ? data.keyMap : []).slice(0, 500)
          .filter((m) => m && typeof m === 'object' && typeof m.combo === 'string' && m.combo && knownKeyAction(m.action))
          .map((m) => ({ combo: m.combo.slice(0, 64), action: m.action.slice(0, 64), param: typeof m.param === 'string' ? m.param.slice(0, 2000) : '' })),
        warnings: [], defaultGuid: null };
    }
  }
  return importIterm(text, path, fontsApi());
}

// What an imported profile would type into a shell by itself or on a key (security scan F1): its initial text, its
// 'send' triggers and its key mappings that send text. Each is said in the import list, and such a profile never
// replaces the default one or becomes it.
// (profilexport.js says which key mappings and triggers act by themselves; the same answer for this list and the summary)
const typingKey = activeKey;
function typesInto(p) {
  const out = [];
  const init = String(p.initialText || '').trim();
  if (init) out.push(T('terminal.prefs.import.types', { text: init.slice(0, 60) }));
  const sends = (p.triggers || []).filter(activeTrigger);
  if (sends.length) out.push(T('terminal.prefs.import.sends', { count: sends.length, text: String(sends[0].param || '').slice(0, 40) }));
  const keys = (p.keyMap || []).filter(typingKey);
  if (keys.length) out.push(T('terminal.prefs.import.typingKeys', { count: keys.length }));
  return out;
}

const actionName = (id) => T(id === 'bell' ? 'terminal.prefs.bell' : `terminal.prefs.tr.${id}`);

// A trigger in a sheet: the expression, what it does, its parameter (with what \\1… stand for), and a line to try it
// on, with what it would match and do (triggers.js, as runTriggers in state.js).
function TriggerSheet({ t, sheet, onCancel, onSave }) {
  useLayer(true, onCancel);
  const [d, setD] = useState(sheet.draft);
  const [sample, setSample] = useState('');
  const upd = (patch) => setD((x) => ({ ...x, ...patch }));
  const act = TRIGGER_ACTIONS.find((a) => a.id === d.action) || TRIGGER_ACTIONS[0];
  const p = triggerPreview(d.regex, d.param, sample);
  const line = previewLine(d.action, p, sample);
  const bad = !d.regex || triggerPreview(d.regex, '', '').error;
  return (
    <View modal style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(0,0,0,0.35)' }}>
      <View style={{ width: 520, maxWidth: '92%', padding: spacing.xl, gap: spacing.m, borderRadius: 12, backgroundColor: t.windowBg, border: `1px solid ${t.separator}`, boxShadow: '0 20px 50px rgba(0,0,0,0.5)' }}>
        <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, textAlign: 'start' }}>{T(sheet.index < 0 ? 'terminal.prefs.tr.newTitle' : 'terminal.prefs.tr.editTitle')}</Text>
        <Field t={t} label={T('terminal.prefs.tr.regex')} note={T('terminal.prefs.tr.regexNote')}>
          <TextInput spellCheck={false} value={d.regex} placeholder="error|failed" onChange={(v) => upd({ regex: v })} style={{ width: 280, maxWidth: '100%', fontFamily: 'monospace', direction: 'ltr' }} />
        </Field>
        <Field t={t} label={T('terminal.prefs.tr.action')}>
          <Picker t={t} width={200} value={d.action} onChange={(v) => upd({ action: v })} options={TRIGGER_ACTIONS.map((a) => [a.id, actionName(a.id)])} />
        </Field>
        {act.param && (
          <Field t={t} label={T('terminal.prefs.tr.param')} note={T(`terminal.prefs.tr.paramNote.${act.param}`)}>
            <TextInput value={d.param || ''} onChange={(v) => upd({ param: v })} style={{ width: 280, maxWidth: '100%', fontFamily: act.param === 'text' ? undefined : 'monospace', direction: 'ltr' }} />
          </Field>
        )}
        <Field t={t} label={T('terminal.prefs.tr.enabled')}><Toggle small on={d.enabled !== false} onChange={(v) => upd({ enabled: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.tr.try')}>
          <TextInput value={sample} placeholder={T('terminal.prefs.tr.tryPh')} onChange={setSample} style={{ width: 280, maxWidth: '100%', fontFamily: 'monospace', direction: 'ltr' }} />
        </Field>
        <Text style={{ fontSize: 12, lineHeight: 1.4, textAlign: 'start', color: p.error && d.regex ? '#ff453a' : p.match == null || p.error ? t.textDim : '#32d74b' }}>
          {!d.regex ? T('terminal.prefs.tr.regexFirst') : p.error ? T('terminal.prefs.tr.invalid') : !sample ? T('terminal.prefs.tr.tryHint') : p.match == null ? T('terminal.prefs.tr.noMatch')
            : `${T('terminal.prefs.tr.matched', { text: p.match })}${line && line.text ? ` → ${T(`terminal.prefs.tr.would.${line.kind}`, { text: line.text })}` : ''}`}
        </Text>
        <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: spacing.s }}>
          <Button label={T('terminal.dialog.cancel')} onClick={onCancel} />
          <Button primary disabled={bad} label={T('terminal.prefs.tr.save')} onClick={() => onSave(d)} />
        </View>
      </View>
    </View>
  );
}

function ImportPanel({ t, onClose, onDone }) {
  useLayer(true, onClose);
  const [path, setPath] = useState('');
  const [result, setResult] = useState(null);
  const [error, setError] = useState(null);
  const [pick, setPick] = useState({});
  const [withKeys, setWithKeys] = useState(false);   // global key mappings that type text: only when asked
  const [mode, setMode] = useState('both');          // a profile that is already here: 'skip' | 'replace' | 'both'
  const [keepRules, setKeepRules] = useState(false); // the switching rules of profiles that type or send text: only when asked
  // this computer, for the rules a file may not bring (one that would match a new tab here)
  const [here] = useState(() => { try { const i = lord.system.info() || {}; return { home: fs.home(), user: i.user || '', host: i.hostname || '' }; } catch (e) { return {}; } });
  const [files] = useState(candidates);
  const load = (p) => {
    setPath(p);
    try {
      const r = readImport(p);
      setResult(r);
      setError(null);
      setPick(Object.fromEntries(r.profiles.map((x, k) => [k, true])));
    } catch (e) {
      setResult(null);
      const c = String(e.code || '');
      setError(c.startsWith('profiles.') ? T(`terminal.prefs.import.err.${c === 'profiles.newer' ? 'newer' : c === 'profiles.tooBig' || c === 'profiles.tooMany' ? 'tooBig' : 'corrupt'}`) : e.message || String(e));
    }
  };
  const apply = (makeDefault) => {
    const cfg = terminalSettings();
    let profiles = [...cfg.profiles];
    let defaultProfile = cfg.defaultProfile;
    let added = 0, skipped = 0, first = null;
    // every imported profile, whatever the file: no rule that matches everything, and no switching rule at all on a
    // profile that types or sends text unless the person ticked it (profilexport.js importGuard)
    const guarded = result.profiles.map((x) => importGuard(x, { keepRules, here }).profile);
    // our own files: what is already here (the same id, the same name) is skipped, replaced or kept beside, as chosen
    if (result.kind === 'lordos') {
      const m = mergeImport(profiles, defaultProfile, guarded, { mode, newId: newProfileId, types: (x) => typesInto(x).length > 0,
        pick: Object.fromEntries(result.profiles.map((x, k) => [k, !!pick[k]])) });
      profiles = m.profiles; added = m.added + m.replaced; skipped = m.skipped; first = m.first;
    }
    for (const [k, np] of (result.kind === 'lordos' ? [] : guarded).entries()) {
      if (!pick[k]) continue;
      // the same iTerm2 profile, or (a LordTerminal export) the same profile id: replaced, not duplicated
      let i = np.itermGuid ? profiles.findIndex((x) => x.itermGuid === np.itermGuid) : -1;
      if (i < 0 && result.kind === 'lordos') i = profiles.findIndex((x) => x.id === np.id);
      // the default profile is never replaced by one that types into the shell by itself (every new tab would run
      // it): that one comes in as a profile of its own, a menu away
      const types = typesInto(np).length > 0;
      if (i >= 0 && types && profiles[i].id === defaultProfile) i = -1;
      const taken = i < 0 && profiles.some((x) => x.id === np.id);
      const prof = i >= 0 ? { ...np, id: profiles[i].id } : taken ? { ...np, id: newProfileId() + added } : np;
      if (i >= 0) profiles[i] = prof; else profiles.push(prof);
      // a profile that types a command when it opens never becomes the default: every new tab would run it
      if (makeDefault && np.itermGuid && np.itermGuid === result.defaultGuid && !types) defaultProfile = prof.id;
      first = first || prof.id;
      added++;
    }
    const schemes = { ...(cfg.schemes || {}) };
    for (const s of result.schemes) {
      if (result.kind === 'lordos') { const { id, ...sc } = s; schemes[id] = sc; } else schemes[`it_${s.name.toLowerCase().replace(/[^a-z0-9]+/g, '_')}`] = s;
    }
    const incoming = result.keyMap.filter((m) => withKeys || !typingKey(m));
    const keyMap = [...(cfg.keyMap || []).filter((m) => !incoming.some((k) => k.combo === m.combo)), ...incoming];
    saveTerminalSettings({ profiles, defaultProfile, schemes, keyMap });
    reconfigureAll();
    onDone(`${T('terminal.prefs.import.done', { p: added, s: result.schemes.length, k: incoming.length })}${skipped ? ` ${T('terminal.prefs.import.skipped', { count: skipped })}` : ''}`, first);
  };
  const taken = result ? result.profiles.filter((x, k) => pick[k]) : [];
  const clash = result && result.kind === 'lordos' ? conflictsOf(terminalSettings().profiles, result.profiles).filter((id, k) => id && pick[k]).length : 0;
  const sum = importSummary(taken, { keepRules, here });
  const runs = sum.runs;
  const anyDropped = importSummary(taken, { here }).dropped > 0;
  return (
    <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: t.windowBg, padding: spacing.xl, gap: spacing.m }}>
      <View style={{ gap: spacing.xs }}>
        <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, textAlign: 'start' }}>{T('terminal.prefs.import.title')}</Text>
        <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{T('terminal.prefs.import.intro')}</Text>
      </View>
      <View style={{ flexDirection: 'row', gap: spacing.s, alignItems: 'center' }}>
        <TextInput spellCheck={false} value={path} placeholder={T('terminal.prefs.import.placeholder')} onChange={setPath} onSubmit={load} style={{ flex: 1 }} />
        <Button label={T('terminal.prefs.cancel')} onClick={onClose} />
        <Button label={T('terminal.prefs.import.open')} primary onClick={() => load(path)} />
      </View>
      <View style={{ flex: 1, flexDirection: 'row', gap: spacing.l }}>
        <View style={{ width: 220, maxWidth: '40%' }}>
          <Heading t={t} top={0}>{T('terminal.prefs.import.found')}</Heading>
          {files.length ? files.map((f) => (
            <SidebarItem key={f} label={f} selected={path === `~/${f}`} onClick={() => load(`~/${f}`)} />
          )) : <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{T('terminal.prefs.import.none')}</Text>}
        </View>
        <View style={{ flex: 1, minWidth: 0 }}>
          <ScrollView>
            {error && <Text style={{ fontSize: 13, color: '#ff453a' }}>{T('terminal.prefs.import.failed', { error })}</Text>}
            {result && (
              <>
                {result.profiles.length > 0 && <Heading t={t} top={0}>{T('terminal.prefs.import.profiles', { count: result.profiles.length })}</Heading>}
                {runs > 0 && <Text style={{ fontSize: 12, color: '#ff9f0a', lineHeight: 1.45, marginBottom: spacing.s, textAlign: 'start' }}>{T('terminal.prefs.import.runs', { count: runs })}</Text>}
                {sum.switches > 0 && <Text style={{ fontSize: 12, color: '#ff9f0a', lineHeight: 1.45, marginBottom: spacing.s, textAlign: 'start' }}>{T('terminal.prefs.import.switches', { count: sum.switches })}</Text>}
                {result.profiles.map((p, k) => {
                  const s = schemeOf(p);
                  const g = importGuard(p, { keepRules, here });
                  const acts = profileActs(g.profile);
                  const cut = (list) => { const x = list.join(' ; '); return x.length > 90 ? `${x.slice(0, 89)}…` : x; };
                  return (
                    <View key={k} style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, minHeight: 32 }}>
                      <Toggle small on={!!pick[k]} onChange={(v) => setPick({ ...pick, [k]: v })} />
                      <View style={{ width: 54, height: 20, borderRadius: 4, backgroundColor: s.bg, flexDirection: 'row', gap: 1, padding: 3 }}>
                        {s.ansi.slice(1, 7).map((c, i) => <View key={i} style={{ flex: 1, backgroundColor: c, borderRadius: 1 }} />)}
                      </View>
                      <Text style={{ fontSize: 13, color: t.text }}>{profileName(p)}{p.itermGuid && p.itermGuid === result.defaultGuid ? '  ★' : ''}</Text>
                      {typesInto(p).map((w, i) => <Text key={i} style={{ fontSize: 11, color: '#ff9f0a' }}>{w}</Text>)}
                      {acts.rules.length > 0 && <Text style={{ fontSize: 11, color: '#ff9f0a' }}>{T('terminal.prefs.import.rule', { rules: cut(acts.rules) })}</Text>}
                      {g.refused.length > 0 && <Text style={{ fontSize: 11, color: t.textDim }}>{T('terminal.prefs.import.ruleAll', { rules: cut(g.refused) })}</Text>}
                      {g.dropped.length > 0 && <Text style={{ fontSize: 11, color: t.textDim }}>{T('terminal.prefs.import.rulesOff')}</Text>}
                      {acts.forwards > 0 && <Text style={{ fontSize: 11, color: '#ff9f0a' }}>{T('terminal.prefs.import.forwards', { count: acts.forwards })}</Text>}
                      <Text style={{ fontSize: 11, color: t.textDim }}>{[`${p.font || 'JetBrains Mono'} ${p.fontSize} pt`, p.ligatures && T('terminal.prefs.import.ligatures'), p.triggers.length && T('terminal.prefs.import.triggers', { count: p.triggers.length }), p.keyMap.length && T('terminal.prefs.import.keys', { count: p.keyMap.length })].filter(Boolean).join(' · ')}</Text>
                    </View>
                  );
                })}
                {result.schemes.length > 0 && <Heading t={t}>{T('terminal.prefs.import.schemes', { count: result.schemes.length })}</Heading>}
                <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s }}>
                  {result.schemes.slice(0, 12).map((s) => <SchemeCard key={s.name} t={t} id={s.name} scheme={s} selected={false} onClick={() => {}} />)}
                </View>
                {result.keyMap.some(typingKey) && (
                  <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, marginTop: spacing.m }}>
                    <Toggle small on={withKeys} onChange={setWithKeys} />
                    <Text style={{ fontSize: 12, color: '#ff9f0a', flex: 1, textAlign: 'start' }}>{T('terminal.prefs.import.withKeys', { count: result.keyMap.filter(typingKey).length, list: result.keyMap.filter(typingKey).slice(0, 4).map((m) => m.combo).join(', ') })}</Text>
                  </View>
                )}
                {result.warnings.length > 0 && <Heading t={t}>{T('terminal.prefs.import.warnings')}</Heading>}
                {result.warnings.map((w, i) => <Text key={i} style={{ fontSize: 12, color: t.textDim, lineHeight: 1.5 }}>• {w}</Text>)}
                {(anyDropped || keepRules) && (
                  <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, marginTop: spacing.m }}>
                    <Toggle small on={keepRules} onChange={setKeepRules} />
                    <Text style={{ fontSize: 12, color: '#ff9f0a', flex: 1, textAlign: 'start' }}>{T('terminal.prefs.import.keepRules')}</Text>
                  </View>
                )}
                {clash > 0 && (
                  <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s, marginTop: spacing.m }}>
                    <Text style={{ fontSize: 12, color: t.text, textAlign: 'start' }}>{T('terminal.prefs.import.conflict', { count: clash })}</Text>
                    <Segmented small value={mode} onChange={setMode}
                      options={[['skip', T('terminal.prefs.import.skip')], ['replace', T('terminal.prefs.import.replace')], ['both', T('terminal.prefs.import.both')]]} />
                  </View>
                )}
                <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s, marginTop: spacing.m, justifyContent: 'flex-end' }}>
                  {result.defaultGuid && <Button label={T('terminal.prefs.import.doDefault')} onClick={() => apply(true)} />}
                  <Button label={T('terminal.prefs.import.do')} primary onClick={() => apply(false)} />
                </View>
              </>
            )}
          </ScrollView>
        </View>
      </View>
    </View>
  );
}

// ---- the configuration file (config.js) ----

const homePath = (p) => (String(p).startsWith('~/') ? `${fs.home()}/${p.slice(2)}` : String(p));
const shortPath = (p) => { const h = fs.home(); return p && p.startsWith(`${h}/`) ? `~/${p.slice(h.length + 1)}` : p || ''; };

// Where the file is, a different place, back to the default one, import and export; and what happens when the
// chosen place isn't there (read-only from the last good copy, Retry, Choose Another).
function ConfigFileSection({ t, onImport, onNotice, pick }) {
  const st = useStore(termConfig);
  const [ask, setAsk] = useState(null);              // { path, exists }
  const [error, setError] = useState(null);
  const move = (path, how) => {
    setAsk(null);
    try { chooseLocation(path, how); setError(null); reconfigureAll(); onNotice(T(path ? 'terminal.prefs.file.moved' : 'terminal.prefs.file.backDefault', { path: shortPath(termConfig.get().path) })); }
    catch (e) { setError(errorText(e)); }
  };
  const picked = (raw) => {
    const path = homePath(raw);
    if (!/\.json$/i.test(path)) { setError(T('terminal.prefs.file.mustJson')); return; }
    if (path === st.path) return;
    let exists = false;
    try { exists = !!fs.stat(path); } catch (e) { exists = false; }
    setAsk({ path, exists });
  };
  const exportTo = (raw) => {
    try { lord.termconf.exportTo(homePath(raw), serializeConfig(st.data || {})); setError(null); onNotice(T('terminal.prefs.file.exported', { path: shortPath(homePath(raw)) })); }
    catch (e) { setError(errorText(e)); }
  };
  const Note = ({ children, bad }) => (
    <View style={{ paddingHorizontal: spacing.m, paddingVertical: spacing.s, borderRadius: 8, marginBottom: spacing.m, backgroundColor: bad ? 'rgba(255,159,10,0.16)' : t.control }}>
      <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.45, textAlign: 'start' }}>{children}</Text>
    </View>
  );
  return (
    <>
      <Text style={{ fontSize: typeScale.callout, color: t.textDim, marginBottom: spacing.m, lineHeight: 1.45, textAlign: 'start' }}>{T('terminal.prefs.file.intro')}</Text>
      {st.readOnly ? (
        <Note bad>{T('terminal.prefs.file.away', { path: shortPath(st.path), why: errorText(st.problem || 'termconf.unavailable') })}</Note>
      ) : st.problem ? <Note bad>{errorText(st.problem)}</Note> : null}
      {error ? <Note bad>{error}</Note> : null}
      <Field t={t} label={T('terminal.prefs.file.where')} note={st.custom ? T('terminal.prefs.file.cacheNote', { path: shortPath(st.cache) }) : T('terminal.prefs.file.defaultNote')}>
        <TextInput spellCheck={false} value={shortPath(st.path)} onChange={() => {}} readOnly style={{ flex: 1, minWidth: 220 }} />
        <Button small label={T('terminal.prefs.file.show')} onClick={() => revealPath(st.readOnly ? st.cache : st.path)} />
      </Field>
      <Field t={t} label="">
        <Button small label={T('terminal.prefs.file.choose')} onClick={() => pick('location', picked)} />
        {st.custom && <Button small label={T('terminal.prefs.file.reset')} onClick={() => move('', 'move')} />}
        {st.readOnly && <Button small label={T('terminal.prefs.file.retry')} onClick={() => { if (retryTermConfig()) { setError(null); reconfigureAll(); onNotice(T('terminal.prefs.file.back')); } }} />}
      </Field>
      <Field t={t} label={T('terminal.prefs.file.profiles')} note={T('terminal.prefs.file.backupsNote')}>
        <Button small label={T('terminal.prefs.file.import')} onClick={onImport} />
        <Button small label={T('terminal.prefs.file.export')} onClick={() => pick('export', exportTo)} />
      </Field>
      {ask && (
        <View style={{ marginTop: spacing.m, padding: spacing.m, borderRadius: 10, gap: spacing.s, borderWidth: 1, borderColor: t.separator }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{shortPath(ask.path)}</Text>
          <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.45, textAlign: 'start' }}>{T(ask.exists ? 'terminal.prefs.file.askExists' : 'terminal.prefs.file.askMove')}</Text>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s, justifyContent: 'flex-end' }}>
            <Button small label={T('terminal.prefs.cancel')} onClick={() => setAsk(null)} />
            {ask.exists && <Button small label={T('terminal.prefs.file.replace')} onClick={() => move(ask.path, 'move')} />}
            <Button small primary label={T(ask.exists ? 'terminal.prefs.file.useThere' : 'terminal.prefs.file.moveThere')} onClick={() => move(ask.path, ask.exists ? 'use' : 'move')} />
          </View>
        </View>
      )}
    </>
  );
}

// ---- "send text at start": the command, or an ssh connection's form over it (sshform.js) ----

const CANT = ['lines', 'notSsh', 'shell', 'remote'];
const cantText = (reason) => T('terminal.prefs.start.cant', { why: T(`terminal.prefs.start.why.${CANT.includes(reason) ? reason : 'other'}`) });

// The Form | Command switch, at the form's top end. The profile keeps the command either way; the form is a view of it,
// so a command the form can't show faithfully stays a command, and the switch says why.
function StartSwitch({ t, p, set, onNotice }) {
  const conv = commandToForm(p.initialText);
  const mode = p.startMode === 'form' && conv.ok ? 'form' : 'command';
  return (
    <View style={{ flexDirection: 'row', justifyContent: 'flex-end', marginBottom: spacing.xs }}>
      <Segmented small value={mode} options={[['form', T('terminal.prefs.start.form')], ['command', T('terminal.prefs.start.command')]]}
        onChange={(v) => {
          if (v === 'form' && !conv.ok) { onNotice(cantText(conv.reason)); return; }
          onNotice(null);
          set({ startMode: v });
        }} />
    </View>
  );
}

function StartForm({ t, p, set, pickKey }) {
  const conv = commandToForm(p.initialText);
  // what is being typed while it doesn't make a command yet (a host still empty, a port half written): the saved
  // command changes as soon as the fields are valid again
  const [draft, setDraft] = useState(null);          // { id, base, form }
  const live = draft && draft.id === p.id && draft.base === p.initialText ? draft.form : null;
  const f = live || conv.form;
  const errs = live ? formErrors(live) : [];
  const change = (patch) => {
    const next = { ...f, ...patch };
    const r = applyForm(conv.parts, next);
    if (r.ok) { setDraft(null); set({ initialText: r.text }); } else setDraft({ id: p.id, base: p.initialText, form: next });
  };
  const bad = (...codes) => codes.some((c) => errs.includes(c));
  const mark = (on) => (on ? { borderWidth: 1, borderColor: '#ff453a' } : null);
  const opt = (id, label, control, note) => (
    <View style={{ gap: 3, paddingVertical: 2 }}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s, minHeight: 26, direction: 'ltr' }}>
        <Checkbox checked={f[id].on} onChange={(on) => change({ [id]: { ...f[id], on } })} label={label} />
        {f[id].on ? control : null}
      </View>
      {note ? <Text style={{ fontSize: typeScale.caption, color: '#ff9f0a', lineHeight: 1.4, textAlign: 'start' }}>{note}</Text> : null}
    </View>
  );
  const val = (id, patch) => change({ [id]: { ...f[id], ...patch } });
  return (
    <>
      <Field t={t} label={T('terminal.prefs.ssh.protocol')}><Segmented small value="ssh" options={[['ssh', 'SSH']]} onChange={() => {}} /></Field>
      <Field t={t} label={T('terminal.prefs.ssh.user')}>
        <TextInput spellCheck={false} value={f.user} placeholder="root" onChange={(v) => change({ user: v.trim() })} style={{ width: 200, ...mark(bad('userBad')) }} />
      </Field>
      <Field t={t} label={T('terminal.prefs.ssh.host')}>
        <TextInput spellCheck={false} value={f.host} placeholder="server.example.com" onChange={(v) => change({ host: v.trim() })} style={{ width: 240, ...mark(bad('host', 'hostBad')) }} />
        <Text style={{ fontSize: 12, color: t.textDim }}>{T('terminal.prefs.ssh.port')}</Text>
        <TextInput spellCheck={false} value={f.port} placeholder="22" onChange={(v) => change({ port: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 70, ...mark(bad('port')) }} />
      </Field>
      <Field t={t} label={T('terminal.prefs.ssh.auth')} note={f.auth === 'ask' ? T('terminal.prefs.ssh.askNote') : null}>
        <Segmented small value={f.auth} onChange={(v) => change({ auth: v })} options={[['key', T('terminal.prefs.ssh.key')], ['ask', T('terminal.prefs.ssh.ask')]]} />
      </Field>
      {f.auth === 'key' && (
        <Field t={t} label={T('terminal.prefs.ssh.keyFile')}>
          <TextInput spellCheck={false} value={f.keyFile} placeholder="~/.ssh/id_ed25519" onChange={(v) => change({ keyFile: v })} style={{ flex: 1, minWidth: 200, maxWidth: 360, ...mark(bad('keyFile', 'keyBad')) }} />
          <Button small label={T('terminal.prefs.ssh.choose')} onClick={() => pickKey((path) => change({ auth: 'key', keyFile: path }))} />
        </Field>
      )}
      <Field t={t} label={T('terminal.prefs.ssh.options')}>
        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
          {opt('strict', 'StrictHostKeyChecking',
            <Picker t={t} width={130} value={String(f.strict.value).toLowerCase()} options={STRICT_VALUES.map((v) => [v, v])} onChange={(value) => val('strict', { value })} />,
            f.strict.on && String(f.strict.value).toLowerCase() === 'no' ? T('terminal.prefs.ssh.strictNote') : null)}
          {opt('knownHosts', 'UserKnownHostsFile',
            <TextInput spellCheck={false} value={f.knownHosts.value} placeholder="/dev/null" onChange={(value) => val('knownHosts', { value })} style={{ width: 220, ...mark(bad('knownHosts')) }} />)}
          {opt('aliveInterval', 'ServerAliveInterval', (
            <>
              <TextInput spellCheck={false} value={f.aliveInterval.value} placeholder="60" onChange={(v) => val('aliveInterval', { value: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 70, ...mark(bad('aliveInterval')) }} />
              <Text style={{ fontSize: 12, color: t.textDim }}>{T('terminal.prefs.ssh.seconds')}</Text>
            </>
          ))}
          {opt('aliveCount', 'ServerAliveCountMax',
            <TextInput spellCheck={false} value={f.aliveCount.value} placeholder="3" onChange={(v) => val('aliveCount', { value: v.replace(/\D/g, '').slice(0, 4) })} style={{ width: 70, ...mark(bad('aliveCount')) }} />)}
        </View>
      </Field>
      <Field t={t} label={T('terminal.prefs.ssh.other')} note={T('terminal.prefs.ssh.otherNote')}>
        <TextInput spellCheck={false} value={f.other} placeholder="-A -o Compression=yes" onChange={(v) => change({ other: v })} style={{ flex: 1, minWidth: 220, maxWidth: 460, fontFamily: 'monospace', ...mark(bad('other')) }} />
      </Field>
      <Field t={t} label={T('terminal.prefs.start.command')} note={errs.length ? T('terminal.prefs.ssh.bad') : null}>
        <Text style={{ flex: 1, minWidth: 0, fontSize: 12, fontFamily: 'monospace', color: errs.length ? '#ff9f0a' : t.textDim, lineHeight: 1.45, direction: 'ltr', textAlign: 'left' }}>
          {String(p.initialText || '').trim() || '—'}
        </Text>
      </Field>
    </>
  );
}

// ---- preferences ----

export function Preferences({ wid, onClose }) {
  const t = useTheme();
  useStore(termConfig);        // re-render on save, and when the file is read again
  const cfg = terminalSettings();
  const [sel, setSel] = useState(cfg.defaultProfile);
  const [section, setSection] = useState('general');
  const [importing, setImporting] = useState(false);
  const [filePick, setFilePick] = useState(null);    // { kind: 'location' | 'export', then }: drawn over the whole window
  useLayer(!!filePick, () => setFilePick(null));
  const [trSheet, setTrSheet] = useState(null);      // { index (-1: a new one), draft }: the trigger's sheet
  const [query, setQuery] = useState('');
  const [closed, setClosed] = useState({});          // tag → folded in the list
  const [notice, setNotice] = useState(null);
  const [oops, setOops] = useState(null);            // what could not be done (an export that failed, a command that stays text)
  const [marked, setMarked] = useState([]);          // the profiles ticked with Ctrl or Shift, for Export Selected and Remove
  const [menu, setMenu] = useState(null);            // { x, y, items }: a row's, a tag's or Other Actions' menu
  const root = useRef(null), actionsBtn = useRef(null);
  const pane = useRef(null);
  const paneW = useWidth(pane);
  const narrow = paneW > 0 && paneW < 480;          // the form stacks its labels
  const narrowWin = paneW > 0 && paneW < 420;       // and the sidebar gets a bit narrower
  const sb = useSidebar(640, 'prefsSidebar');        // a small window: the profiles go behind a button, over the form
  const p = cfg.profiles.find((x) => x.id === sel) || cfg.profiles[0];

  const save = (profiles, extra = {}) => { saveTerminalSettings({ profiles, ...extra }); reconfigureAll(); };
  const set = (patch) => save(cfg.profiles.map((x) => (x.id === p.id ? { ...x, ...patch } : x)));
  const setColor = (key, value, idx) => {
    const base = { ...schemeOf(p), name: T('terminal.prefs.custom') };
    const custom = { ...base, ansi: [...base.ansi] };
    if (key === 'ansi') custom.ansi[idx] = value; else custom[key] = value;
    set({ colors: 'custom', custom });
  };
  const addProfile = (from) => {
    const id = newProfileId();
    const np = { ...(from || DEFAULT_PROFILE), id, itermGuid: '', name: from ? T('terminal.prefs.copyOf', { name: profileName(from) }) : T('terminal.prefs.newProfile') };
    save([...cfg.profiles, np]);
    setSel(id);
  };
  // ids: the profiles to remove (one always stays)
  const removeProfiles = (ids) => {
    const gone = new Set(ids);
    let rest = cfg.profiles.filter((x) => !gone.has(x.id));
    if (!rest.length) rest = [cfg.profiles[0]];
    if (rest.length === cfg.profiles.length) return;
    save(rest, { defaultProfile: rest.some((x) => x.id === cfg.defaultProfile) ? cfg.defaultProfile : rest[0].id });
    setMarked([]);
    if (!rest.some((x) => x.id === p.id)) setSel(rest[0].id);
  };
  const removeProfile = () => removeProfiles([p.id]);
  // Export: these profiles (null: all of them) as a file Import reads back (profilexport.js), where the person says
  const exportProfiles = (ids, name) => {
    const doc = exportDoc(cfg, ids);
    if (!doc.profiles.length) return;
    setFilePick({ kind: 'export', name: name || exportName(''), then: (raw) => {
      try {
        lord.termconf.exportTo(homePath(raw), serializeExport(doc));
        setOops(null);
        setNotice(T('terminal.prefs.exp.done', { count: doc.profiles.length, path: shortPath(homePath(raw)) }));
      } catch (e) { setNotice(null); setOops(errorText(e)); }
    } });
  };
  // the list's selection: a plain click picks one; Ctrl adds or takes one; Shift takes all from the picked one to this
  const clickProfile = (x, e, order) => {
    if (e && (e.ctrl || e.meta)) {
      const base = marked.length ? marked : [p.id];
      setMarked(base.includes(x.id) ? base.filter((id) => id !== x.id) : [...base, x.id]);
      return;
    }
    if (e && e.shift) {
      const a = order.indexOf(p.id), b = order.indexOf(x.id);
      if (a >= 0 && b >= 0) { setMarked([...new Set(order.slice(Math.min(a, b), Math.max(a, b) + 1))]); return; }
    }
    setMarked([]);
    setSel(x.id);
    if (sb.narrow) sb.close();
  };
  const openMenu = (x, y, items) => {
    const r = root.current ? lord.getLayout(root.current.id) : [0, 0, 4000, 4000];
    setMenu({ x: x - r[0], y: y - r[1], w: r[2], h: r[3], items });
  };
  const saveShortcut = (action, combos) => {
    const cur = bindings();
    const custom = { ...(cfg.shortcuts || {}) };
    // a combination belongs to one action only: it is removed from the others
    for (const [a, list] of Object.entries(cur)) {
      if (a === action || !combos.some((c) => list.includes(c))) continue;
      custom[a] = list.filter((c) => !combos.includes(c));
    }
    custom[action] = combos;
    save(cfg.profiles, { shortcuts: custom });
  };
  const resetShortcut = (action) => {
    const custom = { ...(cfg.shortcuts || {}) };
    delete custom[action];
    save(cfg.profiles, { shortcuts: custom });
  };

  const fontList = (() => { try { return lord.fonts.list(); } catch (e) { return []; } })();
  const families = [...new Set(fontList.filter((f) => !f.color).map((f) => f.family))];
  const monoFamilies = [...new Set(fontList.filter((f) => f.mono).map((f) => f.family))];
  const schemes = allSchemes();
  const imported = Object.entries(schemes).filter(([id]) => !PRESETS[id]);
  const scheme = schemeOf(p);

  const body = {
    general: (
      <>
        <StartSwitch t={t} p={p} set={set} onNotice={(m) => { setNotice(null); setOops(m); }} />
        <Field t={t} label={T('terminal.prefs.name')}><TextInput value={p.name} onChange={(v) => set({ name: v })} style={{ width: 240 }} /></Field>
        <Field t={t} label={T('terminal.prefs.tags')} note={T('terminal.prefs.tagsNote')}>
          <TagsField key={p.id} tags={p.tags} onChange={(tags) => set({ tags })} style={{ width: 240 }} />
        </Field>
        <Field t={t} label={T('terminal.prefs.defaultProfile')}>
          {cfg.defaultProfile === p.id ? <Text style={{ fontSize: 12, color: t.textDim }}>{T('terminal.prefs.isDefault')}</Text>
            : <Button label={T('terminal.prefs.useDefault')} onClick={() => save(cfg.profiles, { defaultProfile: p.id })} />}
        </Field>
        <Field t={t} label={T('terminal.prefs.workingDir')}>
          <Segmented small value={p.workingDir} onChange={(v) => set({ workingDir: v })}
            options={[['home', T('terminal.prefs.dir.home')], ['reuse', T('terminal.prefs.dir.reuse')], ['custom', T('terminal.prefs.dir.custom')]]} />
        </Field>
        {p.workingDir === 'custom' && (
          <Field t={t} label={T('terminal.prefs.folder')}><TextInput value={p.customDir} placeholder="~/proyectos" onChange={(v) => set({ customDir: v })} style={{ width: 240 }} /></Field>
        )}
        {p.startMode === 'form' && commandToForm(p.initialText).ok ? (
          <StartForm key={p.id} t={t} p={p} set={set} pickKey={(then) => setFilePick({ kind: 'key', then: (raw) => then(shortPath(homePath(raw))) })} />
        ) : (
        <Field t={t} label={T('terminal.prefs.initialText')} note={T('terminal.prefs.initialTextNote')}>
          <TextArea key={p.id} value={String(p.initialText || '').replace(/\\n/g, '\n')} placeholder={T('terminal.prefs.initialTextPh')}
            onChange={(v) => set({ initialText: v })} minRows={3} style={{ flex: 1, minWidth: 240, maxWidth: 460 }} />
        </Field>
        )}
        <Field t={t} label={T('terminal.prefs.badge')} note={T('terminal.prefs.badgeNote')}>
          <TextInput value={p.badge} placeholder={T('terminal.prefs.badgePh')} onChange={(v) => set({ badge: v })} style={{ width: 200 }} />
        </Field>
        <Field t={t} label={T('terminal.prefs.tabColor')}>
          {['', '#ff453a', '#ff9f0a', '#ffd60a', '#32d74b', '#0a84ff', '#bf5af2'].map((c) => (
            <View key={c || 'none'} onClick={() => set({ tabColor: c })} style={{ width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center',
              backgroundColor: c || 'transparent', border: c ? '0 solid transparent' : `1.5px solid ${t.textDim}` }}>
              {p.tabColor === c ? <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: c ? '#fff' : t.textDim }} /> : null}
            </View>
          ))}
          {p.tabColor && !['#ff453a', '#ff9f0a', '#ffd60a', '#32d74b', '#0a84ff', '#bf5af2'].includes(p.tabColor) && (
            <View style={{ width: 20, height: 20, borderRadius: 10, backgroundColor: p.tabColor, alignItems: 'center', justifyContent: 'center' }}>
              <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: '#fff' }} />
            </View>
          )}
        </Field>
        <Field t={t} label={T('terminal.prefs.rules')} note={`${T('terminal.prefs.rulesNote')}. ${T('terminal.prefs.rulesHint')}`}>
          <TextInput value={(p.rules || '').replace(/\n/g, ' ; ')} placeholder="~/prod/** ; root@* ; *.prod.com" style={{ width: 260, maxWidth: '100%' }}
            onChange={(v) => set({ rules: v.split(/\s*;\s*/).join('\n') })} />
        </Field>
        <Field t={t} label={T('terminal.prefs.confirmClose')}><Toggle small on={p.confirmClose} onChange={(v) => set({ confirmClose: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.programExit')}>
          <Segmented small value={programExitOf(p)} onChange={(v) => set({ programExit: v })}
            options={PROGRAM_EXIT.map((k) => [k, T(`terminal.prefs.programExit.${k}`)])} />
        </Field>
        <Field t={t} label={T('terminal.prefs.hotkey')}>
          <Segmented small value={cfg.hotkey} onChange={(v) => save(cfg.profiles, { hotkey: v })} options={[['F12', 'F12'], ['Super+`', '❖`'], ['off', T('terminal.prefs.off')]]} />
        </Field>
      </>
    ),
    colors: (
      <>
        <Heading t={t} top={0}>{T('terminal.prefs.schemes')}</Heading>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.xs }}>
          {Object.entries(PRESETS).map(([id, s]) => (
            <SchemeCard key={id} t={t} id={id} scheme={s} selected={p.colors === id} onClick={() => set({ colors: id })} />
          ))}
        </View>
        {imported.length > 0 && <Heading t={t}>{T('terminal.prefs.imported')}</Heading>}
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.xs }}>
          {imported.map(([id, s]) => (
            <SchemeCard key={id} t={t} id={id} scheme={s} selected={p.colors === id} onClick={() => set({ colors: id })} />
          ))}
        </View>
        <Heading t={t}>{p.colors === 'custom' ? T('terminal.prefs.customColors') : T('terminal.prefs.editColors')}</Heading>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.l }}>
          <View>
            {[['fg', T('terminal.prefs.sec.text')], ['bg', T('terminal.prefs.c.bg')], ['bold', T('terminal.prefs.c.bold')], ['link', T('terminal.prefs.c.link')]].map(([k, l]) => (
              <ColorWell key={k} t={t} label={l} value={scheme[k] || scheme.fg} onChange={(v) => setColor(k, v)} />
            ))}
          </View>
          <View>
            {[['cursor', T('terminal.prefs.cursor')], ['cursorText', T('terminal.prefs.c.cursorText')], ['selection', T('terminal.prefs.c.selection')], ['selectionText', T('terminal.prefs.c.selectionText')]].map(([k, l]) => (
              <ColorWell key={k} t={t} label={l} value={scheme[k] || scheme.fg} onChange={(v) => setColor(k, v)} />
            ))}
          </View>
          <View>
            {ANSI_NAMES().map((n, i) => <ColorWell key={n} t={t} label={n} value={scheme.ansi[i]} onChange={(v) => setColor('ansi', v, i)} />)}
          </View>
          <View>
            {ANSI_NAMES().map((n, i) => <ColorWell key={n} t={t} label={T('terminal.prefs.bright', { color: n })} value={scheme.ansi[i + 8]} onChange={(v) => setColor('ansi', v, i + 8)} />)}
          </View>
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, marginTop: spacing.s, lineHeight: 1.4, textAlign: 'start' }}>{T('terminal.prefs.colorHint')}</Text>
      </>
    ),
    text: (
      <>
        <Field t={t} label={T('terminal.prefs.font')} note={T('terminal.prefs.monoCount', { count: monoFamilies.length })}>
          <Picker t={t} value={p.font || ''} onChange={(v) => set({ font: v })}
            options={[['', T('terminal.prefs.fontBuiltin')], ...monoFamilies.filter((f) => f !== 'JetBrains Mono').map((f) => [f, f])]} />
        </Field>
        <Field t={t} label={T('terminal.prefs.ligatures')} note="-> => != === (JetBrains Mono, Fira Code…)"><Toggle small on={p.ligatures} onChange={(v) => set({ ligatures: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.bidi')} note={T('terminal.prefs.bidiNote')}><Toggle small on={p.bidi !== false} onChange={(v) => set({ bidi: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.nonAscii')} note={T('terminal.prefs.nonAsciiNote')}>
          <Picker t={t} value={p.nonAsciiFont || ''} onChange={(v) => set({ nonAsciiFont: v })}
            options={[['', T('terminal.prefs.same')], ...families.map((f) => [f, f])]} />
        </Field>
        <Field t={t} label={T('terminal.prefs.size')}><Stepper value={p.fontSize} min={7} max={40} onChange={(v) => set({ fontSize: v })} format={(v) => `${v} pt`} /></Field>
        <Field t={t} label={T('terminal.prefs.lineSpacing')}>
          <Stepper value={p.lineSpacing} min={0.8} max={2} step={0.05} onChange={(v) => set({ lineSpacing: Math.round(v * 100) / 100 })} format={(v) => `${Math.round(v * 100)}%`} />
        </Field>
        <Field t={t} label={T('terminal.prefs.padding')}><Stepper value={p.padding} min={0} max={40} onChange={(v) => set({ padding: v })} format={(v) => `${v} px`} /></Field>
        <Field t={t} label={T('terminal.prefs.cursor')}>
          <Segmented small value={p.cursorStyle} onChange={(v) => set({ cursorStyle: v })} options={[['block', T('terminal.prefs.cur.block')], ['underline', T('terminal.prefs.cur.underline')], ['beam', T('terminal.prefs.cur.beam')]]} />
        </Field>
        <Field t={t} label={T('terminal.prefs.cursorBlink')}><Toggle small on={p.cursorBlink} onChange={(v) => set({ cursorBlink: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.cursorGuide')} note={T('terminal.prefs.cursorGuideNote')}><Toggle small on={p.cursorGuide} onChange={(v) => set({ cursorGuide: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.boldBright')}><Toggle small on={p.boldBright} onChange={(v) => set({ boldBright: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.useBold')} note={T('terminal.prefs.useBoldNote')}><Toggle small on={p.useBoldFont} onChange={(v) => set({ useBoldFont: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.useItalic')}><Toggle small on={p.useItalic} onChange={(v) => set({ useItalic: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.blinkText')}><Toggle small on={p.blinkText} onChange={(v) => set({ blinkText: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.minContrast')} note={`${Math.round(p.minimumContrast * 100)}%`}>
          <Slider value={p.minimumContrast} onChange={(v) => set({ minimumContrast: Math.round(v * 100) / 100 })} />
        </Field>
      </>
    ),
    window: (
      <>
        <Field t={t} label={T('terminal.prefs.transparency')} note={`${Math.round(p.transparency * 100)}%`}>
          <Slider value={p.transparency} max={0.9} onChange={(v) => set({ transparency: Math.round(v * 100) / 100 })} />
        </Field>
        <Field t={t} label={T('terminal.prefs.blur')}><Toggle small on={p.blur} onChange={(v) => set({ blur: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.dimInactive')}><Toggle small on={p.dimInactive} onChange={(v) => set({ dimInactive: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.statusBar')}><Toggle small on={p.statusBar} onChange={(v) => set({ statusBar: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.columns')} note={T('terminal.prefs.columnsNote')}>
          <Stepper value={p.columns || 0} min={0} max={400} step={10} onChange={(v) => set({ columns: v })} format={(v) => (v ? String(v) : '—')} />
        </Field>
        <Field t={t} label={T('terminal.prefs.rows')}>
          <Stepper value={p.rows || 0} min={0} max={200} step={5} onChange={(v) => set({ rows: v })} format={(v) => (v ? String(v) : '—')} />
        </Field>
      </>
    ),
    terminal: (
      <>
        <Field t={t} label={T('terminal.prefs.scrollback')} note={T('terminal.prefs.scrollbackNote')}>
          <Segmented small value={p.scrollback} onChange={(v) => set({ scrollback: v })}
            options={[[1000, formatNumber(1000)], [10000, formatNumber(10000)], [100000, formatNumber(100000)], [1000000, T('terminal.prefs.million')]]} />
        </Field>
        <Field t={t} label={T('terminal.prefs.mouseReporting')} note={T('terminal.prefs.mouseNote')}><Toggle small on={p.mouseReporting} onChange={(v) => set({ mouseReporting: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.copyOnSelect')}><Toggle small on={p.copyOnSelect} onChange={(v) => set({ copyOnSelect: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.altScroll')}><Toggle small on={p.alternateScroll} onChange={(v) => set({ alternateScroll: v })} /></Field>
        <Field t={t} label={T('terminal.prefs.bell')}>
          <Segmented small value={p.bell} onChange={(v) => set({ bell: v })} options={[['visual', T('terminal.prefs.bellVisual')], ['none', T('terminal.prefs.bellNone')]]} />
        </Field>
        <Field t={t} label={T('terminal.prefs.wordChars')} note={T('terminal.prefs.wordNote')}>
          <TextInput value={p.wordChars} onChange={(v) => set({ wordChars: v.slice(0, 60) })} style={{ width: 160 }} />
        </Field>
      </>
    ),
    keys: (
      <>
        <Field t={t} label={T('terminal.prefs.altEsc')}><Toggle small on={p.altSendsEscape} onChange={(v) => set({ altSendsEscape: v })} /></Field>
        <Heading t={t}>{T('terminal.prefs.keys.profile')}</Heading>
        <KeyMapEditor t={t} list={p.keyMap || []} onChange={(keyMap) => set({ keyMap })} />
        <Heading t={t}>{T('terminal.prefs.keys.global')}</Heading>
        <KeyMapEditor t={t} list={cfg.keyMap || []} onChange={(keyMap) => save(cfg.profiles, { keyMap })} />
        <Heading t={t}>{T('terminal.prefs.keys.shortcuts')}</Heading>
        <GroupBox>
        {Object.keys(DEFAULT_BINDINGS).map((a) => {
          const combos = bindings()[a] || [];
          const changed = !!cfg.shortcuts?.[a];
          return (
            <View key={a} style={{ flexDirection: 'row', alignItems: 'center', minHeight: 34, gap: spacing.s, paddingVertical: 4 }}>
              <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{actionLabel(a)}</Text>
              {!narrow && combos.length > 1 ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', direction: 'ltr' }}>{combos.slice(1).map(comboLabel).join('  ')}</Text> : null}
              {changed && <Button small plain label={T('terminal.prefs.reset')} onClick={() => resetShortcut(a)} />}
              <ComboButton t={t} combo={combos[0]} onChange={(c) => saveShortcut(a, [c, ...combos.slice(1).filter((x) => x !== c)])} />
            </View>
          );
        })}
        </GroupBox>
      </>
    ),
    file: <ConfigFileSection t={t} onImport={() => setImporting(true)} onNotice={setNotice} pick={(kind, then) => setFilePick({ kind, then })} />,
    ssh: (
      <>
        <Text style={{ fontSize: typeScale.callout, color: t.textDim, marginBottom: spacing.m, lineHeight: 1.45, textAlign: 'start' }}>{T('terminal.prefs.fwdHint')}</Text>
        {(p.forwards || []).length > 0 && (
        <GroupBox style={{ marginBottom: spacing.s }}>
        {(p.forwards || []).map((f, i) => {
          const upd = (patch) => set({ forwards: p.forwards.map((x, j) => (j === i ? { ...x, ...patch } : x)) });
          const ok = !!cleanForward(f) || f.port === '';     // a row still without its port says nothing yet
          return (
            <View key={i} style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s, paddingVertical: spacing.s, direction: 'ltr' }}>
              <Toggle small on={f.enabled !== false} onChange={(v) => upd({ enabled: v })} />
              <TextInput spellCheck={false} value={f.host || ''} placeholder="localhost" onChange={(v) => upd({ host: v.trim() })} style={{ width: 130 }} />
              <Text style={{ fontSize: 12, color: t.textDim }}>:</Text>
              <TextInput spellCheck={false} value={f.port == null ? '' : String(f.port)} placeholder="80" onChange={(v) => upd({ port: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 60 }} />
              <Text style={{ fontSize: 12, color: t.textDim, whiteSpace: 'nowrap' }}>→ 127.0.0.1:</Text>
              <TextInput value={f.local == null ? '' : String(f.local)} placeholder={T('terminal.fwd.auto')} onChange={(v) => upd({ local: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 70 }} />
              {!ok && <Text style={{ fontSize: 11, color: '#ff453a' }}>{T('terminal.fwd.badInput')}</Text>}
              <View style={{ flex: 1 }} />
              <Button small label="−" onClick={() => set({ forwards: p.forwards.filter((_, j) => j !== i) })} />
            </View>
          );
        })}
        </GroupBox>
        )}
        <Button small label={T('terminal.prefs.fwdAdd')} onClick={() => set({ forwards: [...(p.forwards || []), { host: 'localhost', port: '', local: '', enabled: true }] })} style={{ alignSelf: 'flex-start' }} />
      </>
    ),
    triggers: (
      <>
        <Text style={{ fontSize: typeScale.callout, color: t.textDim, marginBottom: spacing.m, lineHeight: 1.45, textAlign: 'start' }}>{T('terminal.prefs.triggersHint')}</Text>
        {(p.triggers || []).length > 0 && (
        <GroupBox style={{ marginBottom: spacing.s }}>
        {(p.triggers || []).map((tr, i) => (
          <View key={i} style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingVertical: spacing.s, direction: 'ltr' }}>
            <Toggle small on={tr.enabled !== false} onChange={(v) => set({ triggers: p.triggers.map((x, j) => (j === i ? { ...x, enabled: v } : x)) })} />
            <Text onClick={() => setTrSheet({ index: i, draft: { ...tr } })} style={{ flex: 1, minWidth: 0, fontSize: 12, fontFamily: 'monospace', color: tr.enabled === false ? t.textDim : t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{tr.regex || '—'}</Text>
            <Text style={{ fontSize: 12, color: t.textDim, whiteSpace: 'nowrap' }}>{actionName(tr.action)}{tr.param ? ` · ${tr.param.length > 18 ? `${tr.param.slice(0, 17)}…` : tr.param}` : ''}</Text>
            <Button small label={T('terminal.prefs.tr.edit')} onClick={() => setTrSheet({ index: i, draft: { ...tr } })} />
            <Button small label="−" onClick={() => set({ triggers: p.triggers.filter((_, j) => j !== i) })} />
          </View>
        ))}
        </GroupBox>
        )}
        <Button small label={T('terminal.prefs.tr.add')} onClick={() => setTrSheet({ index: -1, draft: { regex: '', action: 'notify', param: '', enabled: true } })} style={{ alignSelf: 'flex-start' }} />
      </>
    ),
  };

  const groups = profileGroups(cfg.profiles, query);
  const tagsOf = (x) => (Array.isArray(x.tags) ? x.tags.filter((g) => typeof g === 'string' && g.trim()) : []);
  const allTags = [...new Set(cfg.profiles.flatMap(tagsOf))].sort(compareNames);
  // what Export Selected, and Remove from a menu, act on: the ticked profiles, or the one shown
  const chosen = marked.filter((id) => cfg.profiles.some((x) => x.id === id));
  const picked = chosen.length ? chosen : [p.id];
  const tagItem = (tag) => { const ids = idsWithTag(cfg.profiles, tag); return { label: T('terminal.prefs.exp.tag', { count: ids.length, tag }), onClick: () => exportProfiles(ids, exportName(tag)) }; };
  // a profile's menu (x: the one under the pointer; with several ticked and x among them, they go together)
  const profileItems = (x) => {
    const many = chosen.length > 1 && chosen.includes(x.id);
    const ids = many ? chosen : [x.id];
    return [
      many ? { label: T('terminal.prefs.exp.selected', { count: ids.length }), onClick: () => exportProfiles(ids) }
        : { label: T('terminal.prefs.exp.one'), onClick: () => exportProfiles(ids, exportName(profileName(x))) },
      '-',
      { label: T('terminal.prefs.duplicate'), disabled: many, onClick: () => addProfile(x) },
      { label: T('terminal.prefs.useDefault'), disabled: many || cfg.defaultProfile === x.id, onClick: () => save(cfg.profiles, { defaultProfile: x.id }) },
      '-',
      { label: many ? T('terminal.prefs.removeSelected', { count: ids.length }) : T('terminal.prefs.remove'), danger: true,
        disabled: cfg.profiles.length - ids.length < 1, onClick: () => removeProfiles(ids) },
    ];
  };
  // Other Actions, under the list (as iTerm2's): import, the exports, and what the buttons beside it do
  const otherItems = () => [
    { label: T('terminal.prefs.importBtn'), onClick: () => setImporting(true) },
    '-',
    { label: T('terminal.prefs.exp.all'), onClick: () => exportProfiles(null) },
    { label: T('terminal.prefs.exp.selected', { count: picked.length }), onClick: () => exportProfiles(picked, picked.length === 1 ? exportName(profileName(p)) : null) },
    { label: T('terminal.prefs.exp.byTag'), disabled: !allTags.length, submenu: allTags.map(tagItem) },
    '-',
    { label: T('terminal.prefs.duplicate'), onClick: () => addProfile(p) },
    { label: T('terminal.prefs.useDefault'), disabled: cfg.defaultProfile === p.id, onClick: () => save(cfg.profiles, { defaultProfile: p.id }) },
    { label: picked.length > 1 ? T('terminal.prefs.removeSelected', { count: picked.length }) : T('terminal.prefs.remove'), danger: true,
      disabled: cfg.profiles.length - picked.length < 1, onClick: () => removeProfiles(picked) },
  ];
  const order = groups.flatMap((g) => (g.tag !== null && !query && closed[g.tag] ? [] : g.items.map((x) => x.id)));
  const sidebar = (
    <>
      <View style={{ padding: 10 }}>
        <SearchField value={query} onChange={setQuery} placeholder={T('terminal.prefs.search')} />
      </View>
      <ScrollView style={{ flex: 1 }}>
        <View style={{ paddingHorizontal: 10, paddingBottom: spacing.m }}>
          {groups.map((g) => {
            const shut = g.tag !== null && !query && !!closed[g.tag];
            return (
              <View key={g.tag ?? ''}>
                {g.tag !== null && (
                  <View onClick={() => setClosed((c) => ({ ...c, [g.tag]: !shut }))} onContextMenu={(e) => { e.stopPropagation?.(); openMenu(e.x, e.y, [tagItem(g.tag)]); }}
                    style={{ flexDirection: 'row', alignItems: 'center', gap: 6, height: 26, paddingHorizontal: 6, marginTop: 4 }}>
                    <DisclosureGlyph open={!shut} color={t.textDim} />
                    <Text style={{ flex: 1, minWidth: 0, fontSize: 11, fontWeight: 600, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{g.tag.toUpperCase()}</Text>
                    <Text style={{ fontSize: 11, color: t.textDim }}>{g.items.length}</Text>
                  </View>
                )}
                {!shut && g.items.map((x) => (
                  <View key={x.id} style={{ paddingLeft: g.tag !== null ? 10 : 0 }} onContextMenu={(e) => { e.stopPropagation?.(); openMenu(e.x, e.y, profileItems(x)); }}>
                    <SidebarItem label={profileName(x)} detail={x.id === cfg.defaultProfile ? '★' : null} selected={chosen.length ? chosen.includes(x.id) : x.id === p.id}
                      onClick={(e) => clickProfile(x, e, order)} />
                  </View>
                ))}
              </View>
            );
          })}
          {!groups.length && <Text style={{ padding: 8, fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{T('terminal.prefs.noMatch')}</Text>}
        </View>
      </ScrollView>
      <View style={{ padding: 10, flexDirection: 'row', alignItems: 'center', gap: spacing.xs }}>
        <Hairline edge="top" />
        <ToolbarGroup>
          <ToolbarButton small icon="+" title={T('terminal.prefs.newProfile')} onClick={() => addProfile(null)} />
          <ToolbarButton small icon="−" title={T('terminal.prefs.remove')} disabled={cfg.profiles.length < 2} onClick={removeProfile} />
        </ToolbarGroup>
        <ToolbarButton small icon="⧉" title={T('terminal.prefs.duplicate')} onClick={() => addProfile(p)} />
        <View style={{ flex: 1 }} />
        <View ref={actionsBtn}>
          <Button small plain label={`⚙ ${T('terminal.prefs.actions')} ▾`}
            onClick={() => { const b = actionsBtn.current ? lord.getLayout(actionsBtn.current.id) : [0, 0, 0, 0]; openMenu(b[0], b[1], otherItems()); }} />
        </View>
      </View>
    </>
  );
  return (
    <View ref={root} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: t.windowBg, flexDirection: 'row' }}>
      {!sb.narrow && (
      <View style={{ width: narrowWin ? 200 : 250, backgroundColor: t.sidebarBg }}>
        <Hairline edge="end" />
        {sidebar}
      </View>
      )}
      <View ref={pane} style={{ flex: 1, minWidth: 0 }}>
        <View style={{ alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.xl, paddingTop: spacing.m, paddingBottom: spacing.m }}>
          <Hairline edge="bottom" />
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, maxWidth: '100%' }}>
            {sb.narrow && <SidebarToggle small shown={sb.shown} onClick={sb.toggle} />}
            <Text style={{ flexShrink: 1, fontSize: typeScale.headline, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{profileName(p)}</Text>
            {p.id === cfg.defaultProfile && <Text style={{ fontSize: typeScale.caption, color: '#ffd60a' }}>★</Text>}
            {tagsOf(p).length ? <Text style={{ flexShrink: 1, fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{tagsOf(p).join(' · ')}</Text> : null}
          </View>
          <Segmented small options={SECTIONS()} value={section} onChange={setSection} style={{ flexWrap: 'wrap', justifyContent: 'center', maxWidth: '100%' }} />
        </View>
        {notice && (
          <View style={{ marginHorizontal: spacing.xl, marginTop: spacing.m, paddingHorizontal: spacing.m, paddingVertical: spacing.s, borderRadius: 8, backgroundColor: 'rgba(50,215,75,0.16)' }}>
            <Text style={{ fontSize: typeScale.callout, color: t.text, textAlign: 'start' }}>{notice}</Text>
          </View>
        )}
        {oops && (
          <View onClick={() => setOops(null)} style={{ marginHorizontal: spacing.xl, marginTop: spacing.m, paddingHorizontal: spacing.m, paddingVertical: spacing.s, borderRadius: 8, backgroundColor: 'rgba(255,159,10,0.16)' }}>
            <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.45, textAlign: 'start' }}>{oops}</Text>
          </View>
        )}
        <ScrollView style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: spacing.xl, paddingTop: spacing.l, paddingBottom: spacing.xl, alignItems: 'center' }}>
            <View style={{ width: '100%', maxWidth: 760 }}>
              <Narrow.Provider value={narrow}>{body[section]}</Narrow.Provider>
            </View>
          </View>
        </ScrollView>
        <View style={{ height: 44, flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.xl }}>
          <Hairline edge="top" />
          <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{T('terminal.prefs.autosave')}</Text>
          <Button primary label={T('terminal.prefs.done')} onClick={onClose} />
        </View>
      </View>
      {sb.narrow && sb.shown && (
        <SidebarOverlay width={250} onClose={sb.close}>{sidebar}</SidebarOverlay>
      )}
      {trSheet && (
        <Narrow.Provider value={narrow}>
        <TriggerSheet t={t} sheet={trSheet} onCancel={() => setTrSheet(null)}
          onSave={(d) => { const list = p.triggers || []; set({ triggers: trSheet.index < 0 ? [...list, d] : list.map((x, j) => (j === trSheet.index ? d : x)) }); setTrSheet(null); }} />
        </Narrow.Provider>
      )}
      {filePick && filePick.kind === 'key' && (
        <FilePicker mode="open" modal start=".ssh" title={T('terminal.prefs.ssh.keyFile')}
          onClose={() => setFilePick(null)} onPick={(x) => { const { then } = filePick; setFilePick(null); then(x); }} />
      )}
      {filePick && filePick.kind !== 'key' && (
        <FilePicker mode="save" modal askReplace={filePick.kind === 'export'} name={filePick.kind === 'export' ? filePick.name || 'terminal-profiles.json' : 'terminal.json'}
          title={T(filePick.kind === 'export' ? 'terminal.prefs.file.exportTitle' : 'terminal.prefs.file.chooseTitle')}
          onClose={() => setFilePick(null)} onPick={(x) => { const { then } = filePick; setFilePick(null); then(x); }} />
      )}
      {menu && <ContextMenu x={menu.x} y={menu.y} items={menu.items} bounds={{ w: menu.w, h: menu.h }} onClose={() => setMenu(null)} />}
      {importing && (
        <ImportPanel t={t} onClose={() => setImporting(false)}
          onDone={(msg, first) => { setImporting(false); setNotice(msg); if (first) setSel(cfg.profiles.find((x) => x.id === first) ? first : terminalSettings().profiles.find((x) => x.id === first)?.id || sel); }} />
      )}
    </View>
  );
}

export { hint };
