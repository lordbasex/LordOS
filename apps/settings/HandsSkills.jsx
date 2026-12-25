// HandsSkills.jsx — Settings → Artificial intelligence → Hands → Skills (docs/HANDS.md "Its settings", "App skills").
//   Installed   a card per app that declares skills (its name, its actions in a line, how many, "from LordOS") and,
//               for the card chosen, a table: Action / How Alma does it / Type / Who uses it. "View the declaration"
//               shows the skills as JSON with Copy; "Export…" writes that JSON to the person's Downloads.
//   Available   said as it is: other developers' skills arrive with 1.0; and the names of LordOS's own apps that
//               declare none on purpose (person-only apps, the Terminal, capture and the like), with why.
// The list is read through the rule Alma's loop reads it with (sdk/almaskills.js declaredSkills + skillsOf, over the
// launcher's apps): the page can't show a skill Alma would not be given. It only shows and copies: no skill is edited,
// imported, switched or added here. Both pages are drawn inside HandsDetail's handsDeny 'never' (HandsPage.jsx) and each
// is a 'never' root of its own, being exported: an agent reads and presses none of it, wherever one is drawn
// (server/tests/hands_deny_test.mjs).
import {
  View, Text, Button, Markdown, useTheme, useLocale, useNarrow, fs, userDirs, clipboard, listApps, appName, formatNumber, spacing, typeScale, t as text, DenyView } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Section, Note, Actions } from './ui.jsx';
import { skillApps, skilllessApps, skillRows, skillSummary, skillsDeclaration, skillsMarkdown, skillExportPath } from './handspagemodel.js';

// the window's width below which a skill is a block of its own instead of a table's row (Settings' sidebar, Hands'
// column and four readable columns)
const SKILLS_TABLE_AT = 1080;
// what "Export…" says afterwards: Logs' own sentences for a file it saved ("Saved to {path}")
const SAVED = 'logs.exported', SAVE_FAILED = 'logs.exportFailed';
// the SDK's CommandBlock's own words (Settings' search does not find this page by them)
const COPY = 'shell.code.copy', COPIED = 'shell.code.copied';

// the apps that declare skills, in the desktop's language (the launcher's list, as Alma's loop takes it)
export const installedSkillApps = () => skillApps(listApps(), appName);
// what the column says at Installed: how many apps declare skills
export const installedSkillCount = () => installedSkillApps().length;

function SkillCard({ app, lang, selected, onClick }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const Icon = app.Icon;
  return (
    <View onClick={onClick} accessibilityLabel={app.name}
      style={{ width: 226, flexGrow: 1, maxWidth: 340, gap: 6, padding: 12, borderRadius: t.groupRadius, backgroundColor: t.control,
        border: `${selected ? 2 : 1}px solid ${selected ? t.accent : t.separator}`, margin: selected ? 0 : 1 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        {Icon ? <Icon size={26} /> : null}
        <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{app.name}</Text>
      </View>
      <Text style={{ fontSize: typeScale.caption, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{skillSummary(app, lang)}</Text>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>
        {`${tr('hands.settings.actions', { count: app.skills.length })} · ${tr('hands.skills.fromLordos')}`}</Text>
    </View>
  );
}

// "Only looks" or "Acts: asks first": what the skill's risk means for the person
function SkillType({ risk }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const write = risk === 'write';
  return (
    <View style={{ flexDirection: 'row' }}>
      <View style={{ paddingHorizontal: 8, paddingVertical: 2, borderRadius: 9, backgroundColor: t.hover, border: `1px solid ${write ? t.accent : t.separator}` }}>
        <Text style={{ fontSize: typeScale.caption, fontWeight: 600, color: write ? t.accent : t.textDim, textAlign: 'start' }}>{write ? tr('hands.skills.write') : tr('hands.skills.read')}</Text>
      </View>
    </View>
  );
}

// The chosen app's skills: a table in a wide window, a block per skill in a narrow one
function SkillTable({ app, lang }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const narrow = useNarrow(SKILLS_TABLE_AT);
  const rows = skillRows(app, lang, (key) => text(key));
  const head = { fontSize: typeScale.caption, fontWeight: 600, color: t.textDim, textAlign: 'start' };
  const title = { fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' };
  // the sentence is the one the model is given, in English with the controls' names as the screen has them
  const how = { fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.45, textAlign: 'start', direction: 'ltr' };
  const who = { fontSize: typeScale.caption, color: t.text, textAlign: 'start' };
  const COL = { action: { width: 140 }, how: { flex: 1, minWidth: 0 }, type: { width: 168 }, who: { width: 84 } };
  if (narrow) {
    return (
      <Section title={app.name} footer={tr('hands.skills.howNote')}>
        {rows.map((r) => (
          <View key={r.id} style={{ paddingVertical: 10, gap: 5 }}>
            <View style={{ flexDirection: 'row', alignItems: 'center', flexWrap: 'wrap', gap: 8 }}>
              <Text style={title}>{r.title}</Text>
              <SkillType risk={r.risk} />
            </View>
            <Text style={head}>{tr('hands.skills.colHow')}</Text>
            <Text style={how}>{r.how}</Text>
            <Text style={head}>{`${tr('hands.skills.colWho')}: ${tr('hands.settings.agentAlma')}`}</Text>
          </View>
        ))}
      </Section>
    );
  }
  return (
    <Section title={app.name} footer={tr('hands.skills.howNote')}>
      <View style={{ flexDirection: 'row', gap: 12, paddingVertical: 8 }}>
        <View style={COL.action}><Text style={head}>{tr('hands.skills.colAction')}</Text></View>
        <View style={COL.how}><Text style={head}>{tr('hands.skills.colHow')}</Text></View>
        <View style={COL.type}><Text style={head}>{tr('hands.skills.colType')}</Text></View>
        <View style={COL.who}><Text style={head}>{tr('hands.skills.colWho')}</Text></View>
      </View>
      {rows.map((r) => (
        <View key={r.id} style={{ flexDirection: 'row', gap: 12, paddingVertical: 10 }}>
          <View style={COL.action}><Text style={title}>{r.title}</Text></View>
          <View style={COL.how}><Text style={how}>{r.how}</Text></View>
          <View style={COL.type}><SkillType risk={r.risk} /></View>
          <View style={COL.who}><Text style={who}>{tr('hands.settings.agentAlma')}</Text></View>
        </View>
      ))}
    </Section>
  );
}

// The skills as a person reads them: Markdown made from the validated skills (handspagemodel.js skillsMarkdown), drawn
// with the SDK's own <Markdown> (headings, lists), and Copy copies that Markdown. Never a field: nothing here edits a
// skill. The JSON is the machine's form: "Export JSON".
function SkillDeclaration({ md }) {
  const json = md;
  const t = useTheme();
  const { t: tr } = useLocale();
  const [copied, setCopied] = useState(false);
  const timer = useRef(null);
  useEffect(() => () => clearTimeout(timer.current), []);
  useEffect(() => { setCopied(false); }, [json]);
  const copy = () => {
    try { clipboard.set(json); } catch (e) { return; }
    setCopied(true);
    clearTimeout(timer.current);
    timer.current = setTimeout(() => setCopied(false), 2000);
  };
  return (
    <View style={{ gap: 8, padding: 12, borderRadius: t.groupRadius, backgroundColor: t.control, border: `1px solid ${t.separator}` }}>
      <Markdown source={md} width={520} />
      <View style={{ flexDirection: 'row' }}>
        <Button small label={tr(copied ? COPIED : COPY)} onClick={copy} />
      </View>
    </View>
  );
}

// Skills → Installed
export function HandsInstalled() {
  const t = useTheme();
  const { t: tr, lang } = useLocale();
  const apps = installedSkillApps();
  const [picked, setPicked] = useState(null);
  const [shown, setShown] = useState(false);
  const [notice, setNotice] = useState(null);
  const app = apps.find((a) => a.id === picked) || apps[0] || null;
  const pick = (id) => { setPicked(id); setNotice(null); };
  if (!app) {
    return (
      <DenyView handsDeny="never" style={{ gap: 16 }}>
        <Section>
          <Text style={{ paddingVertical: 14, fontSize: typeScale.body, color: t.text, lineHeight: 1.45, textAlign: 'start' }}>{tr('hands.skills.none')}</Text>
        </Section>
      </DenyView>
    );
  }
  const md = skillsMarkdown(app, lang, tr, { type: tr('hands.skills.colType'), read: tr('hands.skills.read'), write: tr('hands.skills.write'), how: tr('hands.skills.colHow'), ways: tr('hands.skills.ways') });
  // "Export…": a copy in the person's Downloads, as <app-id>.skill.md (the readable form; "Export JSON": the
  // manifest's own, <app-id>.skill.json), never over a file that is there. Written by lord.fs like any file Settings
  // saves in the home folder (sdk/fs.js; lord-server checks the path).
  const write = fs.useWrite();
  const save = async (ext) => {
    const json = ext === 'json' ? skillsDeclaration(app) : md;
    const home = fs.home();
    let dir = '';
    try {
      dir = userDirs().downloads;
      try { fs.mkdir(dir); } catch (e) { /* it is there */ }
      const path = skillExportPath(dir, app.id, (p) => { try { return !!fs.stat(p); } catch (e) { return false; } }, ext);
      if (!path) { setNotice({ ok: false, text: tr(SAVE_FAILED, { error: dir.replace(home, '~') }) }); return; }
      await write(path, json);
      setNotice({ ok: true, text: tr(SAVED, { path: path.replace(home, '~') }) });
    } catch (e) { setNotice({ ok: false, text: tr(SAVE_FAILED, { error: String((e && e.message) || e) }) }); }
  };
  return (
    <DenyView handsDeny="never" style={{ gap: 16 }}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 10 }}>
        {apps.map((a) => <SkillCard key={a.id} app={a} lang={lang} selected={a.id === app.id} onClick={() => pick(a.id)} />)}
      </View>
      <SkillTable app={app} lang={lang} />
      <Actions start>
        <Button small label={shown ? tr('hands.skills.hide') : tr('hands.skills.view')} onClick={() => setShown(!shown)} />
        <Button small label={tr('hands.skills.export')} onClick={() => save('md')} />
        <Button small plain label={tr('hands.skills.exportJson')} onClick={() => save('json')} />
      </Actions>
      {notice ? <Note tone={notice.ok ? 'ok' : 'error'}>{notice.text}</Note> : null}
      {shown ? <SkillDeclaration md={md} /> : null}
    </DenyView>
  );
}

// Skills → Available: nothing to get yet, said as it is; and LordOS's own apps that declare no skill on purpose, with why
export function HandsAvailable() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const names = skilllessApps(listApps(), appName);
  return (
    <DenyView handsDeny="never" style={{ gap: 16 }}>
      <Section>
        <Text style={{ paddingVertical: 14, fontSize: typeScale.body, color: t.text, lineHeight: 1.45, textAlign: 'start' }}>{tr('hands.skills.more')}</Text>
      </Section>
      {names.length ? (
        <Section title={tr('hands.skills.without')}>
          <Text style={{ paddingTop: 12, fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.skills.withoutWhy')}</Text>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s, paddingVertical: 12 }}>
            {names.map((n) => (
              <View key={n} style={{ paddingHorizontal: 10, paddingVertical: 3, borderRadius: 11, backgroundColor: t.hover }}>
                <Text style={{ fontSize: typeScale.caption, color: t.text, textAlign: 'start' }}>{n}</Text>
              </View>
            ))}
          </View>
        </Section>
      ) : null}
    </DenyView>
  );
}

// the number the column shows at Installed (no number at Available)
export const skillCountLabel = () => { const n = installedSkillCount(); return n ? formatNumber(n, 0) : null; };
