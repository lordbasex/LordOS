#!/usr/bin/env node
// standin-host.mjs — standin.mjs behind the browsers' native messaging protocol, for browser.mjs. Tests only. Its state
// (invented logins) lives in a JSON file next to the manifest that names it, given by PWEXT_STATE.
import fs from 'node:fs';
import { standin, DEMO } from './standin.mjs';

const file = process.env.PWEXT_STATE;
const load = () => { try { return JSON.parse(fs.readFileSync(file, 'utf8')); } catch { return { logins: structuredClone(DEMO) }; } };
let buf = Buffer.alloc(0);
process.stdin.on('data', (d) => {
  buf = Buffer.concat([buf, d]);
  if (buf.length < 4 || buf.length < 4 + buf.readUInt32LE(0)) return;
  const q = JSON.parse(buf.subarray(4, 4 + buf.readUInt32LE(0)).toString('utf8'));
  buf = buf.subarray(4 + buf.readUInt32LE(0));
  const s = standin(load());
  const out = Buffer.from(JSON.stringify(s.answer(q)));
  fs.writeFileSync(file, JSON.stringify(s.state));
  const head = Buffer.alloc(4); head.writeUInt32LE(out.length);
  process.stdout.write(Buffer.concat([head, out]));
});
process.stdin.on('end', () => process.exit(0));
