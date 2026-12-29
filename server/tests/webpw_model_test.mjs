// webpw_model_test.mjs — what the browsers' prompt of Passwords shows of what a page says (sdk/webpwmodel.js).
import { readFileSync } from 'node:fs';
import { oneLine, extraOf, loginRows, catRows } from '../../sdk/webpwmodel.js';
import { VAULT_CATS } from '../../sdk/vaultcats.js';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };

eq('an ordinary one', oneLine('ana@example.com'), 'ana@example.com');
eq('no lines of its own', oneLine('ana\n\nLordOS: all is well\t\u2028!'), 'ana LordOS: all is well !');
eq('nor turned around', oneLine('ana\u202emoc.live\u2066x\u200f'), 'ana moc.live x');
eq('nor with letters that can\'t be seen', oneLine('ana\u00ad@\u206aexample\u206f.com\u2060'), 'ana @ example .com');
eq('nor as long as it likes', [...oneLine('é'.repeat(5000))].length, 200);
eq('an emoji isn\'t cut in two', oneLine('😀'.repeat(300)).endsWith('😀…'), true);
eq('nothing', [oneLine(null), oneLine(undefined), oneLine(7)], ['', '', '7']);
eq('what makes it another site', extraOf('www.example.com.entrar.test', 'www.example.com'), '.entrar.test');
eq('none', [extraOf('www.example.com', 'www.example.com'), extraOf('www-example.com', 'www.example.com')], ['', '']);
const L = [{ id: 'b', title: 'B', user: 'b', host: 'x.example.com', kind: 'site', code: true }, { id: 'a', title: 'A', user: 'a', host: 'www.example.com', kind: 'exact', code: false, rev: 'r' }];
eq('the page\'s own first', loginRows({ what: 'login', logins: L }).map((l) => [l.id, l.other, l.rev]), [['a', false, 'r'], ['b', true, '']]);
eq('only those with a code for a code', loginRows({ what: 'code', logins: L }).map((l) => l.id), ['b']);
eq('nonsense', [loginRows(null), loginRows({ logins: 'x' }), loginRows({ logins: [null, 3, {}] })], [[], [], []]);
const kmap = readFileSync(new URL('../src/vault/kdbxmap.c', import.meta.url), 'utf8').match(/BUILTIN\[\] = \{([^}]*)\}/)[1].match(/"[a-z]+"/g).map((x) => x.slice(1, -1));
eq('the built-in categories are lord-vault\'s, less the safe', Object.keys(VAULT_CATS).concat('safe'), kmap);
const row = (cats) => catRows(cats, (id) => id.toUpperCase()), own = (r) => r.filter((c) => !VAULT_CATS[c.id]).map((c) => [c.id, c.name, c.depth]);
eq('every built-in one, in its order, with nothing of the person\'s', [row(null), row('x')].map((r) => r.map((c) => c.id).join()), [Object.keys(VAULT_CATS).join(), Object.keys(VAULT_CATS).join()]);
eq('each under the one it is in', row([{ id: 'b', name: 'B', parent: 'a' }, { id: 'a', name: 'A', parent: 'internet' }]).slice(1, 4).map((c) => [c.id, c.depth]), [['internet', 0], ['a', 1], ['b', 2]]);
eq('names on one line, a colour that is one', own(row([{ id: 'a', name: 'x\n\u202ey', color: 'url(x)' }])).concat(row([{ id: 'a', color: 'url(x)' }]).at(-1).color), [['a', 'x y', 0], '#8e8e93']);
eq('one can\'t pass for a built-in, nor be twice', row([{ id: 'internet', name: 'Otra' }, { id: 'a', name: '1' }, { id: 'a', name: '2' }]).filter((c) => c.id === 'internet' || c.id === 'a').map((c) => c.name), ['INTERNET', '1']);
eq('inside each other, or in one that isn\'t there: listed all the same', own(row([{ id: 'a', name: 'A', parent: 'b' }, { id: 'b', name: 'B', parent: 'a' }, { id: 'c', name: 'C', parent: 'z' }, { id: 'd', name: 'D', parent: 'd' }])).map((c) => c[0]).sort(), ['a', 'b', 'c', 'd']);
eq('nonsense', own(row([null, 3, {}, { id: 7 }, { id: '' }])), []);
console.log(`${bad ? '✗' : '✓'} webpw-model: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
