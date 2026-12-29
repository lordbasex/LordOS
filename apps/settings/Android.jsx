// Settings → Android (LordOS-bridge docs/ANDROID.md §2, docs/PHASES.md A1 item 7 and "Android lifecycle", approved
// 2026-12-07; sdk/androidsys.js): the "Turn on Android apps" switch (the lordos-bridge-android package, the binder
// modules and LordOS's own Android images, each a closed admin action), what Android is doing now, when it stops by
// itself, the apps allowed to keep running in the background, the apps the person chose to stop when their last window closes
// (opt-in, so a messenger keeps its notifications; the two lists exclude each other), the microphone (off by default; person-only), the
// shared folder ~/Android, the space it takes and "Remove Android": its data deleted (it can't go to the Trash: it
// belongs to Android's own users), and for an administrator the images too. The person's ~/Android folder stays, and
// the dialog says so: it holds the protected ~/Android/From LordOS (fsops_protected), so it can't be moved.
// "Save in ~/Android" (2026-12-25, docs/ANDROID.md): the folders apps save in (Download, Pictures…) are the ones of
// ~/Android; person-only like the microphone, for the next start, with why when it couldn't be.
// Every switch here is the person's: lord.admin.request is refused to an AI agent's input, and the page is person-only.
// Graphics (docs/ANDROID-GPU.md): the graphics card (the default) or the processor, which one Android draws with now, why
// the card isn't used when it isn't, and trying again a card that didn't work.
// Debugging (adb) (docs/ANDROID-ADB.md): off by default, on only with the person's password (a secret field, read by
// lord-server), never saved, and never an agent's.
// microG (LordOS-bridge docs/proto/microg-eval.md, M1–M7, approved 2026-12-08): off by default; its card shows only
// when the Android store can install from microG's own source (sdk/microg.js), with the honest list of what works and
// what doesn't, a confirmation, and "Keep Android running for notifications" (M5) while it is on.
import {
  View, Text, useLocale, useTheme, useStore, Button, Toggle, ConfirmDialog, WindowSheet, errorText, wm, spacing, typeScale,
  admin, useSettings, fs, useLauncherApps, launchApp, direction, formatBytes, useSystemInfo,
  androidSys, refreshAndroidSys, androidSupported, androidOfferNow, ensureAndroid, androidInfo, androidTurnOnSize, turnOnAndroid, removeAndroid, stopAndroid, setAndroidMic, setAndroidGamepads, setAndroidGamepadSwap, androidGamepadsPresent, setAndroidVolume, androidVolumeNote, androidVolumeRestart, androidPrefs, setAndroidPrefs,
  ANDROID_IDLE_CHOICES, androidVersionLabel, microgAvailable, setMicrog, microgLeftoversNow, restartAndroid,
  DenyView, androidAdbReady, setAndroidAdb, holdAndroidAwake, PasswordField, usePassword,
  androidCamera, refreshAndroidCamera, setAndroidCamera, chooseAndroidCamera, androidCameraNote, androidCameraChoices, useCameras,
  androidNetRow, androidGpuPlan, setAndroidGpu, retryAndroidGpu, gpuInUse, gpuNote, gpuRestartNeeded,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Stack, Section, SettingRow, ValueRow, Note, Actions, Message, PopUp } from './ui.jsx';

const homeDir = () => { try { return lord.fs.home(); } catch (e) { return ''; } };
// a path reads left to right in every language, at the row's start
const exists = (p) => { try { return !!fs.stat(p); } catch (e) { return false; } };
const pathStyle = () => ({ direction: 'ltr', textAlign: direction() === 'rtl' ? 'right' : 'left' });

// Debugging (adb): the switch, what it lets a program do, and the password asked in place
function AdbSection({ st, busy, answer, setMsg }) {
  const { t: tr } = useLocale();
  const th = useTheme();
  const pw = usePassword();
  const [step, setStep] = useState(null);        // 'install' | 'start' | 'ask' | 'send'
  const held = useRef(null);                     // Android kept awake while the password is asked for
  const release = () => { held.current?.(); held.current = null; };
  useEffect(() => release, []);
  const fail = (e) => setMsg({ ok: false, text: errorText(e), at: 'adb' });
  const end = () => { release(); pw.clear(); setStep(null); };
  const turn = async (v) => {
    setMsg(null);
    if (!v) { if (st.adb) setAndroidAdb(0).catch(fail); else end(); return; }
    release();
    held.current = holdAndroidAwake();
    try { await androidAdbReady(setStep); setStep('ask'); } catch (e) { end(); fail(e); }
  };
  const go = () => {
    if (step !== 'ask' || !pw.filled || !pw.native) return;
    setStep('send');
    // a wrong password asks again
    setAndroidAdb(pw.take()).then(() => { end(); setMsg(null); }, (e) => { fail(e); pw.clear(); setStep('ask'); });
  };
  const asking = step === 'ask' || step === 'send';
  return (
    <Section title={tr('android.adb.title')} footer={tr('android.adb.warning')}>
      <SettingRow label={tr('android.adb.title')} hint={tr('android.adb.hint')} handsFinal>
        {/* not `pending`: that calls onChange later, when lord.hands.injecting() no longer says the click was an agent's */}
        <Toggle small handsDeny="never" on={st.adb || !!step} busy={!!busy || (!!step && step !== 'ask')} onChange={turn} />
      </SettingRow>
      {step === 'install' || step === 'start' ? <Note>{step === 'start' ? tr('android.settings.starting') : tr('store.job.install', { name: 'adb' })}</Note> : null}
      {asking ? (
        <DenyView handsDeny="never" style={{ marginVertical: spacing.s, padding: spacing.m, gap: spacing.s, borderRadius: 8, backgroundColor: 'rgba(255,159,10,0.14)' }}>
          <Text style={{ fontSize: typeScale.callout, color: th.text, textAlign: 'start', lineHeight: 1.4 }}>{tr('passwords.polkit.typeHere')}</Text>
          <View style={{ flexDirection: 'row', gap: spacing.s, alignItems: 'center' }}>
            <View style={{ flex: 1 }}><PasswordField field={pw} autoFocus onSubmit={go} onCancel={end} placeholder={tr('settings.users.password')} /></View>
            <Button small label={tr('android.settings.cancel')} onClick={() => { setMsg(null); end(); }} />
            <Button small primary label={tr('android.action.turnOn')} disabled={!pw.filled || !pw.native || step === 'send'} onClick={go} />
          </View>
        </DenyView>
      ) : null}
      {answer('adb')}
    </Section>
  );
}

// The camera for Android apps (sdk/androidcam.js, docs/ANDROID-CAMERA.md): the switch (the camera permission of
// "android", off until the person turns it on, 'never' for Hands), what is going on under it, and which camera
function AndroidCameraRows({ running }) {
  const { t: tr } = useLocale();
  const cam = useStore(androidCamera);
  const [err, setErr] = useState(null);
  useEffect(() => { refreshAndroidCamera(); }, [running]);
  const on = cam.why !== 'off';
  const set = (p) => { setErr(null); p.catch((e) => setErr({ ok: false, text: errorText(e) })); };
  const note = androidCameraNote(cam, { lendFailed: cam.lendFailed });
  return (
    <>
      <SettingRow label={tr('android.camera.label')} hint={tr('android.camera.hint')} handsFinal>
        <Toggle small handsDeny="never" on={on} onChange={(v) => set(setAndroidCamera(v))} />
      </SettingRow>
      {on ? <AndroidCameraPick chosen={cam.chosen} set={set} /> : null}
      {note ? <Note>{tr(note.key, note.params)}</Note> : null}
      {note && note.get ? (
        <Actions style={{ paddingVertical: spacing.s }}>
          <Button small label={tr('android.camera.get')} onClick={() => wm.open('store', { args: { page: 'lordos', native: 'studioCamera', nonce: Date.now() } })} />
        </Actions>
      ) : null}
      {err ? <Message msg={err} /> : null}
    </>
  );
}

// its own component: listing the cameras wakes them, so only while the switch is on; nothing to choose with only one
function AndroidCameraPick({ chosen, set }) {
  const { t: tr } = useLocale();
  const choices = androidCameraChoices(useCameras(), chosen);
  if (choices.length < 3 && !chosen) return null;
  return (
    <SettingRow label={tr('android.camera.which')}>
      <PopUp final value={chosen} onChange={(v) => set(chooseAndroidCamera(v))}
        options={choices.map((c) => [c.value, c.label || tr('android.camera.first')])} />
    </SettingRow>
  );
}

export function AndroidSettings() {
  const { t: tr } = useLocale();
  const th = useTheme();
  const [s] = useSettings();
  const info = useSystemInfo(60000);
  const isAdmin = admin.available() && !!info.admin;
  const st = useStore(androidSys);
  const prefs = androidPrefs(s);
  const [step, setStep] = useState(null);
  const [msg, setMsg] = useState(null);          // { ok, text, at }: said by the control it answers ('top' | 'apps' | 'mic' | 'adb' | 'gpu' | 'shared' | 'storage')
  const [pads, setPads] = useState(() => androidGamepadsPresent());   // null: this lord-droid has no controllers
  const [ask, setAsk] = useState(null);          // 'data' | 'all' | 'microgOn' | 'microgOff' while the confirmation shows
  const [mgStep, setMgStep] = useState(null);
  const [mgMsg, setMgMsg] = useState(null);      // the switch's outcome, said in its own card (QA: failures were silent)
  const [mgLeft, setMgLeft] = useState(() => microgLeftoversNow());
  const launcher = useLauncherApps({ all: true });
  const apps = launcher.filter((a) => String(a.id || '').startsWith('desktop:waydroid.'))
    .map((a) => ({ pkg: String(a.id).slice('desktop:waydroid.'.length), name: a.name, Icon: a.Icon,
      version: Number.isFinite(a.androidVersion) ? a.androidVersion : null }));
  useEffect(() => {
    refreshAndroidSys();
    const id = setInterval(() => { refreshAndroidSys(); setPads(androidGamepadsPresent()); }, 3000);
    return () => clearInterval(id);
  }, []);
  const on = st.installed && st.images;
  // what turning it on downloads and takes on disk, from the package engine's plan (read once while it is off)
  const [size, setSize] = useState(null);
  useEffect(() => { if (!on) setSize(androidTurnOnSize()); }, [on]);
  const turnOnHint = size ? tr('android.settings.turnOnHintSize', { download: formatBytes(size.download), size: formatBytes(size.installed) })
    : tr('android.settings.turnOnHint');
  // Android's own Settings app ("Android settings" in the launcher), opened like any Android app: Android starts or
  // thaws first (sdk/apps.js), then its window opens
  const ANDROID_SETTINGS = 'com.android.settings';
  const hasAndroidSettings = apps.some((a) => a.pkg === ANDROID_SETTINGS);
  const openAndroidApp = (pkg) => { setMsg(null); launchApp(`desktop:waydroid.${pkg}`); };
  // x86-64 only for now: elsewhere the switch stays off and says why (an Android already on keeps its other rows)
  const supported = androidSupported();
  // 'soon': no source carries lordos-bridge-android and it isn't installed (a release without Android, QA RC1-01): the
  // page says it is in development, with no switch that could only fail
  const offer = androidOfferNow(st);
  const home = homeDir();
  const shared = home ? `${home}/Android` : '';

  const turnOn = async () => {
    setMsg(null);
    try {
      await turnOnAndroid((k) => setStep(k));
      setMsg({ ok: true, text: tr('android.settings.ready'), at: 'top' });
    } catch (e) {
      setMsg({ ok: false, text: errorText(e), at: 'top' });
    } finally { setStep(null); }
  };
  // mode: 'on' | 'off' | 'update' | 'remove' — called in the click itself (setMicrog issues the store job before any await)
  const microg = async (mode) => {
    setAsk(null);
    setMgMsg(null);
    let o;
    try { o = await setMicrog(mode, setMgStep); } catch (e) { o = { ok: false, key: 'android.microg.failed', code: (e && e.code) || '' }; }
    setMgStep(null);
    setMgLeft(microgLeftoversNow());
    const why = o.code ? errorText(o.code) : '';
    const names = (o.leftovers || []).map((p) => tr(p === 'com.android.vending' ? 'android.microg.companion' : 'android.microg.services')).join(', ');
    setMgMsg({ ok: !!o.ok, text: tr(o.key, { apps: names }) + (why && !o.ok ? ` (${why})` : '') });
  };
  const remove = async () => {
    const all = ask === 'all';
    setAsk(null);
    setMsg(null);
    try {
      await removeAndroid(all);
      setMsg({ ok: true, text: tr('android.settings.removed'), at: 'storage' });
    } catch (e) { setMsg({ ok: false, text: errorText(e), at: 'storage' }); }
  };
  const openShared = () => {
    try { if (shared && !exists(shared)) fs.mkdir(shared); } catch (e) { /* Files says so */ }
    wm.open('files', { new: true, args: { path: shared, nonce: Date.now() } });
  };
  // "Run in the background" and "Stop when its window closes" exclude each other: turning one on turns the other off
  const toggleBackground = (pkg, v) => {
    const list = prefs.background.filter((p) => p !== pkg);
    setAndroidPrefs(v ? { background: [...list, pkg], stopOnClose: prefs.stopOnClose.filter((p) => p !== pkg) } : { background: list });
  };
  const toggleStop = (pkg, v) => {
    const list = prefs.stopOnClose.filter((p) => p !== pkg);
    setAndroidPrefs(v ? { stopOnClose: [...list, pkg], background: prefs.background.filter((p) => p !== pkg) } : { stopOnClose: list });
  };
  const gpu = androidGpuPlan(st);
  const drawing = gpuInUse(st);
  const gpuWhy = gpuNote(gpu);
  const cardName = (st.gpu && st.gpu.name) || '';
  const stateText = st.running ? (st.frozen ? tr('android.status.paused') : st.memoryMiB
    ? tr('android.status.runningMemory', { mb: String(st.memoryMiB) }) : tr('android.status.running')) : tr('android.settings.stopped');
  const busy = !!st.busy || !!step;
  // Android's network (lord-droid's net=): the row only while it runs; what to do when it has none
  const net = androidNetRow(st);
  const netText = net === 'on' ? tr('network.status.connected') : net === 'starting' ? tr('android.settings.starting') : net === 'offline' ? tr('cloud.state.offline')
    : net === 'blocked' ? tr('android.net.state.blocked') : tr('android.net.state.off');
  const volNote = androidVolumeNote({ st, on: st.volumeWanted });
  const volText = !volNote ? '' : volNote.key ? tr(volNote.key) : tr('android.volume.moving', { percent: String(volNote.moving) });
  const volRestart = androidVolumeRestart({ st, on: st.volumeWanted });
  const ver = androidVersionLabel(st.version);
  const versionText = ver ? tr(ver.key, ver.vars) : '—';
  // An answer is drawn beside what was pressed: at the page's end, "Nothing was removed" was below the fold (QA 0.8.10.3
  // R10). A place that is gone (Android removed) says it at the top.
  const places = { apps: on, mic: on, adb: on && st.adbSupported, gpu: on, shared: on, storage: st.installed || st.images };
  const msgAt = msg ? (places[msg.at] ? msg.at : 'top') : '';
  const answer = (at) => (msgAt === at ? <View key={`msg-${at}`} style={{ paddingVertical: at === 'top' ? 0 : spacing.s }}><Message msg={msg} /></View> : null);

  return (
    <Stack>
      <Section title={tr('android.settings.title')} footer={tr('android.settings.footer')}>
        {offer === 'soon' ? <ValueRow label={tr('android.settings.turnOn')} value={tr('store.soon')} /> : (
          <SettingRow label={tr('android.settings.turnOn')} hint={turnOnHint} handsFinal>
            <Toggle small pending on={on || !!step} disabled={busy || on || !supported || !admin.available()} onChange={(v) => { if (v) turnOn(); }} />
          </SettingRow>
        )}
        {offer === 'soon' ? <Note>{tr('android.settings.soon')}</Note> : null}
        {!supported && !on ? <Note>{tr('android.settings.needsPc')}</Note> : null}
        {step ? <Note>{tr(`android.settings.step.${step}`)}</Note> : null}
        {on ? <ValueRow label={tr('android.settings.state')} value={stateText} /> : null}
        {/* the installed images' version, stopped too (what lord-droid read from them at its last start); "—" until then */}
        {on ? <ValueRow label={tr('android.settings.imageVersion')} value={versionText} /> : null}
        {on && net ? <ValueRow label={tr('shell.cc.network')} value={netText} /> : null}
        {on && net === 'off' ? <Note>{tr('android.net.off')}</Note> : null}
        {on && st.running ? (
          <Actions style={{ paddingVertical: spacing.s }}>
            <Button small label={tr('android.status.stop')} disabled={busy} onClick={() => stopAndroid().catch((e) => setMsg({ ok: false, text: errorText(e), at: 'top' }))} />
          </Actions>
        ) : null}
        {/* stopped: start it here too (the same on-demand start as opening an Android app, sdk/androidsys.js) */}
        {on && !st.running ? (
          <Actions style={{ paddingVertical: spacing.s }}>
            <Button small label={tr('android.settings.start')} disabled={busy || !supported}
              onClick={() => { setMsg(null); ensureAndroid().catch((e) => setMsg({ ok: false, text: errorText(e), at: 'top' })); }} />
          </Actions>
        ) : null}
        {st.busy === 'starting' ? <Note>{tr('android.settings.starting')}</Note> : null}
        {on && hasAndroidSettings ? (
          <Actions style={{ paddingVertical: spacing.s }}>
            <Button small label={tr('android.settings.openAndroidSettings')} disabled={busy || !supported} onClick={() => openAndroidApp(ANDROID_SETTINGS)} />
          </Actions>
        ) : null}
      </Section>
      {answer('top')}
      {on ? (
        <Section title={tr('android.settings.appsTitle')}>
          {answer('apps')}
          {apps.length ? apps.map((a) => (
            <SettingRow key={a.pkg} label={a.name} icon={a.Icon ? <a.Icon size={22} /> : null}
              hint={a.version != null ? tr('android.settings.version', { v: String(a.version) }) : undefined}>
              <Actions>
                {/* Android's own App info for it (permissions, storage, notifications, open by default): person-only */}
                <Button small label={tr('android.settings.appInfo')} disabled={busy || !supported}
                  onClick={() => { setMsg(null); ensureAndroid().then(() => androidInfo(a.pkg), (e) => setMsg({ ok: false, text: errorText(e), at: 'apps' })); }} />
                <Button small label={tr('android.action.open')} disabled={busy || !supported} onClick={() => openAndroidApp(a.pkg)} />
              </Actions>
            </SettingRow>
          )) : <Note>{tr('android.settings.noApps')}</Note>}
        </Section>
      ) : null}
      {on ? (
        <Section title={tr('android.settings.whenTitle')} footer={tr('android.settings.whenFooter')}>
          <SettingRow label={tr('android.settings.idle')}>
            <PopUp value={prefs.idleMinutes} onChange={(v) => setAndroidPrefs({ idleMinutes: Number(v) })}
              options={ANDROID_IDLE_CHOICES.map((m) => [m, tr('android.settings.minutes', { count: m })])} />
          </SettingRow>
        </Section>
      ) : null}
      {on ? (
        <Section title={tr('android.settings.backgroundTitle')} footer={tr('android.settings.backgroundFooter')}>
          {apps.length ? apps.map((a) => (
            <SettingRow key={a.pkg} label={a.name} icon={a.Icon ? <a.Icon size={22} /> : null}>
              <Toggle small on={prefs.background.includes(a.pkg)} onChange={(v) => toggleBackground(a.pkg, v)} />
            </SettingRow>
          )) : <Note>{tr('android.settings.noApps')}</Note>}
        </Section>
      ) : null}
      {on && apps.length ? (
        <Section title={tr('android.settings.stopTitle')} footer={tr('android.settings.stopFooter')}>
          {/* force-stopped by lord-server when their last window is closed (wl.c droid_stop_tick, droidshare.c verb_job) */}
          {apps.map((a) => (
            <SettingRow key={a.pkg} label={a.name} icon={a.Icon ? <a.Icon size={22} /> : null}>
              <Toggle small on={prefs.stopOnClose.includes(a.pkg)} onChange={(v) => toggleStop(a.pkg, v)} />
            </SettingRow>
          ))}
        </Section>
      ) : null}
      {on ? (
        <Section title={tr('android.gpu.title')} footer={tr('android.gpu.footer')}>
          <SettingRow label={tr('android.gpu.use')}>
            <PopUp value={prefs.gpu} onChange={setAndroidGpu} options={[['card', tr('android.gpu.card')], ['cpu', tr('android.gpu.cpu')]]} />
          </SettingRow>
          <ValueRow label={tr('android.gpu.inUse')} value={drawing === 'card' ? cardName || tr('android.gpu.card') : drawing === 'cpu' ? tr('android.gpu.cpu') : '—'} />
          {gpuWhy ? <Note>{tr(gpuWhy === 'failed' ? 'android.gpu.failed' : gpuWhy === 'node' || gpuWhy === 'driver' ? 'android.gpu.cant' : 'android.gpu.none')}</Note> : null}
          {gpuRestartNeeded(st, gpu) && st.busy !== 'starting' ? <Note>{tr('android.gpu.next')}</Note> : null}
          {gpuWhy === 'failed' || (gpuRestartNeeded(st, gpu) && !busy) ? (
            <Actions style={{ paddingVertical: spacing.s }}>
              {gpuWhy === 'failed' ? <Button small label={tr('android.gpu.retry')} disabled={busy} onClick={retryAndroidGpu} /> : null}
              {gpuRestartNeeded(st, gpu) ? <Button small label={tr('android.microg.restart')} disabled={busy}
                onClick={() => { setMsg(null); restartAndroid().catch((e) => setMsg({ ok: false, text: errorText(e), at: 'gpu' })); }} /> : null}
            </Actions>
          ) : null}
          {answer('gpu')}
        </Section>
      ) : null}
      {on && pads ? (
        <Section title={tr('android.gamepads.title')} footer={tr('android.gamepads.footer')}>
          {/* docs/ANDROID-CONTROLLERS.md: only once the installed lord-droid knows them (null before). The names are LordOS's
              own for each model; what a controller does never reaches JavaScript */}
          <SettingRow label={tr('android.gamepads.use')} hint={tr('android.gamepads.useHint')} handsFinal>
            <Toggle small handsDeny="never" on={prefs.gamepads} onChange={(v) => { try { setAndroidGamepads(v); } catch (e) { setMsg({ ok: false, text: errorText(e), at: 'gamepads' }); } }} />
          </SettingRow>
          {pads.map((p) => (
            <SettingRow key={p.id} label={p.name} hint={tr('android.gamepads.swap')}>
              <Toggle small handsDeny="never" disabled={!prefs.gamepads} on={prefs.gamepadSwap.includes(p.id)}
                onChange={(v) => { try { setAndroidGamepadSwap(p.id, v); } catch (e) { setMsg({ ok: false, text: errorText(e), at: 'gamepads' }); } }} />
            </SettingRow>
          ))}
          {pads.length ? null : <Note>{tr('android.gamepads.none')}</Note>}
          {answer('gamepads')}
        </Section>
      ) : null}
      {on ? (
        <Section title={tr('android.settings.privacyTitle')}>
          {/* the microphone is the person's at every Hands level, `full` included ('never', like the other capture
              controls; setAndroidMic refuses an agent's input before it asks anything). The choice is root's
              (android-mic, X28): lord.android.state().mic */}
          <SettingRow label={tr('android.settings.mic')} hint={tr('android.settings.micHint')} handsFinal>
            <Toggle small handsDeny="never" on={st.mic} onChange={(v) => setAndroidMic(v).catch((e) => setMsg({ ok: false, text: errorText(e), at: 'mic' }))} />
          </SettingRow>
          {answer('mic')}
          <AndroidCameraRows running={st.running} />
        </Section>
      ) : null}
      {on && st.adbSupported ? <AdbSection st={st} busy={busy} answer={answer} setMsg={setMsg} /> : null}
      {on && (st.microg || microgAvailable()) ? (
        <Section title={tr('android.microg.title')} footer={tr('android.microg.footer')}>
          <Note>{tr('android.microg.what')}</Note>
          <Note>{tr('android.microg.works')}</Note>
          <Note>{tr('android.microg.doesnt')}</Note>
          <SettingRow label={tr('android.microg.turnOn')} hint={tr('android.microg.turnOnHint')} handsFinal>
            <Toggle small pending on={st.microg || mgStep === 'install'} disabled={busy || !!mgStep}
              onChange={(v) => setAsk(v ? 'microgOn' : 'microgOff')} />
          </SettingRow>
          {mgStep ? <Note>{tr(`android.microg.step.${mgStep}`)}</Note> : null}
          {mgMsg ? <Message msg={mgMsg} /> : null}
          {!st.microg && mgLeft.length && !mgStep ? (
            <SettingRow label={tr('android.microg.leftTitle')}
              hint={mgLeft.map((p) => tr(p === 'com.android.vending' ? 'android.microg.companion' : 'android.microg.services')).join(', ')}>
              <Button small destructive handsDeny="never" label={tr('android.microg.removeLeft')} disabled={busy} onClick={() => microg('remove')} />
            </SettingRow>
          ) : null}
          {st.microg ? (
            <SettingRow label={tr('android.microg.push')}
              hint={st.running && st.memoryMiB ? tr('android.microg.pushHint', { mb: String(st.memoryMiB) }) : tr('android.microg.pushHintIdle')}>
              <Toggle small on={prefs.microgPush} onChange={(v) => setAndroidPrefs({ microgPush: v })} />
            </SettingRow>
          ) : null}
          {st.microg ? (
            <Actions style={{ paddingVertical: spacing.s }}>
              {microgAvailable() ? <Button small handsDeny="never" label={tr('android.microg.update')} disabled={busy || !!mgStep}
                onClick={() => microg('update')} /> : null}
              {st.running ? <Button small label={tr('android.microg.restart')} disabled={busy || !!mgStep}
                onClick={() => restartAndroid().catch((e) => setMgMsg({ ok: false, text: errorText(e) }))} /> : null}
            </Actions>
          ) : null}
        </Section>
      ) : null}
      {on ? (
        <Section title={tr('android.settings.sharedTitle')} footer={tr('android.settings.sharedFooter')}>
          <ValueRow label={tr('android.settings.sharedFolder')}>
            <Text style={{ fontSize: typeScale.body, color: th.textDim, ...pathStyle() }}>{shared ? '~/Android' : '—'}</Text>
          </ValueRow>
          {/* the person's at every Hands level and root's record, as the microphone (android-volume) */}
          {st.volumeSupported ? (
            <SettingRow label={tr('android.volume.use')} hint={tr('android.volume.hint')} handsFinal>
              <Toggle small handsDeny="never" on={st.volumeWanted} onChange={(v) => setAndroidVolume(v).catch((e) => setMsg({ ok: false, text: errorText(e), at: 'shared' }))} />
            </SettingRow>
          ) : null}
          {st.volumeSupported && volText ? <Note>{volText}</Note> : null}
          {st.volumeSupported && volRestart ? <Note>{tr('android.gpu.next')}</Note> : null}
          {answer('shared')}
          <Actions style={{ paddingVertical: spacing.s }}>
            <Button small label={tr('android.settings.openShared')} disabled={!shared} onClick={openShared} />
            {st.volumeSupported && volRestart ? <Button small label={tr('android.microg.restart')} disabled={busy}
              onClick={() => { setMsg(null); restartAndroid().catch((e) => setMsg({ ok: false, text: errorText(e), at: 'shared' })); }} /> : null}
          </Actions>
        </Section>
      ) : null}
      {st.installed || st.images ? (
        <Section title={tr('android.settings.storageTitle')} footer={tr('android.settings.storageFooter')}>
          <ValueRow label={tr('android.settings.memory')} value={st.running ? formatBytes(st.memoryMiB * 1048576) : '—'} />
          {st.busy === 'removing' ? <Note style={{ marginVertical: spacing.s }}>{tr('android.settings.removing')}</Note> : answer('storage')}
          <Actions style={{ paddingVertical: spacing.s }}>
            <Button small destructive label={tr('android.settings.removeData')} disabled={busy} onClick={() => setAsk('data')} />
            {isAdmin ? <Button small destructive label={tr('android.settings.removeAll')} disabled={busy} onClick={() => setAsk('all')} /> : null}
          </Actions>
        </Section>
      ) : null}
      {st.busy === 'removing' && !places.storage ? <Note>{tr('android.settings.removing')}</Note> : null}
      {ask === 'microgOn' || ask === 'microgOff' ? (
        <WindowSheet>{(area) => (
          <ConfirmDialog area={area} destructive={ask === 'microgOff'} handsDeny="never" title={tr(ask === 'microgOn' ? 'android.microg.onTitle' : 'android.microg.offTitle')}
            detail={tr(ask === 'microgOn' ? 'android.microg.onDetail' : 'android.microg.offDetail')}
            okLabel={tr(ask === 'microgOn' ? 'android.microg.onOk' : 'android.microg.offOk')} cancelLabel={tr('android.settings.cancel')}
            onOk={() => microg(ask === 'microgOn' ? 'on' : 'off')} onCancel={() => setAsk(null)} />
        )}</WindowSheet>
      ) : null}
      {ask === 'data' || ask === 'all' ? (
        <WindowSheet>{(area) => (
          <ConfirmDialog area={area} destructive title={tr(ask === 'all' ? 'android.settings.removeAllTitle' : 'android.settings.removeDataTitle')}
            detail={`${tr(ask === 'all' ? 'android.settings.removeAllDetail' : 'android.settings.removeDataDetail')}\n\n${tr('android.settings.removeOwn')}`}
            okLabel={tr(ask === 'all' ? 'android.settings.removeAll' : 'android.settings.removeData')} cancelLabel={tr('android.settings.cancel')}
            onOk={remove} onCancel={() => setAsk(null)} />
        )}</WindowSheet>
      ) : null}
    </Stack>
  );
}
