// HandsPage.jsx — Settings → Artificial intelligence → Hands (docs/HANDS.md "Its settings"; reorganised 2026-12-04):
// an AI agent using this computer. A column of its own beside Settings' sidebar, built like the Store's second column
// (the SDK's SidebarItem and SectionTitle on the sidebar's background): "‹ Artificial intelligence", Hands, then
// Agents (Claude Code, Alma, Other programs), Skills (Installed, Available) and General (Settings, Audit trail). Each
// entry is one short page (handspagemodel.js names them; a place of the AI section, subpage.js):
//   Claude Code     its level, the connection, "Add it to Claude Code" with Copy, Stop
//   Alma            "Let Alma use this computer", its level (never above "Ask me"), the model, "Ask Alma to act…"
//   Other programs  their level and their connections
//   Skills          Installed: the apps that declare skills, a card each, and the chosen one's actions; Available:
//                   what is to come (HandsSkills.jsx)
//   Settings        paused with Resume first, the switch, agent motion, the apps an agent may use, what agents type
//   Audit trail     how long and how much is kept, Clear, "Open in Logs"
// In a window too narrow for the column the same entries are chips over the page.
//
// Every page and the column are handsDeny 'never': an agent never reads them, clicks them or sees them in a screenshot
// at any level (`full` included), so it can't turn itself on, widen its allowlist, raise its own level, read the action
// log or answer for the person (server/tests/hands_deny_test.mjs). The switch, the levels and "Let Alma use this
// computer" are one draft across the pages: nothing changes until the person's password confirms it in LordOS's own
// prompt (sdk/hands.jsx HandsConfirm). Where nothing can confirm (lockable false: no root helper, or an account with no
// password) Hands is this session's only.
import {
  View, Text, Button, Toggle, Segmented, Checkbox, CommandBlock, ConfirmDialog, ScrollView, SidebarItem, SectionTitle, Hairline, useTheme, useLocale, useStore, useNarrow,
  direction, settings, formatBytes, formatNumber, spacing, typeScale, wm, listApps, appName,
  handsStatus, setHandsOn, setHandsAllow, handsAllowSaved, openAlmaPanel, handsMotionSaved, setHandsMotion, stopHands, refreshHands, HANDS_LEVELS,
  handsPersist, confirmHands, forgetHandsAndroid, androidLabel, handsConfirmResult, handsStopped, handsGrantChange, handsGrantPaused, handsPausedNotice, HandsPausedBox, handsPeerOf, handsAuditInfo, setHandsAudit, clearHandsAudit,
  LLM_MODELS, llmHandsModel,
  DenyView,
} from '@lordos/sdk';
import { appNever } from '../../sdk/handsdeny.js';

// the three apps that turn the camera or the microphone on, as this desktop names them (never5, fullWarnCapture): the
// person's own at every level (sdk/handsdeny.js CAPTURE_APPS)
const captureNames = (tr) => ({ camera: tr('apps.camera'), studio: tr('apps.studio'), recorder: tr('apps.recorder') });
import { useEffect, useState } from 'react';
import { ALMA_STEPS_MAX } from '../../sdk/almahandsmodel.js';
import { almaHandsModel } from '../../sdk/almahands.js';
import { Section, SettingRow, ValueRow, Note, Actions, tint } from './ui.jsx';
import { subPage } from './subpage.js';
import { handsLast } from './handsnav.js';
import { HandsInstalled, HandsAvailable, skillCountLabel } from './HandsSkills.jsx';
import { HANDS_NAV, HANDS_LABEL, HANDS_GROUP, HANDS_SKILL_PAGES, handsPageOf, handsPlace, handsConnected, handsClientsOf, handsLevelOptions } from './handspagemodel.js';

// the commands the Claude Code page shows, each with Copy (docs/HANDS.md): -s user adds lordos-mcp for every project,
// not only the folder the command runs in
const HANDS_MCP_ADD = 'claude mcp add -s user lordos-mcp -- lordos-mcp';
const HANDS_MCP_QA = 'lordos-mcp --headless notes';
// what the audit trail's settings offer: days kept, and MiB (hands/handsaudit.h holds the bounds)
const AUDIT_DAYS = [7, 30, 90, 365], AUDIT_MB = [16, 64, 256, 1024];
const PAUSED_AMBER = '#ffb020';
// the column's width, and the window's below which the column becomes chips over the page (Settings' own sidebar and
// a readable page beside it)
const HANDS_COLUMN_W = 232;
const HANDS_COLUMN_AT = 860;
export const useHandsColumn = () => !useNarrow(HANDS_COLUMN_AT);

const go = (page) => subPage.set(handsPlace(page));
const back = () => subPage.set(null);

// who is on the other end of a connection, as lord-server read it (reported, never an identity): how it was let in
// (the grant's token, or the person's answer), the program that started it and the terminal it came from
function clientVia(tr, c) {
  const p = handsPeerOf(c.via);
  const parts = [tr(c.token ? 'hands.settings.viaToken' : 'hands.settings.viaPrompt')];
  // the whole path of the program that started it, as lord-server read it: what gives a token connection its kind is
  // that program's file name, and any program can be named "claude", so the person sees where it really is
  const parent = typeof c.parent === 'string' && c.parent.startsWith('/') ? c.parent.slice(0, 200) : p.parent;
  if (parent) parts.push(tr('hands.settings.viaParent', { program: parent }));
  if (p.tty) parts.push(tr('hands.settings.viaTty', { tty: p.tty }));
  return parts.join(' · ');
}

// what an entry says at its end: Claude Code connected or not, Alma runs here, how many other programs are connected,
// how many apps declare skills
function navDetail(page, status, tr) {
  const n = handsConnected(status);
  if (page === 'claude') return tr(n.claude ? 'shell.cc.connected' : 'shell.cc.notConnected');
  if (page === 'alma') return tr('hands.nav.local');
  if (page === 'other') return n.other ? formatNumber(n.other, 0) : null;
  if (page === 'installed') return skillCountLabel();
  return null;
}

// ---- the column ----

// Drawn by index.jsx between Settings' sidebar and the page while a Hands page is shown in a wide window.
export function HandsColumn() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const st = useStore(handsStatus);
  const page = handsPageOf(useStore(subPage));
  return (
    <DenyView handsDeny="never" style={{ width: HANDS_COLUMN_W, backgroundColor: t.sidebarBg }}>
      <Hairline edge="end" />
      <ScrollView style={{ flex: 1, paddingHorizontal: 10, paddingTop: 4 }}>
        <View style={{ height: 8 }} />
        <SidebarItem icon={direction() === 'rtl' ? '›' : '‹'} label={tr('settings.section.ai')} onClick={back} />
        <View style={{ paddingHorizontal: 10, paddingTop: 12, paddingBottom: 2, gap: 2 }}>
          <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.name')}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, textAlign: 'start' }}>{tr('hands.nav.sub')}</Text>
        </View>
        {HANDS_NAV.map(([group, pages]) => (
          <View key={group}>
            <SectionTitle>{tr(HANDS_GROUP[group])}</SectionTitle>
            {pages.map((p) => <SidebarItem key={p} label={tr(HANDS_LABEL[p])} detail={navDetail(p, st, tr)} selected={p === page} onClick={() => go(p)} />)}
          </View>
        ))}
        <View style={{ height: 12 }} />
      </ScrollView>
    </DenyView>
  );
}

// A narrow window's column: the way back and the same entries, as chips that wrap (the Store's OriginChips look).
function HandsChips({ page }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const chip = (key, label, on, onClick) => (
    <View key={key} onClick={onClick} style={{ height: 26, paddingHorizontal: 12, borderRadius: 13, justifyContent: 'center', backgroundColor: on ? t.accent : t.hover }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: on ? '#fff' : t.text, whiteSpace: 'nowrap' }}>{label}</Text>
    </View>
  );
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6 }}>
      {chip('back', `${direction() === 'rtl' ? '›' : '‹'} ${tr('settings.section.ai')}`, false, back)}
      {HANDS_NAV.flatMap(([group, pages]) => pages.map((p) => chip(p, group === 'skills' ? `${tr(HANDS_GROUP.skills)} · ${tr(HANDS_LABEL[p])}` : tr(HANDS_LABEL[p]), p === page, () => go(p))))}
    </View>
  );
}

// ---- the grant: one draft for every page ----

function useHandsGrant() {
  useStore(settings);
  const st = useStore(handsStatus);
  useEffect(() => { refreshHands(); }, []);
  // the grant as lord-server holds it, and what the person is choosing here
  const persist = handsPersist(st);
  const stopped = useStore(handsStopped);
  const [draft, setDraft] = useState(null);
  const shown = draft || { on: persist.on, levels: persist.levels, almaUse: persist.almaUse, android: persist.android };
  const change = persist.lockable ? handsGrantChange(persist, shown) : null;
  const [refusal, setRefusal] = useState(0);
  useEffect(() => { setDraft(null); }, [persist.on, persist.levels.other, persist.levels.claude, persist.levels.alma, persist.almaUse, persist.android.claude, persist.android.other]);
  return {
    st, persist, shown, change, refusal,
    levels: shown.levels,
    setOn: (v) => { if (persist.lockable) setDraft({ ...shown, on: !!v }); else setHandsOn(v); },
    setLevel: (a, v) => setDraft({ ...shown, levels: { ...shown.levels, [a]: v } }),
    setAlmaUse: (v) => setDraft({ ...shown, almaUse: !!v }),
    setAndroid: (a, v) => setDraft({ ...shown, android: { ...shown.android, [a]: !!v } }),
    ask: () => setRefusal(confirmHands(shown)),
    cancel: () => { setDraft(null); setRefusal(0); if (closedByItself(handsConfirmResult.get())) handsConfirmResult.set(null); },
    // paused: the person's Stop or the panic key holds Hands (or it was paused for this session)
    paused: handsGrantPaused(st, stopped) || handsPausedNotice(st),
  };
}

// "Confirm this change with your password": on whichever page the person is while the draft differs from the grant
// the password prompt closed by itself (five minutes, the lock) before a password was sent: sdk/hands.jsx HandsConfirm
const closedByItself = (r) => !!(r && typeof r === 'object' && r.result === 'closed');
function HandsConfirmBox({ g }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const res = useStore(handsConfirmResult);
  if (!g.change || g.persist.pending) return null;
  return (
    <View style={{ gap: 8, padding: 12, borderRadius: t.groupRadius, border: `1px solid ${t.accent}`, backgroundColor: t.control }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.confirmTitle')}</Text>
      {g.refusal === -4 ? <Text style={{ fontSize: typeScale.caption, color: tint.error, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.confirmRefused')}</Text> : null}
      {g.refusal !== -4 && closedByItself(res) ? <Text style={{ fontSize: typeScale.caption, color: tint.error, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.confirmClosed')}</Text> : null}
      <View style={{ flexDirection: 'row', gap: 8 }}>
        <Button small primary label={tr('contacts.ok')} onClick={g.ask} />
        <Button small label={tr('shell.dialog.cancel')} onClick={g.cancel} />
      </View>
    </View>
  );
}

// An agent's level (docs/HANDS.md "Levels"): the person's ceiling for that kind of agent; a connection may ask for less
function HandsLevel({ g, agent, children }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { persist, levels } = g;
  return (
    <Section title={tr('hands.settings.levelsTitle')}>
      <View style={{ paddingVertical: 10, gap: 8 }}>
        <View style={{ flexDirection: 'row' }}>
          <Segmented small value={levels[agent]} onChange={(v) => { if (persist.lockable) g.setLevel(agent, v); }}
            options={handsLevelOptions(HANDS_LEVELS, agent, levels[agent], persist.lockable).map(([l, off]) => [l, tr(`hands.level.${l}`), off])} />
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr(persist.lockable ? 'hands.settings.levelsHint' : 'hands.settings.levelsSession')}</Text>
      </View>
      {children}
    </Section>
  );
}

// "Use Android apps" (docs/HANDS.md "Android apps"): part of the grant, changed with the password like a level; the apps
// answered "Always for this app", taken back here without it. The package is shown with the name the app gives itself.
function HandsAndroid({ g, agent }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { persist, shown } = g;
  if (!persist.lockable) return null;
  const apps = persist.androidApps.filter((a) => a.agent === agent);
  // at `full` an app asks once and its actions don't; at any other level the sentence is about `approve`
  const full = shown.levels[agent] === 'full';
  // an Android image that doesn't say which app draws each layer: no agent can act there, so it isn't offered. One left
  // on, or apps kept from another image, can still be taken back
  if (!persist.androidTold && !persist.android[agent] && !shown.android[agent] && !apps.length) return null;
  return (
    <Section title={tr('hands.settings.androidTitle')}>
      <SettingRow label={tr('hands.settings.android')} hint={tr('hands.settings.androidHint', { level: tr(full ? 'hands.level.full' : 'hands.level.approve') })}>
        <Toggle on={shown.android[agent]} onChange={(v) => g.setAndroid(agent, v)} />
      </SettingRow>
      {apps.length ? <Text style={{ paddingTop: 10, fontSize: typeScale.caption, fontWeight: 600, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.androidApps')}</Text> : null}
      {apps.map((a) => {
        const name = androidLabel(a.pkg);
        return (
          <SettingRow key={a.pkg} label={name ? `${name} · ${a.pkg}` : a.pkg} hint={tr(a.ask && !full ? 'hands.settings.androidAsks' : 'hands.settings.androidFree')}>
            <Button small label={tr('settings.ai.remove')} onClick={() => forgetHandsAndroid(agent, a.pkg)} />
          </SettingRow>
        );
      })}
    </Section>
  );
}

// "Connected now": the connections of one kind of agent, with the one Stop (it stops every agent and pauses Hands)
function HandsClients({ st, kind }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const clients = handsClientsOf(st, kind);
  return (
    <Section title={tr('hands.settings.clients')} accessory={clients.length ? <Button small destructive label={tr('hands.banner.stop')} onClick={stopHands} /> : null}>
      {clients.length ? clients.map((c) => (
        <View key={c.bus} style={{ paddingVertical: 8, gap: 2 }}>
          <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{`${c.name} · ${tr(`hands.state.${c.state}`)}`}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start', direction: 'ltr' }}>{c.exe || tr('hands.prompt.unknownProgram')}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{clientVia(tr, c)}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.actions', { count: c.actions || 0 })}</Text>
        </View>
      )) : <Text style={{ paddingVertical: 10, fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.noClients')}</Text>}
    </Section>
  );
}

// ---- the pages ----

function HandsClaude({ g }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const line = { fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' };
  return (
    <>
      <HandsLevel g={g} agent="claude" />
      <HandsAndroid g={g} agent="claude" />
      <Note>{tr('hands.settings.fullWarn')}</Note>
      <Note>{tr('hands.settings.fullWarnCapture', captureNames(tr))}</Note>
      <HandsClients st={g.st} kind="claude" />
      <Note>{tr('hands.settings.tokenHint')}</Note>
      <Section title={tr('hands.settings.howTitle')}>
        <View style={{ paddingVertical: 10, gap: 6 }}>
          <Text style={line}>{tr('hands.settings.how')}</Text>
          <CommandBlock text={HANDS_MCP_ADD} />
          <Text style={line}>{tr('hands.settings.qa')}</Text>
          <CommandBlock text={HANDS_MCP_QA} />
        </View>
      </Section>
    </>
  );
}

// Alma as a Hands client (docs/HANDS.md "Alma as a client"): the person's own switch, off by default, part of the
// grant: changed with their password like a level. While it is on, the button opens Alma's panel.
function HandsAlma({ g, onBrain }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { st, persist, shown } = g;
  // the installed model Alma's functions use (sdk/almahands.js), by its catalog name
  const id = almaHandsModel();
  const model = id ? (LLM_MODELS.find((m) => m.id === id) || {}).name || id : '';
  // the model measured for acting (sdk/llmcatalog.js `hands: 'recommended'`), with the memory it needs
  const best = llmHandsModel();
  const brainLink = <Text onClick={onBrain} style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.accent, whiteSpace: 'nowrap' }}>{tr('writing.settings.openBrain')}</Text>;
  return (
    <>
      <Section>
        <SettingRow label={tr('hands.settings.almaUse')} hint={tr('hands.settings.almaUseHint')}>
          {persist.lockable ? <Toggle on={shown.almaUse} onChange={g.setAlmaUse} /> : null}
        </SettingRow>
      </Section>
      {st.alma && st.alma.use && st.on ? (
        <Actions start><Button small label={tr('hands.settings.almaOpen')} onClick={() => openAlmaPanel()} /></Actions>
      ) : null}
      <HandsLevel g={g} agent="alma" />
      <Note>{tr('hands.alma.ceiling', { level: tr('hands.level.approve'), max: formatNumber(ALMA_STEPS_MAX, 0) })}</Note>
      <Section title={tr('sentinela.settings.model')}>
        {model ? <ValueRow label={model}>{brainLink}</ValueRow> : <SettingRow label={tr('hands.settings.almaNeedsModel')}>{brainLink}</SettingRow>}
        {best ? (
          <SettingRow label={tr('hands.settings.almaRecommended', { model: best.name })}
            hint={tr(best.id === id ? 'hands.settings.almaRecommendedInUse' : 'hands.settings.almaRecommendedHint', { size: formatBytes(best.ramMb * 1048576) })}>
            {best.id === id ? null : brainLink}
          </SettingRow>
        ) : null}
      </Section>
    </>
  );
}

function HandsOther({ g }) {
  const { t: tr } = useLocale();
  return (
    <>
      <HandsLevel g={g} agent="other" />
      <HandsAndroid g={g} agent="other" />
      <Note>{tr('hands.settings.fullWarn')}</Note>
      <Note>{tr('hands.settings.fullWarnCapture', captureNames(tr))}</Note>
      <HandsClients st={g.st} kind="other" />
    </>
  );
}

// the audit trail's settings (docs/HANDS.md "The audit trail"), the person's alone like the rest of these pages
function useHandsAudit(st) {
  const [audit, setAudit] = useState(() => handsAuditInfo());
  useEffect(() => { setAudit(handsAuditInfo()); }, [st.events, (st.clients || []).length, !!st.on]);
  const reload = () => setAudit(handsAuditInfo());
  const set = (patch) => { if (!audit) return; setHandsAudit({ inputs: audit.inputs, days: audit.days, mb: audit.mb, ...patch }); reload(); };
  return { audit, set, reload };
}

function HandsGeneral({ g }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { st, persist, shown, paused } = g;
  const { audit, set: auditSet } = useHandsAudit(st);
  const allow = handsAllowSaved();
  const motion = handsMotionSaved();
  // the apps an agent may be kept to: never one that no level opens (sdk/handsdeny.js NEVER_APPS: Passwords, and the
  // Camera, LordOS Studio and the Voice Recorder), which a tick here would only seem to allow
  const apps = listApps().filter((a) => !appNever(a.id)).map((a) => ({ id: a.id, name: appName(a) || a.name || a.id })).sort((a, b) => a.name.localeCompare(b.name));
  const toggleApp = (id, on) => setHandsAllow(on ? [...new Set([...allow, id])] : allow.filter((x) => x !== id));
  const list = (title, keys) => (
    <View style={{ flex: 1, minWidth: 240, gap: 4 }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
      {keys.map((k) => <Text key={k} style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.45, textAlign: 'start' }}>{`• ${tr(k, captureNames(tr))}`}</Text>)}
    </View>
  );
  return (
    <>
      {/* paused is the first thing the page says, with the way back: the same notice and Resume as where the banner
          was (sdk/hands.jsx HandsPausedBox; lord.hands.unhold, the person's only, no password) */}
      {paused ? (
        <HandsPausedBox style={{ padding: 14, borderRadius: 12, border: `2px solid ${PAUSED_AMBER}`, backgroundColor: t.control }}
          colors={{ title: t.text, text: t.textDim, button: PAUSED_AMBER, buttonText: '#2b2110', dot: PAUSED_AMBER }} />
      ) : null}
      <Section footer={tr(persist.lockable ? 'hands.settings.persist' : 'hands.settings.session')}>
        <SettingRow label={tr('hands.settings.toggle')} hint={tr('hands.settings.what')} labelStyle={{ fontWeight: 600 }}>
          <Toggle on={persist.lockable ? shown.on : !!st.on} onChange={g.setOn} />
        </SettingRow>
      </Section>
      {persist.nopassword && persist.stored ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, padding: 12, borderRadius: t.groupRadius, backgroundColor: t.control }}>
          {/* the account lost its password after Hands was turned on for good: that grant isn't in force, and turning it
              off needs no password (lord-server refuses anything but off or lower there) */}
          <Text style={{ flex: 1, fontSize: typeScale.caption, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{tr('errors.users.noPassword')}</Text>
          <Button small label={tr('cleaner.prefs.off')} onClick={() => { confirmHands({ on: false, levels: persist.levels, almaUse: false }); refreshHands(); }} />
        </View>
      ) : null}
      {/* how the agent's cursor moves (docs/HANDS.md "The agent's cursor"): like a person, or at once */}
      <Section>
        <SettingRow label={tr('hands.settings.motionTitle')} hint={tr(motion === 'machine' ? 'hands.settings.motionMachineHint' : 'hands.settings.motionHumanHint')}>
          <Segmented small value={motion} onChange={setHandsMotion}
            options={[['human', tr('hands.settings.motionHuman')], ['machine', tr('hands.settings.motionMachine')]]} />
        </SettingRow>
        {audit && audit.ready ? (
          <SettingRow label={tr('hands.settings.auditInputs')} hint={tr('hands.settings.auditInputsHint')}>
            <Toggle small on={!!audit.inputs} onChange={(v) => auditSet({ inputs: !!v })} accessibilityLabel={tr('hands.settings.auditInputs')} />
          </SettingRow>
        ) : null}
      </Section>
      <Section title={tr('hands.settings.allowTitle')} footer={allow.length ? tr('hands.settings.allowSome', { count: allow.length }) : tr('hands.settings.allowAll')}>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 10, paddingVertical: 12 }}>
          {apps.map((a) => <View key={a.id} style={{ width: 180 }}><Checkbox checked={allow.includes(a.id)} label={a.name} onChange={(v) => toggleApp(a.id, v)} /></View>)}
        </View>
      </Section>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.l, paddingHorizontal: spacing.xs }}>
        {list(tr('hands.settings.can'), ['hands.settings.can1', 'hands.settings.can2', 'hands.settings.can3', 'hands.settings.can4', 'hands.settings.can5'])}
        {list(tr('hands.settings.never'), ['hands.settings.never1', 'hands.settings.never2', 'hands.settings.never3', 'hands.settings.never4', 'hands.settings.never5'])}
      </View>
      <Note>{tr('hands.settings.stop')}</Note>
    </>
  );
}

// The audit trail (hands/handsaudit.h): read, filtered and exported in Logs → "Alma - Hands"; its settings here
function HandsAudit({ g }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { audit, set: auditSet, reload } = useHandsAudit(g.st);
  const [clearing, setClearing] = useState(false);
  const bytes = audit ? (audit.bytes.actions || 0) + (audit.bytes.reads || 0) + (audit.bytes.control || 0) : 0;
  return (
    <>
      {audit && audit.ready ? (
        <Section footer={tr('hands.settings.auditKeepHint')}>
          <SettingRow stack label={tr('hands.settings.auditDays')}>
            <Segmented small value={audit.days} onChange={(v) => auditSet({ days: v })}
              options={AUDIT_DAYS.map((d) => [d, tr('hands.settings.auditDaysN', { n: formatNumber(d, 0) })])} />
          </SettingRow>
          <SettingRow stack label={tr('hands.settings.auditSize')}>
            <Segmented small value={audit.mb} onChange={(v) => auditSet({ mb: v })}
              options={AUDIT_MB.map((m) => [m, formatBytes(m * 1024 * 1024)])} />
          </SettingRow>
        </Section>
      ) : null}
      <Actions start>
        <Button small label={tr('hands.settings.auditOpen')} onClick={() => wm.open('logs', { new: true, args: { source: 'hands' } })} />
        {audit && audit.ready ? <Button small destructive label={tr('hands.settings.auditClear')} onClick={() => setClearing(true)} /> : null}
        {audit ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.auditUse', { size: formatBytes(bytes) })}</Text> : null}
      </Actions>
      {clearing ? (
        <ConfirmDialog destructive handsDeny="never" title={tr('hands.settings.auditClearTitle')} detail={tr('hands.settings.auditClearDetail')}
          okLabel={tr('hands.settings.auditClearOk')} onCancel={() => setClearing(false)}
          onOk={() => { setClearing(false); clearHandsAudit(); reload(); }} />
      ) : null}
    </>
  );
}

// what a page says under its name, in one line (Available says it in its card)
const PAGE_SUB = { claude: 'hands.page.claude', alma: 'hands.page.alma', other: 'hands.page.other', installed: 'hands.page.installed', settings: 'hands.page.settings', audit: 'hands.settings.auditHint' };

// The page of a Hands place (AI.jsx draws it for "hands/…"): its name, one line about it, the change waiting for the
// person's password, and the page. onBrain: opens the Brain's page (the models).
export function HandsDetail({ place, onBrain }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const g = useHandsGrant();
  const column = useHandsColumn();
  const page = handsPageOf(place) || 'settings';
  // remembered while this Settings window is open: the Hands card comes back to the page shown last
  useEffect(() => { handsLast.set(page); }, [page]);
  const skills = HANDS_SKILL_PAGES.includes(page);
  return (
    <DenyView handsDeny="never" style={{ width: '100%', maxWidth: 720, alignSelf: 'center', gap: 16 }}>
      {column ? null : <HandsChips page={page} />}
      <View style={{ gap: 3, paddingHorizontal: spacing.xs }}>
        <Text style={{ fontSize: typeScale.title, fontWeight: 700, color: t.text, textAlign: 'start' }}>
          {skills ? `${tr(HANDS_GROUP.skills)} · ${tr(HANDS_LABEL[page])}` : tr(HANDS_LABEL[page])}</Text>
        {PAGE_SUB[page] ? <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr(PAGE_SUB[page])}</Text> : null}
      </View>
      <HandsConfirmBox g={g} />
      {page === 'claude' ? <HandsClaude g={g} /> : null}
      {page === 'alma' ? <HandsAlma g={g} onBrain={onBrain} /> : null}
      {page === 'other' ? <HandsOther g={g} /> : null}
      {page === 'installed' ? <HandsInstalled /> : null}
      {page === 'available' ? <HandsAvailable /> : null}
      {page === 'settings' ? <HandsGeneral g={g} /> : null}
      {page === 'audit' ? <HandsAudit g={g} /> : null}
    </DenyView>
  );
}
