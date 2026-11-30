// big.mjs — prints a long synthetic newsletter (LordOS tests, never real mail): a 600 px card centered on a gray page
// with ROWS product rows (default 200), each a table four deep with a picture, a title, a 40-word description mixing
// bold, links and colors, a price and a button made of a table cell; about 10,000 words. Mail used to stop answering
// for seconds on mail this size (tests/mail_html_layout_test.mjs and the mail_html_scene time it).
const ROWS = Number(process.argv[2]) || 200;
const words = 'fresh warm light strong quiet simple bright soft classic modern compact durable handy smart clever useful'.split(' ');
const desc = (i) => Array.from({ length: 40 }, (_, k) => {
  const w = words[(i * 7 + k * 3) % words.length];
  return k % 13 === 5 ? `<b>${w}</b>` : k % 17 === 9 ? `<a href="https://shop.example/p/${i}/${k}" style="color:#1a73e8">${w}</a>` : k % 11 === 3 ? `<span style="color:#c0392b">${w}</span>` : w;
}).join(' ');
let rows = '';
for (let i = 0; i < ROWS; i++) {
  rows += `<tr><td align="left" style="padding:12px 24px"><table width="100%" cellpadding="0" cellspacing="0" style="border:1px solid #e0e0e0;border-radius:6px"><tr>
<td width="120" valign="top" style="padding:12px"><a href="https://shop.example/p/${i}"><img src="https://cdn.shop.example/p/${i}.jpg" width="96" height="96" alt="Product ${i}" style="display:block"></a></td>
<td valign="top" align="left" style="padding:12px 12px 12px 0;font-family:Arial,sans-serif"><table width="100%" cellpadding="0" cellspacing="0"><tr><td style="font-size:17px;font-weight:bold;color:#222">Product number ${i}: a ${words[i % words.length]} thing for every day</td></tr>
<tr><td style="font-size:14px;line-height:20px;color:#555;padding-top:6px">${desc(i)}</td></tr>
<tr><td style="padding-top:10px"><table cellpadding="0" cellspacing="0"><tr><td style="font-size:18px;color:#0a7d32;padding-right:16px">$ ${(19.99 + i).toFixed(2)}</td>
<td bgcolor="#1a73e8" style="border-radius:4px"><a href="https://shop.example/buy/${i}" style="display:inline-block;padding:8px 18px;color:#ffffff;text-decoration:none;font-size:14px">Buy now</a></td></tr></table></td></tr></table></td>
</tr></table></td></tr>\n`;
}
process.stdout.write(`<html><body style="margin:0;background:#eeeeee"><div style="display:none">PREHEADER-SECRET ${ROWS} deals</div>
<table width="100%" cellpadding="0" cellspacing="0" bgcolor="#eeeeee"><tr><td align="center" style="padding:20px 0">
<table width="600" cellpadding="0" cellspacing="0" bgcolor="#ffffff" align="center" style="max-width:600px">
<tr><td style="padding:24px;font-family:Arial,sans-serif;font-size:26px;font-weight:bold;color:#222">This week's ${ROWS} deals</td></tr>
${rows}<tr><td align="center" style="padding:24px;font-size:12px;color:#888">You get this because you subscribed. <a href="https://shop.example/unsub">Unsubscribe</a></td></tr>
</table></td></tr></table></body></html>
`);
