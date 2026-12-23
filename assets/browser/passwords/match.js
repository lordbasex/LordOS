// match.js — which saved login belongs to which page (docs/PASSWORDS-BROWSER.md, "Matching").
//
// Pure rules: no DOM, no browser API. The extension runs them to decide what it asks for and what it shows, and
// LordOS runs its own copy again before it lets go of anything: a mistake or a lie on this side must not be enough.
//
// siteOf(host) → the registrable domain ("example.co.uk"), or '' for a public suffix, an address or an unknown name.
// In the browser it is chrome.publicSuffix; in the tests, a small fixed list.

const LOOPBACK = /^(localhost|.+\.localhost|127(\.\d{1,3}){3}|\[::1\])$/;
const IPV4 = /^\d{1,3}(\.\d{1,3}){3}$/;

// The parts of a web origin, or null. Only http and https; never an opaque origin ("null": a sandboxed frame, a
// data: page), a name with a trailing dot (another origin to the browser, the same machine to DNS), or an empty label.
export function parseOrigin(text) {
  if (typeof text !== 'string' || !text || text.length > 2048 || text === 'null') return null;
  let u;
  try { u = new URL(text); } catch { return null; }
  if (u.protocol !== 'https:' && u.protocol !== 'http:') return null;
  const host = u.hostname;
  if (!host || host.length > 253 || host.endsWith('.') || host.startsWith('.') || host.includes('..')) return null;
  const https = u.protocol === 'https:';
  return { origin: u.origin, https, host, port: u.port || (https ? '443' : '80'), plain: !u.port };
}

// What the person has written in an entry's website field. People write "example.com" as often as an address: with no
// scheme it means https. A port or a path is fine; anything with a user name in it is read as the browser would (the
// host is what comes after the @).
export function parseSaved(text) {
  if (typeof text !== 'string') return null;
  const s = text.trim();
  if (!s || /[\s\\\u0000-\u001f]/.test(s)) return null;
  const hasScheme = /^[a-z][a-z0-9+.-]*:\/\//i.test(s);
  if (!hasScheme && /^[a-z][a-z0-9+.-]*:(?!\d)/i.test(s)) return null;   // mailto:, javascript:, data:
  return parseOrigin(hasScheme ? s : `https://${s}`);
}

export const isAddress = (host) => IPV4.test(host) || host.startsWith('[');
export const isLoopback = (host) => LOOPBACK.test(host);

// How a saved address stands to the page:
//   'exact'     the same host, port and scheme (or saved for http and the page is that same host on https)
//   'site'      another host of the same registrable domain, both on https and on the default port: never offered as
//               if it were the same, the person confirms it
//   'insecure'  the login was saved for https and this page is the same host without it: never filled
//   null        nothing to do with this page
export function compare(savedText, pageText, siteOf) {
  const saved = parseSaved(savedText);
  const page = parseOrigin(pageText);
  if (!saved || !page) return null;
  if (saved.host === page.host) {
    if (saved.https && !page.https) return saved.plain && page.plain ? 'insecure' : null;
    if (saved.https === page.https) return saved.port === page.port ? 'exact' : null;
    return saved.plain && page.plain ? 'exact' : null;                    // http → https, default ports
  }
  if (!saved.https || !page.https || !saved.plain || !page.plain) return null;
  if (isAddress(saved.host) || isAddress(page.host)) return null;
  const a = siteOf(saved.host), b = siteOf(page.host);
  return a && a === b ? 'site' : null;
}

// Best of an entry's addresses (its website, and the ones the person added with "Always here").
const RANK = { exact: 3, site: 2, insecure: 1 };
export function best(urls, pageText, siteOf) {
  let kind = null;
  for (const url of urls || []) {
    const k = compare(url, pageText, siteOf);
    if ((RANK[k] || 0) > (RANK[kind] || 0)) kind = k;
  }
  return kind;
}

export function sameSite(a, b, siteOf) {
  const x = parseOrigin(a), y = parseOrigin(b);
  if (!x || !y) return false;
  if (x.origin === y.origin) return true;
  if (!x.https || !y.https || isAddress(x.host) || isAddress(y.host)) return false;
  const s = siteOf(x.host);
  return !!s && s === siteOf(y.host);
}

// Where a form sends what is typed in it. A form put into a page by someone who can write HTML there but not run
// scripts would take the password to another site with nothing to see: that needs the person's word.
//   'ok' | 'elsewhere' (another site) | 'plain' (from https to http: never filled)
export function actionRisk(actionText, pageText, siteOf) {
  if (!actionText) return 'ok';
  const page = parseOrigin(pageText);
  const target = parseOrigin(actionText);
  if (!page) return 'elsewhere';
  if (!target) return /^javascript:/i.test(actionText) ? 'ok' : 'elsewhere';
  if (page.https && !target.https) return 'plain';
  return target.origin === page.origin || sameSite(target.origin, page.origin, siteOf) ? 'ok' : 'elsewhere';
}

// The worst of all the addresses a form can send to, and which one: the order they come in must not matter.
const WORSE = { ok: 0, elsewhere: 1, plain: 2 };
export function formRisk(actions, pageText, siteOf) {
  let out = { risk: 'ok', to: '' };
  if (!Array.isArray(actions) || actions.length > 64) return { risk: 'elsewhere', to: '?' };
  for (const a of actions) {
    const risk = typeof a === 'string' && a.length <= 8192 ? actionRisk(a, pageText, siteOf) : 'elsewhere';
    if (WORSE[risk] > WORSE[out.risk]) out = { risk, to: parseOrigin(a)?.host || String(a).slice(0, 60) };
  }
  return out;
}

// A frame may offer its menu only when everything around it is the same site. unknown: the browser didn't say.
export function framePlace(origin, ancestors, framed, siteOf) {
  if (!framed) return 'top';
  if (!Array.isArray(ancestors) || !ancestors.length) return 'foreign';
  return ancestors.every((a) => sameSite(a, origin, siteOf)) ? 'own' : 'foreign';
}
