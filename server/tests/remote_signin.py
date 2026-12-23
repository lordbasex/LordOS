#!/usr/bin/env python3
"""remote_signin.py USER PASSWORD [PORT] — signs in to this computer's own remote desktop, as a browser does, and leaves: the session it opens stays
(docs/SESSIONS.md). For the end-to-end scripts that need a person with a real session, in a throwaway virtual machine. 0: signed in and connected."""
import base64
import os
import socket
import ssl
import sys
import urllib.parse

user, password, port = sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 5673
host = f'127.0.0.1:{port}'
ctx = ssl.create_default_context()          # its certificate is its own, made on the spot
ctx.check_hostname = False
ctx.verify_mode = ssl.CERT_NONE


def ask(text, until=None):
    s = ctx.wrap_socket(socket.create_connection(('127.0.0.1', port), 20))
    s.settimeout(60)
    s.sendall(text.encode())
    got = b''
    while until is None or until not in got:
        b = s.recv(65536)
        if not b:
            break
        got += b
    s.close()
    return got.decode('latin1').split('\r\n')


form = urllib.parse.urlencode({'user': user, 'pass': password})
r = ask(f'POST /login HTTP/1.1\r\nHost: {host}\r\nOrigin: https://{host}\r\nContent-Type: application/x-www-form-urlencoded\r\n'
        f'Content-Length: {len(form)}\r\nConnection: close\r\n\r\n{form}')
cookies = [x.split(':', 1)[1].split(';')[0].strip() for x in r if x.lower().startswith('set-cookie')]
if not cookies or 'location: /desk' not in (x.lower() for x in r):
    sys.exit(f'not signed in: {r[0]}')
r = ask(f'GET /ws?w=1280&h=800 HTTP/1.1\r\nHost: {host}\r\nOrigin: https://{host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n'
        f'Sec-WebSocket-Key: {base64.b64encode(os.urandom(16)).decode()}\r\nCookie: {"; ".join(cookies)}\r\n\r\n', b'\r\n\r\n')
sys.exit(0 if ' 101 ' in r[0] else f'no session: {r[0]}')
