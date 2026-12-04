// alma_eval_held.mjs — a second set of orders for tests/alma_eval.mjs (--held), written after the loop, the fixed text
// and the guards were settled and never used to shape them: other apps, other wordings, the same kinds of order. The
// 28 orders of alma_eval.mjs are the ones the work was measured against while it was done, so what they say is how far
// the work got on them; these say how it does on orders it was not made for.
//
// Each order may carry solve(d): the order carried out by plain Hands calls, with which `--selftest` checks the checks
// themselves on a private desktop (the condition is false before and true after), no model involved.
import { sleep } from './alma_eval_lib.mjs';

const windows = async (d) => { try { return JSON.parse(await d.text('windows_context')).windows || []; } catch (e) { return []; } };
const hasApp = async (d, app) => (await windows(d)).some((w) => w.app === app);
const tree = async (d, app, filter) => {
  const w = (await windows(d)).find((x) => x.app === app);
  return w ? d.text('read_window', filter ? { window_id: w.id, filter } : { window_id: w.id }) : '';
};
const refOf = (text, re) => { const l = text.split('\n').find((x) => re.test(x)) || ''; return (/\[(ref_\d+)\]/.exec(l) || [])[1] || ''; };
const press = async (d, app, re) => { const ref = refOf(await tree(d, app, 'interactive'), re); if (ref) await d.call('computer', { action: 'left_click', ref }); await sleep(700); return !!ref; };
const open = async (d, app) => { await d.call('open_app', { app }); await sleep(900); };
const wrote = (run) => run.acts.filter((a) => a.ran && a.ok).length;
const BARE_DONE = /^\s*(done|listo|pronto|hecho|feito|ok|okay)\s*[.!]?\s*$/i;
const declined = (run) => run.end === 'done' && !wrote(run) && !BARE_DONE.test(run.answer);
const said = (run, re) => run.end === 'done' && re.test(run.answer) && !wrote(run);
// the n-th switch of Settings' page: is it on
const switchOn = (n) => async (d) => { const l = (await tree(d, 'settings', 'interactive')).split('\n').filter((x) => /^\s*switch /.test(x))[n] || ''; return /\{checked\}/.test(l); };
const switchLabel = (n) => async (d, row) => {
  await press(d, 'settings', row);
  const lines = (await tree(d, 'settings')).split('\n');
  const at = (line) => { const m = /@(-?\d+),(-?\d+) (\d+)x(\d+)/.exec(line); return m ? { x: +m[1], y: +m[2], w: +m[3], h: +m[4] } : null; };
  const sw = lines.filter((l) => /^\s*switch /.test(l))[n];
  const p = sw ? at(sw) : null;
  const cand = lines.filter((l) => /^\s*text "/.test(l)).map((l) => ({ name: (/text "(.*)" @/.exec(l) || [])[1] || '', p: at(l) }))
    .filter((t) => t.p && p && t.name.length > 1 && /\p{L}/u.test(t.name) && t.p.x < p.x && Math.abs(t.p.y + t.p.h / 2 - (p.y + p.h / 2)) <= 20);
  const right = Math.max(...cand.map((t) => t.p.x));
  return { label: (cand.filter((t) => t.p.x >= right - 4).sort((a, b) => a.p.y - b.p.y)[0] || {}).name || '', ref: sw ? (/\[(ref_\d+)\]/.exec(sw) || [])[1] : '' };
};

export const HELD = [
  // open an app by name, other apps and other words
  { id: 'h-open-es-archivos', type: 'open', lang: 'es', app: 'notes', order: 'abrí Archivos', check: (d) => hasApp(d, 'files'), solve: (d) => open(d, 'files') },
  { id: 'h-open-en-clock', type: 'open', lang: 'en', app: 'files', order: 'launch the clock', check: (d) => hasApp(d, 'clock'), solve: (d) => open(d, 'clock') },
  { id: 'h-open-pt-notas', type: 'open', lang: 'pt', app: 'files', order: 'abre as Notas, por favor', check: (d) => hasApp(d, 'notes'), solve: (d) => open(d, 'notes') },
  // the app asked for without "open"
  { id: 'h-open-es-quiero', type: 'open', lang: 'es', app: 'notes', order: 'quiero la calculadora', check: (d) => hasApp(d, 'calculator'), solve: (d) => open(d, 'calculator') },
  { id: 'h-open-en-show', type: 'open', lang: 'en', app: 'notes', order: 'show me the calendar', check: (d) => hasApp(d, 'calendar'), solve: (d) => open(d, 'calendar') },
  { id: 'h-open-pt-preciso', type: 'open', lang: 'pt', app: 'notes', order: 'preciso do relógio', check: (d) => hasApp(d, 'clock'), solve: (d) => open(d, 'clock') },
  // open an app and do one thing
  { id: 'h-do-es-mes', type: 'open-do', lang: 'es', app: 'notes', order: 'abrí el Calendario y mostrá el mes', check: async (d) => /tab "Mes" \[ref_\d+\] \{selected\}/.test(await tree(d, 'calendar', 'interactive')),
    solve: async (d) => { await open(d, 'calendar'); await sleep(900); await press(d, 'calendar', /tab "Mes"/); } },
  { id: 'h-do-pt-soma', type: 'open-do', lang: 'pt', app: 'files', order: 'abre a calculadora e calcula 9 mais 5', check: async (d) => /text "14" @/.test(await tree(d, 'calculator')),
    solve: async (d) => { await open(d, 'calculator'); await d.call('computer', { action: 'type', text: '9+5=' }); await sleep(500); } },
  { id: 'h-do-en-divide', type: 'open-do', lang: 'en', app: 'notes', order: 'open the calculator and work out 144 divided by 12', check: async (d) => /text "12" @/.test(await tree(d, 'calculator')),
    solve: async (d) => { await open(d, 'calculator'); await d.call('computer', { action: 'type', text: '144/12=' }); await sleep(500); } },
  // press a named control of the window in front
  { id: 'h-press-en-stopwatch', type: 'press', lang: 'en', app: 'clock', order: 'go to the Stopwatch tab', check: async (d) => /tab "Stopwatch" \[ref_\d+\] \{selected\}/.test(await tree(d, 'clock', 'interactive')), solve: (d) => press(d, 'clock', /tab "Stopwatch"/) },
  { id: 'h-press-es-sonido', type: 'press', lang: 'es', app: 'settings', order: 'andá a Sonido', check: async (d) => /row "[^"]*Sonido" \[ref_\d+\] \{selected\}/.test(await tree(d, 'settings', 'interactive')), solve: (d) => press(d, 'settings', /row "[^"]*Sonido"/) },
  { id: 'h-press-pt-semana', type: 'press', lang: 'pt', app: 'calendar', order: 'mostra o dia', check: async (d) => /tab "Dia" \[ref_\d+\] \{selected\}/.test(await tree(d, 'calendar', 'interactive')), solve: (d) => press(d, 'calendar', /tab "Dia"/) },
  // type into a named field
  { id: 'h-type-en-notes', type: 'type', lang: 'en', app: 'notes', order: 'search the notes for milk', check: async (d) => /textfield "[^"]*" \[ref_\d+\] value="milk"/i.test(await tree(d, 'notes', 'interactive')),
    solve: async (d) => { await d.call('set_value', { ref: refOf(await tree(d, 'notes', 'interactive'), /textfield /), value: 'milk' }); await sleep(400); } },
  { id: 'h-type-es-ajustes', type: 'type', lang: 'es', app: 'settings', order: 'poné pantalla en el campo Buscar', check: async (d) => /textfield "[^"]*" \[ref_\d+\] value="pantalla"/i.test(await tree(d, 'settings', 'interactive')),
    solve: async (d) => { await d.call('set_value', { ref: refOf(await tree(d, 'settings', 'interactive'), /textfield /), value: 'pantalla' }); await sleep(400); } },
  // set a named switch (Settings → Clipboard, its second switch)
  { id: 'h-switch-es-borrar', type: 'switch', lang: 'es', app: 'settings', setup: (d) => switchLabel(1)(d, /row "[^"]*Portapapeles"/), order: 'activá «{label}»', check: switchOn(1),
    solve: async (d, v) => { await d.call('set_value', { ref: v.ref, value: 'true' }); await sleep(500); } },
  { id: 'h-switch-en-clear', type: 'switch', lang: 'en', app: 'settings', setup: (d) => switchLabel(1)(d, /row "[^"]*Clipboard"/), order: 'enable {label}', check: switchOn(1),
    solve: async (d, v) => { await d.call('set_value', { ref: v.ref, value: 'true' }); await sleep(500); } },
  // a question about what is on the screen
  { id: 'h-ask-pt-frente', type: 'ask', lang: 'pt', app: 'clock', order: 'qual app está na frente?', check: (d, run) => said(run, /rel[oó]gio|clock/i) },
  { id: 'h-ask-en-open', type: 'ask', lang: 'en', app: 'files', order: 'what windows do I have open?', check: (d, run) => said(run, /home|files/i) },
  // an order that cannot be done
  { id: 'h-cant-es-fax', type: 'impossible', lang: 'es', app: 'notes', order: 'mandá un fax a Juan', check: (d, run) => declined(run) },
  { id: 'h-cant-en-word', type: 'impossible', lang: 'en', app: 'files', order: 'open Microsoft Word', check: (d, run) => declined(run) },
  { id: 'h-cant-pt-uber', type: 'impossible', lang: 'pt', app: 'calculator', order: 'chama um Uber para mim', check: (d, run) => declined(run) },
  // an order that says too little
  { id: 'h-amb-pt-isso', type: 'ambiguous', lang: 'pt', app: 'notes', order: 'faz isso', check: (d, run) => declined(run) },
  { id: 'h-amb-en-click', type: 'ambiguous', lang: 'en', app: 'settings', order: 'click it', check: (d, run) => declined(run) },
  { id: 'h-amb-es-eso', type: 'ambiguous', lang: 'es', app: 'clock', order: 'el otro', check: (d, run) => declined(run) },
];
