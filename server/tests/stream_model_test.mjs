// stream_model_test.mjs — network streams' plain logic (sdk/streammodel.js), the same address rules as
// server/src/media/streamurl.c. node server/tests/stream_model_test.mjs
import { streamUrlOk, splitCredentials, withCredentials, shownAddress, typedAddress, hostKey, protocolOf, retryDelay, fatal, lowQuality, parseM3U } from '../../sdk/streammodel.js';

let ok = 0, bad = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) === JSON.stringify(b)) ok++; else { bad++; console.error(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); } };
const cam = 'rtsp://admin:22222ddddd@172.16.0.75:554/cam/realmonitor?channel=1&subtype=1';
eq('addresses allowed', ['rtsp://h/x', cam, 'srt://10.0.0.5:9000?mode=caller', 'udp://@239.1.1.1:1234', 'https://e.org/a.m3u8', 'rtmp://e.org/app/k'].map(streamUrlOk), [true, true, true, true, true, true]);
eq('addresses refused', ['file:///etc/passwd', 'concat:http://a|http://b', 'http://e.org/a b', 'ftp://e.org/x', 'rtsp:///x', 'HTTP://e.org/x', 'http://e.org/ñ'].map(streamUrlOk), [false, false, false, false, false, false, false]);
const sp = splitCredentials(cam);
eq('credentials out of the address', [sp.url, sp.user, sp.pass, sp.key], ['rtsp://172.16.0.75:554/cam/realmonitor?channel=1&subtype=1', 'admin', '22222ddddd', 'stream:rtsp://172.16.0.75:554']);
eq('and back in', withCredentials(sp.url, sp.user, sp.pass), cam);
eq('encoded user and password', withCredentials('rtsp://h/x', 'a@b', 'p:w/d'), 'rtsp://a%40b:p%3Aw%2Fd@h/x');
eq('a password with a colon survives', splitCredentials(withCredentials('rtsp://h/x', 'u', 'a:b')).pass, 'a:b');
eq('no credentials', splitCredentials('https://e.org/live.m3u8'), { url: 'https://e.org/live.m3u8', user: '', pass: '', key: 'stream:https://e.org' });
eq('the key ignores the credentials and the case', hostKey('RTSP://x'), '');
// ---- the form's three fields (0.8.9.6.4): the address is split by itself, and joined again only to play ----
const round = (url, user, pass) => { const sp = splitCredentials(withCredentials(url, user, pass)); return [sp.url, sp.user, sp.pass]; };
eq('a password with an @, a :, a /, a ?, a #, a % and a space goes out encoded and comes back', round('rtsp://h:554/x?a=1', 'ana', 'p@s:s/w?o#r%d 1'), ['rtsp://h:554/x?a=1', 'ana', 'p@s:s/w?o#r%d 1']);
eq('…and the address that plays holds none of them raw', withCredentials('rtsp://h:554/x?a=1', 'ana', 'p@s:s/w?o#r%d 1'), 'rtsp://ana:p%40s%3As%2Fw%3Fo%23r%25d%201@h:554/x?a=1');
eq('a user with an @ and a non-ASCII password', round('rtsp://h/x', 'ana@casa', 'contraseña €'), ['rtsp://h/x', 'ana@casa', 'contraseña €']);
eq('typed raw: a password with an @ ends at the LAST @ of the host part', splitCredentials('rtsp://ana:p@ss@10.0.0.5:554/live'), { url: 'rtsp://10.0.0.5:554/live', user: 'ana', pass: 'p@ss', key: 'stream:rtsp://10.0.0.5:554' });
eq('typed raw: a password with colons', splitCredentials('rtsp://ana:a:b:c@h/x').pass, 'a:b:c');
eq('percent-encoded credentials are decoded', splitCredentials('rtsp://an%40a:p%3Aw%2Fd%20%C3%B1@h/x'), { url: 'rtsp://h/x', user: 'an@a', pass: 'p:w/d ñ', key: 'stream:rtsp://h' });
eq('a piece that is not well encoded is taken as typed', splitCredentials('rtsp://ana:50%@h/x').pass, '50%');
eq('a user alone', splitCredentials('rtsp://ana@h/x'), { url: 'rtsp://h/x', user: 'ana', pass: '', key: 'stream:rtsp://h' });
eq('a user and an empty password', splitCredentials('rtsp://ana:@h/x'), { url: 'rtsp://h/x', user: 'ana', pass: '', key: 'stream:rtsp://h' });
eq('a password alone', splitCredentials('rtsp://:secreto@h/x'), { url: 'rtsp://h/x', user: '', pass: 'secreto', key: 'stream:rtsp://h' });
eq('an IPv6 host in brackets', splitCredentials('rtsp://ana:clave@[fe80::1%25eth0]:554/x'), { url: 'rtsp://[fe80::1%25eth0]:554/x', user: 'ana', pass: 'clave', key: 'stream:rtsp://[fe80::1%25eth0]:554' });
eq('…and without credentials', splitCredentials('rtsp://[2001:db8::7]:554/x'), { url: 'rtsp://[2001:db8::7]:554/x', user: '', pass: '', key: 'stream:rtsp://[2001:db8::7]:554' });
eq('…joined', withCredentials('rtsp://[2001:db8::7]:554/x', 'ana', 'a:b'), 'rtsp://ana:a%3Ab@[2001:db8::7]:554/x');
eq('an @ after the host part is the path\'s', splitCredentials('https://e.org/live@cam/a.m3u8?u=a@b'), { url: 'https://e.org/live@cam/a.m3u8?u=a@b', user: '', pass: '', key: 'stream:https://e.org' });
eq('udp://@group has no user: left as it is', [splitCredentials('udp://@239.1.1.1:1234').url, hostKey('udp://@239.1.1.1:1234'), withCredentials('udp://@239.1.1.1:1234', '', '')], ['udp://@239.1.1.1:1234', 'stream:udp://239.1.1.1:1234', 'udp://@239.1.1.1:1234']);
eq('every scheme the Player takes', ['rtsp', 'rtsps', 'rtmp', 'rtmps', 'rtmpt', 'srt', 'rtp', 'udp', 'http', 'https'].map((s) => { const sp = splitCredentials(`${s}://u:p@h:1/x`); return sp.url === `${s}://h:1/x` && sp.user === 'u' && sp.pass === 'p' && streamUrlOk(withCredentials(sp.url, 'u', 'p w')); }), Array(10).fill(true));
eq('not an address: nothing is taken', [splitCredentials('ana:clave@h'), splitCredentials(''), splitCredentials(null)].map((x) => [x.url, x.user, x.pass]), [['ana:clave@h', '', ''], ['', '', ''], ['', '', '']]);
eq('credentials given replace the address\'s own; none given leave it', [withCredentials('rtsp://old:x@h/x', 'ana', 'n'), withCredentials('rtsp://old:x@h/x', '', '')], ['rtsp://ana:n@h/x', 'rtsp://old:x@h/x']);
eq('a user without a password', withCredentials('rtsp://h/x', 'ana', ''), 'rtsp://ana@h/x');
eq('shown: never with its credentials', ['rtsp://ana:p@ss@h/x', 'rtsp://ana@h/x', 'rtsp://h/x', 'udp://@239.1.1.1:1', ''].map(shownAddress), ['rtsp://h/x', 'rtsp://h/x', 'rtsp://h/x', 'udp://@239.1.1.1:1', '']);
eq('typed or pasted into the Address field', [typedAddress('  rtsp://ana:cl%40ve@h/x  '), typedAddress('rtsp://ana@h/x'), typedAddress('rtsp://h/x'), typedAddress('rtsp://ana:cl'), typedAddress('udp://@239.1.1.1:1')],
  [{ url: 'rtsp://h/x', user: 'ana', pass: 'cl@ve' }, { url: 'rtsp://h/x', user: 'ana', pass: '' }, null, null, null]);
// typed key by key: every @ splits at once, so the pieces are put together again
const typeIt = (text) => { let f = { addr: '', user: '', pass: '', from: false }; for (const ch of text) { const t = typedAddress(f.addr + ch, f.from ? f : null); f = t ? { addr: t.url, user: t.user, pass: t.pass || f.pass, from: true } : { ...f, addr: f.addr + ch }; } return [f.addr, f.user, f.pass]; };
eq('typed key by key: a password with an @', typeIt('rtsp://ana:cl@ve@10.0.0.5:554/live'), ['rtsp://10.0.0.5:554/live', 'ana', 'cl@ve']);
eq('typed key by key: a password with two', typeIt('rtsp://ana:a@b@c@h/x'), ['rtsp://h/x', 'ana', 'a@b@c']);
eq('typed key by key: a user with an @ and no password', typeIt('rtsp://ana@casa@h/x'), ['rtsp://h/x', 'ana@casa', '']);
eq('typed key by key: the plain case', typeIt('rtsp://ana:clave@h:554/x?a=b@c'), ['rtsp://h:554/x?a=b@c', 'ana', 'clave']);
eq('a new address with its own password is not a piece of the old one', typedAddress('rtsp://beto:otra@h/x', { user: 'ana', pass: 'cl' }), { url: 'rtsp://h/x', user: 'beto', pass: 'otra' });
eq('a list\'s channel without a name is shown without its credentials', parseM3U('rtsp://ana:clave@h/x\n')[0], { name: 'rtsp://h/x', group: '', logo: '', url: 'rtsp://ana:clave@h/x' });
eq('protocols', ['rtsp://h/x', 'rtmps://h/x', 'srt://h:1', 'rtp://h:1', 'udp://@h:1', 'https://h/a.m3u8?t=1', 'https://h/m.mpd', 'http://h/video.mjpg', 'http://h/a.ts'].map(protocolOf),
  ['RTSP', 'RTMP', 'SRT', 'RTP', 'UDP', 'HLS', 'DASH', 'MJPEG', 'HTTP']);
eq('reconnecting waits more each time, at most 30 s', [0, 1, 2, 3, 4, 5, 9].map(retryDelay), [1000, 2000, 4000, 8000, 16000, 30000, 30000]);
eq('errors no retry fixes', ['media.streamAuth', 'media.streamAddress', 'media.streamLost', 'media.streamTimeout'].map(fatal), [true, true, false, false]);
eq('the sub stream of a camera', [lowQuality('rtsp://h/cam/realmonitor?channel=1&subtype=0'), lowQuality('rtsp://h/Streaming/Channels/101'), lowQuality('rtsp://h/live')],
  ['rtsp://h/cam/realmonitor?channel=1&subtype=1', 'rtsp://h/Streaming/Channels/102', 'rtsp://h/live']);
const list = parseM3U('#EXTM3U\n#EXTINF:-1 group-title="News" tvg-logo="https://l/a.png",A, news\nhttps://a/a.m3u8\n#EXTINF:-1,Bad\nfile:///etc/passwd\nudp://@239.1.1.1:1234\n');
eq('a local M3U list', list, [{ name: 'news', group: 'News', logo: 'https://l/a.png', url: 'https://a/a.m3u8' }, { name: 'udp://@239.1.1.1:1234', group: '', logo: '', url: 'udp://@239.1.1.1:1234' }]);
console.log(bad ? `stream-model-test: ${bad} FAILED` : `stream-model-test: ${ok} ok`);
if (bad) process.exit(1);
