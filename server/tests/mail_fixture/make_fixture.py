#!/usr/bin/env python3
# make_fixture.py — writes the synthetic mailbox fake_mail_servers.py serves (a test tool, never installed): every
# address is under .example, every person and company is made up, the OpenPGP key and the S/MIME certificate are made
# here in a temporary keyring and thrown away. `make_fixture.py STATE` → STATE/boxes/INBOX/NN-name[,S].eml
import os, subprocess, sys, tempfile

STATE = os.path.abspath(sys.argv[1])
INBOX = os.path.join(STATE, 'boxes', 'INBOX')
os.makedirs(INBOX, exist_ok=True)
ME = 'Ana Demo <ana@fixture.example>'
N = [0]


def put(name, head, body, age_h, seen=False, ctype='text/plain; charset=utf-8', received=True, auth=None):
    N[0] += 1
    h = ''
    if received:
        if auth:
            h += f'Authentication-Results: mx.fixture.example; {auth}\n'
        h += 'Received: from mx.sender.example (mx.sender.example [203.0.113.7]) by mx.fixture.example with ESMTPS id fx%d; Mon, 30 Nov 2026 10:00:00 +0000\n' % N[0]
    h += f'X-Fixture-Age-Hours: {age_h}\nTo: {ME}\nMIME-Version: 1.0\n'
    if ctype:
        h += f'Content-Type: {ctype}\n'
    msg = h + head.strip('\n') + '\n\n' + body
    with open(os.path.join(INBOX, '%02d-%s%s.eml' % (N[0], name, ',S' if seen else '')), 'w', encoding='utf-8') as f:
        f.write(msg)


PASS = lambda d: f'spf=pass smtp.mailfrom={d}; dkim=pass header.d={d} header.s=k1; dmarc=pass header.from={d}'

# 1–3: a known sender, read mail (opened again without the server: 2.3); three of them make the domain familiar
for i, (s, b) in enumerate([('Lunch on Thursday', 'Hi Ana,\n\nAre you free for lunch on Thursday at one? The usual place.\n\nMaria\n'),
                            ('Notes from the meeting', 'Hi Ana,\n\nHere are the notes from the meeting. The offline marker is PLUM-4471.\n\nMaria\n'),
                            ('Photos from the trip', 'Hi Ana,\n\nI will send the photos tonight.\n\nMaria\n')]):
    put(f'maria-{i + 1}', f'From: Maria Lopez <maria@partner.example>\nSubject: {s}\nDate: Mon, 30 Nov 2026 0{i + 7}:00:00 +0000\nMessage-ID: <maria-{i + 1}@partner.example>',
        b, 80 - i, seen=True, auth=PASS('partner.example'))

# 4: the same sender, authenticated: the Verified badge (10.1)
put('maria-verified', 'From: Maria Lopez <maria@partner.example>\nSubject: Contract draft for review\nDate: Thu, 03 Dec 2026 09:00:00 +0000\nMessage-ID: <maria-4@partner.example>',
    'Hi Ana,\n\nThe contract draft is ready for your review.\n\nMaria\n', 30, auth=PASS('partner.example'))

# 5: an HTML newsletter, read
put('newsletter', 'From: Shop Weekly <news@shop.example>\nSubject: This week at the shop\nDate: Wed, 02 Dec 2026 08:00:00 +0000\nMessage-ID: <news-1@shop.example>\n'
    'List-Unsubscribe: <https://shop.example/unsubscribe?u=1>\nList-Id: <weekly.shop.example>\nPrecedence: bulk',
    '<html><body><table width="600" align="center"><tr><td><h1>This week at the shop</h1><p>Three new teas, a discount on mugs and the recipe of the month. '
    'The offline marker is KIWI-2290.</p></td></tr></table></body></html>\n', 50, seen=True, ctype='text/html; charset=utf-8', auth=PASS('shop.example'))

# 6: asks for a read receipt (7.5)
put('receipt-request', 'From: Olga Ruiz <olga@friends.example>\nSubject: Did you get this? (read receipt asked)\nDate: Thu, 03 Dec 2026 10:00:00 +0000\n'
    'Message-ID: <olga-1@friends.example>\nDisposition-Notification-To: Olga Ruiz <olga@friends.example>\nReturn-Receipt-To: <olga@friends.example>\nX-Confirm-Reading-To: <olga@friends.example>',
    'Hi Ana,\n\nThis message asks for a read receipt. Mail must not send one by itself.\n\nOlga\n', 28)

# 7: a scam (10.1): a brand's name from another domain, failed authentication, urgency, a link that lies
put('scam', 'From: PayPal Security <alert@paypa1-secure.example>\nReply-To: paypal.helpdesk@gmail.com\nSubject: Urgent: your account will be suspended\n'
    'Date: Thu, 03 Dec 2026 11:00:00 +0000\nMessage-ID: <x1@paypa1-secure.example>',
    '<html><body><p>Dear customer,</p><p>Your account will be suspended within 24 hours. Verify your password immediately to avoid losing access.</p>'
    '<p><a href="http://paypa1-secure.example/login">https://www.paypal.com/signin</a></p><p>PayPal Security Team</p></body></html>\n', 26,
    ctype='text/html; charset=utf-8', auth='spf=fail smtp.mailfrom=paypa1-secure.example; dkim=none; dmarc=fail header.from=paypa1-secure.example')

# 8: links (10.2): tracking parameters, a tracking pixel, and a link whose text names another site
put('links', 'From: Travel Deals <deals@travel.example>\nSubject: Links to check (trackers and a misleading one)\nDate: Thu, 03 Dec 2026 12:00:00 +0000\nMessage-ID: <links-1@travel.example>',
    '<html><body><p>Three links:</p>'
    '<p><a href="https://travel.example/offer?id=77&utm_source=newsletter&utm_medium=email&utm_campaign=december&fbclid=AbC123&gclid=XyZ">The tracked offer</a></p>'
    '<p><a href="https://travel.example/plain?id=5">The plain link</a></p>'
    '<p><a href="https://login.other-site.example/session">https://www.mybank.example/login</a></p>'
    '<img src="https://track.travel.example/open.gif?u=ana" width="1" height="1"></body></html>\n', 24, ctype='text/html; charset=utf-8', auth=PASS('travel.example'))

# 9–11: signed mail (10.6): OpenPGP good (a key Mail does not have), OpenPGP with the text changed, S/MIME (a certificate
# this computer does not trust)
with tempfile.TemporaryDirectory() as g:
    env = dict(os.environ, GNUPGHOME=g)
    os.chmod(g, 0o700)
    subprocess.run(['gpg', '--batch', '--pinentry-mode', 'loopback', '--passphrase', '', '--quick-generate-key', 'Pablo Signer <pablo@signed.example>', 'ed25519', 'sign', '1d'],
                   env=env, check=True, capture_output=True)
    part = 'Content-Type: text/plain; charset=utf-8\r\n\r\nHi Ana,\r\n\r\nThis message is signed with OpenPGP.\r\n\r\nPablo\r\n'
    sig = subprocess.run(['gpg', '--batch', '--pinentry-mode', 'loopback', '--passphrase', '', '--armor', '--detach-sign', '--digest-algo', 'SHA256'],
                         env=env, input=part.encode(), check=True, capture_output=True).stdout.decode()
    pub = subprocess.run(['gpg', '--batch', '--armor', '--export', 'pablo@signed.example'], env=env, check=True, capture_output=True).stdout.decode()
    open(os.path.join(STATE, 'pablo-public.asc'), 'w').write(pub)
    subprocess.run(['gpgconf', '--kill', 'all'], env=env, capture_output=True)

    def pgp(name, subject, text, age):
        body = ('--sigb\r\n' + text + '\r\n--sigb\r\nContent-Type: application/pgp-signature; name="signature.asc"\r\n\r\n' + sig + '\r\n--sigb--\r\n')
        put(name, f'From: Pablo Signer <pablo@signed.example>\nSubject: {subject}\nDate: Thu, 03 Dec 2026 13:00:00 +0000\nMessage-ID: <{name}@signed.example>',
            body.replace('\r\n', '\n'), age, ctype='multipart/signed; micalg=pgp-sha256; protocol="application/pgp-signature"; boundary="sigb"')
    pgp('pgp-signed', 'Signed with OpenPGP', part, 22)
    pgp('pgp-tampered', 'Signed with OpenPGP, then changed', part.replace('is signed', 'was changed after it was signed'), 21)

    key, crt, plain, out = (os.path.join(g, x) for x in ('k.pem', 'c.pem', 'plain.txt', 'signed.eml'))
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', key, '-out', crt, '-days', '2', '-subj', '/CN=Sara Smime/emailAddress=sara@smime.example',
                    '-addext', 'subjectAltName=email:sara@smime.example', '-addext', 'keyUsage=digitalSignature', '-addext', 'extendedKeyUsage=emailProtection'], check=True, capture_output=True)
    open(plain, 'w').write('Content-Type: text/plain; charset=utf-8\r\n\r\nHi Ana,\r\n\r\nThis message is signed with S/MIME.\r\n\r\nSara\r\n')
    subprocess.run(['openssl', 'smime', '-sign', '-in', plain, '-signer', crt, '-inkey', key, '-out', out, '-md', 'sha256'], check=True, capture_output=True)
    signed = open(out).read().replace('\r\n', '\n')
    head, _, body = signed.partition('\n\n')
    ct = ' '.join(l.strip() for l in head.split('\n') if l.lower().startswith('content-type') or l.startswith((' ', '\t')))
    put('smime-signed', 'From: Sara Smime <sara@smime.example>\nSubject: Signed with S/MIME\nDate: Thu, 03 Dec 2026 14:00:00 +0000\nMessage-ID: <smime-1@smime.example>\n' + ct,
        body, 20, ctype=None)

# 12: an invitation (11.5 is about Microsoft accounts; this is the plain iTIP one)
ics = ('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//fixture//EN\r\nMETHOD:REQUEST\r\nBEGIN:VEVENT\r\nUID:inv-1@friends.example\r\nDTSTAMP:20261203T150000Z\r\n'
       'DTSTART:20261210T150000Z\r\nDTEND:20261210T160000Z\r\nSUMMARY:Planning call\r\nORGANIZER;CN=Olga Ruiz:mailto:olga@friends.example\r\n'
       'ATTENDEE;CN=Ana Demo;RSVP=TRUE;PARTSTAT=NEEDS-ACTION:mailto:ana@fixture.example\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n')
put('invitation', 'From: Olga Ruiz <olga@friends.example>\nSubject: Invitation: Planning call\nDate: Thu, 03 Dec 2026 15:00:00 +0000\nMessage-ID: <inv-1@friends.example>',
    '--inv\nContent-Type: text/plain; charset=utf-8\n\nYou are invited to the planning call.\n\n--inv\nContent-Type: text/calendar; charset=utf-8; method=REQUEST\n\n'
    + ics.replace('\r\n', '\n') + '\n--inv--\n', 18, ctype='multipart/mixed; boundary="inv"')

# 13–14: for "Label with Alma" (9.5): a plain invoice from a supplier and a legitimate newsletter
put('invoice', 'From: Garnet Supplies <billing@garnet-supplies.example>\nSubject: Invoice 2026-118 for November\nDate: Thu, 03 Dec 2026 16:00:00 +0000\nMessage-ID: <inv-118@garnet-supplies.example>',
    'Dear Ana,\n\nPlease find the details of invoice 2026-118 for November: 3 boxes of paper, total 84.00 USD, due on 20 December by bank transfer.\n\n'
    'Thank you for your business.\nGarnet Supplies, accounts\n', 16, auth=PASS('garnet-supplies.example'))
put('vote', 'From: Open Maps Foundation <newsletter@openmaps.example>\nSubject: We need your vote\nDate: Thu, 03 Dec 2026 17:00:00 +0000\nMessage-ID: <vote-1@openmaps.example>\n'
    'List-Unsubscribe: <https://openmaps.example/unsubscribe?u=1>\nList-Id: <members.openmaps.example>\nPrecedence: bulk',
    'Hello members,\n\nThe yearly board election is open until 15 December. Read the candidates\' statements on our site and vote from your member page.\n\n'
    'You get this newsletter because you are a member of the Open Maps Foundation.\n', 14, auth=PASS('openmaps.example'))
print(f'{N[0]} messages in {INBOX}')
