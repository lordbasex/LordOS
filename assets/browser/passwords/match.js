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
  // shown: what the person reads, with everything that makes it another place
  return { origin: u.origin, https, host, port: u.port || (https ? '443' : '80'), plain: !u.port, shown: `${https ? '' : 'http://'}${u.host}` };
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

// ---- what the page says about itself ----
//
// Everything a page declares that a decision rests on goes through this one function, and every surface (the menu, a pick
// in it, the toolbar's popup, the moment of writing) uses the answer as it is: nobody asks again in another way, and
// nothing in it can be overridden by a click. When in doubt it says no.
//
//   declared: { actions: every address the form can send to, ancestors: the origins around a frame }
//   page:     { origin, frame }: the browser's word
//
//   → { place: 'top' | 'own' (a frame in its own site) | 'foreign' (in another's, or not known),
//       send:  true, or false: this form is not filled,
//       why:   '' | 'away' (some address is another site, or drops the encryption) | 'unknown' (it can't be told),
//       to:    every distinct place that made it so, for the person to read,
//       menu:  whether the menu in the page may offer anything }
const MAX_ACTIONS = 64, MAX_ADDRESS = 8192, MAX_AROUND = 32;

function wayOut(text, page, siteOf) {
  if (/^javascript:/i.test(text)) return '';                      // sends nothing by itself; a page that runs scripts needs no form
  const target = parseOrigin(text);
  if (!target) return text.slice(0, 40);
  if (page.https && !target.https) return target.shown;
  return target.origin === page.origin || sameSite(target.origin, page.origin, siteOf) ? '' : target.shown;
}

export function verdict(page, declared, siteOf) {
  const at = parseOrigin(page.origin);
  const { actions, ancestors } = declared || {};
  let place = 'top';
  if (page.frame !== 0) {
    const known = Array.isArray(ancestors) && ancestors.length > 0 && ancestors.length <= MAX_AROUND;
    place = at && known && ancestors.every((a) => sameSite(a, at.origin, siteOf)) ? 'own' : 'foreign';
  }
  const readable = !!at && Array.isArray(actions) && actions.length <= MAX_ACTIONS && actions.every((a) => typeof a === 'string' && a && a.length <= MAX_ADDRESS);
  const to = readable ? [...new Set(actions.map((a) => wayOut(a, at, siteOf)).filter(Boolean))] : [];
  const send = readable && !to.length;
  return Object.freeze({ place, send, why: send ? '' : readable ? 'away' : 'unknown', to: Object.freeze(to), menu: send && place !== 'foreign' });
}
