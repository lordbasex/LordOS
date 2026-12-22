// pdf_carry_model_test.mjs — apps/pdf/carrymodel.js: what a PDF Viewer window carries across a theme switch or a change
// of language (the TL-1 follow-up of QA Round 15). Run with node; prints "ok"/"FAIL" lines and exits non-zero on a failure.
import { pdfCarry, readPdfCarry, setFieldIn, hasSecret, dropLastOnPage } from '../../apps/pdf/carrymodel.js';
import { encodeCarry, decodeCarry } from '../../sdk/themecarrymodel.js';

let bad = 0, n = 0;
const check = (name, ok, detail = '') => { n++; if (ok) console.log(`ok ${name}`); else { bad++; console.log(`FAIL ${name} ${detail}`); } };
const P = '/home/test/form.pdf';
const note = { page: 0, type: 'note', r: [10, 10, 22, 22], text: 'hola', color: '#ffd60a' };

// form values in the order they were set; set again, a field goes to the end with its last value
let f = [];
f = setFieldIn(f, 3, true);
f = setFieldIn(f, 4, true);
f = setFieldIn(f, 3, false);
check('fields: in the order set, the last value', JSON.stringify(f) === JSON.stringify([{ id: 4, value: true }, { id: 3, value: false }]), JSON.stringify(f));

// nothing done: nothing carried
check('nothing done: null', pdfCarry({ path: P, annots: [], fields: [], saved: true }) === null);
check('no path: null', pdfCarry({ path: '', annots: [note], fields: [] }) === null);

// through the theme-carry file and back: the same journal
const s = pdfCarry({ path: P, annots: [note], fields: f, saved: false, note: null, ink: null });
const back = readPdfCarry(decodeCarry(encodeCarry({ pdf: s })).get('pdf'));
check('file round trip: the same journal', JSON.stringify(back) === JSON.stringify(s), JSON.stringify(back));
check('file round trip: unsaved stays unsaved', back && back.saved === false);

// a password field of the form: the state says so, and what comes through the file never holds one
const withSecret = pdfCarry({ path: P, annots: [note], fields: setFieldIn(f, 9, 'hunter2', true) });
check('secret: hasSecret', hasSecret(withSecret) && !hasSecret(s));
check('secret: dropped when read from the file', !JSON.stringify(readPdfCarry(withSecret)).includes('hunter2'));
check('secret: kept when read from memory', JSON.stringify(readPdfCarry(withSecret, true)).includes('hunter2'));

// what comes back is checked: a relative path, another version, odd annotations and fields are dropped
check('read: a relative path is refused', readPdfCarry({ ...s, path: 'form.pdf' }) === null);
check('read: another version is refused', readPdfCarry({ ...s, v: 2 }) === null);
const odd = readPdfCarry({ ...s, annots: [note, { page: -1, type: 'note' }, { page: 0, type: 'script' }, null], fields: [{ id: 'x', value: 1 }, { id: 2, value: {} }, { id: 5, value: 'ok' }] });
check('read: odd annotations and fields dropped', odd && odd.annots.length === 1 && odd.fields.length === 1 && odd.fields[0].id === 5, JSON.stringify(odd));

// undo on a page drops that page's last annotation only
const a = [{ ...note, page: 0, text: 'a' }, { ...note, page: 1, text: 'b' }, { ...note, page: 0, text: 'c' }];
check('undo: the page\'s last one', JSON.stringify(dropLastOnPage(a, 0).map((x) => x.text)) === '["a","b"]');
check('undo: a page with none leaves the list', dropLastOnPage(a, 7) === a);

console.log(`pdf_carry_model_test: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
