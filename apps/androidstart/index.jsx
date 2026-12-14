// The loading window of Android apps (LordOS-bridge docs/ANDROID.md §3.1, mockup 1): the first Android app opened
// after power-on shows a LordOS window, titled with the app's name, holding the crown, "Preparing Android apps…" and a
// bar while Android starts, never Android's own boot screen. sdk/android.js opens it (args: pkg, name, desktopId,
// startedAt, launchFailed) and it closes itself when the app's own window has been on screen a second (app id
// "waydroid.<package>"); an app that closed as it opened (lord-droid-wm's launch_failed) makes it say so. After
// androidmodel.js BOOT.timeoutMs, a refused launch or the bridge's "failed" it says so, with Try Again.
import { View, Text, Image, Button, useTheme, useAppWindow, useStore, windows, wm, androidModel, androidState, androidSys, refreshAndroidSys, relaunchAndroidApp, typeScale, t as tr } from '@lordos/sdk';
import { useEffect, useReducer, useRef, useState } from 'react';

export function Icon({ size }) {
  return (
    <View style={{ width: size, height: size, borderRadius: size * 0.225, alignItems: 'center', justifyContent: 'center', background: 'linear-gradient(180deg, #2a2d3a, #14151c)' }}>
      <Image src="asset:icons/lordos-crown-512.png" style={{ width: size * 0.7, height: size * 0.7, objectFit: 'contain' }} />
    </View>
  );
}

export default function AndroidStart() {
  const t = useTheme();
  const { id, args } = useAppWindow();
  const a = args || {};
  const appId = `${androidModel.ANDROID_PREFIX}${a.pkg || ''}`;
  const [state, send] = useReducer((s, ev) => androidModel.loadingStep(s, ev), { status: 'waiting', startedAt: a.startedAt || Date.now() });
  const [now, setNow] = useState(Date.now());
  const shown = useStore(windows, (ws) => ws.some((w) => w.args?.appId === appId));
  const phase = useStore(androidState, (s) => s.phase);
  // Android itself up (lord.android.state(); paused counts as up: Android pauses itself a moment after a launch whose
  // window never came, ws244 e2e): the app didn't open, Android did. Read live, so the text follows a later stop.
  const sysUp = useStore(androidSys, (s) => s.running);
  useEffect(() => { wm.setTitle(id, a.name || ''); }, [id, a.name]);
  // opened again (the Dock, the launcher): it waits again from then
  const first = useRef(true);
  useEffect(() => { if (first.current) { first.current = false; return; } send({ type: 'retry', now: a.startedAt || Date.now() }); setNow(Date.now()); }, [a.startedAt]);
  useEffect(() => { if (a.launchFailed) send({ type: 'launch-failed' }); }, [a.launchFailed, a.startedAt]);
  useEffect(() => { send({ type: 'phase', phase }); }, [phase]);
  // the app's own window ends it once it stayed SHOWN_MIN_MS (an app that closes as it opens shows one for 30 ms, QA ws248)
  useEffect(() => {
    if (!shown) return undefined;
    const tm = setTimeout(() => send({ type: 'window' }), androidModel.SHOWN_MIN_MS);
    return () => clearTimeout(tm);
  }, [shown]);
  useEffect(() => { if (state.status === 'done') wm.close(id, true); }, [state.status]);
  useEffect(() => {
    if (state.status !== 'waiting') return undefined;
    const tm = setInterval(() => { const n = Date.now(); setNow(n); send({ type: 'tick', now: n }); }, 250);
    return () => clearInterval(tm);
  }, [state.status]);
  const failed = state.status === 'failed';
  // the store brought up to date the moment the wait fails (the launch's own checks keep it fresh until then)
  useEffect(() => { if (failed) refreshAndroidSys(); }, [failed, state.startedAt]);
  const fk = androidModel.failedKeys(sysUp, phase, a.launchClosed === true);
  const p = androidModel.progressAt(state.startedAt, now);
  // Try Again: Android started or thawed again, the app once its launcher is up (an answer that comes later: a promise)
  const retry = () => {
    const n = Date.now();
    send({ type: 'retry', now: n });
    setNow(n);
    // a new failure of this try must reach the window again (the args change back from false)
    wm.setArgs(id, { launchFailed: false, launchClosed: false });
    const r = relaunchAndroidApp(a.desktopId);
    if (r && typeof r.then === 'function') r.then((ok) => { if (!ok) send({ type: 'launch-failed' }); }, () => send({ type: 'launch-failed' }));
    else if (!r) send({ type: 'launch-failed' });
  };
  return (
    <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', gap: 22, padding: 32, background: `linear-gradient(180deg, ${t.windowBg}, #0e0e12)` }}>
      <Image src="asset:icons/lordos-crown-512.png" style={{ width: 132, height: 132, objectFit: 'contain' }} />
      <Text style={{ fontSize: typeScale.largeTitle, fontWeight: 700, color: t.text, textAlign: 'center' }}>
        {failed ? tr(fk.title) : tr('shell.android.loading')}
      </Text>
      {failed ? (
        <View style={{ flexDirection: 'row', gap: 10 }}>
          <Button label={tr('shell.android.close')} onClick={() => wm.close(id, true)} />
          <Button primary label={tr('shell.android.retry')} onClick={retry} />
        </View>
      ) : (
        // the bar fills from the start side (right to left in Arabic, Hebrew, Persian and Urdu)
        <View style={{ width: 260, height: 4, borderRadius: 2, backgroundColor: 'rgba(255,255,255,0.14)', flexDirection: 'row', overflow: 'hidden' }}>
          <View style={{ width: Math.round(260 * p), height: 4, borderRadius: 2, backgroundColor: t.accent }} />
        </View>
      )}
      <Text style={{ fontSize: typeScale.body, color: t.textDim, textAlign: 'center' }}>
        {failed ? tr(fk.hint) : tr('shell.android.loadingHint')}
      </Text>
    </View>
  );
}
