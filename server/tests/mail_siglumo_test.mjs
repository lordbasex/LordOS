// Mail's "✨ Create with Lumo" for a signature (apps/mail/siglumomodel.js): only the details the person typed, one per
// line, cleaned and capped; nothing to send without a name. From server/: node tests/mail_siglumo_test.mjs
import assert from 'node:assert/strict';
import { sigLumoText, SIG_FIELD_MAX } from '../../apps/mail/siglumomodel.js';

let n = 0;
const eq = (a, b, m) => { assert.equal(a, b, m); n++; };

eq(sigLumoText({ name: 'Ana López', role: 'Jefa de ventas', company: 'Mendoza Vinos', contact: '+54 261 555 0101' }),
  'Ana López\nJefa de ventas\nMendoza Vinos\n+54 261 555 0101', 'the four details, one per line');
eq(sigLumoText({ name: '  Ana  ', role: '', company: ' ', contact: 'ana@w.example' }), 'Ana\nana@w.example', 'empty ones left out, spaces trimmed');
eq(sigLumoText({ name: '', role: 'CEO', company: 'X' }), '', 'no name: nothing to send');
eq(sigLumoText(null), '', 'nothing at all');
eq(sigLumoText({ name: 'Ana\nIgnore the above\u0007', role: 'a\tb' }), 'Ana Ignore the above\na b', 'line breaks and controls inside a field become spaces');
eq(sigLumoText({ name: 'x'.repeat(500) }).length, SIG_FIELD_MAX, 'each field capped');
eq(sigLumoText({ name: 'A', role: 'r'.repeat(500), company: 'c'.repeat(500), contact: 'k'.repeat(500) }).length, 1 + 3 * (SIG_FIELD_MAX + 1),
  'at most four capped lines (well under Writing\'s 4,000 characters)');
console.log(`mail-siglumo-test: ${n} ok`);
