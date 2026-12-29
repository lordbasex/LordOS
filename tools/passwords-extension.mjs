// passwords-extension.mjs — packs LordOS's own browser extension (assets/browser/passwords) for Chromium and Google Chrome: a .crx
// (CRX3) signed with the extension's key (docs/PASSWORDS-BROWSER.md "The package"; the key: docs/SIGNING.md). Firefox ESR takes the
// folder as it is.
//
// The same files give the same bytes: a zip without compression, names in byte order, one fixed date. So the key signs once for
// each content: the signature is a small file in the repository (assets/browser/passwords.sig.json) and every build puts the package
// together again and checks it with the public half, the "key" of manifest.json. A content that was changed and not signed again,
// or signed with another key, makes no package.
//
//   node tools/passwords-extension.mjs pack OUT.crx           the package, or exit 1 and why
//   node tools/passwords-extension.mjs build                  (npm run build) assets/browser/passwords.crx and passwords.json, which
//                                                             go in LordOS's package; not signed: neither, and it says so
//   tools/release/sign-extension.sh KEY.pem                   signs (the maintainer; "describe" and "sign" here)
//   node tools/passwords-extension.mjs test DIR               a package with a key made for the moment, for tests: DIR gets the
//                                                             folder, test.crx, external.json and id
import { createHash, createPrivateKey, createPublicKey, generateKeyPairSync, sign, verify } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';

const repo = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
export const SOURCE = path.join(repo, 'assets/browser/passwords');
export const SIGNED = path.join(repo, 'assets/browser/passwords.sig.json');
export const INSTALLED = '/usr/lib/lordos/assets/browser/passwords.crx';

// a Chromium id: the first 128 bits of the SHA-256 of the public key, written with a…p
export const idOf = (der) => createHash('sha256').update(der).digest('hex').slice(0, 32).replace(/./g, (c) => String.fromCharCode(97 + parseInt(c, 16)));

const KINDS = /\.(js|json|html|css|png)$/;
// { name: bytes } of the folder. Anything that isn't a plain file of the kinds it has stops here: nothing else is ever signed
export function readTree(dir = SOURCE) {
  const out = {};
  const walk = (rel) => {
    for (const e of fs.readdirSync(path.join(dir, rel), { withFileTypes: true })) {
      const name = rel ? `${rel}/${e.name}` : e.name;
      if (e.isDirectory()) walk(name);
      else if (e.isFile() && KINDS.test(e.name) && /^[A-Za-z0-9_./-]+$/.test(name)) out[name] = fs.readFileSync(path.join(dir, name));
      else throw new Error(`not a file of the extension: ${name}`);
    }
  };
  walk('');
  if (!out['manifest.json']) throw new Error('no manifest.json');
  return out;
}

const TABLE = Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1; return n >>> 0; });
const crc = (b) => { let c = 0xffffffff; for (const x of b) c = TABLE[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };

export function zip(files) {
  const body = [], dir = [];
  let at = 0;
  const names = Object.keys(files).sort((a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b)));
  for (const name of names) {
    const data = files[name], n = Buffer.from(name), h = Buffer.alloc(26);
    h.writeUInt16LE(10, 0); h.writeUInt16LE(0x0800, 2);                  // version; the name is UTF-8
    h.writeUInt16LE(0, 4); h.writeUInt16LE(0, 6); h.writeUInt16LE(0x5a21, 8);     // stored; 2025-01-01 00:00
    h.writeUInt32LE(crc(data), 10); h.writeUInt32LE(data.length, 14); h.writeUInt32LE(data.length, 18); h.writeUInt16LE(n.length, 22);
    body.push(Buffer.from('PK\x03\x04', 'latin1'), h, n, data);
    const tail = Buffer.alloc(14);
    tail.writeUInt32LE(at, 10);
    dir.push(Buffer.from('PK\x01\x02\x0a\x00', 'latin1'), h, tail, n);
    at += 30 + n.length + data.length;
  }
  const d = Buffer.concat(dir), end = Buffer.alloc(22);
  end.write('PK\x05\x06', 0, 'latin1');
  end.writeUInt16LE(names.length, 8); end.writeUInt16LE(names.length, 10); end.writeUInt32LE(d.length, 12); end.writeUInt32LE(at, 16);
  return Buffer.concat([...body, d, end]);
}

// protobuf: a field of bytes
const varint = (n) => { const b = []; for (; n > 127; n = Math.floor(n / 128)) b.push((n & 127) | 128); return Buffer.from([...b, n]); };
const field = (no, data) => Buffer.concat([varint(no * 8 + 2), varint(data.length), data]);
const u32 = (n) => { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; };
const signedData = (der) => field(1, createHash('sha256').update(der).digest().subarray(0, 16));

// what the key signs, as CRX3 says
export const toSign = (der, z) => Buffer.concat([Buffer.from('CRX3 SignedData\x00', 'latin1'), u32(signedData(der).length), signedData(der), z]);
export function crx(der, signature, z) {
  if (!verify('sha256', toSign(der, z), createPublicKey({ key: der, format: 'der', type: 'spki' }), signature)) throw new Error('the signature isn\'t of this content, or isn\'t of this key');
  const header = Buffer.concat([field(2, Buffer.concat([field(1, der), field(2, signature)])), field(10000, signedData(der))]);
  return Buffer.concat([Buffer.from('Cr24'), u32(3), u32(header.length), header, z]);
}

const manifestOf = (files) => JSON.parse(files['manifest.json'].toString());
export const publicHalf = (files) => Buffer.from(manifestOf(files).key || '', 'base64');
export const contentHash = (z) => createHash('sha256').update(z).digest('hex');

// { version, sha256, signature } for the folder, with the private key in keyFile. The browsers replace a package only for a higher
// version: a new content under the version of the last signed one is refused
export function signTree(keyFile, { dir = SOURCE, last = null } = {}) {
  const files = readTree(dir), der = publicHalf(files), key = createPrivateKey(fs.readFileSync(keyFile));
  if (!createPublicKey(key).export({ format: 'der', type: 'spki' }).equals(der)) throw new Error('this isn\'t the key of manifest.json');
  const z = zip(files), version = manifestOf(files).version, sha256 = contentHash(z);
  if (last && last.sha256 !== sha256 && last.version === version) throw new Error(`the content changed since ${version} was signed: raise "version" in manifest.json`);
  const signature = sign('sha256', toSign(der, z), key);
  crx(der, signature, z);
  return { files: Object.keys(files).length, id: idOf(der), version, sha256, signature: signature.toString('base64') };
}

// the package of the folder, checked. signed: what signTree gave
export function pack(signed, dir = SOURCE) {
  const files = readTree(dir), der = publicHalf(files), z = zip(files);
  if (!der.length) throw new Error('manifest.json has no "key"');
  if (contentHash(z) !== signed.sha256 || manifestOf(files).version !== signed.version) throw new Error('assets/browser/passwords changed after it was signed: tools/release/sign-extension.sh');
  return crx(der, Buffer.from(signed.signature, 'base64'), z);
}

// the file that tells Chromium and Chrome where the package is
export const external = (crxPath, version) => `${JSON.stringify({ external_crx: crxPath, external_version: version }, null, 2)}\n`;

// what npm run build does, in out (assets/browser). '' or why there is no package: then nothing of an older one stays either
export function buildInto(out = path.dirname(SOURCE), { dir = SOURCE, signed = SIGNED } = {}) {
  const crxFile = path.join(out, 'passwords.crx'), json = path.join(out, 'passwords.json');
  try {
    if (!fs.existsSync(signed)) throw new Error('it isn\'t signed: tools/release/sign-extension.sh');
    const s = JSON.parse(fs.readFileSync(signed, 'utf8'));
    fs.writeFileSync(crxFile, pack(s, dir));
    fs.writeFileSync(json, external(INSTALLED, s.version));
    return '';
  } catch (e) {
    for (const f of [crxFile, json]) fs.rmSync(f, { force: true });
    return e.message;
  }
}

export function testPackage(out, { version, change } = {}) {
  fs.mkdirSync(out, { recursive: true });
  const keyFile = path.join(out, 'test-key.pem');
  if (!fs.existsSync(keyFile)) fs.writeFileSync(keyFile, generateKeyPairSync('rsa', { modulusLength: 2048 }).privateKey.export({ format: 'pem', type: 'pkcs8' }), { mode: 0o600 });
  const der = createPublicKey(createPrivateKey(fs.readFileSync(keyFile))).export({ format: 'der', type: 'spki' }), dir = path.join(out, 'passwords');
  fs.rmSync(dir, { recursive: true, force: true });
  for (const [name, data] of Object.entries(readTree())) {
    fs.mkdirSync(path.dirname(path.join(dir, name)), { recursive: true });
    const m = name === 'manifest.json' ? JSON.parse(data) : null;
    if (m) { m.key = der.toString('base64'); m.version = version || m.version; change?.(m); }
    fs.writeFileSync(path.join(dir, name), m ? `${JSON.stringify(m, null, 2)}\n` : data);
  }
  const s = signTree(keyFile, { dir });
  fs.writeFileSync(path.join(out, 'test.crx'), pack(s, dir));
  fs.writeFileSync(path.join(out, 'external.json'), external(path.resolve(out, 'test.crx'), s.version));
  fs.writeFileSync(path.join(out, 'id'), `${s.id}\n`);
  return s;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [what, arg, version] = process.argv.slice(2);
  try {
    if (what === 'pack' && arg) {
      if (!fs.existsSync(SIGNED)) throw new Error('the extension isn\'t signed: tools/release/sign-extension.sh');
      const b = pack(JSON.parse(fs.readFileSync(SIGNED, 'utf8')));
      fs.writeFileSync(arg, b);
      console.log(`${arg}: ${b.length} bytes, id ${idOf(publicHalf(readTree()))}, version ${manifestOf(readTree()).version}, signature verified`);
    } else if (what === 'build') {
      const no = buildInto();
      console.log(no ? `the extension of Passwords for Chromium and Google Chrome: no package, ${no}` : 'assets/browser/passwords.crx: signature verified');
    } else if (what === 'describe') {
      const files = readTree(), m = manifestOf(files), old = fs.existsSync(SIGNED) ? JSON.parse(fs.readFileSync(SIGNED, 'utf8')) : null;
      console.log(`LordOS's browser extension, assets/browser/passwords\n  id        ${idOf(publicHalf(files))}\n  version   ${m.version}${old ? ` (signed before: ${old.version})` : ''}`);
      console.log(`  pages     ${[...new Set(m.content_scripts.flatMap((c) => c.matches))].join(', ')}\n  may       ${m.permissions.join(', ')}; if the person allows it: ${(m.optional_permissions || []).join(', ')}`);
      console.log(`  content   ${contentHash(zip(files))}\n  ${Object.keys(files).length} files:`);
      for (const n of Object.keys(files).sort()) console.log(`    ${contentHash(files[n]).slice(0, 16)}  ${n}`);
    } else if (what === 'sign' && arg) {
      const s = signTree(arg, { last: fs.existsSync(SIGNED) ? JSON.parse(fs.readFileSync(SIGNED, 'utf8')) : null });
      fs.writeFileSync(SIGNED, `${JSON.stringify(s, null, 2)}\n`);
      pack(JSON.parse(fs.readFileSync(SIGNED, 'utf8')));                 // read back, and checked with the public half
      console.log(`signed: ${path.relative(process.cwd(), SIGNED)}, version ${s.version}, id ${s.id}; the signature verifies`);
    } else if (what === 'test' && arg) console.log(testPackage(path.resolve(arg), { version }).id);
    else { console.error('usage: passwords-extension.mjs pack OUT.crx | build | describe | sign KEY.pem | test DIR [version]'); process.exit(2); }
  } catch (e) { console.error(`passwords-extension: ${e.message}`); process.exit(1); }
}
