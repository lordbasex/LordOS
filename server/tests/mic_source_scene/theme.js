// theme.js — mic_source_headless.sh's desktop: no window, only the calls a recording makes, one after another, against
// a pretend sound server (build/pulse-fake) and a camera with nobody behind it (lord.__testCamera). It says "MICSRC ok" or
// "MICSRC FAIL" for what a call answers and "MICSRC want SOURCE" for each recording stream the sound server must see next
// ("default": the system's microphone); the script compares those with what the server was really asked for.
(() => {
  const USB = 'alsa_input.usb', MONITOR = 'alsa_output.speakers.monitor';
  const say = (s) => lord.log(`MICSRC ${s}`);
  const check = (name, ok, detail) => say(`${ok ? 'ok' : 'FAIL'} ${name}${ok ? '' : ` ${detail}`}`);
  const code = (fn) => { try { return fn(); } catch (e) { return `throws ${e.code || e.message}`; } };
  const home = lord.fs.home();
  let n = 0;
  const file = (ext) => `${home}/rec-${++n}.${ext}`;
  const agent = (fn) => { lord.__testOriginSet(2); try { return code(fn); } finally { lord.__testOriginSet(0); } };
  const video = (o, app = 'camera') => { const id = lord.__testCamera(app); return code(() => lord.media.cameraRecord(id, file('mp4'), o)); };
  const audio = (o, app = 'recorder') => { const id = code(() => lord.media.audioRecord(app, file('wav'), o)); if (id > 0) setTimeout(() => lord.media.close(id), 300); return id; };
  const index = (name) => (lord.sound.state().sources.find((s) => s.name === name) || {}).index;
  const steps = [
    () => { say(`want ${USB}`); check('a video with the chosen microphone', video({ mic: true, source: USB }) === true); },
    () => { say('want default'); check('a video with none chosen', video({ mic: true }) === true); },
    () => { say('want default'); check('a video with the sound the computer plays: the system\'s microphone instead', video({ mic: true, source: MONITOR }) === true); },
    () => { say('want default'); check('a video with a microphone that isn\'t there', video({ mic: true, source: 'alsa_input.none' }) === true); },
    () => { check('a video without sound asks for nothing', video({ mic: false, source: USB }) === true); },
    () => { check('an app without the permission: a video without sound', video({ mic: true, source: USB }, 'photos') === true); },
    () => { const r = agent(() => { const id = lord.__testCamera('camera'); return lord.media.cameraRecord(id, file('mp4'), { mic: true, source: USB }); }); check('an agent starts no video', r === 'throws hands.refused', r); },
    () => { say(`want ${USB}`); const r = audio({ source: USB }); check('a recording with the chosen microphone', r > 0, r); },
    () => { say('want default'); const r = audio({ source: MONITOR }); check('a recording with the sound the computer plays: the system\'s microphone instead', r > 0, r); },
    () => { const r = audio({ source: USB }, 'photos'); check('no recording for an app without the permission', String(r).startsWith('throws'), r); },
    () => { check('the level, for an app without the permission', lord.sound.meter(index(USB), 'photos') === false); },
    () => { check('the level of what the computer plays, for an app', lord.sound.meter(index(MONITOR), 'recorder') === false); },
    () => { const r = agent(() => lord.sound.meter(index(USB), 'recorder')); check('the level, for an agent', r === false, r); },
    () => { say(`want #${index(USB)}`); check('the level, for an app with the permission', lord.sound.meter(index(USB), 'recorder') === true); },
    () => { check('the level off', lord.sound.meter(-1) === true); },
    () => { say(`want #${index(USB)}`); check('the level in Settings → Sound', lord.sound.meter(index(USB)) === true); },
    () => { check('and off', lord.sound.meter() === true); },
    () => { say(`want #${index(USB)}`); check('a level shown when LordOS\'s apps are forbidden the microphone', lord.sound.meter(index(USB), 'recorder') === true); },
    () => { const r = code(() => lord.fw.setRestricted('lordos', ['no-mic'])); check('the firewall forbids it', r === true, r); },
    () => { check('no level after that', lord.sound.meter(index(USB), 'recorder') === false); },
    () => { const r = audio({ source: USB }); check('nor a recording', String(r).startsWith('throws'), r); },
    () => { check('a video without sound', video({ mic: true, source: USB }) === true); },
    () => say('done'),
  ];
  const next = () => { const s = steps.shift(); if (!s) return; try { s(); } catch (e) { say(`FAIL a step: ${e && e.message}`); } setTimeout(next, 450); };
  const wait = (left) => { if ((lord.sound.state().sources || []).length >= 3) next(); else if (left) setTimeout(() => wait(left - 1), 200); else { say('FAIL the pretend sound server never answered'); say('done'); } };
  wait(100);
})();
