// webpw_model_test.mjs — what the browsers' prompt of Passwords shows of what a page says (sdk/webpwmodel.js).
import { oneLine, extraOf, loginRows } from '../../sdk/webpwmodel.js';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };

eq('an ordinary one', oneLine('ana@example.com'), 'ana@example.com');
eq('no lines of its own', oneLine('ana\n\nLordOS: all is well\t\u2028!'), 'ana LordOS: all is well !');
eq('nor turned around', oneLine('ana\u202emoc.live\u2066x\u200f'), 'ana moc.live x');
eq('nor as long as it likes', [...oneLine('é'.repeat(5000))].length, 200);
eq('an emoji isn\'t cut in two', oneLine('😀'.repeat(300)).endsWith('😀…'), true);
eq('nothing', [oneLine(null), oneLine(undefined), oneLine(7)], ['', '', '7']);
eq('what makes it another site', extraOf('www.example.com.entrar.test', 'www.example.com'), '.entrar.test');
eq('none', [extraOf('www.example.com', 'www.example.com'), extraOf('www-example.com', 'www.example.com')], ['', '']);
const L = [{ id: 'b', title: 'B', user: 'b', host: 'x.example.com', kind: 'site', code: true }, { id: 'a', title: 'A', user: 'a', host: 'www.example.com', kind: 'exact', code: false, rev: 'r' }];
eq('the page\'s own first', loginRows({ what: 'login', logins: L }).map((l) => [l.id, l.other, l.rev]), [['a', false, 'r'], ['b', true, '']]);
eq('only those with a code for a code', loginRows({ what: 'code', logins: L }).map((l) => l.id), ['b']);
eq('nonsense', [loginRows(null), loginRows({ logins: 'x' }), loginRows({ logins: [null, 3, {}] })], [[], [], []]);
console.log(`${bad ? '✗' : '✓'} webpw-model: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
