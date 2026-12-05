// alma_eval_lib.mjs — what tests/alma_eval.mjs runs on: a private desktop (lordos-mcp --headless, speaking MCP over its
// stdio as any agent does) and the real engine (its own llama-server with lord-llm's arguments, on a socket in a
// private folder). Nothing of the person's session is read or touched: not their desktop, not their engine.
import { spawn, spawnSync } from 'node:child_process';
import http from 'node:http';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { appWords } from '../../sdk/almaskills.js';

export const HERE = path.dirname(fileURLToPath(import.meta.url));
export const SERVER = path.resolve(HERE, '..');
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ---- the private desktop ----
export class Desk {
  constructor(p, home) { this.p = p; this.home = home; this.id = 0; this.buf = ''; this.waiting = new Map(); this.dir = ''; }

  // app: the app open at the start; lang: the desktop's language; level: the connection's (Alma's is `approve`)
  static async start(app, { lang = 'en', level = 'approve', mcp = path.join(SERVER, 'build/lordos-mcp'), server = '', env = {} } = {}) {
    const home = fs.mkdtempSync(path.join(os.tmpdir(), 'alma-eval-'));
    const e = { ...process.env, HOME: home, LORDOS_MCP_LANG: lang, ...env };
    if (server) e.LORDOS_MCP_SERVER = server;
    for (const k of ['DBUS_SESSION_BUS_ADDRESS', 'LORD_HANDS_QA_LEVEL', 'LORD_HANDS_QA_APPROVE', 'LORD_HANDS_QA_APPROVE_MS', 'LORDOS_MCP_LEVEL', 'WAYLAND_DISPLAY', 'DISPLAY']) if (!(k in env)) delete e[k];
    const p = spawn(mcp, ['--headless', app, '--level', level], { env: e, stdio: ['pipe', 'pipe', 'pipe'] });
    const d = new Desk(p, home);
    p.stdout.setEncoding('utf8');
    p.stdout.on('data', (c) => d.feed(c));
    await new Promise((resolve, reject) => {
      let err = '';
      const t = setTimeout(() => reject(new Error(`the QA desktop did not start: ${err.slice(-300)}`)), 120000);
      p.stderr.setEncoding('utf8');
      p.stderr.on('data', (c) => {
        err += c;
        const m = /demo home (\S+)\/home/.exec(err);
        if (m) { d.dir = m[1]; clearTimeout(t); resolve(); }
      });
      p.on('exit', () => { clearTimeout(t); reject(new Error(`lordos-mcp ended: ${err.slice(-300)}`)); });
    });
    await d.req('initialize', { protocolVersion: '2025-06-18', clientInfo: { name: 'alma-eval' } });
    return d;
  }

  feed(chunk) {
    this.buf += chunk;
    for (;;) {
      const i = this.buf.indexOf('\n');
      if (i < 0) break;
      const line = this.buf.slice(0, i);
      this.buf = this.buf.slice(i + 1);
      let m = null;
      try { m = JSON.parse(line); } catch (e) { continue; }
      if (m && m.id != null && this.waiting.has(m.id)) { const w = this.waiting.get(m.id); this.waiting.delete(m.id); w(m); }
    }
  }

  req(method, params = {}) {
    const id = ++this.id;
    return new Promise((resolve, reject) => {
      const t = setTimeout(() => { this.waiting.delete(id); reject(new Error(`no answer to ${method}`)); }, 120000);
      this.waiting.set(id, (m) => { clearTimeout(t); resolve(m); });
      this.p.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', id, method, params })}\n`);
    });
  }

  // one tool call → the MCP result ({ content, isError, _meta })
  async call(name, args = {}) { const m = await this.req('tools/call', { name, arguments: args }); return m.result || { isError: true, content: [] }; }

  async text(name, args = {}) {
    const r = await this.call(name, args);
    const t = (r.content || []).filter((c) => c.type === 'text').map((c) => c.text).join('\n');
    return (r.isError ? 'ERROR: ' : '') + t;
  }

  async close() {
    try { this.p.stdin.end(); } catch (e) { /* gone */ }
    await Promise.race([new Promise((r) => this.p.on('exit', r)), sleep(15000)]);
    if (this.p.exitCode == null) this.p.kill('SIGKILL');          // our own child, by its pid
    fs.rmSync(this.home, { recursive: true, force: true });
  }
}

// ---- the engine ----
// ALMA_EVAL_MODEL_DIR: another folder of <id>.gguf files, to measure a model that is not installed (the 4B run of
// 2026-12-04)
export const MODEL_DIR = process.env.ALMA_EVAL_MODEL_DIR || '/usr/share/lordos/llm';
export const ENGINE = '/usr/bin/llama-server';
// lord-llm's arguments for the processor (src/llm/llmjail.c LJ_COMMON, argv_cpu): the same context, one request, no
// prompt cache, no thinking, nothing online
const engineArgs = (model, threads) => ['-m', model, '--host', 'engine.sock', '-t', String(threads), '-tb', String(threads), '--threads-http', '2',
  '-c', '4096', '-np', '1', '--no-webui', '--no-slots', '-cram', '0', '--offline', '--reasoning', 'off', '--no-warmup', '-ngl', '0', '-dev', 'none'];

export class Engine {
  constructor(p, dir) { this.p = p; this.dir = dir; this.sock = path.join(dir, 'engine.sock'); }

  static async start(model, threads) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'alma-eval-llm-'));
    fs.chmodSync(dir, 0o700);
    const log = fs.openSync(path.join(dir, 'engine.log'), 'w');
    const p = spawn('nice', ['-n', '10', ENGINE, ...engineArgs(model, threads)], { cwd: dir, stdio: ['ignore', log, log] });
    const e = new Engine(p, dir);
    for (let i = 0; i < 600; i++) {
      if (p.exitCode != null) throw new Error('the engine ended');
      if (fs.existsSync(e.sock)) { try { const r = await e.http('GET', '/health'); if (r.status === 200) return e; } catch (x) { /* not yet */ } }
      await sleep(500);
    }
    throw new Error('the engine did not load the model');
  }

  http(method, url, body) {
    return new Promise((resolve, reject) => {
      const data = body ? Buffer.from(body) : null;
      const r = http.request({ socketPath: this.sock, path: url, method, headers: data ? { 'Content-Type': 'application/json', 'Content-Length': data.length } : {}, timeout: 600000 }, (res) => {
        let out = '';
        res.setEncoding('utf8');
        res.on('data', (c) => { out += c; });
        res.on('end', () => resolve({ status: res.statusCode, body: out }));
      });
      r.on('error', reject);
      r.on('timeout', () => r.destroy(new Error('timeout')));
      if (data) r.write(data);
      r.end();
    });
  }

  // one request's body (as llm/agent.c made it) → { content, promptTokens, tokens, ms } ; throws with .code as llm/engine.c names it
  async ask(body) {
    const t0 = Date.now();
    const r = await this.http('POST', '/v1/chat/completions', body);
    let o = null;
    try { o = JSON.parse(r.body); } catch (e) { o = null; }
    const msg = o && o.choices && o.choices[0] && o.choices[0].message;
    if (r.status !== 200 || !msg || typeof msg.content !== 'string') { const e = new Error('llm.failed'); e.code = 'llm.failed'; e.detail = r.body.slice(0, 300); throw e; }
    return { content: msg.content, promptTokens: (o.usage || {}).prompt_tokens || 0, tokens: (o.usage || {}).completion_tokens || 0, ms: Date.now() - t0 };
  }

  async close() {
    this.p.kill('SIGTERM');                                       // our own child, by its pid
    await Promise.race([new Promise((r) => this.p.on('exit', r)), sleep(8000)]);
    if (this.p.exitCode == null) this.p.kill('SIGKILL');
    fs.rmSync(this.dir, { recursive: true, force: true });
  }
}

// the request lord-server would make (build/alma-agent-body: llm/agent.c llm_agent_body), or null when it refuses it
export function agentBody(req) {
  const r = spawnSync(path.join(SERVER, 'build/alma-agent-body'), [], { input: JSON.stringify(req), encoding: 'utf8', maxBuffer: 1 << 24 });
  return r.status === 0 ? r.stdout : null;
}

// ---- what the shell would give with an order: the launcher's apps and their skills, the labels ----
const ROOT = path.resolve(SERVER, '..');
const readJson = (p) => { try { return JSON.parse(fs.readFileSync(p, 'utf8')); } catch (e) { return null; } };
// t('notes.new') as sdk/i18n.js finds it: assets/locales/<lang>/<namespace>.json, then English
export function labels(lang) {
  const cache = new Map();
  const ns = (l, n) => { const k = `${l}/${n}`; if (!cache.has(k)) cache.set(k, readJson(path.join(ROOT, 'assets/locales', l, `${n}.json`)) || {}); return cache.get(k); };
  return (key) => { const i = key.indexOf('.'); if (i < 0) return null; const n = key.slice(0, i), rest = key.slice(i + 1); const v = ns(lang, n)[rest] ?? ns('en', n)[rest]; return typeof v === 'string' ? v : null; };
}
// the apps of apps/ a launcher lists (sdk/windows.js listApps: not hidden, not the live system's), named in `lang`
export function launcherApps(lang) {
  const t = labels(lang);
  const dir = path.join(ROOT, 'apps');
  return fs.readdirSync(dir).map((id) => readJson(path.join(dir, id, 'manifest.json'))).filter((m) => m && m.id && !m.hidden && !m.live && !m.builtin)
    .map((m) => ({ id: m.id, name: t(`apps.${m.id}`) || m.name, skills: m.skills || [] })).map((a) => ({ ...a, words: appWords(a) }));
}
