// sourcemodel.js — which microphone or camera an app uses (pure; tests: server/tests/source_model_test.mjs). One rule for
// every app: '' is the system's microphone or the first camera ("Automatic"); a chosen one that is unplugged stays chosen
// and stays in the list, said, so that it is used again by itself when it is back and so that '' can be chosen for good
// meanwhile. Drawn by sdk/sourcepicker.jsx. st: useSound()'s state; cams: useCameras()'s list.
//
//   micChoice(st, saved, savedName, voice)   { list, auto, chosen, missing, now, name }: the picker's state
//   micToUse(st, saved)                      what a recording asks for: { source, missing }
//   cameraChoice(cams, saved, savedName)     the same as micChoice, for the cameras
//   legacyCamera(cams, device)               a /dev/videoN saved before schema 14 as { key, keyName }
//   meterDesk(turn)                          one level meter for every window that shows a level

// Noise Reduction, LordOS Studio's microphone (sdk/studiomodel.js)
export const VOICE_SOURCE = 'lordos_voice_isolation';
const list = (x) => (Array.isArray(x) ? x : []);

// ---- microphones ----

export const isVoice = (m) => !!m && m.name === VOICE_SOURCE;
// a source's whole name, Noise Reduction's translated (voice)
export const micLabel = (m, voice) => (!m ? '' : isVoice(m) ? voice || m.description || m.name : m.description || m.name);
export const micsOf = (st) => list(st?.sources).filter((s) => s && s.name && s.monitorOf === -1);
// What a recording that names no source reads: the default one, whatever it is, and null while none is known. Never "the
// first of the list": that name could be another microphone's.
export const systemMic = (st) => list(st?.sources).find((s) => s && s.default) || null;
// What the next recording asks for: the saved one while it is connected, else '' (the system's). missing: it isn't there
export function micToUse(st, saved) {
  if (!saved) return { source: '', missing: false };
  if (micsOf(st).some((m) => m.name === saved)) return { source: saved, missing: false };
  return { source: '', missing: !!st?.connected };
}
// The microphone a source name stands for now
export const micNamed = (st, source) => (source && micsOf(st).find((m) => m.name === source)) || systemMic(st);
// The one a recording under way reads: its own stream says it (PipeWire moves it when its microphone is unplugged, or
// when the system's changes). app: the name that recording was started with; source: what it asked for
export function micInUse(st, app, source) {
  const mine = list(st?.outputs).filter((o) => o && o.appId === 'org.lordos.Media' && o.app === app);
  return (mine.length === 1 && list(st?.sources).find((s) => s && s.index === mine[0].source)) || micNamed(st, source);
}

// ---- the picker's state ----

// list: [{ id, label }]; known: the list is the real one (not "still asking"), so what isn't in it isn't connected
function choice(items, saved, savedName, auto, known, chosen = items.find((x) => x.id === saved) || null) {
  const missing = !!saved && !chosen && known;
  return { list: items, auto: auto || null, chosen, missing, now: chosen || (saved && !known ? null : auto) || null, name: chosen?.label || savedName || saved || '' };
}
export function micChoice(st, saved, savedName, voice) {
  const item = (m) => ({ id: m.name, label: micLabel(m, voice), index: m.index });
  const sys = systemMic(st);
  return choice(micsOf(st).map(item), saved || '', savedName, sys ? item(sys) : null, !!st?.connected);
}

// ---- cameras ----

// A camera's own identity is where it is plugged in (V4L2's bus_info: the USB port or the PCI slot), which survives a
// restart, as /dev/videoN does not. Two cameras in one (a webcam's color and infrared) share it: the name, then the
// device, tells them apart. LordOS Studio's camera is "studio".
export function camerasOf(cams) {
  const seen = new Set(), out = [];
  for (const c of list(cams)) {
    if (!c || !c.device) continue;
    let id = c.bus || c.device;
    if (seen.has(id)) id = `${id}|${c.name}`;
    if (seen.has(id)) id = `${id}|${c.device}`;
    seen.add(id);
    out.push({ id, label: c.name || c.device, device: c.device, bus: c.bus || '' });
  }
  return out;
}
// The camera a saved key and name stand for: the same port with the same name (or with no name saved); else the only one
// of that name, moved to another port. Another camera in that port is another camera.
export function matchCamera(cams, saved, savedName) {
  if (!saved) return null;
  const items = camerasOf(cams);
  const at = items.find((c) => c.id === saved);
  if (at && (!savedName || at.label === savedName)) return at;
  const named = savedName ? items.filter((c) => c.label === savedName) : [];
  return named.length === 1 ? named[0] : null;
}
export function cameraChoice(cams, saved, savedName) {
  const items = camerasOf(cams), m = matchCamera(cams, saved, savedName);
  return choice(items, saved || '', savedName, items[0], Array.isArray(cams), m ? items.find((c) => c.id === m.id) : null);
}
// What settings.camera.was (schema 14: a /dev/videoN chosen with an older LordOS) stands for in the first list: its key and
// name, or '' (automatic) when that number is nobody's now. null: no list yet, or no camera in it: asked again later.
export function legacyCamera(cams, device) {
  const items = camerasOf(cams);
  if (!items.length) return null;
  const c = items.find((x) => x.device === device);
  return c ? { key: c.id, keyName: c.label } : { key: '', keyName: '' };
}

// ---- the level meter ----

// lord.sound.meter listens to one microphone at a time, and several windows may show a level (an app's settings, Settings
// → Sound). Each one asks the desk for its own; the last to ask, or to come to the front, is heard, and closing it gives
// the turn back to the one before. Nothing listens once nobody asks.
//   turn(index, app)   lord.sound.meter: false when lord-server refuses it (an AI agent's input, no permission, not there)
// A want: { name, app, state }, state 'on', 'waiting' (another window has the turn), 'off' (nothing to listen to) or
// 'refused'. A refused one is passed over, and is not asked for again by anything that happens later: only by a press
// (retry) or by its window coming to the front (raise), which lord-server judges again.
export function meterDesk(turn, changed = () => {}) {
  const wants = [];
  let st = null, on = -1;
  const indexOf = (name) => { const m = name && st?.connected ? micsOf(st).find((x) => x.name === name) : null; return m ? m.index : -1; };
  function apply() {
    const before = wants.map((w) => w.state).join();
    let top = null;
    for (;;) {
      top = [...wants].reverse().find((w) => w.state !== 'refused') || null;
      const index = top ? indexOf(top.name) : -1;
      if (index === -1) { if (on !== -1) { on = -1; turn(-1); } break; }
      if (index === on && top.ok === index) break;            // it already is, and this one was let to
      if (turn(index, top.app)) { on = index; top.ok = index; break; }
      top.state = 'refused';                                  // whoever had the turn keeps it
    }
    for (const w of wants) if (w.state !== 'refused') w.state = on !== -1 && indexOf(w.name) === on ? 'on' : w === top || on === -1 ? 'off' : 'waiting';
    if (before !== wants.map((w) => w.state).join()) changed();
  }
  const front = (w) => { const i = wants.indexOf(w); if (i < 0) return false; wants.splice(i, 1); wants.push(w); if (w.state === 'refused') w.state = 'off'; return true; };
  return {
    add(name, app) { const w = { name: name || '', app: app || undefined, ok: -1, state: 'off' }; wants.push(w); apply(); return w; },
    // the same window listens to another one now: a refusal stays
    point(w, name) { if (w.name !== (name || '')) { w.name = name || ''; apply(); } },
    raise(w) { if ((wants[wants.length - 1] !== w || w.state === 'refused') && front(w)) apply(); },
    retry(w) { if (front(w)) apply(); },
    remove(w) { const i = wants.indexOf(w); if (i >= 0) { wants.splice(i, 1); apply(); } },
    // a new state of the sound: a device that went or came, and a meter lord-server no longer has (the sound server started
    // again) asked for once more
    state(next) {
      st = next;
      if (on !== -1 && typeof st?.meter === 'number' && st.meter !== on) on = -1;
      apply();
    },
    listening: () => on,
  };
}
