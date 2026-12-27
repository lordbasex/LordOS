// The filters shared by the private statistics (stats.mjs) and the saved totals (totals.mjs), and how long the logs are
// kept. Nothing here reads a file or calls AWS.

// How many days lordos.org's request logs, which hold IP addresses, are kept. The one place it is written: stats.mjs and
// totals.mjs use it, and tools/web/totals_test.mjs checks that the legal pages (web/content/legal/) say the same number.
// CloudWatch takes only the values of RETENTION_VALUES. Distinct visitors of a period can only be counted while the logs of
// all of it are there: 60 days is the least that keeps a month's figure for them; under it there are only the day's and the week's.
export const RETENTION_DAYS = 60;
export const RETENTION_VALUES = [1, 3, 5, 7, 14, 30, 60, 90, 120, 150, 180, 365, 400, 545, 731, 1096, 1827, 2192, 2557, 2922, 3288, 3653];

export const UA = '`cs(User-Agent)`';
export const BOTS = '/(?i)bot|crawl|spider|slurp|curl|wget|python|go-http|headless|lighthouse|preview|monitor|externalhit|ahrefs|semrush|scan|httpclient|java\\/|okhttp|axios|node-fetch|lordos-stats-test/';
// A page view: a successful GET of an HTML page, not the APT repository, not a bot.
export const PAGE = '`cs-method` = "GET" and `sc-status` in ["200", "304"] and `cs-uri-stem` like /\\/$|\\.html$/'
  + ' and `cs-uri-stem` not like /^\\/(apt|apt-staging|keys)\\//';
export const HUMAN_PAGES = `filter ${PAGE} and ${UA} not like ${BOTS}`;
// Operating system and kind of device from the user agent (Android and iOS before Linux and macOS,
// whose names also appear in their user agents).
export const OS = `parse ${UA} /(?<os_raw>Android|iPhone|iPad|CrOS|Windows|Macintosh|Linux)(?!.*(Android|iPhone|iPad))/`
  + ' | fields coalesce(os_raw, "Otro") as os_name'
  + ' | fields if(os_name = "Macintosh", "macOS", if(os_name = "iPhone" or os_name = "iPad", "iOS", if(os_name = "CrOS", "ChromeOS", os_name))) as sistema';

// ---- LordOS computers: its requests to lordos.org/apt, counted since the policy said so (2026-11-12)
export const SINCE = `toMillis(@timestamp) >= ${Date.UTC(2026, 10, 12)}`;
// the clients that check for updates: LordOS's own package engine and apt (the user agent is URL-encoded)
export const CLIENT = `${UA} like /LordOS-pkg|APT-HTTP/`;
export const OK = '`sc-status` in ["200", "304"]';
// the daily check: every check starts with the signed index of the live repository
export const CHECK = `filter ${SINCE} and \`cs-method\` = "GET" and \`cs-uri-stem\` = "/apt/dists/stable/InRelease" and ${OK} and ${CLIENT}`;
export const REPO = `${SINCE} and \`cs-uri-stem\` like /^\\/apt\\//`;
// a package downloaded whole: pool/<component>/<letter>/<source>/<name>_<version>_<arch>.deb
export const DEB = `filter ${REPO} and \`cs-method\` = "GET" and \`sc-status\` = "200" and \`cs-uri-stem\` like /\\.deb$/ and ${CLIENT}`
  + ' | parse `cs-uri-stem` /^\\/apt\\/pool\\/(?<componente>[^\\/]+)\\/.*\\/(?<paquete>[^\\/_]+)_(?<version>[^_\\/]+)_(?<arq>[a-z0-9]+)\\.deb$/';
