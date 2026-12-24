# Databases

Databases (`apps/databases/`, since 0.8.8.7) is the MySQL / MariaDB client. The approved mockups cover
Connect, Structure, Content, Query, Relations, Triggers, Table Info, Users, Console, Processes, Export, Import,
Sheets and Preferences. Today the app has favorites and groups, Connect, Structure, Content, Query, Table Info
and Console; the Relations, Triggers, Users and Processes panes only show a "later" placeholder, and Export,
Import (of data) and Preferences are not built yet (phase 2, below). It reads Sequel Ace's and
Sequel Pro's favorites from a Mac disk or home folder (see "Importing").

**An optional app since 0.8.9.6.3.** `lord-sql` is the `lordos-databases` package
(`tools/iso/mkdeb-databases.sh`), which a new system doesn't have: Store → LordOS apps installs it, and a system updated
from 0.8.9.6.2 keeps it (`lordos` recommends it). Without it Databases is out of the launcher and offered from the
Store; removing it keeps the favorites and their passwords ([PACKAGES.md](PACKAGES.md), "Optional LordOS apps").

## How it connects

```
apps/databases  ──lord.sql.request/poll──▶  lord-server (ui/js_sql.c, sql/sqlc.c)
                                              │ reads the favorite by id from favorites.json
                                              │ resolves it; the sql connector (lordos:sql in the
                                              │ firewall) makes the TCP socket; a Unix socket is local
                                              ▼
                                           lord-sql (sql/lordsql.c), one process per connection,
                                           sandboxed, no sockets of its own: gets the connected fd,
                                           speaks the MySQL protocol, TLS (OpenSSL), auth plugins
```

- **lord-server never takes a host from JS.** `open` names a favorite id; lord-server reads host, port, socket
  and TLS settings from `~/.config/lordos/databases/favorites.json`. Quick Connect saves a favorite marked
  `quick: true` first. The folder is in `fsops_protected`, and the file is written only by
  `lord.sql.saveFavorites`, which validates it and refuses any key that could hold a secret.
- **lord-sql** is started like `lord-maild`: fixed path (`<lord-server dir>/lord-sql`, owned by root or the
  user, not writable by others), no arguments, `LANG` only, channel on fd 3, the connected socket on fd 4. It
  loads the CA bundle and calls `sandbox_apply_helper` (scope `lordos-sql`; no socket, connect, bind or exec;
  no files) before it reads a byte from the server. It links OpenSSL (TLS starts in the middle of the MySQL
  handshake, and `caching_sha2_password` without TLS needs RSA), which makes it the fifth binary to do so.
- **One connection, one process.** Closing or cancelling kills it; a crash only closes that tab.
- **Passwords** live in the keyring (`databases:<favorite id>`, account = user, shown in Passwords under the
  session keyring), reach lord-sql in memory in the `open` request, and are never written to disk, the console
  or logs. Every password field has the 🔑 `<AutofillButton>`: the password kept for that favorite, and the
  Passwords entries whose host field or site is exactly the favorite's host (no title guesses; none for a
  socket), each shown with its host, while the vault is unlocked; the secret leaves lord-vault only when the
  user picks one.
- **Certificates** are checked against the system store (or the favorite's CA file, opened by lord-server, and never one in
  a folder other computers have open)
  and the host name. A failure is an event; only an explicit Trust stores that sha256 in the favorite.
- **The password itself** (`caching_sha2_password` full authentication, the first login of a user on MySQL 8)
  goes only over TLS whose certificate was verified or trusted by fingerprint: over plain text, or TLS with an
  unchecked certificate (`preferred`, `required`), whoever sits in the middle could read it, so the login fails
  with `tls` and asks for `verify`. The server's RSA key is never requested.
- **The compositor never waits**: every call is asynchronous; results are polled.
- **Not in the broker**: isolated `.lpk` apps get no `lord.sql`.

## SSH tunnel

A favorite of type SSH reaches its database through `ssh -W <db host>:<db port>` to the favorite's SSH server, run by
lord-server (`server/src/sql/sshtun.c`, `connect_ssh` in `sqlc.c`; approved 2026-11-10, see AGENTS.md). The database
host and port are as the SSH server sees them (`localhost:3306` for a database on that same machine). ssh's stdin and
stdout are lord-sql's socket: nothing listens on this computer, and the tunnel ends with the connection.

- **Fixed and closed:** `/usr/bin/ssh -F none` (the user's `~/.ssh/config` is never read: a `ProxyCommand` there would
  run anything), `BatchMode=yes`, no proxy, no control master, no local command, no agent or X11 forwarding, only the
  favorite's private key (`IdentitiesOnly`). Hosts and the user are checked so none can pass for an option, and `--`
  comes before the server. The key has to be the user's own file under home or a mount that nobody else can read
  (`chmod 600`); a key with a passphrase works when it is loaded in the user's SSH agent.
- **The server key:** the first connection runs ssh with every authentication off, only to learn the server's key,
  and shows its SHA-256 fingerprint ("First connection to this SSH server"). Trust and Connect keeps the key in the
  favorite (`ssh.hostKey`); from then on ssh accepts only that key (a known_hosts file of that one connection,
  `StrictHostKeyChecking=yes`), and a different one is refused ("hostkey"; Forget, next to the tunnel's fields,
  starts over).
- **Errors** from ssh's stderr (`ssh_err_code`): `sshauth` (the key was refused), `sshkey` (the key file can't be
  used), `sshforward` (the SSH server would not open the database's port), `hostkey`, `dns`, `connect`, `ssh`.
- **Not yet:** a password for the SSH server (keys only) and jump hosts.
- Tested: `tests/sqlc_test.c` (the key, its fingerprint against `ssh-keygen -l`, known_hosts lines, ssh's argv with
  hostile hosts, users and paths, the errors), and end to end through a real sshd to MariaDB 11.8 on a VM.

## lord.sql (native)

| Call | |
| --- | --- |
| `available()` | lord-sql is installed |
| `favorites()` | the favorites file as a JSON string (`{"version":1,"groups":[],"favorites":[]}` when missing) |
| `saveFavorites(json)` | validates and writes it (0600, atomic); throws on a bad file |
| `request(json)` | → request id, or -1; `json` is `{"op": …, …}` |
| `poll()` | → `[{ id, type: 'ok'\|'err'\|'evt', data }]` |

Requests:

| op | arguments | reply |
| --- | --- | --- |
| `open` | `fav`, `password?`, `database?` | `{ conn, server: { version, flavor: 'mariadb'\|'mysql' }, threadId, tls: { version, cipher, verified } \| null, db }` |
| `query` | `conn`, `sql`, `maxRows?` (default 1000, at most 200000) | `{ results: [Result], ms }` |
| `use` | `conn`, `db` | `{}` |
| `ping` | `conn` | `{ ms }` |
| `close` | `conn` | `{}` |

`Result` is one per statement: `{ columns: [Column], rows: [[string \| null]], affected, insertId, warnings,
info, truncated }`. A statement without rows has `columns: []`. `Column` is `{ name, orgName, table, orgTable,
db, type (protocol number), typeName ('INT', 'VARCHAR', …), length, decimals, charset, flags: { notNull, pk,
unique, multiKey, unsigned, zerofill, binary, autoInc, blob } }`. Binary values (charset 63) come as
`"\u0000hex:<hex>"`. A result over 64 MB or `maxRows` stops reading, sets `truncated` and discards the rest.

Errors (`data.error`): `unavailable`, `notfound` (favorite), `dns`, `connect`, `tls`, `cert`, `auth`, `sql`
(with `errno`, `sqlstate`, `message`), `closed`, `busy` (a query is running), `toolarge`, `unsupported`.

Events: `{ ev: 'closed', conn, reason }`, `{ ev: 'cert', conn, fav, sha256, subject, issuer, problem }`.

One query runs per connection at a time (`busy` otherwise); at most 16 connections.

## favorites.json

```json
{ "version": 1,
  "groups": [{ "id": "g1", "name": "Clients", "parent": null, "expanded": true }],
  "favorites": [{
    "id": "prod-shop", "name": "prod-shop", "group": "g1", "color": 0,
    "type": "tcp", "host": "db.example.net", "port": 3306, "user": "shop_admin", "database": "shop",
    "socket": "", "ssh": { "host": "", "port": 22, "user": "", "key": "", "hostKey": "" },
    "tls": { "mode": "preferred", "ca": "", "cert": "", "key": "" },
    "cloud": { "service": "", "region": "", "iamProfile": "" },
    "readOnly": false, "production": true, "timeZone": "", "trust": "",
    "imported": { "from": "sequel-ace", "id": "…" }, "quick": false }] }
```

`type`: `tcp`, `socket`, `ssh`, `cloud`. `tls.mode`: `off`, `preferred` (encrypt when the server offers it),
`required`, `verify` (required, and the certificate and host name must check). `color`: 0–6 (red, orange,
yellow, green, blue, purple, gray) or null. `tcp`, `socket` and `cloud` open with a password,
`ssh` through the SSH tunnel (above; `ssh.hostKey` is the trusted server key); a `cloud` favorite with an IAM
profile and no password answers `unsupported` (IAM tokens are phase 2).

## Importing

The app looks for Sequel Ace (`Library/Containers/com.sequel-ace.sequel-ace/Data/Library/Application
Support/Sequel Ace/Data/Favorites.plist`) and Sequel Pro (`Library/Application Support/Sequel
Pro/Data/Favorites.plist`) under the home folder and under `/media/<user>/*/Users/*/`, and offers to import
what it finds on first run (and from File > Import Connections). The XML plist is parsed in JS
(`apps/databases/plist.js`, tested): groups (`Favorites Root` → `Children`), name, host, port, user, database,
socket, type (0 standard, 1 socket, 2 SSH), SSH host/user/port/key, SSL files, color, AWS IAM profile and
region. Passwords stay in the Mac's keychain, which can't be read here: the first connection asks for each one
and offers to keep it in Passwords.

## Phases

1. lord-sql and `lord.sql`; the app: Connect (Standard, Socket, Cloud with a password), favorites and groups,
   the import, the table list, Structure (read, and field edits shown as ALTER before applying), Content
   (filter, sort, pages, edit a cell, add and delete rows), Query (run current, run all, results, messages,
   history), Table Info, Console.
2. ✅ SSH tunnel (0.8.8.8, above); IAM tokens, Relations and Triggers editing, Users, Processes,
   Export and Import, query favorites and history from Sequel Ace, Preferences.
