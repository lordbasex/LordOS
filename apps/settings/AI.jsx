// Settings → Artificial intelligence (0.8.9.6.2): a store around Alma (docs/AI.md). At the top Alma with the chain of
// its pieces (Ear → Brain → Voice → Eyes → Hands, each ✓ when installed; the Hands when they are turned on) and "Talk
// to Alma", disabled until the Ear and Alma's own agent exist (Hands serves outside agents such as Claude Code); then a
// search with the filters All, Installed and one per capability (each with its count); "What Alma can do": the
// functions of the one brain with their level (✨ Writing, Sentinela and Hands work today and open their own pages; the
// others are "coming soon"); the capabilities as cards (Brain, Ear, Voice, Vision, Image; Vision counts its reading
// languages, Tesseract's OCR data, not models) and one row of each; a
// capability's own page ("‹ Artificial intelligence › Voice", Esc and the mouse's Back go back: subpage.js); a sheet
// per model (its size, memory, license, source, what uses it, "try it" where it really works, install, remove, use);
// and at the bottom the space the models take, where they run and the privacy note.
//
// Everything the page had before is here: the Voice capability page holds reading aloud (on/off, ❖Esc, the player, live
// speech, where speech is made, quality), the languages' models and voices with their recorded samples, downloaded and
// removed as signed lordos-voice-* packages (sdk/voicemanager.js), the voice used, and the person's own voices
// (PersonalVoice.jsx, CloneSheet below). The Brain holds the lordos-llm-* models and the engine (sdk/llmcatalog.js),
// chosen for Sentinela, whose page (Sentinela.jsx) opens from its function card or with { section: 'ai', page:
// 'sentinela' }. Vision is Tesseract (the confined lord-ocr helper) with Debian's language data. Image is Real-ESRGAN in
// the confined lord-upscale helper (sdk/upscale.js), its two models installed and removed as the lordos-ai-esrgan-*
// packages, tried on the sheet with "Enhance a picture…" (opened with { section: 'ai', page: 'img' }, as Files' "Get AI
// image tools…" does). The Ear is Whisper in the confined lord-stt helper (0.8.9.6.4; docs/VOICE.md "Dictation"), its
// three models installed and removed as the lordos-ai-whisper-* packages; Mail's Dictate uses the first installed of
// small, turbo and base. The pure parts are sdk/aistore.js.
import {
  View, Text, Image, Button, Toggle, Segmented, Dropdown, TextInput, SearchField, WindowSheet, useWindowSheetArea, FilePicker, ScrollView, Alma, useTheme, useLocale,
  tOptional, useSettings, useStore, useKeyboard, direction, media, admin, formatBytes, spacing, typeScale, settings,
  VOICE_DEFAULTS, speakAvailable, previewVoice, tryVoice, player as voicePlayer, VOICE_LANGS, voiceLabel, voicePackage, modelPackage, hasVoice,
  PREVIEWS_PACKAGE, scanVoices, installVoices, removeVoices, packagesFor, voiceConf, setVoiceConf, addOwnVoice, removeOwnVoice, ownVoiceName,
  takeName, errorText, fs, LLM_MODELS, packagesForModel, sentinelaEngine, sentinelaPrefs, setSentinelaPrefs, refreshSentinelaEngine, installLlm, setBrainBackend, setBrainThreads, Slider,
  removeLlm, almaReady, translateWithAlma, ENGINE_PACKAGE, writingChoice, writingEnabled, setWritingOn,
  upscaleModels, enhanceImage, openFileWithApps, dictationModels,
  Checkbox, CommandBlock, listApps, appName, handsStatus, setHandsOn, setHandsAllow, handsAllowSaved, openAlmaPanel, handsMotionSaved, setHandsMotion, stopHands, refreshHands, HANDS_LEVELS, HANDS_AGENTS, handsPersist, confirmHands, cancelHandsConfirm, handsStopped, handsGrantChange, handsGrantPaused, handsPausedNotice, HandsPausedBox, handsPeerOf, handsAuditInfo, setHandsAudit, clearHandsAudit, wm, ConfirmDialog, formatNumber,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import {
  CAPS, CAP_COLOR, CAP_ICON, FUNCTIONS, matchFunctions, llmFunctions, llmTryReady, LEVELS, AI_FILTERS, TESSDATA, ocrPackageOk, imagePackageOk, earPackageOk, tessCodes, ocrLangs, brainEntries, voiceEntries,
  eyeEntries, earEntries, imageEntries, almaState, filterEntries, filterCounts, groupByCap, capCard, modelBytes, sortForPage, voicePage,
  BRAIN_BACKENDS, brainBackend, brainWhere, brainThreads, brainCores,
} from '../../sdk/aistore.js';
import { Stack, Section, SettingRow, Note, Actions, tint } from './ui.jsx';
import { PersonalVoiceSheet } from './PersonalVoice.jsx';
import { SentinelaSettings } from './Sentinela.jsx';
import { subPage } from './subpage.js';

const BACKENDS = ['auto', 'cpu', 'gpu'];
const QUALITIES = ['auto', 'standard', 'hd'];
const CARD = 200, GAP = 12, FN_CARD = 190;
const SYS_VOICE = '/usr/share/lordos/voice', LLM_DIR = '/usr/share/lordos/llm', ESRGAN_DIR = '/usr/share/lordos/ai/esrgan';
const userVoice = () => `${fs.home()}/.local/share/lordos/voice`;
// the recorded samples (lordos-voice-previews), where say looks for them: the person's voice folder, then the system's
const hasPreviews = () => [userVoice(), SYS_VOICE].some((root) => { try { return !!fs.stat(`${root}/previews/es/lola.wav`); } catch (e) { return false; } });
// Tesseract's language data on this computer; ready: lord-ocr's English is there
function readTess() {
  let names = [];
  try { names = fs.list(TESSDATA, { hidden: false }).filter((e) => !e.dir).map((e) => e.name); } catch (e) { names = []; }
  const codes = tessCodes(names);
  return { codes, ready: codes.includes('eng') };
}
// as many columns of at least min px as fit, each stretched to share the width
const columns = (avail, min) => { const cols = Math.max(1, Math.floor((avail + GAP) / (min + GAP))); return { cols, w: Math.floor((avail - (cols - 1) * GAP) / cols) }; };
// "progress download <done> <total>" from the package engine (docs/PACKAGES.md)
const progressOf = (line) => { const m = /^progress download (\d+) (\d+)/.exec(String(line || '')); return m ? { done: Number(m[1]), total: Number(m[2]) } : null; };
const ocrNames = (list) => { if (!list.length || !list.every(ocrPackageOk)) throw new Error('not an OCR package'); return list.join(' '); };
const installOcr = (list, onP) => admin.run('pkg-install', ocrNames(list), (l) => { const p = progressOf(l); if (p && onP) onP(p); });
const removeOcr = (list) => admin.run('pkg-remove', ocrNames(list));
// Image's models (lordos-ai-esrgan-*), through the same package engine actions: only those packages
const imageNames = (list) => { if (!list.length || !list.every(imagePackageOk)) throw new Error('not an image model package'); return list.join(' '); };
const installImage = (list, onP) => admin.run('pkg-install', imageNames(list), (l) => { const p = progressOf(l); if (p && onP) onP(p); });
const removeImage = (list) => admin.run('pkg-remove', imageNames(list));
// the Ear's models (lordos-ai-whisper-*), the same way: only those packages
const earNames = (list) => { if (!list.length || !list.every(earPackageOk)) throw new Error('not a dictation model package'); return list.join(' '); };
const installEar = (list, onP) => admin.run('pkg-install', earNames(list), (l) => { const p = progressOf(l); if (p && onP) onP(p); });
const removeEar = (list) => admin.run('pkg-remove', earNames(list));

// The width of a box after layout (the page column narrows with the window), as the wallpaper gallery does.
function useWidth(ref, fallback) {
  const [w, setW] = useState(fallback);
  useEffect(() => {
    const measure = () => {
      const n = ref.current;
      if (!n) return;
      const x = Math.round(lord.getLayout(n.id)[2]);
      if (x > 0) setW((old) => (Math.abs(x - old) > 1 ? x : old));
    };
    measure();
    const id = setTimeout(measure, 60);
    return () => clearTimeout(id);
  });
  return w;
}

// a capability's icon, white (assets/ai/icons: <name>-96.png made from <name>-symbolic.svg by rsvg-convert, docs/AI.md)
function Icon({ name, size = 24 }) {
  return <Image src={`asset:ai/icons/${name}-96.png`} style={{ width: size, height: size }} />;
}
function IconTile({ cap, size = 44 }) {
  return (
    <View style={{ width: size, height: size, borderRadius: Math.round(size * 0.27), alignItems: 'center', justifyContent: 'center', backgroundColor: CAP_COLOR[cap] || '#5e5ce6' }}>
      <Icon name={CAP_ICON[cap] || 'brain'} size={Math.round(size * 0.55)} />
    </View>
  );
}

// NEW, COMING SOON, RECOMMENDED, IN USE and the functions' levels
function Tag({ label, tone }) {
  const t = useTheme();
  const bg = tone === 'accent' ? t.accent : tone === 'ok' ? 'rgba(48,209,88,0.22)' : tone === 'warn' ? 'rgba(255,159,10,0.22)' : tone === 'dark' ? 'rgba(0,0,0,0.55)' : 'rgba(142,142,147,0.35)';
  const fg = tone === 'ok' ? tint.ok : tone === 'warn' ? tint.warn : tone === 'accent' || tone === 'dark' ? '#fff' : t.text;
  return (
    <View style={{ paddingHorizontal: 5, height: 15, borderRadius: 4, justifyContent: 'center', backgroundColor: bg }}>
      <Text style={{ fontSize: 9, fontWeight: 700, color: fg, whiteSpace: 'nowrap' }}>{label}</Text>
    </View>
  );
}

function Link({ label, onClick }) {
  const t = useTheme();
  return <Text onClick={onClick} style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.accent, whiteSpace: 'nowrap' }}>{label}</Text>;
}

// A heading over cards (the cards sit on the page, not in a group box): its title, a note and an accessory at the end.
function Head({ title, sub, accessory }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, flexWrap: 'wrap', paddingHorizontal: spacing.xs }}>
      <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
      {sub ? <Text style={{ flex: 1, minWidth: 120, fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{sub}</Text> : <View style={{ flex: 1 }} />}
      {accessory || null}
    </View>
  );
}

// The filters as wrapping pills, each with its count.
function Chips({ value, options, onChange }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6 }}>
      {options.map(([id, label, count]) => {
        const on = id === value;
        return (
          <View key={id} focusable onClick={() => onChange(id)} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') onChange(id); }}
            style={{ flexDirection: 'row', alignItems: 'center', gap: 5, height: 28, paddingHorizontal: 11, borderRadius: 14,
              backgroundColor: on ? 'rgba(224,79,134,0.22)' : t.control, border: `1px solid ${on ? t.accent : 'transparent'}` }}>
            <Text style={{ fontSize: typeScale.callout, color: on ? t.text : t.textDim, whiteSpace: 'nowrap' }}>{label}</Text>
            <Text style={{ fontSize: typeScale.caption, fontWeight: 600, color: t.textDim, fontVariantNumeric: 'tabular-nums' }}>{String(count)}</Text>
          </View>
        );
      })}
    </View>
  );
}

// One model: a band in its capability's colour with its icon, the state at the bottom (✓ installed, ☁ downloads), its
// tags at the top, the download's progress along the band's edge; its name, a short description and its facts.
function ModelCard({ e, w, ctx }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(false);
  const percent = ctx.percentOf(e.id);
  const facts = [e.bytes ? formatBytes(e.bytes) : null, e.ramMb ? tr('settings.aiStore.ram', { size: formatBytes(e.ramMb * 1048576) }) : null, e.license || null].filter(Boolean);
  const dim = e.state === 'soon';
  return (
    <View focusable onClick={() => ctx.open(e)} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') ctx.open(e); }}
      onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: w, borderRadius: 12, overflow: 'hidden', border: `1px solid ${hover ? t.accent : t.separator}`, backgroundColor: hover ? t.hover : t.control }}>
      <View style={{ height: 78, alignItems: 'center', justifyContent: 'center', backgroundColor: CAP_COLOR[e.cap], opacity: dim ? 0.6 : 1 }}>
        <Icon name={CAP_ICON[e.cap]} size={32} />
        <View style={{ position: 'absolute', top: 7, insetInlineEnd: 7, flexDirection: 'row', gap: 4 }}>
          {e.inUse ? <Tag tone="dark" label={tr('settings.aiStore.tag.inUse')} /> : null}
          {e.recommended && !e.inUse ? <Tag tone="dark" label={tr('settings.aiStore.tag.recommended')} /> : null}
          {e.state === 'soon' ? <Tag tone="dark" label={tr('settings.aiStore.tag.soon')} /> : null}
        </View>
        {e.state === 'soon' || percent != null ? null : (
          <View style={{ position: 'absolute', bottom: 7, insetInlineStart: 7, width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center',
            backgroundColor: e.state === 'installed' ? tint.ok : 'rgba(0,0,0,0.45)' }}>
            <Text style={{ fontSize: 11, fontWeight: 700, color: e.state === 'installed' ? '#08240f' : '#fff' }}>{e.state === 'installed' ? '✓' : '☁'}</Text>
          </View>
        )}
        {percent != null ? (
          <View style={{ position: 'absolute', left: 0, right: 0, bottom: 0, height: 4, backgroundColor: 'rgba(0,0,0,0.4)', direction: 'ltr' }}>
            <View style={{ width: `${Math.max(2, percent)}%`, height: 4, backgroundColor: '#fff' }} />
          </View>
        ) : null}
      </View>
      <View style={{ padding: 10, paddingTop: 9, gap: 3 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{ctx.label(e)}</Text>
        <Text style={{ height: 30, overflow: 'hidden', fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, textAlign: 'start' }}>{ctx.desc(e)}</Text>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 5, marginTop: 4, height: 18, overflow: 'hidden' }}>
          {facts.map((f, i) => (
            <View key={i} style={{ paddingHorizontal: 6, height: 18, borderRadius: 5, justifyContent: 'center', backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.07)' : 'rgba(0,0,0,0.05)' }}>
              <Text style={{ fontSize: 10.5, color: t.textDim, whiteSpace: 'nowrap', fontVariantNumeric: 'tabular-nums' }}>{f}</Text>
            </View>
          ))}
        </View>
      </View>
    </View>
  );
}

function Grid({ list, avail, ctx }) {
  const { w } = columns(avail, CARD);
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: GAP }}>
      {list.map((e) => <ModelCard key={e.id} e={e} w={w} ctx={ctx} />)}
    </View>
  );
}

// ---- the top: Alma and its pieces ----

function AlmaHero({ st, width }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const narrow = width < 560;
  const arrow = direction() === 'rtl' ? '←' : '→';
  return (
    <View style={{ flexDirection: narrow ? 'column' : 'row', alignItems: narrow ? 'flex-start' : 'center', gap: 20, padding: 18, borderRadius: 14,
      border: `1px solid ${t.separator}`, background: t.mode === 'dark' ? 'linear-gradient(135deg, #2c2148, #241d33 55%, #2d1b2b)' : 'linear-gradient(135deg, #ece6ff, #f6f2fb 55%, #fbe9f1)' }}>
      <Alma pose={st.pose} size={140} />
      <View style={{ flex: 1, minWidth: 0, gap: 8 }}>
        <Text style={{ fontSize: typeScale.title, fontWeight: 700, color: t.text, textAlign: 'start' }}>{tr('settings.aiStore.alma.title')}</Text>
        <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.aiStore.alma.tagline')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('settings.aiStore.alma.acronym')}</Text>
        <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('settings.aiStore.alma.sub')}</Text>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 6, marginTop: 4 }}>
          {st.pieces.map((p, i) => (
            <View key={p.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
              {i ? <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{arrow}</Text> : null}
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, height: 28, paddingHorizontal: 10, borderRadius: 14, backgroundColor: t.control, border: `1px solid ${t.separator}` }}>
                <View style={{ width: 17, height: 17, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: p.ready ? tint.ok : 'transparent',
                  border: `1.5px solid ${p.ready ? tint.ok : t.textDim}` }}>
                  {p.ready ? <Text style={{ fontSize: 10, fontWeight: 700, color: '#062214' }}>✓</Text> : null}
                </View>
                <Text style={{ fontSize: typeScale.callout, color: t.text, whiteSpace: 'nowrap' }}>{tr(`settings.aiStore.piece.${p.id}`)}</Text>
                {p.soon ? <Text style={{ fontSize: 10, color: t.textDim, whiteSpace: 'nowrap' }}>{tr('settings.aiStore.soonShort')}</Text> : null}
              </View>
            </View>
          ))}
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('settings.aiStore.alma.ready', { ready: st.ready, total: st.total })}</Text>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s, marginTop: 2 }}>
          <Button primary small disabled={!st.canTalk} label={tr('settings.aiStore.alma.talk')} onClick={() => {}} />
          {!st.canTalk ? <Text style={{ flex: 1, minWidth: 200, fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, textAlign: 'start' }}>{tr('settings.aiStore.alma.talkSoon')}</Text> : null}
        </View>
      </View>
    </View>
  );
}

// ---- what Alma can do: the one brain's functions ----

const fnName = (f, tr) => (f.id === 'sentinela' ? tr('sentinela.name') : f.id === 'writing' ? tr('writing.name') : f.id === 'hands' ? tr('hands.name') : tr(`settings.aiStore.fn.${f.id}`));
const fnExample = (f, tr) => (f.id === 'writing' ? tr('writing.example') : f.id === 'hands' ? tr('hands.example') : tr(`settings.aiStore.fnExample.${f.id}`));

function FunctionCard({ f, w, on, onOpen }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(false);
  const level = LEVELS[f.level];
  const name = fnName(f, tr);
  return (
    <View focusable={!!onOpen} onClick={onOpen} onKeyDown={(ev) => { if (onOpen && (ev.key === 'Enter' || ev.key === ' ')) onOpen(); }}
      onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: w, minHeight: 116, padding: 12, gap: 6, borderRadius: 12, opacity: f.ready ? 1 : 0.72, justifyContent: 'space-between',
        border: `1px solid ${f.ready && on ? t.accent : hover && onOpen ? t.accent : t.separator}`, backgroundColor: hover && onOpen ? t.hover : t.control }}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{name}</Text>
        <Tag tone={level === 'read' ? 'ok' : level === 'admin' ? 'warn' : undefined} label={tr(`settings.aiStore.level.${level}`)} />
      </View>
      <Text style={{ height: 30, overflow: 'hidden', fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, textAlign: 'start' }}>{fnExample(f, tr)}</Text>
      {f.ready ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
          <Text style={{ flex: 1, fontSize: typeScale.caption, fontWeight: 600, color: on ? tint.ok : t.textDim, textAlign: 'start' }}>{tr(on ? 'settings.aiStore.fnOn' : 'settings.aiStore.fnOff')}</Text>
          <Text style={{ fontSize: typeScale.caption, fontWeight: 600, color: t.accent }}>{tr('settings.aiStore.fnSettings')}</Text>
        </View>
      ) : <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('settings.aiStore.soon')}</Text>}
    </View>
  );
}

// ---- a capability's card ----

function CapCard({ card, w, onOpen }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(false);
  return (
    <View focusable onClick={onOpen} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') onOpen(); }} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: w, padding: 12, gap: 8, borderRadius: 12, border: `1px solid ${hover ? t.accent : t.separator}`, backgroundColor: hover ? t.hover : t.control }}>
      <IconTile cap={card.cap} />
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr(`settings.aiStore.cap.${card.cap}`)}</Text>
        {card.soon ? <Tag label={tr('settings.aiStore.tag.soon')} /> : null}
      </View>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr(`settings.aiStore.tech.${card.cap}`)}</Text>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr(card.cap === 'eye' ? 'settings.aiStore.capMetaEye' : 'settings.aiStore.capMeta', { count: card.count, installed: card.installed })}</Text>
    </View>
  );
}

// "‹ Artificial intelligence › Voice": the first part goes back (so do Esc and the mouse's Back)
function Crumb({ here, onBack }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
      <View focusable onClick={onBack} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') onBack(); }}
        style={{ flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 8, paddingVertical: 4, marginInlineStart: -8, borderRadius: 6 }}>
        <Text style={{ fontSize: 17, color: t.accent, transform: direction() === 'rtl' ? 'scaleX(-1)' : undefined }}>‹</Text>
        <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.accent }}>{tr('settings.section.ai')}</Text>
      </View>
      <Text style={{ fontSize: typeScale.callout, color: t.textDim }}>›</Text>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{here}</Text>
    </View>
  );
}

function CapHeader({ cap }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 14, padding: 16, borderRadius: 12, border: `1px solid ${t.separator}`, backgroundColor: t.control }}>
      <IconTile cap={cap} size={52} />
      <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, flexWrap: 'wrap' }}>
          <Text style={{ fontSize: typeScale.largeTitle, fontWeight: 700, color: t.text, textAlign: 'start' }}>{tr(`settings.aiStore.cap.${cap}`)}</Text>
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr(`settings.aiStore.tech.${cap}`)}</Text>
        <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{tr(`settings.aiStore.capDesc.${cap}`)}</Text>
      </View>
    </View>
  );
}

// ---- a model's sheet ----

function Fact({ k, v }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', gap: spacing.m }}>
      <Text style={{ width: 92, fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{k}</Text>
      <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.caption, color: t.text, textAlign: 'start' }}>{v}</Text>
    </View>
  );
}
function Box({ title, children }) {
  const t = useTheme();
  return (
    <View style={{ padding: 14, gap: 8, borderRadius: 12, border: `1px solid ${t.separator}`, backgroundColor: t.control }}>
      {title ? <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text> : null}
      {children}
    </View>
  );
}

// "Try it" where it really works: listen to a voice, ask the brain to translate, read a picture's text, enhance a
// picture (and compare one before and after); nothing for what is coming soon.
function TryBox({ e, ctx }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [text, setText] = useState('');
  const [out, setOut] = useState('');
  const [busy, setBusy] = useState(false);
  const [picking, setPicking] = useState(false);
  useEffect(() => { setOut(''); setText(''); setBusy(false); }, [e.id]);
  const outBox = (s, placeholder) => (
    <View style={{ minHeight: 36, padding: 9, borderRadius: 8, backgroundColor: 'rgba(0,0,0,0.22)' }}>
      <Text style={{ fontSize: typeScale.caption, color: s ? t.text : t.textDim, lineHeight: 1.4, textAlign: 'start', userSelect: 'text' }}>{s || placeholder}</Text>
    </View>
  );
  if (e.kind === 'voiceLang' || e.kind === 'voiceVoice' || e.kind === 'voiceModel' || e.kind === 'ownVoice') {
    const L = VOICE_LANGS.find((x) => x.id === e.lang);
    const voice = e.kind === 'ownVoice' ? e.voice : e.voice || (L && L.own);
    return (
      <Box title={tr('settings.aiStore.try.listen')}>
        {L ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{`«${L.sample}»`}</Text> : null}
        <Actions start>
          {e.kind !== 'ownVoice' ? <Button small label={tr('settings.aiStore.try.sample')} disabled={!ctx.previews} onClick={() => previewVoice(e.lang, voice)} /> : null}
          <Button small label={tr('settings.ai.try')} disabled={!ctx.voiceReady(e)} onClick={() => tryVoice(e.lang, voice)} />
        </Actions>
        {!ctx.previews && e.kind !== 'ownVoice' ? <Note>{tr('settings.ai.previewsHint')}</Note> : null}
      </Box>
    );
  }
  if (e.kind === 'llm') {
    const eng = sentinelaEngine.get() || {};
    const can = llmTryReady({ installed: (eng.models || []).some((m) => m.id === e.model.id), engine: eng.available,
      sentinelaOn: sentinelaPrefs().on, writingChoice: writingChoice() });
    const go = async () => {
      if (!text.trim() || busy) return;
      setBusy(true);
      setOut('');
      const r = await translateWithAlma(text.trim(), { model: e.model.id });
      setBusy(false);
      setOut(r.ok ? r.text : errorText(r.error));
    };
    return (
      <Box title={tr('settings.aiStore.try.title')}>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('settings.aiStore.try.translate')}</Text>
        <View style={{ flexDirection: 'row', gap: spacing.s, alignItems: 'center' }}>
          <TextInput value={text} onChange={(v) => setText(v.slice(0, 400))} onSubmit={go} placeholder={tr('settings.aiStore.try.translateHint')} style={{ flex: 1, minWidth: 0 }} />
          <Button small primary disabled={!can || busy || !text.trim()} label={tr('settings.aiStore.try.translateDo')} onClick={go} />
        </View>
        {can ? outBox(busy ? tr('settings.aiStore.try.thinking') : out, tr('settings.aiStore.try.out')) : <Note>{tr('writing.brain.tryNeeds')}</Note>}
      </Box>
    );
  }
  if (e.kind === 'ocr' || e.kind === 'ocrLang') {
    const read = async (p) => {
      setPicking(false);
      const path = Array.isArray(p) ? p[0] : p;
      if (!path) return;
      setBusy(true);
      setOut('');
      try { setOut((await readPictureText(path.startsWith('/') ? path : `${fs.home()}/${path}`, ocrLangs(ctx.uiLang, ctx.tess.codes))).trim() || tr('settings.aiStore.try.ocrNone')); }
      catch (err) { setOut(errorText(err)); }
      setBusy(false);
    };
    return (
      <Box title={tr('settings.aiStore.try.title')}>
        <Actions start><Button small disabled={!ctx.tess.ready || busy} label={tr('settings.aiStore.try.ocr')} onClick={() => setPicking(true)} /></Actions>
        {outBox(busy ? tr('settings.aiStore.try.reading') : out, tr('settings.aiStore.try.ocrOut'))}
        {picking ? (
          <WindowSheet>
            <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>
              <FilePicker computer title={tr('settings.aiStore.try.ocr')} filter={/\.(png|jpe?g|webp|bmp|tiff?)$/i} onClose={() => setPicking(false)} onPick={read} />
            </View>
          </WindowSheet>
        ) : null}
      </Box>
    );
  }
  const compare = e.compare ? (
    <Box title={tr('settings.aiStore.try.compare')}>
      <View style={{ borderRadius: 8, overflow: 'hidden', direction: 'ltr' }}>
        <Image src="asset:ai/esrgan-compare.jpg" style={{ width: '100%', height: 150, objectFit: 'cover' }} />
      </View>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('settings.aiStore.try.compareHint')}</Text>
    </Box>
  ) : null;
  if (e.kind === 'upscale') return <View style={{ gap: 16 }}><EnhanceTry e={e} />{compare}</View>;
  if (e.compare) {
    return (
      <Box title={tr('settings.aiStore.try.compare')}>
        <View style={{ borderRadius: 8, overflow: 'hidden', direction: 'ltr' }}>
          <Image src="asset:ai/esrgan-compare.jpg" style={{ width: '100%', height: 150, objectFit: 'cover' }} />
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('settings.aiStore.try.compareHint')}</Text>
      </Box>
    );
  }
  return null;
}

// Image's "Try it": a picture chosen, enhanced with this model by lord-upscale (sdk/upscale.js), the new file saved next
// to it ("<name> (×4).png", never over anything); its progress, Cancel, and the result's path with Open.
function EnhanceTry({ e }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [picking, setPicking] = useState(false);
  const [pct, setPct] = useState(null);           // 0..100 while it runs
  const [out, setOut] = useState(null);           // { ok, text, path }
  const job = useRef(null);
  useEffect(() => () => { job.current?.cancel(); }, []);
  useEffect(() => { setOut(null); setPct(null); }, [e.id]);
  const ready = e.state === 'installed';
  const go = async (p) => {
    setPicking(false);
    const path0 = Array.isArray(p) ? p[0] : p;
    if (!path0 || job.current) return;
    const path = path0.startsWith('/') ? path0 : `${fs.home()}/${path0}`;
    setOut(null);
    setPct(0);
    const j = enhanceImage('settings', path, e.model, { onProgress: (x) => setPct(Math.floor((x || 0) * 100)) });
    job.current = j;
    const r = await j.promise;
    job.current = null;
    setPct(null);
    if (r.ok) {
      const where = tr(r.backend === 'vulkan' ? 'settings.aiStore.try.enhancedGpu' : 'settings.aiStore.try.enhancedCpu');
      setOut({ ok: true, path: r.path, text: tr('settings.aiStore.try.enhanced', { path: r.path, size: r.width && r.height ? `${r.width} × ${r.height}` : '?', where }) });
    } else setOut({ ok: false, text: r.code === 'cancelled' ? tr('settings.aiStore.try.enhanceCancelled') : errorText(r.code || 'media.upscaleFailed') });
  };
  return (
    <Box title={tr('settings.aiStore.try.title')}>
      <Actions start>
        <Button small disabled={!ready || pct != null} label={tr('settings.aiStore.try.enhance')} onClick={() => setPicking(true)} />
        {pct != null ? <Button small label={tr('settings.aiStore.try.cancel')} onClick={() => job.current?.cancel()} /> : null}
        {out && out.ok ? <Button small label={tr('settings.aiStore.try.open')} onClick={() => openFileWithApps(out.path, fs.basename(out.path))} /> : null}
      </Actions>
      {pct != null ? (
        <View style={{ gap: 4 }}>
          <View style={{ flexDirection: 'row', height: 6, borderRadius: 3, backgroundColor: 'rgba(0,0,0,0.25)', overflow: 'hidden' }}>
            <View style={{ width: `${Math.max(2, pct)}%`, height: 6, backgroundColor: t.accent }} />
          </View>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('settings.aiStore.try.enhancing', { pct })}</Text>
        </View>
      ) : null}
      <View style={{ minHeight: 36, padding: 9, borderRadius: 8, backgroundColor: 'rgba(0,0,0,0.22)' }}>
        <Text style={{ fontSize: typeScale.caption, color: out ? (out.ok ? t.text : tint.error) : t.textDim, lineHeight: 1.4, textAlign: 'start', userSelect: 'text' }}>
          {out ? out.text : tr(ready ? 'settings.aiStore.try.enhanceOut' : 'settings.aiStore.try.enhanceNeeds')}</Text>
      </View>
      {picking ? (
        <WindowSheet>
          <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>
            <FilePicker computer title={tr('settings.aiStore.try.enhance')} filter={/\.(png|jpe?g|webp|bmp|tiff?)$/i} onClose={() => setPicking(false)} onPick={go} />
          </View>
        </WindowSheet>
      ) : null}
    </Box>
  );
}

// a picture's text: decoded by lord-media, read by the confined lord-ocr helper (as Screenshots' "copy the text")
function readPictureText(path, langs) {
  return new Promise((resolve, reject) => {
    const img = media.image('settings', path);
    if (!img) { reject(new Error(tOptional('errors.media.imageUnreadable') || 'media.imageUnreadable')); return; }
    const off = media.on(img, (type, d) => {
      if (type !== 'ready' && type !== 'error') return;
      off();
      if (type === 'error') { media.close(img); reject(new Error(d.message || 'media.imageUnreadable')); return; }
      const id = media.crop(img, 0, 0, d.width, d.height);
      media.close(img);
      if (!id) { reject(new Error('media.imageUnreadable')); return; }
      media.ocr(id, langs || 'eng').then((s) => { media.close(id); resolve(String(s || '').replace(/\f/g, '').replace(/\n{3,}/g, '\n\n')); },
        (err) => { media.close(id); reject(err); });
    });
  });
}

function Sheet({ e, ctx, onClose }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  useKeyboard((ev) => { if (ev.key === 'Escape') onClose(); });
  // a sheet of this Settings window, over its content only (QA 0.8.9.6.2: in the shell's modal layer it stayed drawn
  // over Thunderbird and the launcher opened afterwards)
  const g = useWindowSheetArea();
  const W = g.w || 720, H = g.h || 560;
  const wide = W >= 760;
  const sw = Math.min(820, W - 32);
  const percent = ctx.percentOf(e.id);
  const busy = !!ctx.job;
  const installed = e.state === 'installed', soon = e.state === 'soon';
  const sub = [tr(`settings.aiStore.cap.${e.cap}`), tr(`settings.aiStore.tech.${e.cap}`), e.recommended ? tr('settings.aiStore.recommended') : null].filter(Boolean).join(' · ');
  // the brain's models: the functions that really use the model, from the list of functions, and Monitor's Investigate
  const used = e.cap === 'brain' && e.kind !== 'engine'
    ? tr('writing.brain.usedBy', { list: llmFunctions().map((f) => fnName(f, tr)).join(', ') })
    : tr(`settings.aiStore.used.${e.kind === 'engine' ? 'engine' : e.cap}`);
  const stateText = tr(soon ? 'settings.aiStore.state.soon' : installed ? 'settings.aiStore.state.installed' : 'settings.aiStore.state.cloud');
  const hint = tr(soon ? 'settings.aiStore.hint.soon' : installed ? 'settings.aiStore.hint.installed' : e.kind === 'ocrLang' ? 'settings.aiStore.hint.debian' : 'settings.aiStore.hint.cloud');
  const acts = ctx.actions(e);
  const facts = (
    <Box>
      <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.45, textAlign: 'start' }}>{ctx.desc(e)}</Text>
      <View style={{ gap: 5, marginTop: 4 }}>
        {e.bytes ? <Fact k={tr('settings.aiStore.fact.size')} v={formatBytes(e.bytes)} /> : null}
        {e.ramMb ? <Fact k={tr('settings.aiStore.fact.memory')} v={formatBytes(e.ramMb * 1048576)} /> : null}
        {e.license ? <Fact k={tr('settings.aiStore.fact.license')} v={e.license} /> : null}
        {e.source ? <Fact k={tr('settings.aiStore.fact.source')} v={e.source} /> : null}
        <Fact k={tr('settings.aiStore.fact.usedBy')} v={used} />
      </View>
    </Box>
  );
  const state = (
    <Box>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: installed ? tint.ok : soon ? tint.off : tint.warn }} />
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{e.inUse ? `${stateText} · ${tr('settings.ai.inUse')}` : stateText}</Text>
      </View>
      {percent != null ? (
        <View style={{ gap: 4 }}>
          <View style={{ height: 6, borderRadius: 3, backgroundColor: 'rgba(0,0,0,0.25)', overflow: 'hidden', direction: 'ltr' }}>
            <View style={{ width: `${Math.max(2, percent)}%`, height: 6, backgroundColor: t.accent }} />
          </View>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('settings.ai.downloading', { pct: percent })}</Text>
        </View>
      ) : null}
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{hint}</Text>
      {acts.length ? (
        <Actions start>
          {acts.map((a) => <Button key={a.id} small primary={a.primary} destructive={a.destructive} disabled={(a.needsIdle && busy) || a.disabled} label={a.label} onClick={a.run} />)}
        </Actions>
      ) : null}
      {ctx.msg ? <Note tone={ctx.msg.ok ? 'ok' : 'error'}>{ctx.msg.text}</Note> : null}
    </Box>
  );
  return (
    <WindowSheet>
      <View onClick={onClose} style={{ position: 'absolute', left: 0, top: 0, width: W, height: H, alignItems: 'center', justifyContent: 'center',
        backgroundColor: 'rgba(0,0,0,0.5)' }}>
        <View onClick={(ev) => ev?.stopPropagation?.()} style={{ width: sw, maxHeight: H - 32, borderRadius: 14, overflow: 'hidden',
          backgroundColor: t.windowBg, border: `1px solid ${t.separator}`, boxShadow: '0 16px 40px rgba(0,0,0,0.45)' }}>
          <ScrollView style={{ maxHeight: H - 34 }}>
            <View style={{ padding: 20, gap: 16 }}>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 16 }}>
                <IconTile cap={e.cap} size={64} />
                <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
                  <Text style={{ fontSize: typeScale.title, fontWeight: 700, color: t.text, textAlign: 'start' }}>{ctx.label(e)}</Text>
                  <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{sub}</Text>
                </View>
                <Link label={tr('settings.aiStore.close')} onClick={onClose} />
              </View>
              <View style={{ flexDirection: wide ? 'row' : 'column', gap: 16, alignItems: 'flex-start' }}>
                <View style={{ flex: wide ? 1.3 : undefined, width: wide ? undefined : '100%', minWidth: 0, gap: 16 }}>
                  {facts}
                  <TryBox e={e} ctx={ctx} />
                </View>
                <View style={{ flex: wide ? 1 : undefined, width: wide ? undefined : '100%', minWidth: 0 }}>{state}</View>
              </View>
            </View>
          </ScrollView>
        </View>
      </View>
    </WindowSheet>
  );
}

// ---- the Voice capability page: reading aloud, a language's models and voices, your own voices ----

function VoicePage({ ctx, avail }) {
  const { t: tr } = useLocale();
  const th = useTheme();
  const [s, set] = useSettings();
  const v = { ...VOICE_DEFAULTS, ...(s.voice || {}) };
  const put = (patch) => set({ voice: { ...(s.voice || {}), ...patch } });
  const [clone, setClone] = useState(null);        // 'record' | 'file' while the clone sheet is open
  useStore(voicePlayer);
  const { conf, lang, setLang, voiceView: vp } = ctx;
  const quality = QUALITIES.includes(conf.quality) ? conf.quality : 'auto';
  const own = vp.own;
  return (
    <View style={{ gap: 20 }}>
      <Section title={tr('settings.ai.voice')} footer={tr('settings.ai.voiceFooter')}>
        <SettingRow label={tr('settings.ai.readAloud')} hint={tr('settings.ai.readAloudHint')}>
          <Toggle small on={v.enabled} onChange={(enabled) => put({ enabled })} />
        </SettingRow>
        <SettingRow label={tr('settings.ai.shortcut')} hint={tr('settings.ai.shortcutHint')} disabled={!v.enabled}>
          <Toggle small on={v.shortcut} onChange={(shortcut) => v.enabled && put({ shortcut })} />
        </SettingRow>
        <SettingRow label={tr('settings.ai.player')} hint={tr('settings.ai.playerHint')} disabled={!v.enabled}>
          <Toggle small on={v.player} onChange={(player) => v.enabled && put({ player })} />
        </SettingRow>
        <SettingRow label={tr('settings.ai.liveSpeech')} hint={tr('settings.ai.liveSpeechHint')} disabled={!v.enabled}>
          <Toggle small on={v.liveSpeech} onChange={(liveSpeech) => v.enabled && put({ liveSpeech })} />
        </SettingRow>
        <SettingRow label={tr('settings.ai.backend')} hint={tr('settings.ai.backendHint')}>
          <Segmented small value={BACKENDS.includes(conf.backend) ? conf.backend : 'auto'} onChange={(b) => ctx.saveConf({ backend: b })}
            options={BACKENDS.map((b) => [b, tr(`settings.ai.backend.${b}`)])} />
        </SettingRow>
        <SettingRow label={tr('settings.ai.quality')} hint={tr('settings.ai.qualityHint')}>
          <Segmented small value={quality} onChange={(q) => ctx.saveConf({ quality: q })} options={QUALITIES.map((q) => [q, tr(`settings.ai.quality.${q}`)])} />
        </SettingRow>
      </Section>

      <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m, flexWrap: 'wrap' }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: th.text }}>{tr('settings.aiStore.language')}</Text>
        {/* seven languages don't fit a segmented control in every interface language: a pop-up */}
        <Dropdown value={lang} onChange={setLang} width={220} options={VOICE_LANGS.map((l) => [l.id, tr(`settings.ai.lang.${l.id}`)])} />
      </View>

      <Head title={tr('settings.ai.models')} sub={tr('settings.ai.modelsFooter')} />
      <Grid list={vp.models} avail={avail} ctx={ctx} />

      <Head title={tr(vp.hd ? 'settings.ai.voicesHd' : 'settings.ai.voicesStandard')} sub={tr('settings.ai.voicesFooter')} />
      {!ctx.previews ? (
        <Section>
          <SettingRow label={tr('settings.ai.previews')} hint={tr('settings.ai.previewsHint')}>
            {ctx.percentOf('previews') != null ? <Text style={{ fontSize: typeScale.caption, color: th.textDim }}>{tr('settings.ai.downloading', { pct: ctx.percentOf('previews') })}</Text>
              : <Button small label={tr('settings.ai.download')} disabled={!!ctx.job} onClick={() => ctx.run('previews', (onP) => installVoices([PREVIEWS_PACKAGE], onP))} />}
          </SettingRow>
        </Section>
      ) : null}
      <Grid list={sortForPage(vp.voices)} avail={avail} ctx={ctx} />

      <Head title={tr('settings.ai.own')} sub={tr('settings.ai.ownFooter')}
        accessory={(
          <View style={{ flexDirection: 'row', gap: spacing.s }}>
            <Button small primary label={tr('settings.ai.record')} onClick={() => setClone('record')} />
            <Button small label={tr('settings.ai.upload')} onClick={() => setClone('file')} />
          </View>
        )} />
      {own.length ? <Grid list={own} avail={avail} ctx={ctx} /> : <Note>{tr('settings.ai.ownEmpty')}</Note>}
      <Note>{speakAvailable() ? tr('settings.ai.privacy') : tr('settings.ai.notInstalled')}</Note>
      {clone ? (() => {
        const done = (name) => {
          setClone(null);
          if (name) { ctx.saveConf({ voices: { [lang]: name } }); ctx.setMsg({ ok: true, text: tr('settings.ai.clone.saved', { name }) }); }
          ctx.rescan();
        };
        return clone === 'record' ? <PersonalVoiceSheet lang={lang} onClose={done} /> : <CloneSheet lang={lang} onClose={done} />;
      })() : null}
    </View>
  );
}

// ---- the bottom: space, where the models run, privacy ----

function Footer({ ctx, width }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { w } = columns(width, 240);
  const used = modelBytes(ctx.sizes);
  // (0.8.9.6.2) where the Brain computes: the choice, and what the engine used (or will use)
  useStore(settings);
  const eng = useStore(sentinelaEngine) || {};
  const brainMode = brainBackend(settings.get());
  const where = brainWhere(eng.state, brainMode);
  // (0.8.9.6.2) the Brain's processor cores: 0 (automatic) .. the online cores
  const cores = brainCores(brainThreads(settings.get()), eng.state);
  useEffect(() => {
    const id = setInterval(() => refreshSentinelaEngine(), 5000);
    return () => clearInterval(id);
  }, []);
  const box = (title, children) => (
    <View style={{ width: w, padding: 14, gap: 8, borderRadius: 12, border: `1px solid ${t.separator}`, backgroundColor: t.control }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
      {children}
    </View>
  );
  const line = (s) => <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{s}</Text>;
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: GAP }}>
      {box(tr('settings.aiStore.foot.space'), (
        <>
          <View style={{ height: 7, borderRadius: 4, backgroundColor: 'rgba(0,0,0,0.22)', overflow: 'hidden', direction: 'ltr' }}>
            <View style={{ width: `${Math.min(100, Math.max(used ? 2 : 0, (used / (8 * 1024 * 1024 * 1024)) * 100))}%`, height: 7, backgroundColor: t.accent }} />
          </View>
          {line(ctx.sizes ? tr('settings.aiStore.foot.spaceUsed', { size: formatBytes(used) }) : tr('settings.aiStore.foot.measuring'))}
        </>
      ))}
      {box(tr('settings.aiStore.foot.where'), (
        <>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, flexWrap: 'wrap' }}>
            <Text style={{ fontSize: typeScale.caption, color: t.text }}>{tr('settings.aiStore.cap.voice')}</Text>
            <Segmented small value={BACKENDS.includes(ctx.conf.backend) ? ctx.conf.backend : 'auto'} onChange={(b) => ctx.saveConf({ backend: b })}
              options={BACKENDS.map((b) => [b, tr(`settings.ai.backend.${b}`)])} />
          </View>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, flexWrap: 'wrap' }}>
            <Text style={{ fontSize: typeScale.caption, color: t.text }}>{tr('settings.aiStore.cap.brain')}</Text>
            <Segmented small value={brainMode} onChange={(b) => setBrainBackend(b)}
              options={BRAIN_BACKENDS.map((b) => [b, tr(`settings.ai.backend.${b}`)])} />
          </View>
          {cores ? (
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, flexWrap: 'wrap' }}>
              <Text style={{ fontSize: typeScale.caption, color: t.text }}>{tr('settings.aiStore.foot.brainCores')}</Text>
              <Slider value={cores.value} min={0} max={cores.max} step={1} width={Math.max(100, Math.min(180, w - 60))} track="rgba(0,0,0,0.22)"
                onChange={(v) => { const n = Math.round(v); if (n !== cores.value) setBrainThreads(n); }} />
              <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr(`settings.aiStore.foot.${cores.label.key}`, cores.label.vars)}</Text>
            </View>
          ) : null}
          {cores ? line(tr('settings.aiStore.foot.brainCoresHint')) : null}
          {line(tr(`settings.aiStore.foot.${where.key}`, where.vars))}
          {line(tr('settings.aiStore.foot.brainHint'))}
          {line(tr('settings.aiStore.foot.eyeCpu'))}
        </>
      ))}
      {box(tr('settings.aiStore.foot.privacy'), line(tr('settings.aiStore.foot.privacyText')))}
    </View>
  );
}

// ---- Writing: ✨ AI on selected text (docs/AI.md "Writing"), off by default ----

function WritingPage({ ready, onBrain }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  useStore(settings);
  // on with a model unless turned off; the switch writes the person's choice, kept for good
  const on = writingEnabled(writingChoice(), ready);
  return (
    <View style={{ gap: 14 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, padding: 14, borderRadius: 12, border: `1px solid ${t.separator}`, backgroundColor: t.control }}>
        <Text style={{ fontSize: 24 }}>✨</Text>
        <View style={{ flex: 1, gap: 3 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('writing.settings.toggle')}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('writing.settings.what')}</Text>
        </View>
        <Toggle on={on} onChange={(v) => setWritingOn(v)} />
      </View>
      {!ready ? <Note tone="warn">{tr('writing.settings.noModel')}</Note> : null}
      {!ready ? <View style={{ flexDirection: 'row' }}><Link label={tr('writing.settings.openBrain')} onClick={onBrain} /></View> : null}
      <Note>{tr('writing.settings.privacy')}</Note>
      <Note>{tr('writing.settings.how')}</Note>
      <Note>{tr('writing.settings.terminal')}</Note>
    </View>
  );
}

// ---- Hands: an AI agent using this computer (docs/HANDS.md) ----
// The whole page is handsDeny 'never': an agent never reads it, clicks it or sees it in a screenshot at any level (`full`
// included), so it can't turn itself on, widen its allowlist, raise its own level, read the action log or answer for the
// person. On is for this session only (lord-server forgets it at the next login).

// the commands the Hands page shows, each with Copy (docs/HANDS.md): -s user adds lordos-mcp for every project, not only
// the folder the command runs in
// what the audit trail's settings offer: days kept, and MiB (hands/handsaudit.h holds the bounds)
const AUDIT_DAYS = [7, 30, 90, 365], AUDIT_MB = [16, 64, 256, 1024];
export const HANDS_MCP_ADD = 'claude mcp add -s user lordos-mcp -- lordos-mcp';
export const HANDS_MCP_QA = 'lordos-mcp --headless notes';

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

const PAUSED_AMBER = '#ffb020';
function HandsPage() {
  const t = useTheme();
  const { t: tr } = useLocale();
  useStore(settings);
  const st = useStore(handsStatus);
  useEffect(() => { refreshHands(); }, []);
  const allow = handsAllowSaved();
  const motion = handsMotionSaved();
  // (step 3) the grant as lord-server holds it, and what the person is choosing here: nothing changes until their
  // password confirms it in LordOS's own prompt (sdk/hands.jsx HandsConfirm). Where nothing can confirm (lockable false:
  // no root helper, or an account with no password) Hands is this session's only.
  const persist = handsPersist(st);
  const stopped = useStore(handsStopped);
  const [draft, setDraft] = useState(null);
  const shown = draft || { on: persist.on, levels: persist.levels, almaUse: persist.almaUse };
  const change = persist.lockable ? handsGrantChange(persist, shown) : null;
  const [refusal, setRefusal] = useState(0);
  useEffect(() => { setDraft(null); }, [persist.on, persist.levels.other, persist.levels.claude, persist.levels.alma, persist.almaUse]);
  const levels = shown.levels;
  const setOn = (v) => { if (persist.lockable) setDraft({ ...shown, on: !!v }); else setHandsOn(v); };
  const setLevel = (a, v) => setDraft({ ...shown, levels: { ...shown.levels, [a]: v } });
  const ask = () => setRefusal(confirmHands(shown));
  // paused: the person's Stop or the panic key holds Hands (or it was paused for this session): said first on the page
  const paused = handsGrantPaused(st, stopped) || handsPausedNotice(st);
  // the audit trail (docs/HANDS.md "The audit trail"): read and exported in Logs; here only its settings, the person's
  // alone like the rest of this page: recording what agents type (off by default), how long and how much is kept, Clear
  const [audit, setAudit] = useState(() => handsAuditInfo());
  const [clearing, setClearing] = useState(false);
  useEffect(() => { setAudit(handsAuditInfo()); }, [st.events, (st.clients || []).length, !!st.on]);
  const auditSet = (patch) => { if (!audit) return; setHandsAudit({ inputs: audit.inputs, days: audit.days, mb: audit.mb, ...patch }); setAudit(handsAuditInfo()); };
  const auditBytes = audit ? (audit.bytes.actions || 0) + (audit.bytes.reads || 0) + (audit.bytes.control || 0) : 0;
  const apps = listApps().map((a) => ({ id: a.id, name: appName(a) || a.name || a.id })).sort((a, b) => a.name.localeCompare(b.name));
  const toggleApp = (id, on) => setHandsAllow(on ? [...new Set([...allow, id])] : allow.filter((x) => x !== id));
  const clients = (st.clients || []).filter((c) => c.state !== 'free');
  const line = (k) => <Text key={k} style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.45, textAlign: 'start' }}>{`• ${tr(k)}`}</Text>;
  return (
    <View handsDeny="never" style={{ gap: 14 }}>
      {/* (2026-12-04) paused is the first thing the page says, with the way back: the same notice and Resume as where
          the banner was (sdk/hands.jsx HandsPausedBox; lord.hands.unhold, the person's only, no password) */}
      {paused ? (
        <HandsPausedBox style={{ padding: 14, borderRadius: 12, border: `2px solid ${PAUSED_AMBER}`, backgroundColor: t.control }}
          colors={{ title: t.text, text: t.textDim, button: PAUSED_AMBER, buttonText: '#2b2110', dot: PAUSED_AMBER }} />
      ) : null}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, padding: 14, borderRadius: 12, border: `1px solid ${t.separator}`, backgroundColor: t.control }}>
        <Text style={{ fontSize: 24 }}>🖐</Text>
        <View style={{ flex: 1, gap: 3 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.toggle')}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.what')}</Text>
        </View>
        <Toggle on={persist.lockable ? shown.on : !!st.on} onChange={setOn} />
      </View>
      <Note>{tr(persist.lockable ? 'hands.settings.persist' : 'hands.settings.session')}</Note>
      {persist.nopassword && persist.stored ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, padding: 12, borderRadius: 10, backgroundColor: t.control }}>
          {/* the account lost its password after Hands was turned on for good: that grant isn't in force, and turning it
              off needs no password (lord-server refuses anything but off or lower there) */}
          <Text style={{ flex: 1, fontSize: typeScale.caption, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{tr('errors.users.noPassword')}</Text>
          <Button small label={tr('cleaner.prefs.off')} onClick={() => { confirmHands({ on: false, levels: persist.levels, almaUse: false }); refreshHands(); }} />
        </View>
      ) : null}
      {change && !persist.pending ? (
        <View style={{ gap: 8, padding: 12, borderRadius: 10, border: `1px solid ${t.accent}`, backgroundColor: t.control }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.confirmTitle')}</Text>
          {refusal === -4 ? <Text style={{ fontSize: typeScale.caption, color: tint.error, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.confirmRefused')}</Text> : null}
          <View style={{ flexDirection: 'row', gap: 8 }}>
            <Button small primary label={tr('contacts.ok')} onClick={ask} />
            <Button small label={tr('shell.dialog.cancel')} onClick={() => { setDraft(null); setRefusal(0); }} />
          </View>
        </View>
      ) : null}
      <View style={{ gap: 4 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.can')}</Text>
        {['hands.settings.can1', 'hands.settings.can2', 'hands.settings.can3', 'hands.settings.can4', 'hands.settings.can5'].map(line)}
      </View>
      <View style={{ gap: 4 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.never')}</Text>
        {['hands.settings.never1', 'hands.settings.never2', 'hands.settings.never3', 'hands.settings.never4'].map(line)}
      </View>
      <Note>{tr('hands.settings.stop')}</Note>
      <View style={{ gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.allowTitle')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>
          {allow.length ? tr('hands.settings.allowSome', { count: allow.length }) : tr('hands.settings.allowAll')}</Text>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 10 }}>
          {apps.map((a) => <View key={a.id} style={{ width: 180 }}><Checkbox checked={allow.includes(a.id)} label={a.name} onChange={(v) => toggleApp(a.id, v)} /></View>)}
        </View>
      </View>
      {/* Alma as a Hands client (docs/HANDS.md "Alma as a client"): the person's own switch, off by default, part of the
          grant: changed with their password like a level. While it is on, the button opens Alma's panel */}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, padding: 12, borderRadius: 10, backgroundColor: t.control }}>
        <View style={{ flex: 1, gap: 3 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.almaUse')}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.almaUseHint')}</Text>
        </View>
        {persist.lockable ? <Toggle on={shown.almaUse} onChange={(v) => setDraft({ ...shown, almaUse: !!v })} /> : null}
      </View>
      {st.alma && st.alma.use && st.on ? (
        <View style={{ flexDirection: 'row' }}>
          <Button small label={tr('hands.settings.almaOpen')} onClick={() => openAlmaPanel()} />
        </View>
      ) : null}
      {/* the level of each kind of agent (docs/HANDS.md "Levels"): the person's ceiling; a connection may ask for less */}
      <View style={{ gap: 8 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.levelsTitle')}</Text>
        {HANDS_AGENTS.map((a) => (
          <View key={a} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, flexWrap: 'wrap' }}>
            <Text style={{ width: 150, fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>
              {tr(a === 'claude' ? 'hands.settings.agentClaude' : a === 'alma' ? 'hands.settings.agentAlma' : 'hands.settings.agentOther')}</Text>
            <Segmented small value={levels[a]} onChange={(v) => { if (persist.lockable) setLevel(a, v); }}
              options={HANDS_LEVELS.map((l) => [l, tr(`hands.level.${l}`), !persist.lockable && l !== levels[a]])} />
          </View>
        ))}
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr(persist.lockable ? 'hands.settings.levelsHint' : 'hands.settings.levelsSession')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.tokenHint')}</Text>
        <Note>{tr('hands.settings.fullWarn')}</Note>
      </View>
      {/* how the agent's cursor moves (docs/HANDS.md "The agent's cursor"): like a person, or at once */}
      <View style={{ gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.motionTitle')}</Text>
        <View style={{ flexDirection: 'row' }}>
          <Segmented small value={motion} onChange={setHandsMotion}
            options={[['human', tr('hands.settings.motionHuman')], ['machine', tr('hands.settings.motionMachine')]]} />
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>
          {tr(motion === 'machine' ? 'hands.settings.motionMachineHint' : 'hands.settings.motionHumanHint')}</Text>
      </View>
      <View style={{ gap: 6 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
          <Text style={{ flex: 1, fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.clients')}</Text>
          {clients.length ? <Button small destructive label={tr('hands.banner.stop')} onClick={stopHands} /> : null}
        </View>
        {clients.length ? clients.map((c) => (
          <View key={c.bus} style={{ padding: 10, gap: 2, borderRadius: 10, backgroundColor: t.control }}>
            <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{`${c.name} · ${tr(`hands.state.${c.state}`)}`}</Text>
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start', direction: 'ltr' }}>{c.exe || tr('hands.prompt.unknownProgram')}</Text>
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{clientVia(tr, c)}</Text>
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.actions', { count: c.actions || 0 })}</Text>
          </View>
        )) : <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.noClients')}</Text>}
      </View>
      {/* the audit trail (hands/handsaudit.h): read, filtered and exported in Logs → "Alma - Hands"; its settings here */}
      <View style={{ gap: 8 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.auditTitle')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.auditHint')}</Text>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, flexWrap: 'wrap' }}>
          <Button small label={tr('hands.settings.auditOpen')} onClick={() => wm.open('logs', { new: true, args: { source: 'hands' } })} />
          {audit ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('hands.settings.auditUse', { size: formatBytes(auditBytes) })}</Text> : null}
        </View>
        {audit && audit.ready ? (
          <View style={{ gap: 8 }}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
              <Toggle small on={!!audit.inputs} onChange={(v) => auditSet({ inputs: !!v })} accessibilityLabel={tr('hands.settings.auditInputs')} />
              <Text style={{ flex: 1, fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{tr('hands.settings.auditInputs')}</Text>
            </View>
            <Note>{tr('hands.settings.auditInputsHint')}</Note>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, flexWrap: 'wrap' }}>
              <Text style={{ width: 150, fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{tr('hands.settings.auditDays')}</Text>
              <Segmented small value={audit.days} onChange={(v) => auditSet({ days: v })}
                options={AUDIT_DAYS.map((d) => [d, tr('hands.settings.auditDaysN', { n: formatNumber(d, 0) })])} />
            </View>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, flexWrap: 'wrap' }}>
              <Text style={{ width: 150, fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{tr('hands.settings.auditSize')}</Text>
              <Segmented small value={audit.mb} onChange={(v) => auditSet({ mb: v })}
                options={AUDIT_MB.map((m) => [m, formatBytes(m * 1024 * 1024)])} />
            </View>
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.auditKeepHint')}</Text>
            <View style={{ flexDirection: 'row' }}>
              <Button small destructive label={tr('hands.settings.auditClear')} onClick={() => setClearing(true)} />
            </View>
          </View>
        ) : null}
        {clearing ? (
          <ConfirmDialog destructive handsDeny="never" title={tr('hands.settings.auditClearTitle')} detail={tr('hands.settings.auditClearDetail')}
            okLabel={tr('hands.settings.auditClearOk')} onCancel={() => setClearing(false)}
            onOk={() => { setClearing(false); clearHandsAudit(); setAudit(handsAuditInfo()); }} />
        ) : null}
      </View>
      <View style={{ gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('hands.settings.howTitle')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.how')}</Text>
        <CommandBlock text={HANDS_MCP_ADD} />
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('hands.settings.qa')}</Text>
        <CommandBlock text={HANDS_MCP_QA} />
      </View>
    </View>
  );
}

// ---- the page ----

// page: index.jsx turns { section: 'ai', page } into the sub-page; alert: the Sentinela alert to open
export function AISettings({ alert }) {
  const { t: tr, lang: uiLang } = useLocale();
  const t = useTheme();
  useStore(settings);
  const view = useStore(subPage);                      // a capability's page, 'sentinela', or null: the store
  const setView = (v) => subPage.set(v || null);
  const eng = useStore(sentinelaEngine);
  const [conf, setConf] = useState(voiceConf);
  const [scan, setScan] = useState(scanVoices);
  const [previews, setPreviews] = useState(hasPreviews);
  const [tess, setTess] = useState(readTess);
  const [ups, setUps] = useState(upscaleModels);   // Image's models lord-upscale finds
  const [ears, setEars] = useState(dictationModels);   // the Ear's models lord-stt finds
  const [sizes, setSizes] = useState(null);
  const [lang, setLang] = useState(() => (VOICE_LANGS.some((l) => l.id === uiLang) ? uiLang : 'es'));
  const [job, setJob] = useState(null);            // { key, done, total } while a package downloads
  const [msg, setMsg] = useState(null);            // { ok, text }
  const [query, setQuery] = useState('');
  const [filter, setFilter] = useState('all');
  const [sheet, setSheet] = useState(null);        // the id of the entry whose sheet is open
  const pageRef = useRef(null);
  const width = useWidth(pageRef, 680);
  useKeyboard((ev) => { if (ev.key === 'Escape' && view && !sheet) setView(null); });
  const measure = () => {
    const dirs = { voiceSys: SYS_VOICE, voiceUser: userVoice(), llm: LLM_DIR, ocr: TESSDATA, esrgan: ESRGAN_DIR };
    Promise.all(Object.entries(dirs).map(([k, p]) => fs.duAsync(p, 4000).then((r) => [k, r && typeof r.size === 'number' ? r.size : 0], () => [k, 0])))
      .then((pairs) => setSizes(Object.fromEntries(pairs)));
  };
  useEffect(() => { refreshSentinelaEngine(); measure(); }, []);

  const p = sentinelaPrefs();
  const installedLlm = new Set((eng.models || []).map((m) => m.id));
  const chosen = p.model && installedLlm.has(p.model) ? p.model : null;
  const rescan = () => { setScan(scanVoices()); setPreviews(hasPreviews()); setTess(readTess()); setUps(upscaleModels()); setEars(dictationModels()); refreshSentinelaEngine(); measure(); };
  const saveConf = (patch) => { try { setConf(setVoiceConf(patch)); } catch (e) { setMsg({ ok: false, text: e.message }); } };
  const run = async (key, fn) => {
    if (job) return;
    setMsg(null);
    setJob({ key, done: 0, total: 0 });
    try { await fn((pr) => setJob({ key, ...pr })); } catch (e) { setMsg({ ok: false, text: e.message || errorText(e) }); }
    setJob(null);
    rescan();
  };
  const percentOf = (key) => (job && job.key === key ? (job.total ? Math.floor((job.done * 100) / job.total) : 0) : null);
  const langName = (code) => tOptional(`languages.${code}`) || code;
  const ocrName = (e) => {
    const base = langName(e.locale.split('-')[0]);
    return e.locale === 'zh-Hans' || e.locale === 'zh-Hant' ? tr('settings.aiStore.scriptName', { language: base, script: tr(`settings.aiStore.script.${e.locale === 'zh-Hans' ? 'hans' : 'hant'}`) }) : base;
  };
  const label = (e) => {
    if (e.kind === 'voiceLang') return tr('settings.aiStore.voiceLangName', { language: tr(`settings.ai.lang.${e.lang}`), voice: voiceLabel(e.voice) });
    if (e.kind === 'voiceModel') return tr(`settings.ai.${e.q}`);
    if (e.kind === 'voiceVoice') return voiceLabel(e.voice);
    if (e.kind === 'ocrLang') return ocrName(e);
    return e.name;
  };
  const desc = (e) => {
    if (e.kind === 'voiceLang') return tr('settings.aiStore.desc.voiceLang', { voice: voiceLabel(e.voice) });
    if (e.kind === 'voiceModel') return tr(`settings.ai.${e.q}Hint`, { size: formatBytes(e.bytes) });
    if (e.kind === 'voiceVoice') return [tr(e.gender === 'f' ? 'settings.ai.female' : 'settings.ai.male'), e.inUse ? tr('settings.ai.inUse') : null].filter(Boolean).join(' · ');
    if (e.kind === 'ownVoice') return tr('settings.aiStore.desc.ownVoice');
    if (e.kind === 'ocrLang') return tr('settings.aiStore.desc.ocrLang', { language: ocrName(e) });
    return tr(`settings.aiStore.desc.${e.id.replace(/^[a-z]+:/, '').replace(/\./g, '_')}`);
  };

  const entries = [
    ...brainEntries(LLM_MODELS, eng, chosen),
    ...earEntries(ears),
    ...voiceEntries(VOICE_LANGS, scan, conf.voices || {}),
    ...eyeEntries(tess.ready, tess.codes),
    ...imageEntries(ups),
  ];
  const handsOn = !!useStore(handsStatus).on;
  const alma = almaState(entries, { handsOn });

  // what each sheet offers; a voice of the page's language, model or own voice as the old Voice page did
  const voiceReady = (e) => {
    const st = scan[e.lang] || {};
    if (e.kind === 'voiceVoice') return e.state === 'installed';
    return !!(st.standard || st.hd);
  };
  const removeLang = (lang_) => {
    const st = scan[lang_];
    const out = [];
    for (const hd of [false, true]) {
      if (!(hd ? st.hd : st.standard)) continue;
      out.push(modelPackage(lang_, hd), ...[...st.voices[hd ? 'hd' : 'standard']].filter((x) => hasVoice(x, hd, lang_)).map((x) => voicePackage(lang_, x, hd)));
    }
    return out.filter(Boolean);
  };
  const actions = (e) => {
    const A = [];
    const add = (id, lbl, fn, o = {}) => A.push({ id, label: lbl, run: fn, needsIdle: true, ...o });
    if (e.state === 'soon') return A;
    if (e.kind === 'llm') {
      if (e.state === 'installed') {
        if (!e.inUse) add('use', tr('settings.ai.use'), () => setSentinelaPrefs({ model: e.model.id }), { primary: true, needsIdle: false });
        add('remove', tr('settings.ai.remove'), () => run(e.id, async () => { await removeLlm([e.model.package]); if (p.model === e.model.id) setSentinelaPrefs({ model: null }); }), { destructive: true });
      } else {
        add('get', tr('settings.aiStore.install', { size: formatBytes(e.bytes) }), () => run(e.id, async (onP) => {
          await installLlm(packagesForModel(e.model.id, eng.available), onP);
          const v = refreshSentinelaEngine();
          if (!chosen && v.models.some((x) => x.id === e.model.id)) setSentinelaPrefs({ model: e.model.id });
        }), { primary: true });
      }
    } else if (e.kind === 'engine') {
      if (e.state !== 'installed') add('get', tr('settings.ai.download'), () => run(e.id, (onP) => installLlm([ENGINE_PACKAGE], onP)), { primary: true });
    } else if (e.kind === 'voiceLang') {
      const st = scan[e.lang] || {};
      const own = VOICE_LANGS.find((l) => l.id === e.lang).own;
      if (!st.standard) add('get', tr('settings.aiStore.install', { size: formatBytes(e.bytes) }), () => run(e.id, (onP) => installVoices(packagesFor(e.lang, own, false, scan), onP)), { primary: true });
      if (!st.hd) add('getHd', tr('settings.aiStore.installHd', { size: formatBytes(e.bytesHd) }), () => run(e.id, (onP) => installVoices(packagesFor(e.lang, own, true, scan), onP)));
      add('open', tr('settings.aiStore.openVoices'), () => { setSheet(null); setLang(e.lang); setView('voice'); }, { needsIdle: false });
      if (e.state === 'installed') add('remove', tr('settings.ai.remove'), () => run(e.id, () => removeVoices(removeLang(e.lang))), { destructive: true });
    } else if (e.kind === 'voiceModel') {
      const L = VOICE_LANGS.find((l) => l.id === e.lang);
      const hd = e.q === 'hd', st = scan[e.lang];
      if (e.state === 'installed') {
        add('remove', tr('settings.ai.remove'), () => run(e.id, () => removeVoices([modelPackage(e.lang, hd),
          ...[...st.voices[hd ? 'hd' : 'standard']].filter((x) => hasVoice(x, hd, e.lang)).map((x) => voicePackage(e.lang, x, hd))].filter(Boolean))), { destructive: true });
      } else add('get', tr('settings.aiStore.install', { size: formatBytes(e.bytes) }), () => run(e.id, (onP) => installVoices(packagesFor(e.lang, L.own, hd, scan), onP)), { primary: true });
    } else if (e.kind === 'voiceVoice') {
      if (e.state === 'installed') {
        if (!e.inUse) add('use', tr('settings.ai.use'), () => saveConf({ voices: { [e.lang]: e.voice } }), { primary: true, needsIdle: false });
        add('remove', tr('settings.ai.remove'), () => run(e.id, () => removeVoices([voicePackage(e.lang, e.voice, e.hd)])), { destructive: true });
      } else {
        const need = packagesFor(e.lang, e.voice, e.hd, scan);
        const L = VOICE_LANGS.find((l) => l.id === e.lang);
        add('get', tr('settings.ai.downloadSize', { size: formatBytes(e.bytes) }), () => run(e.id, (onP) => installVoices(need, onP)), { primary: true });
        if (need.length > 1) A.push({ id: 'needs', label: tr('settings.ai.needsModel', { size: formatBytes(L.mb[e.hd ? 'hd' : 'standard'] * 1e6) }), run: () => {}, disabled: true });
      }
    } else if (e.kind === 'ownVoice') {
      if (!e.inUse) add('use', tr('settings.ai.use'), () => saveConf({ voices: { [e.lang]: e.voice } }), { primary: true, needsIdle: false });
      add('remove', tr('settings.ai.remove'), () => {
        try {
          removeOwnVoice(e.voice);
          if (e.inUse) saveConf({ voices: { [e.lang]: VOICE_LANGS.find((l) => l.id === e.lang).own } });
          setSheet(null);
          rescan();
        } catch (err) { setMsg({ ok: false, text: err.message }); }
      }, { destructive: true, needsIdle: false });
    } else if (e.kind === 'stt') {
      if (e.state === 'installed') add('remove', tr('settings.ai.remove'), () => run(e.id, () => removeEar([e.package])), { destructive: true });
      else add('get', tr('settings.aiStore.install', { size: formatBytes(e.bytes) }), () => run(e.id, (onP) => installEar([e.package], onP)), { primary: true });
    } else if (e.kind === 'upscale') {
      if (e.state === 'installed') add('remove', tr('settings.ai.remove'), () => run(e.id, () => removeImage([e.package])), { destructive: true });
      else add('get', tr('settings.aiStore.install', { size: formatBytes(e.bytes) }), () => run(e.id, (onP) => installImage([e.package], onP)), { primary: true });
    } else if (e.kind === 'ocrLang') {
      if (e.state === 'installed') add('remove', tr('settings.ai.remove'), () => run(e.id, () => removeOcr([e.package])), { destructive: true });
      else add('get', tr('settings.aiStore.install', { size: formatBytes(e.bytes) }), () => run(e.id, (onP) => installOcr([e.package], onP)), { primary: true });
    }
    return A;
  };

  // the Voice page's cards for the language chosen there: its two models, its voices (of the quality reading uses), your own voices
  const voiceView = (() => {
    const L = VOICE_LANGS.find((l) => l.id === lang);
    const vp = voicePage(L, scan[lang], QUALITIES.includes(conf.quality) ? conf.quality : 'auto', (conf.voices && conf.voices[lang]) || L.own, scan.own);
    return { ...vp, own: vp.own.map((e) => ({ ...e, license: tr('settings.aiStore.yours') })) };
  })();
  const voiceList = [...voiceView.models, ...voiceView.voices, ...voiceView.own];
  const ctx = {
    job, msg, setMsg, run, percentOf, label, desc, actions, previews, voiceReady, tess, uiLang, conf, saveConf, scan, lang, setLang, rescan, sizes, voiceView,
    open: (e) => { setMsg(null); setSheet(e.id); },
  };
  const sheetEntry = sheet ? entries.find((e) => e.id === sheet) || voiceList.find((e) => e.id === sheet) : null;
  const capName = (c) => tr(`settings.aiStore.cap.${c}`);
  const avail = width;

  let body;
  if (view === 'hands') {
    body = (
      <View style={{ gap: 20 }}>
        <Crumb here={tr('hands.name')} onBack={() => setView(null)} />
        <HandsPage />
      </View>
    );
  } else if (view === 'writing') {
    body = (
      <View style={{ gap: 20 }}>
        <Crumb here={tr('writing.name')} onBack={() => setView(null)} />
        <WritingPage ready={!!chosen || installedLlm.size > 0} onBrain={() => setView('brain')} />
      </View>
    );
  } else if (view === 'sentinela') {
    body = (
      <View style={{ gap: 20 }}>
        <Crumb here={tr('sentinela.name')} onBack={() => setView(null)} />
        <SentinelaSettings alertId={alert} />
      </View>
    );
  } else if (view && CAPS.includes(view)) {
    const list = sortForPage(entries.filter((e) => e.cap === view));
    body = (
      <View style={{ gap: 20 }}>
        <Crumb here={capName(view)} onBack={() => setView(null)} />
        <CapHeader cap={view} />
        {view === 'brain' ? <Note>{tr('settings.aiStore.brainNote')}</Note> : null}
        {view === 'voice' ? <VoicePage ctx={ctx} avail={avail} /> : <Grid list={list} avail={avail} ctx={ctx} />}
        {view === 'voice' ? (
          <>
            <Head title={tr('settings.aiStore.languages')} />
            <Grid list={list} avail={avail} ctx={ctx} />
          </>
        ) : null}
        {msg && !sheetEntry ? <Note tone={msg.ok ? 'ok' : 'error'}>{msg.text}</Note> : null}
      </View>
    );
  } else {
    const counts = filterCounts(entries, query, label, capName);
    const shown = filterEntries(entries, { filter, query, label, capName });
    const groups = groupByCap(shown);
    const perRow = columns(avail, CARD).cols;
    const fn = columns(avail, FN_CARD);
    const caps = columns(avail, 170);
    const plain = !query.trim() && filter === 'all';
    // a search finds functions too (Sentinela, Writing…), by their name and description in the person's language
    const fnFound = filter === 'all' ? matchFunctions(FUNCTIONS, query, (f) => fnName(f, tr), (f) => fnExample(f, tr)) : [];
    body = (
      <View style={{ gap: 20 }}>
        <AlmaHero st={alma} width={width} />
        <View style={{ gap: 10 }}>
          <SearchField value={query} onChange={setQuery} placeholder={tr('settings.aiStore.search')} style={{ width: '100%' }} />
          <Chips value={filter} onChange={setFilter}
            options={AI_FILTERS.map((f) => [f, f === 'all' || f === 'installed' ? tr(`settings.aiStore.filter.${f}`) : capName(f), counts[f]])} />
        </View>
        {plain || fnFound.length ? (
          <View style={{ gap: 10 }}>
            <Head title={tr('settings.aiStore.functions')} sub={tr('settings.aiStore.functionsSub')} />
            <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: GAP }}>
              {(plain ? FUNCTIONS : fnFound).map((f) => <FunctionCard key={f.id} f={f} w={fn.w} on={f.id === 'sentinela' ? p.on : f.id === 'writing' ? writingEnabled(writingChoice(), installedLlm.size > 0) : f.id === 'hands' ? !!handsStatus.get().on : false} onOpen={f.ready ? () => setView(f.id) : null} />)}
            </View>
          </View>
        ) : null}
        {plain ? (
          <View style={{ gap: 10 }}>
            <Head title={tr('settings.aiStore.capabilities')} sub={tr('settings.aiStore.capabilitiesSubOcr', { count: entries.filter((e) => e.cap !== 'eye').length, langs: entries.filter((e) => e.cap === 'eye').length })} />
            <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: GAP }}>
              {CAPS.map((c) => <CapCard key={c} card={capCard(c, entries)} w={caps.w} onOpen={() => setView(c)} />)}
            </View>
          </View>
        ) : null}
        {!groups.length && !fnFound.length ? (
          <Text style={{ paddingVertical: spacing.xl, fontSize: typeScale.callout, color: t.textDim, textAlign: 'center' }}>{tr('settings.aiStore.noMatch', { query: query.trim() })}</Text>
        ) : groups.map(([c, es]) => {
          const cut = query.trim() || filter !== 'all' ? es.length : perRow;
          const list = sortForPage(es);
          return (
            <View key={c} style={{ gap: 10 }}>
              <Head title={capName(c)} sub={tr(`settings.aiStore.tech.${c}`)}
                accessory={<Link label={es.length > cut ? tr('settings.aiStore.seeAll', { count: es.length }) : tr('settings.aiStore.open')} onClick={() => setView(c)} />} />
              <Grid list={list.slice(0, cut)} avail={avail} ctx={ctx} />
            </View>
          );
        })}
        {msg && !sheetEntry ? <Note tone={msg.ok ? 'ok' : 'error'}>{msg.text}</Note> : null}
        <Footer ctx={ctx} width={avail} />
      </View>
    );
  }
  return (
    <Stack>
      <View ref={pageRef} style={{ gap: 20 }}>{body}</View>
      {sheetEntry ? <Sheet e={sheetEntry} ctx={ctx} onClose={() => setSheet(null)} /> : null}
    </Stack>
  );
}

// ---- a voice from a recording the person already has (the guided recording is PersonalVoice.jsx) ----

const CACHE = '.cache/lordos/voice';
const MAX_MS = 30000;
const MIN_MS = 3000;

function CloneSheet({ onClose }) {
  const th = useTheme();
  const { t: tr } = useLocale();
  const [name, setName] = useState('');
  const [consent, setConsent] = useState(false);
  const [wav, setWav] = useState(null);           // the clip, a WAV in ~/.cache/lordos/voice
  const [picking, setPicking] = useState(true);
  const [err, setErr] = useState(null);
  const [busy, setBusy] = useState(false);
  useEffect(() => { for (const d of ['.cache', '.cache/lordos', CACHE]) { try { fs.mkdir(d); } catch (e) { /* there */ } } }, []);

  // any audio file → a WAV of its first 30 s (lord-media, sandboxed), checked for length
  const convert = async (path) => {
    setBusy(true);
    setErr(null);
    try {
      const info = await media.probe(path).catch(() => null);
      const ms = info && Number.isFinite(info.duration) && info.duration > 0 ? info.duration : null;   // milliseconds (lm_image.c)
      if (ms !== null && ms < MIN_MS) throw new Error(tr('settings.ai.clone.tooShort'));
      // a new name each time: lord-media never writes over a file, and a fixed one made the second try fail (and keep
      // the first clip)
      const out = `${fs.home()}/${CACHE}/${takeName('clone', Date.now(), 0)}`;
      const r = await media.transcode('settings', path, out, { format: 'wav', from: 0, to: MAX_MS });
      if (!r || !r.ok) throw new Error(r && r.error ? errorText(r.error) : tr('settings.ai.clone.failed'));
      setWav(out);
    } catch (e) { setErr(e.message || tr('settings.ai.clone.failed')); }
    setBusy(false);
  };
  const save = () => {
    const n = ownVoiceName(name);
    if (!n || !wav || !consent) return;
    try { addOwnVoice(n, wav); onClose(n); } catch (e) { setErr(e.message); }
  };

  return (
    <WindowSheet>
      <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, alignItems: 'center',
        justifyContent: 'center', backgroundColor: 'rgba(0,0,0,0.35)' }}>
        {picking ? (
          <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>
            <FilePicker title={tr('settings.ai.clone.pick')} filter={/\.(wav|mp3|m4a|ogg|oga|opus|flac|aac|webm)$/i}
              onClose={() => { setPicking(false); if (!wav) onClose(null); }} onPick={(p) => { setPicking(false); convert(Array.isArray(p) ? p[0] : p); }} />
          </View>
        ) : (
          <View style={{ width: 520, maxWidth: '94%', padding: 20, gap: spacing.m, borderRadius: 12, backgroundColor: th.windowBg,
            border: `1px solid ${th.separator}`, boxShadow: '0 16px 40px rgba(0,0,0,0.45)' }}>
            <Text style={{ fontSize: 15, fontWeight: 600, color: th.text }}>{tr('settings.ai.clone.titleFile')}</Text>
            <Text style={{ fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4 }}>{tr('settings.ai.clone.tips')}</Text>
            <Text style={{ fontSize: typeScale.caption, color: th.textDim, lineHeight: 1.4 }}>{tr('settings.ai.clone.format')}</Text>
            <View style={{ flexDirection: 'row', gap: spacing.s }}>
              <Button label={tr('settings.ai.clone.choose')} onClick={() => setPicking(true)} disabled={busy} />
            </View>
            {busy ? <Text style={{ fontSize: typeScale.caption, color: th.textDim }}>{tr('settings.ai.clone.converting')}</Text> : null}
            {wav ? <Text style={{ fontSize: typeScale.caption, color: '#30d158' }}>{tr('settings.ai.clone.ready')}</Text> : null}
            <TextInput value={name} onChange={(x) => setName(x.slice(0, 60))} placeholder={tr('settings.ai.clone.name')} />
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
              <Toggle small on={consent} onChange={setConsent} />
              <Text style={{ flex: 1, fontSize: typeScale.callout, color: th.text, lineHeight: 1.4 }}>{tr('settings.ai.clone.consent')}</Text>
            </View>
            <Text style={{ fontSize: typeScale.caption, color: th.textDim, lineHeight: 1.4 }}>{tr('settings.ai.clone.terms')}</Text>
            {err ? <Text style={{ fontSize: typeScale.callout, color: '#ff453a' }}>{err}</Text> : null}
            <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: spacing.s }}>
              <Button label={tr('settings.ai.clone.cancel')} onClick={() => onClose(null)} />
              <Button primary label={tr('settings.ai.clone.save')} disabled={!wav || !consent || !ownVoiceName(name) || busy} onClick={save} />
            </View>
          </View>
        )}
      </View>
    </WindowSheet>
  );
}
