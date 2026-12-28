// driver_kernels_test.mjs — when the desktop says that a DKMS driver stops working on a kernel (sdk/driverkernelsmodel.js).
import assert from 'node:assert';
import fs from 'node:fs';
import { driverNotices, kernelNumber, DRIVER_NAMES } from '../../sdk/driverkernelsmodel.js';

const A = '6.12.122+deb13-amd64', B = '7.3.8+deb13-amd64';
const st = (running, kernels, built, id = 'v4l2loopback') => ({ running, kernels, drivers: [{ id, built }] });

assert.deepEqual(driverNotices(st(A, [A], [A])), [], 'it works: nothing');
assert.deepEqual(driverNotices(st(B, [A, B], [A, B])), [], 'it works on both: nothing');
const next = driverNotices(st(A, [A, B], [A]));
assert.deepEqual(next, [{ id: 'v4l2loopback', kernel: B, when: 'next', back: A, key: `v4l2loopback ${B} next` }], 'before the restart');
assert.deepEqual(driverNotices(st(A, [A, B], [A]), [next[0].key]), [], 'once');
const now = driverNotices(st(B, [A, B], [A]), [next[0].key]);
assert.equal(now.length, 1, 'and once more on that kernel');
assert.equal(now[0].when, 'now');
assert.equal(now[0].back, A, 'the kernel to choose in the boot menu');
assert.equal(driverNotices(st(B, [B], []))[0].back, '', 'it works on none that is installed');
assert.deepEqual(driverNotices(st(A, [B], [A])), [], "a running kernel that isn't Debian's: nothing about the next one");
assert.deepEqual(driverNotices(st(B, [B], [], 'nvidia')), [], 'a driver LordOS has no text for');
assert.deepEqual(driverNotices(null), []);
assert.deepEqual(driverNotices({ running: '', kernels: [], drivers: [] }), []);
assert.equal(kernelNumber(B), '7.3.8');
assert.equal(Object.keys(DRIVER_NAMES).length, 3);
// the three drivers of packaging/dkms are told the same way, each with a name in the catalog
const names = JSON.parse(fs.readFileSync(new URL('../../assets/locales/en/shell.json', import.meta.url)));
for (const id of ['broadcom-sta', 'v4l2loopback', 'linux-apfs-rw']) {
  assert.equal(driverNotices(st(A, [A, B], [A], id))[0].when, 'next', `${id}: before the restart`);
  assert.equal(driverNotices(st(B, [A, B], [A], id))[0].back, A, `${id}: the kernel to go back to`);
  assert(names[DRIVER_NAMES[id].replace('shell.', '')], `${id} has a name`);
}
console.log('driver_kernels_test: ok');
