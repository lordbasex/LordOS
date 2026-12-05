// hands_editors_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself; QA ws226, F3): the editors an app draws
// by hand read to Hands (and a screen reader) as what they are. Notes' editor (apps/notes/NoteEditor.jsx), the Text
// Editor's (apps/editor/EditorView.jsx, inside the app), and Mail's two (apps/mail/BodyEditor.jsx, RichEditor.jsx):
//   - a `textarea` with a name and the beginning of its text as its value, cut as every field's value is (one line, 200
//     characters), where it read `clickable "<its whole first rows>"` with no role and no name;
//   - the rows it shows stay readable as texts below it (handsLines), as they were;
//   - set_value's setter (handsSetValue, called as sdk/hands.jsx setvalue calls it) replaces the text through the
//     editor's own edit path: the app is told (the note changed, the document marked changed), and one Undo brings the
//     old text back; the Text Editor refuses while one of its sheets covers the text, Mail's rich editor refuses a
//     message that holds a picture or a table.
// Prints "ok <name>" or "FAIL <name> <detail>".
import './hands_app_names_scene_lord.js';
import React, { useRef, useState } from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext, clearTextFocus } from '../../sdk/components.jsx';
import { serializeTree, makeRefs, own, editorValue, EDITOR_VALUE_MAX } from '../../sdk/handsmodel.js';
import { NoteEditor } from '../../apps/notes/NoteEditor.jsx';
import { editKey } from '../../apps/notes/editmenu.js';
import Editor from '../../apps/editor/index.jsx';
import { BodyEditor } from '../../apps/mail/BodyEditor.jsx';
import { RichEditor } from '../../apps/mail/RichEditor.jsx';
import { docFromText, docInsertTable, OBJ } from '../../apps/mail/richdoc.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let k = 0; k < 2; k++) { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); } };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodesOf = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const ctrl = 2;
const read = (filter) => serializeTree(rt.hostRoots(), { box: () => [0, 0, 10, 10], refs: makeRefs(), filter, maxChars: 400000 }).text;
// the text area's host node, and its setter called as sdk/hands.jsx `setvalue` calls it: 'ok', 'not-editable'
const area = () => { let hit = null; const walk = (n, d) => { if (!n || d > 200 || hit) return; if (own(n.props, 'accessibilityRole') === 'textarea') { hit = n; return; } for (let c = n.first; c; c = c.next) walk(c, d + 1); }; for (const r of rt.hostRoots()) walk(r.node, 0); return hit; };
const setValue = async (v) => {
  const n = area(), set = n && own(n.props, 'handsSetValue');
  if (typeof set !== 'function') return 'not-editable';
  let r;
  try { r = set(String(v)) === false ? 'not-editable' : 'ok'; } catch (e) { r = 'threw'; }
  await flush();
  return r;
};
const colors = { text: '#000', dim: '#666', heading: '#000', code: '#000', accent: '#00f', selection: '#ccf', caret: '#00f', popupBg: '#fff', popupText: '#000', border: '#ccc', link: '#00f', quote: '#666', mark: '#999' };

check('editorValue: a text, or its lines, cut before it is a prop', editorValue('abc') === 'abc' && editorValue(['a', 'b']) === 'a\nb'
  && editorValue('x'.repeat(5000)).length === EDITOR_VALUE_MAX && editorValue(Array.from({ length: 5000 }, () => 'line')).length === EDITOR_VALUE_MAX);

// ---- Notes ----
{
  const now = { body: '# List\n\nmilk and bread', changes: 0 };
  let api = null;
  function Scene() {
    const [body, setBody] = useState(now.body);
    const ref = useRef(null);
    api = ref;
    now.body = body;
    return h(rt.View, { style: { width: 600, height: 400 } },
      h(NoteEditor, { value: body, onChange: (b) => { now.changes++; setBody(b); }, colors, autoFocus: true, apiRef: ref, label: 'Note text' }));
  }
  rt.render(h(Scene));
  await flush();
  const t0 = read('interactive'), all = read();
  check('Notes: the editor is a text area with its name and its text as value', /^\s*textarea "Note text" \[ref_\d+\] value="# List milk and bread"/m.test(t0), t0);
  check('Notes: it is no longer a nameless clickable holding its text', !/clickable "# List/.test(t0), t0);
  check('Notes: the rows it shows are still read as texts under it', /textarea "Note text"[^\n]*\n\s+text "# List"/.test(all) && /text "milk and bread"/.test(all), all);
  check('Notes: set_value replaces the text', (await setValue('eggs\nflour')) === 'ok' && now.body === 'eggs\nflour', JSON.stringify(now.body));
  check('Notes: the note is told once (the app marks it changed and saves it as any edit)', now.changes === 1, String(now.changes));
  check('Notes: the tree shows the new value', /textarea "Note text" \[ref_\d+\] value="eggs flour"/.test(read('interactive')), read('interactive'));
  api.current.send(editKey('undo'));
  await flush();
  check('Notes: one Undo brings the old text back', now.body === '# List\n\nmilk and bread', JSON.stringify(now.body));
  check('Notes: the same text set again changes nothing', (await setValue('# List\n\nmilk and bread')) === 'ok' && now.changes === 2, String(now.changes));
  await setValue(`${'word '.repeat(300)}end`);
  const v = /textarea "Note text" \[ref_\d+\] value="([^"]*)"/.exec(read('interactive'));
  check('Notes: a long note\'s value is cut like every field\'s (200 characters)', v && [...v[1]].length === 200 && v[1].endsWith('…'), v ? String([...v[1]].length) : 'no value');
  rt.render(null);
  await flush();
}

// ---- the Text Editor (the whole app: the tab's ● and the sheet over the text are its own) ----
{
  rt.render(h(rt.View, { style: { width: 900, height: 600 } },
    h(AppWindowContext.Provider, { value: { id: 'editor-1', args: {}, focused: true } }, h(Editor))));
  await flush();
  const t0 = read('interactive');
  check('Text Editor: the text is a text area with its name, empty', /^\s*textarea "editor\.textArea" \[ref_\d+\] value=""/m.test(t0), t0);
  check('Text Editor: its hand-drawn scroll bars are not controls', !/^\s*clickable \[ref_\d+\]/m.test(t0), t0);
  check('Text Editor: a new document is not marked changed', nodesOf('●').length === 0);
  check('Text Editor: set_value replaces the text', (await setValue('first line\nsecond line')) === 'ok' && /textarea "editor\.textArea" \[ref_\d+\] value="first line second line"/.test(read('interactive')), read('interactive'));
  check('Text Editor: the rows are read as texts under it', /text "first line"/.test(read()) && /text "second line"/.test(read()), read().slice(0, 600));
  check('Text Editor: the document is marked changed (the tab\'s ●)', nodesOf('●').length === 1);
  clearTextFocus();                 // the keys go to the document, as with the window in front and no field focused
  await key('z', 'z', ctrl);
  check('Text Editor: one Undo brings the old (empty) text back', /textarea "editor\.textArea" \[ref_\d+\] value=""/.test(read('interactive')) && nodesOf('first line').length === 0, read('interactive'));
  await setValue('kept');
  // closing the changed tab: the editor's own "Save changes?" sheet covers the text
  let n = nodesOf('●')[0];
  for (let i = 0; n && i < 4 && !/dialog "editor\.confirm\.title"/.test(read()); i++, n = parents.get(n)) await click(n);
  check('Text Editor: the unsaved-changes sheet is up', /dialog "editor\.confirm\.title"/.test(read()), read().slice(0, 400));
  check('Text Editor: set_value is refused while the sheet covers the text (not-editable), the text kept',
    (await setValue('over the sheet')) === 'not-editable' && /value="kept"/.test(read('interactive')), read('interactive'));
  rt.render(null);
  await flush();
}

// ---- Mail: the Markdown / plain editor ----
{
  const now = { body: 'Hello,\n\nthanks.', changes: 0 };
  function Scene() {
    const [body, setBody] = useState(now.body);
    now.body = body;
    return h(rt.View, { style: { width: 600, height: 400 } },
      h(BodyEditor, { value: body, onChange: (b) => { now.changes++; setBody(b); }, colors, label: 'Message' }));
  }
  rt.render(h(Scene));
  await flush();
  check('Mail: the message is a text area with its name and value', /^\s*textarea "Message" \[ref_\d+\] value="Hello, thanks\."/m.test(read('interactive')), read('interactive'));
  check('Mail: set_value replaces the message, the draft told once', (await setValue('See you at five.')) === 'ok' && now.body === 'See you at five.' && now.changes === 1, JSON.stringify(now));
  rt.render(null);
  await flush();
}

// ---- Mail: the rich text editor ----
{
  const now = { doc: docFromText('Dear Ana,\nhello.'), changes: 0 };
  function Scene() {
    const [doc, setDoc] = useState(now.doc);
    now.doc = doc;
    return h(rt.View, { style: { width: 600, height: 400 } },
      h(RichEditor, { doc, onChange: (d) => { now.changes++; setDoc(d); }, colors, label: 'Message' }));
  }
  rt.render(h(Scene));
  await flush();
  check('Mail (rich text): a text area with its name and value', /^\s*textarea "Message" \[ref_\d+\] value="Dear Ana, hello\."/m.test(read('interactive')), read('interactive'));
  check('Mail (rich text): set_value replaces the text', (await setValue('Short answer')) === 'ok' && now.doc.text === 'Short answer' && now.changes === 1, JSON.stringify(now.doc.text));
  check('Mail (rich text): a value that holds the picture mark is refused', (await setValue(`a${OBJ}b`)) === 'not-editable' && now.doc.text === 'Short answer');
  rt.render(null);
  await flush();
  now.doc = docInsertTable(docFromText('Prices'), 6, 2, 2).doc || docInsertTable(docFromText('Prices'), 6, 2, 2);
  now.changes = 0;
  rt.render(h(Scene, { key: 'table' }));
  await flush();
  const before = now.doc;
  check('Mail (rich text): a message with a table refuses set_value (plain text can\'t put it back), nothing changed',
    (await setValue('gone')) === 'not-editable' && now.doc === before && now.changes === 0, `${now.changes}`);
  rt.render(null);
  await flush();
}
process.exit(0);
