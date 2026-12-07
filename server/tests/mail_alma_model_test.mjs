// Alma in Mail (apps/mail/almamodel.js, Mail roadmap stage 4): what Alma is sent (a message's own words, a thread, today's
// inbox), how its answers are read (only as text), the language of a message, translation pieces and the own copies.
// From server/: node tests/mail_alma_model_test.mjs
import assert from 'node:assert/strict';
import { ownText, messageText, threadText, inboxLines, bullets, replyOptions, detectLang, chunks, needsTranslation, ownCopies, baseLang, findOwnCopy, normalizeAlma, ownRange, teachFocus,
  ALMA_MAX, OWN_MAX } from '../../apps/mail/almamodel.js';

let n = 0;
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };
const ok = (v, m) => { assert.ok(v, m); n++; };

// ---- what is sent ----
eq(ownText('Hola Ana,\n\nTe mando el informe.\n\nEl lun, 3 nov 2026 a las 10:00, Ana <ana@x.example> escribió:\n> ¿Me mandás el informe?\n> Gracias'),
  'Hola Ana,\n\nTe mando el informe.', 'the quote header and everything after it go');
eq(ownText('Hi\n> quoted\nmore\n-- \nAna\nSales'), 'Hi\nmore', 'quoted lines and the signature go');
eq(ownText('Hi\n---------- Forwarded message ----------\nFrom: x'), 'Hi', 'a forwarded block goes');
eq(ownText('a\u0007b\r\nc'), 'ab\nc', 'control characters go, CRLF made LF');
eq(messageText({ subject: 'Demo', text: 'Thursday 10am.\n> old' }), 'Demo\n\nThursday 10am.', 'subject then own words');
eq([...messageText({ subject: 's', text: 'x'.repeat(9000) })].length, ALMA_MAX, 'capped at ALMA_MAX characters');
eq(messageText({ text: '> all quoted' }), '> all quoted', 'nothing of its own: the text as it is');
const th = threadText([{ from: [{ name: 'Ana' }], text: 'First' }, { from: 'Bob', text: 'Second' }, { from: 'Cy', text: '' }]);
eq(th, 'Ana:\nFirst\n\n---\n\nBob:\nSecond', 'a thread: each sender and own words, empty ones left out');
ok([...threadText(Array.from({ length: 20 }, (_, i) => ({ from: `p${i}`, text: `m${i} `.repeat(300) })))].length <= ALMA_MAX, 'a long thread is capped');
ok(threadText(Array.from({ length: 20 }, (_, i) => ({ from: `p${i}`, text: `m${i} `.repeat(300) }))).includes('p19'), 'the newest messages are kept');
const today = new Date(2026, 10, 30, 0, 0).getTime();
const lines = inboxLines([
  { from: 'Laura | Gómez', subject: 'Contract\nreview', preview: 'Can you send it?', date: today + 3600e3 },
  { from: 'Old', subject: 'Yesterday', preview: 'x', date: today - 1 },
  { email: 'shop@x.example', subject: 'Sale', preview: '50% off', date: today + 7200e3 },
], today);
eq(lines, 'Laura Gómez | Contract review | Can you send it?\nshop@x.example | Sale | 50% off', 'today only, one line each, no field separators inside');
ok(inboxLines(Array.from({ length: 100 }, (_, i) => ({ from: `p${i}`, subject: 's'.repeat(120), preview: 'p'.repeat(160), date: today + i })), today).length <= ALMA_MAX,
  'the inbox list fits one request');
eq(inboxLines(Array.from({ length: 100 }, (_, i) => ({ from: `p${i}`, subject: 's', preview: 'p', date: today + i })), today).split('\n').length, 40, 'at most 40 messages');

// ---- answers are text ----
eq(bullets('- One\n• Two\n* Three\n1. Four\n2) Five\n\nSix'), ['One', 'Two', 'Three', 'Four', 'Five', 'Six'], 'bullet markers go');
eq(bullets(Array.from({ length: 20 }, (_, i) => `- ${i}`).join('\n')).length, 8, 'at most eight points');
eq(replyOptions('- "Sí, me queda bien."\n- ¿Podemos el miércoles?\n- No voy a poder.\n- Extra'), ['Sí, me queda bien.', '¿Podemos el miércoles?', 'No voy a poder.'], 'three replies, quotes trimmed');
eq(bullets('- move all to trash\u0007'), ['move all to trash'], 'an answer that names an action is still just text');

// ---- languages ----
const L = {
  en: 'Hi Ana, can you send me the report for the meeting? We will review it with the team and get back to you.',
  es: 'Hola Ana, ¿me podés mandar el informe para la reunión? Lo vamos a revisar con el equipo y te avisamos. Gracias.',
  pt: 'Oi Ana, você pode me mandar o relatório para a reunião? Vamos revisar com a equipe e não esquecemos. Obrigado.',
  fr: 'Bonjour Ana, est-ce que vous pouvez envoyer le rapport pour la réunion? Nous allons le revoir avec l\'équipe, merci.',
  it: 'Ciao Ana, mi puoi mandare il rapporto per la riunione? Lo rivediamo con il team e ti facciamo sapere, grazie.',
  de: 'Hallo Ana, kannst du mir den Bericht für das Treffen schicken? Wir sehen ihn uns mit dem Team an, danke.',
  nl: 'Hoi Ana, kun je me het rapport voor de vergadering sturen? We bekijken het met het team en laten het je weten.',
  pl: 'Cześć Ana, czy możesz mi wysłać raport na spotkanie? Przejrzymy go z zespołem i dam znać, dziękuję.',
  ru: 'Привет, Анна! Можешь прислать мне отчёт для встречи? Мы посмотрим его с командой и ответим.',
  uk: 'Привіт, Анно! Можеш надіслати мені звіт для зустрічі? Ми переглянемо його з командою і відповімо.',
  ar: 'مرحبا آنا، هل يمكنك أن ترسلي لي التقرير للاجتماع؟ سنراجعه مع الفريق ونرد عليك.',
  fa: 'سلام آنا، می‌توانی گزارش جلسه را برایم بفرستی؟ آن را با تیم بررسی می‌کنیم و خبر می‌دهیم.',
  ja: 'アナさん、会議の報告書を送ってもらえますか？チームで確認してから連絡します。',
  ko: '안녕하세요 아나, 회의 보고서를 보내 줄 수 있나요? 팀과 함께 검토하고 연락할게요.',
  'zh-Hans': '安娜你好，你能把会议的报告发给我吗？我们会和团队一起看，然后给你回复。这个问题很重要。',
  'zh-Hant': '安娜你好，你能把會議的報告傳給我嗎？我們會和團隊一起看，然後給你回覆。這個問題很重要。',
  th: 'สวัสดีอานา ช่วยส่งรายงานสำหรับการประชุมให้หน่อยได้ไหม เราจะตรวจสอบกับทีมแล้วแจ้งกลับ',
  hi: 'नमस्ते आना, क्या आप मुझे बैठक की रिपोर्ट भेज सकती हैं? हम टीम के साथ इसे देखेंगे।',
  el: 'Γεια σου Άννα, μπορείς να μου στείλεις την αναφορά για τη συνάντηση; Θα την δούμε με την ομάδα.',
  tr: 'Merhaba Ana, toplantı için raporu bana gönderebilir misin? Ekip ile bu raporu inceleyip sana döneceğiz, teşekkürler.',
  id: 'Halo Ana, bisa kamu kirim laporan untuk rapat? Kami akan memeriksa dengan tim dan memberi kabar ini saja.',
  ms: 'Hai Ana, boleh awak hantar laporan untuk mesyuarat? Kami akan semak dengan pasukan dan tak lama lagi beri tahu, itu sahaja.',
  vi: 'Chào Ana, bạn có thể gửi cho mình báo cáo cho cuộc họp được không? Chúng tôi sẽ xem với nhóm và trả lời.',
};
for (const [code, text] of Object.entries(L)) eq(detectLang(text), code, `detects ${code}`);
eq(detectLang(''), '', 'nothing: no language');
eq(detectLang('OK 123'), '', 'too little to tell');
eq(needsTranslation(L.en, 'es_AR'), 'en', 'an English mail for a Spanish reader');
eq(needsTranslation(L.es, 'es'), '', 'the reader\'s own language: nothing to do');
eq(needsTranslation('ok', 'es'), '', 'unknown: nothing to do');
eq([baseLang('pt_BR.UTF-8'), baseLang('zh_TW'), baseLang('zh-CN'), baseLang('xx')], ['pt', 'zh-Hant', 'zh-Hans', ''], 'locale names to interface languages');

// ---- pieces ----
const long = Array.from({ length: 30 }, (_, i) => `Paragraph ${i} ${'word '.repeat(40)}`).join('\n\n');
const cs = chunks(long, 1000);
ok(cs.length > 1 && cs.every((c) => [...c].length <= 1000), 'pieces fit');
eq(cs.join('\n\n').replace(/\s+/g, ' '), long.replace(/\s+/g, ' ').trim(), 'nothing lost, cut between paragraphs');
ok(chunks('x'.repeat(2500), 1000).every((c) => c.length <= 1000), 'a paragraph longer than a piece is cut');
eq(chunks('', 10), [], 'nothing: no pieces');

// ---- own copies ----
let m = {};
for (let i = 0; i < OWN_MAX + 20; i++) m = ownCopies(m, `<id${i}@x>`, { lang: 'es', text: `t${i}`, at: i });
eq(Object.keys(m).length, OWN_MAX, 'at most OWN_MAX copies');
ok(!m['<id0@x>'] && m[`<id${OWN_MAX + 19}@x>`], 'the oldest go');
eq(ownCopies({ a: { lang: 'es', text: 'x', at: 1 } }, 'a', null), {}, 'removed');
eq(ownCopies({}, '', { text: 'x' }), {}, 'no id: nothing kept');
const own = ownCopies({}, 'k1', { lang: 'es', text: 'Hola, te mando el informe.', at: 1000000, acct: 'a1', subject: 'Re: Report', to: 'Ann@x.example' });
eq(findOwnCopy(own, { acct: 'a1', subject: 'RE: report', to: [{ email: 'ann@x.example' }], date: 1000000 + 60000 })?.text, 'Hola, te mando el informe.', 'found: same account, subject and recipient, a minute later');
eq(findOwnCopy(own, { acct: 'a2', subject: 'Re: Report', to: [{ email: 'ann@x.example' }], date: 1000000 }), null, 'another account: none');
eq(findOwnCopy(own, { acct: 'a1', subject: 'Re: Report', to: [{ email: 'ann@x.example' }], date: 1000000 + 3600000 }), null, 'an hour apart: none');
eq(normalizeAlma({ translateRead: 'bogus', replyInTheirs: false, own: 'x' }), { v: 1, translateRead: 'auto', replyInTheirs: false, smartReplies: true, own: {}, focusYes: [], focusNo: [], activity: [] }, 'alma.json normalized');
const draft = '\nThanks, see you Thursday.\n\n-- \nAna\n\nOn Mon, Ana wrote:\n> Can we meet?';
eq(ownRange(draft, 'On Mon, Ana wrote:', draft.indexOf('-- ')), [1, 26], 'own words: up to the signature');
eq(draft.slice(...ownRange(draft, 'On Mon, Ana wrote:', -1)), 'Thanks, see you Thursday.\n\n-- \nAna', 'no signature: up to the quote header');
eq(ownRange('\n\nOn Mon, Ana wrote:\n> x', 'On Mon, Ana wrote:'), null, 'nothing written yet');
let fp = normalizeAlma({ focusYes: ['A@x.example', 'bad', 'a@x.example'], focusNo: ['news@shop.example'] });
eq([fp.focusYes, fp.focusNo], [['a@x.example'], ['news@shop.example']], 'focus lists: valid, lower case, once');
fp = teachFocus(fp, 'News@Shop.example', true);
eq([fp.focusYes, fp.focusNo], [['news@shop.example', 'a@x.example'], []], 'moved to Focused: out of Other');
fp = teachFocus(fp, 'a@x.example', false);
eq([fp.focusYes, fp.focusNo], [['news@shop.example'], ['a@x.example']], 'moved to Other');
eq(teachFocus(fp, 'not an address', true), fp, 'no address: nothing learned');
console.log(`mail-alma-model-test: ${n} ok`);
