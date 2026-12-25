// voicecatalog.js — the voices and models LordOS offers for reading aloud (docs/VOICE.md, phase 3), and the names of
// the packages that carry them. Pure data: Settings → AI → Voice (apps/settings/AI.jsx) and the package builder
// (tools/voice/mkdeb-voice.mjs) read it, so the two never disagree. Tested by server/tests/voicecatalog_test.mjs.
//
// Every voice is Kyutai's (Pocket TTS, CC-BY-4.0), prepared from a recording whose own license allows redistribution
// and commercial use (https://huggingface.co/kyutai/tts-voices): VCTK (CC-BY-4.0), voice-zero (CC0), Alba McKenna
// (CC-BY-4.0), or Kyutai's own voices shipped with the model. Left out on purpose: jean (EARS: non-commercial only),
// cosette, javert and marius (their recordings' origin isn't documented).
//
//   VOICE_LANGS                    [{ id: 'es', hd: 'spanish_24l', standard: 'spanish', own: 'lola', mb, sample }, …]
//                                  standardDir: the standard model is Kyutai's own folder (6 layers), as audio.cpp
//                                  publishes no GGUF of it (Dutch): models/<lang>/standard/
//   VOICES                         [{ id: 'lola', gender: 'f', source: 'kyutai' }, …]   every voice speaks every language;
//                                  hdOnly: only the HD models carry it, but in the standardIn languages
//   hasVoice(voice, hd, lang)      whether that quality (of that language) offers the voice
//   modelPackage(lang, hd)         'lordos-voice-es' | 'lordos-voice-es-hd'
//   voicePackage(lang, voice, hd)  'lordos-voice-es-lola' | 'lordos-voice-es-lola-hd'
//   PREVIEWS_PACKAGE               'lordos-voice-previews': a recorded sample of every voice in every language
//   voiceFiles()                   [{ file, repo, revision, path, sha256 }, …]   every file the packages are made of: where it
//                                  comes from on Hugging Face and the SHA-256 it must have (tools/voice/fetch-voices.sh)
//   voiceLabel(id)                 'Bill Boerst' from 'bill_boerst' (a proper name: not translated)

// sample: what a voice reads to be tried, and what its recorded preview says (tools/voice/make-previews.sh); in the
// language itself, not the interface's. mb: download sizes, rounded up. Each language's own voice is Kyutai's voice of
// that language (Lola, Rafael, Estelle, Juergen, Giovanni, Daan); English's is Alba.
export const VOICE_LANGS = [
  { id: 'es', hd: 'spanish_24l', standard: 'spanish', own: 'lola', mb: { standard: 128, hd: 672, voice: 7, voiceHd: 32 },
    sample: 'Hola, soy una de las voces de LordOS. Puedo leerte en voz alta cualquier texto que selecciones.' },
  { id: 'en', hd: 'english_2026-09_24l', standard: 'english', own: 'alba', mb: { standard: 128, hd: 1304, voice: 7, voiceHd: 32 },
    sample: 'Hello, I am one of the LordOS voices. I can read aloud any text you select.' },
  { id: 'pt', hd: 'portuguese_24l', standard: 'portuguese', own: 'rafael', mb: { standard: 128, hd: 672, voice: 7, voiceHd: 32 },
    sample: 'Olá, eu sou uma das vozes do LordOS. Posso ler em voz alta qualquer texto que você selecionar.' },
  { id: 'fr', hd: 'french_24l', standard: 'french', own: 'estelle', mb: { standard: 129, hd: 672, voice: 7, voiceHd: 32 },
    sample: 'Bonjour, je suis l\'une des voix de LordOS. Je peux lire à voix haute tout texte que vous sélectionnez.' },
  { id: 'de', hd: 'german_24l', standard: 'german', own: 'juergen', mb: { standard: 128, hd: 672, voice: 7, voiceHd: 32 },
    sample: 'Hallo, ich bin eine der Stimmen von LordOS. Ich kann jeden Text, den du auswählst, laut vorlesen.' },
  { id: 'it', hd: 'italian_24l', standard: 'italian', own: 'giovanni', mb: { standard: 128, hd: 672, voice: 7, voiceHd: 32 },
    sample: 'Ciao, sono una delle voci di LordOS. Posso leggere ad alta voce qualsiasi testo che selezioni.' },
  { id: 'nl', hd: 'dutch_24l', standard: 'dutch', standardDir: true, own: 'daan', mb: { standard: 220, hd: 672, voice: 7, voiceHd: 32 },
    sample: 'Hallo, ik ben een van de stemmen van LordOS. Ik kan elke tekst die je selecteert hardop voorlezen.' },
];

// gender as Kyutai's demo lists it; source: where the recording comes from (its license above)
export const VOICES = [
  { id: 'lola', gender: 'f', source: 'kyutai' },
  { id: 'juergen', gender: 'm', source: 'kyutai' },
  { id: 'rafael', gender: 'm', source: 'kyutai' },
  { id: 'estelle', gender: 'f', source: 'kyutai' },
  { id: 'giovanni', gender: 'm', source: 'kyutai' },
  // not among the standard models' voices, but French's (audio.cpp's GGUF) and Dutch's (Kyutai's own)
  { id: 'daan', gender: 'm', source: 'kyutai', hdOnly: true, standardIn: ['fr', 'nl'] },
  { id: 'alba', gender: 'm', source: 'alba-mackenna' },
  { id: 'bill_boerst', gender: 'm', source: 'voice-zero' },
  { id: 'caro_davy', gender: 'f', source: 'voice-zero' },
  { id: 'peter_yearsley', gender: 'm', source: 'voice-zero' },
  { id: 'stuart_bell', gender: 'm', source: 'voice-zero' },
  { id: 'jane', gender: 'f', source: 'vctk' },
  { id: 'anna', gender: 'f', source: 'vctk' },
  { id: 'azelma', gender: 'f', source: 'vctk' },
  { id: 'charles', gender: 'm', source: 'vctk' },
  { id: 'eponine', gender: 'f', source: 'vctk' },
  { id: 'eve', gender: 'f', source: 'vctk' },
  { id: 'fantine', gender: 'f', source: 'vctk' },
  { id: 'george', gender: 'm', source: 'vctk' },
  { id: 'mary', gender: 'f', source: 'vctk' },
  { id: 'michael', gender: 'm', source: 'vctk' },
  { id: 'paul', gender: 'm', source: 'vctk' },
  { id: 'vera', gender: 'f', source: 'vctk' },
];

export const SOURCE_LICENSES = {
  kyutai: 'CC-BY-4.0',
  'alba-mackenna': 'CC-BY-4.0',
  'voice-zero': 'CC0-1.0',
  vctk: 'CC-BY-4.0',
};

export const PREVIEWS_PACKAGE = 'lordos-voice-previews';

const LANG_IDS = new Set(VOICE_LANGS.map((l) => l.id));
const VOICE_IDS = new Set(VOICES.map((v) => v.id));
const pkgPart = (s) => String(s).replace(/_/g, '-');        // Debian package names have no underscores

export function modelPackage(lang, hd) {
  if (!LANG_IDS.has(lang)) return null;
  return `lordos-voice-${lang}${hd ? '-hd' : ''}`;
}

export function voicePackage(lang, voice, hd) {
  if (!LANG_IDS.has(lang) || !VOICE_IDS.has(voice) || !hasVoice(voice, hd, lang)) return null;
  return `lordos-voice-${lang}-${pkgPart(voice)}${hd ? '-hd' : ''}`;
}

export const voiceLabel = (id) => String(id).split('_').map((w) => w.charAt(0).toUpperCase() + w.slice(1)).join(' ');
export const hasVoice = (voice, hd, lang) =>
  VOICES.some((v) => v.id === voice && (hd || !v.hdOnly || (v.standardIn || []).includes(lang)));
export const langOf = (id) => VOICE_LANGS.find((l) => l.id === id) || null;

// What the packages are built from, pinned as sdk/llmcatalog.js pins its models (GitHub #635): the repository at one
// revision, and each file's SHA-256. A file that changes upstream is refused until its new hash is reviewed and written
// here. These are the files of the published packages (2026-11-08 and 2026-11-24), the same upstream has at these
// revisions. Only the tools read them: no theme bundle carries this list.
export const VOICE_SOURCES = {
  kyutai: { repo: 'kyutai/pocket-tts', revision: '64d365c78d353ddeadadf12dd2a2baaeeb7ae602' },          // gated: needs a read token
  gguf: { repo: 'audio-cpp/audio.cpp-gguf', revision: 'b0cc520b36ebcf0434a97184224a670677379895' },
};
export const VOICE_SHA256 = {
  'es/hd': {
    'model.safetensors': 'c5ce7e8b8fa3cf0e59d4dc2befa301ed73a49e2506dcc73a6470fc298d034840',
    'tokenizer.model': '9714c8ce180d8147ab4c1406cd759619828f95d7000c87c41dc9ccec527a3e89',
  },
  'es/hd/embeddings': {
    'lola.safetensors': '3faac2398fb97f01c11af3ce45023063b0aa30b7b5569ab724fe57b87f46e43a',
    'juergen.safetensors': '4e6f17c5aca609fed7004519fb3f5bad3b47bab6f9b2208ef811eb4901e9ceb5',
    'rafael.safetensors': '78d9acf5da0c74f519c16c67ce4bdf4537a288e0ec12f3693677ec1651a71f72',
    'estelle.safetensors': '8d231ad63a63c1a184046fd1e2547d02000dd501d9541bc6ea54bfb5c7d4bc89',
    'giovanni.safetensors': 'fce4e86368684a36431011799ce99e21b38f21409c376e6ac67b23b6685cb874',
    'daan.safetensors': '60b31c70d7726fa2c1eb9149fdeb2dda8c7d3c7154dfa7f7f32fe8f1988d1862',
    'alba.safetensors': 'ce62b3f44f1b910086ef251c0cefd02e6b76ce923953e17317d39eb15e2b408f',
    'bill_boerst.safetensors': '252e6e6c8f14b836461f1b51175617adfa9dd10105505da8f19158fdbb4d0ca5',
    'caro_davy.safetensors': '6773d73df87b009593f8772d87c1cfd930fcd240ae708195819cb7f95459aed1',
    'peter_yearsley.safetensors': 'fdb84739052c30587173cfec816d497add3c3e2e0e46c287bf4b3bc3d9658a9e',
    'stuart_bell.safetensors': 'a287d14b01da53bd8fea5cb2c7347b882f651d67f86c3433d747b8be5d95fe14',
    'jane.safetensors': '528688225d15a16b8e2f225176b8a43066490a708acb03a0f35a80f946f72b54',
    'anna.safetensors': '864dec4db627f76d3883563d148d32bc0c1002eda291adb0f3b77f6e35b820d3',
    'azelma.safetensors': 'd97b58cc878e50151aab8bcd5b22c0307026fb581764e5eb9ce4fa6e8e4a172c',
    'charles.safetensors': '407cd860b6353ac866c8330cbaaa8e7f4c26db13aaca7461bbed0b0eb772da26',
    'eponine.safetensors': 'f98af6e1a0490836fade4625bc29fbf88f078f7af91722e8933f2ed80bb3ec90',
    'eve.safetensors': '4f10a1c05a38016ace3a370d14498588ab057b7289f19fedd3d62c29b2524244',
    'fantine.safetensors': '58f192c57cc0ad93954b88e7e11b31b2c4c03670ab94642e1fa7615047e35265',
    'george.safetensors': '9b4051033560098bab6ebde75269822e74d719a456502e5c62f2b7216480e3b9',
    'mary.safetensors': '0e98ca5e68ca1158139f3e50b1b7422c6dab484d5a2518185097b0f48724e7c4',
    'michael.safetensors': '59deb06cb38fbb79ad7b50f066376bfae9a5775417fada7404150a49f59f63a2',
    'paul.safetensors': '2d97df735569469902f65e5975dc495b0ac6ef1e5007f802f437e5cdbd27e1d8',
    'vera.safetensors': '4e5b07e1ab9d5de485e70ec29d455f0616d1df9c6045749a95fc42ce8481a6cc',
  },
  'es': {
    'standard.gguf': 'd2645064c191d0b9b8daf6d24d2b8a310d89f694c9b3523c1258bc9455adcaff',
  },
  'es/embeddings': {
    'lola.safetensors': '5ec51484cea179be24582c3d3326398c5175a6d4ed7e1f2eb3491f8933e5a243',
    'juergen.safetensors': 'acb46a675179db6baeac24189eeaaa7ca581cc56c14bd60b0086014a0aae6902',
    'rafael.safetensors': '9a4d50795a8a0b30d925124572b687b9a88485bb1d15a92a403b61d9d1569195',
    'estelle.safetensors': '2342bd79d85e80da2f39a9cb4b4a5c3db4dec79cbbecfdf01c9af7e9578ea187',
    'giovanni.safetensors': 'aed540f9c8b2336f9ff6670fcab8d077f7bc7b076790da773a6038d7bb041cb4',
    'alba.safetensors': '694be334ed6dda508b125e22a6ae480036d1c99923cccd92a643a348867f3235',
    'bill_boerst.safetensors': '5b95f21e267bd88357fbb4fe3cba173d9e4ba39ade8f386bb004a293ab5b470f',
    'caro_davy.safetensors': 'd07fb793439eca0e2d650e5c8b49f21b829351ca76e9525f9ab39c136ceaf079',
    'peter_yearsley.safetensors': '088277ee6dbb17f00ac3519dd41c0c7dd5b977b4b946f173f6122f513d1921a7',
    'stuart_bell.safetensors': '3182401767b42c6c6cf42c08047c939a903c9fb8895633e0b71bca65c6b476b0',
    'jane.safetensors': '1bf9bfe3172412c44d0c7227e49eeb40b060f6833e2f6f365f0bbcde757afd09',
    'anna.safetensors': 'fe964cdad79e8c2c0d2ca30bc9dc8479c6f38b45b77512975a6e272109367337',
    'azelma.safetensors': '7fe8e3e2bf5258c73c765f5553478b95386e760ccecbb46fe24c2632b5fd7458',
    'charles.safetensors': 'd620942926b0a30dcf002212221c89bb4f3b8b9b9bd2cc7d034c5e1c792a675f',
    'eponine.safetensors': '06e688d7b179125afc56009a0f9d263768daa2c9ac3a0c7d07d70e411c01d5a7',
    'eve.safetensors': '3fdb6a2ddd06f339b015ec90aea2ea004c260fe463c9526e020249b307096a41',
    'fantine.safetensors': '7941dd5a2666afc6db9dadfcd27ee0255df89b50227cbd9628a3c0f280ff6f91',
    'george.safetensors': 'da140d63300c46c31b49ec26402a0b4efed5d773da8310cf4ccca115853cdc87',
    'mary.safetensors': '9a2ccf97785a059592b3e56c6277ec1091b997e38452c69dd3f0e10ba1096603',
    'michael.safetensors': 'ca3dfdaff6a2bf70ef9b2ab69bc66dce6d16fb06d4d7473be92610d3e43e9e15',
    'paul.safetensors': 'fcd677f0459352f7cdf62d7a1424a663bd49fc8921fb2b8e346ef9b45c92dd04',
    'vera.safetensors': '65787d133a1a55bc26ce50bb9cc0a992e8343b3ab006e27c2e755239512cd727',
  },
  'en/hd': {
    'model.safetensors': '778b53dbb241068107362d9fc73e53751f5f1176ac4b690a7f96b4ad7d8b9f9a',
    'tokenizer.model': 'd461765ae179566678c93091c5fa6f2984c31bbe990bf1aa62d92c64d91bc3f6',
  },
  'en/hd/embeddings': {
    'lola.safetensors': 'f89f164d78f4f7b6c70bd0e6433c4371299066c10ee5f27d3e77fcfe612eaee0',
    'juergen.safetensors': 'dfd1c211cd199832e4044a45aa6836f3d52673470d6f3ad922f2ac28f1679f8f',
    'rafael.safetensors': '099de1354b7e4efc4ff15d86487857e6e53c312d30a7bfb40be8d10a39c7ceef',
    'estelle.safetensors': '54778ee5e226df72e652fa8e9b5af612a1ce1b1a52ce1fb4888c04fa79b6c923',
    'giovanni.safetensors': '3c1bd37d1fa1391d532fece5c4a53ab0e8a1f02aa1568b8b75e1d7786ed45fa5',
    'daan.safetensors': '6db8ee18c5f687cb2f450d5fa74c1a8dc2c038f39a8b89fb4a435bd0102a93fc',
    'alba.safetensors': '23305fad273b37be7ff3b17770b80ce2e0e0aa5edf153ecfd6cf5217de6dd489',
    'bill_boerst.safetensors': 'c65a91ce318b251c1087a0cd781201468a5860eeac9a0e6b11e5c6920208c6ff',
    'caro_davy.safetensors': 'c0c55ba9eeb0fcdf92a9922c53653b5bc61b2edda1b8be767f8b57dcf4054531',
    'peter_yearsley.safetensors': 'd8c513ae5b96c1c0c68b599b12b0793b73c4f114987d807d728b0b177206c18c',
    'stuart_bell.safetensors': '20e1072f2208d6f60a5c9f143d26b3fb0bbc97dea50b00a0ad0d3cce1502a649',
    'jane.safetensors': 'b7c3a5b8f17f3093af640483a9e024666725abc9aee511e9de9394bd8823c987',
    'anna.safetensors': '6b5966b960d46ab36661f8a3d434bf345ccb6ad3e325fcb2083cd68968a2c591',
    'azelma.safetensors': 'a4e64a879bc1f8de1a5fe011e9d8bab2b22b5c234f12706fc854119a11957bb6',
    'charles.safetensors': 'a4a16364349315b141d1995f93d9d2b959f4e54ede641dc80d77ef1145d2a689',
    'eponine.safetensors': '3e8cd76945612624ab8467900df57d112a9ba55ed915a1b76cb463a86099c435',
    'eve.safetensors': '7871b3f32a626d48b5fbc875c20ae5148794ba2e67a9f6c3be0bdef5afd5e769',
    'fantine.safetensors': '9f69167260950129a62f8b81f92c3252c8b6599eab7b2da079db0ed888546910',
    'george.safetensors': '7422a0b5bc7001566b826a6ef4338d2cbe612aeb274213ff2a76c90a014c1dd7',
    'mary.safetensors': '425d7f19283700fca7541b83a78ed7caba8399810607c4631b813ca3d7e03acb',
    'michael.safetensors': 'c2a1d8fd6b192d69a0db9425d9dab8532fe44749360d6f04f161a97646fda2a7',
    'paul.safetensors': '318783a913b3920da19203683830e4c981cfa8a36835f4dd8b345f9d598241c6',
    'vera.safetensors': '22e4d41abc70a44cd4603d3385e60874cb59329458ff526f32a174716e8e57bd',
  },
  'en': {
    'standard.gguf': '3f71cf6a51f93c2f2e554e98970a3f49fb9a98d0c64bed5a815e65be3d2ff588',
  },
  'en/embeddings': {
    'lola.safetensors': '34972e86b07b17272a8061460054a08119399cace9454979052b9e2d96664e8c',
    'juergen.safetensors': 'e74d67b38339fc01118e3bbe2c90d6d40e601b161dbf7be906421956ba80a532',
    'rafael.safetensors': 'ac19f099f6cd839875a629c3e2e91e0dfc2c197acf2875db168d0ae244fb58bd',
    'estelle.safetensors': 'ccebef7f51762c7fc08870f5ecf268e8713551ae2c9f7984ddaec0c1e1c77153',
    'giovanni.safetensors': 'a5ee718157ec1c6fd9c1e66a7733c7e6337d474a74a7da756455d27717885c59',
    'alba.safetensors': '69c32db63ca56843d994f81f343f62e0bf2d73f7e4c9bc73e44bb1110b1d8845',
    'bill_boerst.safetensors': '75610127d44e0b05b442154f80f89f993df235aecc6cad7070f11000d006c188',
    'caro_davy.safetensors': 'a5961b63a2e7a5cfd7edc383aa9042fb70fd14a9dee6310cdc633881a7f2449a',
    'peter_yearsley.safetensors': 'dd977a6e15591e347c9a23fa7cc09e35a65b462917f5eeb162baff6dc9e3f685',
    'stuart_bell.safetensors': '5a49da7ca5df05d02587ec4a0981c0d318e045f68e24423c4203ce474d9b33dc',
    'jane.safetensors': '37386227ca8ec5bf1b8e516c13d132ce5ff5437a304fe90129a1c62f41d9a008',
    'anna.safetensors': '5ea82f78db006c9fd34e32ddd5aae82674b5b32646097977436458d00af80dfa',
    'azelma.safetensors': '9f3e69f29075f991fd47774566865ef0e0e637cb5a35992c9919761b5b84b1de',
    'charles.safetensors': '299edc20182eeccfbf94e308626f259da4fbf339daa8d5905218f2b1774639b8',
    'eponine.safetensors': 'bda3b76a384ff355fe0350736387765946304ae8ca16e59f60ea3296a1c99cc6',
    'eve.safetensors': 'ea9c2faf862a6c9d2cb61910fdf02842ae56940382cc8c1000fdb1b43269692b',
    'fantine.safetensors': '51a8a4355d7f912d4959e4b1918314fda85ad47eba0a33a1d78a4a505d3465f5',
    'george.safetensors': '0c1c6c57c55a98d81254b33728150c7776f40647fe95258d1a6c1a02780b5d02',
    'mary.safetensors': 'a8f2adf260cab966fe0a113d6b549d6efdeaa79de544ae0ff34b5b6a41445a59',
    'michael.safetensors': '8937f724ac4719b9aa51ea0ba1f18f9de0af7a663ad6263558266c1a53c9722d',
    'paul.safetensors': 'ed7a019168f94dfe77009f1b0de59387abc6fbb0db954d38ce722ecb77da61aa',
    'vera.safetensors': '4bf50ddd957b5d218b264fdcf18efbbc7384d12da3eca98ca19b9e8dd6976acc',
  },
  'pt/hd': {
    'model.safetensors': 'd7c4af1b7afe4e15b8d976a939cc9158eb793a4ee0a7754ce6ee47f10c05bc7f',
    'tokenizer.model': 'fe9db388dc987c8a26bb88789d2f20989e68e00d8534442a141ecccec21cedba',
  },
  'pt/hd/embeddings': {
    'lola.safetensors': '7fe59d61a5e2eaff4fd6fc6b36c6496236da6277372985b1649582ba105c7ae9',
    'juergen.safetensors': '37b0e4796c156595027435b266d064c7dbe8f531617345c85f7285d34839c885',
    'rafael.safetensors': 'a786e0035e6dd6655259164172e7feeb58a519bf072db83dd034a0d39c85433f',
    'estelle.safetensors': '8e42e3657a6292e3fc5c0a318e1cf151fcf084faa2b1148cab0975494f54bf65',
    'giovanni.safetensors': 'fed44b26c70832e34861f6bbd76e24403a20f31f2d40adc00074b1c7ac24fd8d',
    'daan.safetensors': '88bebdf964a9dab0532d5069b66a7629355246e0194d26bac90a33c42e3776b1',
    'alba.safetensors': 'b2c5226cf0cc08311f7213a61919a6238a58035e0ea7195351477bd4e1376018',
    'bill_boerst.safetensors': '300e9190967911195c564b228e1445d2ac81e4e60a20c3c8b9db687c2c1a14c6',
    'caro_davy.safetensors': '06425f19a40c5546fb8e0e630e7f1165a11d90621815cab1b5b974b0eafe4ddf',
    'peter_yearsley.safetensors': '0c7f891458a42eae7de5520c547400f5c878c119ca06144be474bc2429c63ecc',
    'stuart_bell.safetensors': '6dddd3a29a53d48f7305dcc3e70c66fc6bd0c4d0c7fd739f045a5ca105b2fe57',
    'jane.safetensors': 'e31042faf099a246303aef0f10dc4a3b2ece3417a3afbdfbcbb2555fd3caed75',
    'anna.safetensors': 'ca4ca4a9f77b4b74315a4ea584792b03aed138af456d1b7dddcbd5d2c4cc4243',
    'azelma.safetensors': 'e38620a2adcccce23dc61f827a26b2fa2c5b813054823db663ed2e9020d059cc',
    'charles.safetensors': '9fe91a19e3695c89df60fe91d59bf6f4bcae5bb19b83871e7b5aeecb1f19054f',
    'eponine.safetensors': 'ebdbb9cc9fb831e63417306873eb23ae9eca12bf274181427234c48a8b985d17',
    'eve.safetensors': '7a48ddb121acae875cd2d12f525b5ed7e0b2244adc6bb5b1bd78fec9c401d73b',
    'fantine.safetensors': '31a090e96b8001d239eda188f916a43ba9753070f8eaa65da1dcb872b71944a1',
    'george.safetensors': '1edd2433779cd4ec0f125864dad8a493f24059e3098ec07290440cc9da654a0a',
    'mary.safetensors': '7529e4df44432d1fd2ee62659d86bba2e8b536eacc9cada2ee3a68f1632e4d20',
    'michael.safetensors': '1d7f19070f39e643b09c670e13a0447714b12a6307de3df2ceaed4b1bc2806fb',
    'paul.safetensors': 'd7b917743ae8710bcbe8df8abda9b7bef9a1b86250b41866bd3b7a8653048597',
    'vera.safetensors': 'bf72dd5a85de2a23d51ef2b0541c4ff0ed09f87708ea92d7068ce5c84ac6aed5',
  },
  'pt': {
    'standard.gguf': 'e6e76fde1770586b11fab5a7d4fa07006d911098718991e242ca6006bd0513cd',
  },
  'pt/embeddings': {
    'lola.safetensors': '50a3a48ec0b67918e4775894a719ef9d4ce642bd355c275ad84decf14471fc55',
    'juergen.safetensors': 'fca811ed558b25da1f651da9b1eaab3e45b158258449060ce7694ccc8faaeca7',
    'rafael.safetensors': '7e7194d9ab6f1fb78db6f3a0574a605cd5ac666e6c78825f68028aa5e14592bd',
    'estelle.safetensors': '8d6489742a5d4026f23f115f3430cafc4fe931fe9faa2df69e6c3cca5ba8e3c4',
    'giovanni.safetensors': '099e94d27a8eb01df59e9284de8ca9fd5dc9c1cd48929b9818bed28f7958bb56',
    'alba.safetensors': '855b277ffa0e1f1600acacdb72f4e8609af7db7bbb5236dd904d1472c27541d2',
    'bill_boerst.safetensors': 'e5ed6c383f0ae3c92d86202d5f20b2cdd424ad3221873f4322728bdf61890cc6',
    'caro_davy.safetensors': '85ff67e73e0f1c58e573eb10786da410e1fb79fdc71a10989e7bc11690cb8c04',
    'peter_yearsley.safetensors': 'fad9560971b95008f09a58b9faf689c6e35dc6e1594d8a049c9ce9d65392a6cf',
    'stuart_bell.safetensors': '4e069c47b4a88d163847763efd654666de6c745f692d56d04a52a6b2e662bfa5',
    'jane.safetensors': 'de8f3516290a8f554785366cd2ce5dac1ad6abf694b6d37a41553b092eeb508e',
    'anna.safetensors': '70ef78480c1d90f502826c10b0512effa34262453e22a76d5992d5fa1e8182bb',
    'azelma.safetensors': '9abb3ad69fbea053e44faa7c93d62d660b3552157ee02bcefc9157101ef269c2',
    'charles.safetensors': 'e643bddfba4c1c302f0589c09a18ac553af9fa2c7e82109e12a1a89225dd06bb',
    'eponine.safetensors': '268bf106463dc70867a965a724af55c7d25c926d5408a6d962cb601c7bdac957',
    'eve.safetensors': 'c3d3526bdf0d4f82a3e6cc8bca62148a20c69bbe6596fb72920478688f378488',
    'fantine.safetensors': '826b7131c94bb43ef9123780189e1f1ffac737c2bfec1c897e1244437b481d06',
    'george.safetensors': 'f727f2820a343dc8cb0f867478e8feae9ecc8da41d6a84e6e051f1c192d20bb4',
    'mary.safetensors': '7c7a02fa20d4581e36b54fef748d189873e2ce398ccc57376bf76a8466a6d9cb',
    'michael.safetensors': 'd9348313f6e9d7badd420cffac11a59dc5767eeeccc7a679f8cfaaffecce7f2c',
    'paul.safetensors': 'ce48b67d732704f38985b38f5d5dea54175fa5bca795379cad0cffd55e534668',
    'vera.safetensors': 'af141d1203871caef36d734d28b3aaee1acd2db00cf690fedcbc48d8268887de',
  },
  'fr/hd': {
    'model.safetensors': 'deaee4da0688c157932219dcaa62e6e7584f2b15805314ad088a6e2ae1d103f8',
    'tokenizer.model': 'dd8dc8cfad3c4b3711a8629ede27d5be934eb98bcb00462bf91ed40fb8f6f38a',
  },
  'fr/hd/embeddings': {
    'lola.safetensors': '7e69c2618c1a5f671a2a226392c99012aca11ba592ef74d53adbdf350d3a1f9f',
    'juergen.safetensors': '89df600785ec108e136ab6d7d4bcee2509cab4054c6c088cbcb5ef5ba7d8662c',
    'rafael.safetensors': '355340961b397b4d1bc1f4e68086c15f0dd9bac8962d526d91d31f2a070894bd',
    'estelle.safetensors': '67e6a77965ff80c91755f29319521069ee3f41e70753afd1a64d7a35b54f48af',
    'giovanni.safetensors': '4ea0f16351819cc04ae15b1c346f184d2effc0e40128ee538988b755f8054c66',
    'daan.safetensors': '60f57792f1422be7abb892627aa5ab04323583874d89b6acb008ce9c3e724dc6',
    'alba.safetensors': 'bb8d708e00d777bd44861ad28edb3fe00f3205ccb113704e0fd9870a578f5387',
    'bill_boerst.safetensors': '44d9b4afe8b4e490816015832f4306a6a05a9be1f461b62e858651aa7386eb54',
    'caro_davy.safetensors': '13998862582950dcac2f211d08a1f5798b65367569caa2b5e5b9d869e223e4f1',
    'peter_yearsley.safetensors': 'efe9d2db1c290fa7b901fc686f117bf0c0d96df875f421f5f13916c94326fbf2',
    'stuart_bell.safetensors': 'f51c99d00a901d76838b54c12ebb4e01f2e72063614740bb6b074e6faaae99b4',
    'jane.safetensors': '50966dedc66c214aa3aeabafc0447e348505165eea196258ae5792a7316b1db6',
    'anna.safetensors': 'd296b13111b7c6bdc6ba03a38ae0424c34e2c6432f8ed9d772f5c8509752eb09',
    'azelma.safetensors': 'ee78f2c9ce2025b6720ed72a46dfe1468f5dc7a76c024154ab6cc7e213b0cd43',
    'charles.safetensors': '38bbe043051d15f78d7a11f583d5186b68229abeb8ea767ac212d8faf1e1f010',
    'eponine.safetensors': '38d4eaadfb582b84b9cd2cba54341dccb63a926db4427cc9e93aca413c26b33a',
    'eve.safetensors': '4c83e0cc5873de73bc80d73fd1e61fc66407d05864471aa009daadb7d7fcaeeb',
    'fantine.safetensors': '3214baeae7a957c05063a04957bb23fee45c1761ca967451f0453d4d7cfd31ab',
    'george.safetensors': '12e99f90631aeabf0c964c856610a2cdf475a87f332c9e52465cf1f372502fcc',
    'mary.safetensors': '4cc65e735b683ac0481e36e5bac6f2ea386929d3e424db97604bff444d2561ad',
    'michael.safetensors': '2adc7994ad3fb6996665b14f1b7a01fc20092c7b6e559b0b5a2aaffd6e8af25e',
    'paul.safetensors': 'efe89bf38ecf9f3b4a6fe3b44a1c1eb89e31c4fc0e33d75b6b2ecd61f0df40c8',
    'vera.safetensors': '7e7100f86bca8595b2cf5d42357d3cb563364e97e0038f8668ed6078e8ea71df',
  },
  'fr': {
    'standard.gguf': 'ae7e6d536c20245d216a7ec9404124cf67f913380bf41a6380c55d6ca9dbaef5',
  },
  'fr/embeddings': {
    'lola.safetensors': '751ff3e4cf0a917cf520e8ece16960d588b350b2dcb7463ce5c2ea1d4ee1666a',
    'juergen.safetensors': 'e511d635b210ca69ca8be39bce6e6dc0f269d6fb1eca7b5c2ccb2e2fd6fde1c8',
    'rafael.safetensors': '707877e2e90ffc668a999328895b7eb4f75fb834c92f0d0b606ea7097ab6d530',
    'estelle.safetensors': 'd9efd55657f74ba9483caec23f9fd1d155e121b058feef86af3760d54ea8aa15',
    'giovanni.safetensors': 'b43d37b9ac7c48cb47d7d4bb5b320635b31d4e9d2ff036453414f634305c7896',
    'daan.safetensors': '2b0282b9597ed5938b8c3f454198e7d491330b07d1514db6db903de71c937c5d',
    'alba.safetensors': '4c80b1438668290542068bbc9515abd2c267f4cc86764c6633fcde395d1b2681',
    'bill_boerst.safetensors': 'acf6b6911e12f9e46b35971cdefb5d2a63b9308834a06477b2cc22ec4003ee61',
    'caro_davy.safetensors': '40db2cb5e47bb98f151d7a3591ae269fd437682c08e4762a231009ac516bb66d',
    'peter_yearsley.safetensors': 'ecd54a21b65e9d94964756421b0b2d2742be3075409aeb52806da2ea15b90880',
    'stuart_bell.safetensors': '7d5442a128569a5e81e20e1e43866a7773b989438ee2e0f7e2f0a7904672944d',
    'jane.safetensors': '1482685d8a1a22a7294df650f61293bab353445710e26a60ae057cbf4ad85221',
    'anna.safetensors': '7a7fae31e4b0e16102cb2514f96189cdb57c8403f5f7aba2b37aa942e2d03488',
    'azelma.safetensors': 'd5f6e1176878323101cecf7595c3a8fd998048a0a5eefb864dbfcc0e453065f8',
    'charles.safetensors': '956942f32745023f512ca99a45514648c8bbf4a4edc5bb5fdcb7c1a5dd5fbf97',
    'eponine.safetensors': '8e216220a7e8a69f7aa01ec85db2e63a445f9af6b907c43640a53a1889e6125b',
    'eve.safetensors': 'b642a43b786fb60571656814cc66f9c24f8a457ea9f727903ea97d647d5ceedb',
    'fantine.safetensors': '2ebba7baef8586851c589226e58414b21386a20dbac4c45746cd4317e51ff57b',
    'george.safetensors': 'b7513caf686418ec303dfd87dc6ddbcc020df9bf5964cb4afcd0b72b602afa6f',
    'mary.safetensors': '8d5d4f03bce7660da0ea81d96f8a0ea0913685b21fbbbd7bba714242822368dc',
    'michael.safetensors': '7dc7c44c71e514fcec8203a310676c410b3a68280dd52f6d60c424d51a8b638a',
    'paul.safetensors': '85d2f623d5de93dbc33b56f7cbdb90bfaf100c1a7a0958848326223bc7cda5ed',
    'vera.safetensors': 'dca0db2aa7d5e63dab39a1826f7a4833b6852057eebb1ce21f4cd0945dce9870',
  },
  'de/hd': {
    'model.safetensors': '580b9077400c48a801e130d972e5e603f29d4263a65df1a5fa115b185d89aeff',
    'tokenizer.model': 'b3d6fb751a0bbc0b18df78687a03c11e4f2fbb0fa4b8f85e83064cd9d80ee34b',
  },
  'de/hd/embeddings': {
    'lola.safetensors': '70a6af6d2c48a0f3fcc89248a344744ecb366ad3f48a4459bca593de9c5d1fed',
    'juergen.safetensors': 'd675f5b06f7816bdcd921abf4a4ec5916e30557391372d36747f70852b503f3a',
    'rafael.safetensors': 'fc08604f8ea963d1aec20027430ebd46daf3761a5a19a113b92f145360ea45ff',
    'estelle.safetensors': 'a9bf861ee468ff0e78cc7103afb14e472b4260e112f180a165fee419561d463a',
    'giovanni.safetensors': '307ec45b35f38b84a9ac3792cbabeb3b2dfd97b7c75fd7565f98d5789d5f4308',
    'daan.safetensors': '1288dfd1e431701d899832df20ad77beb7bd17cc5451057124d665d9ac054eaa',
    'alba.safetensors': 'd625caeb4cf50dc6b16239801a92e437a4fbcd5f85026c3206a5eb90c56db583',
    'bill_boerst.safetensors': 'f1a0b36a39c8fb34cf9674552953934c0410ba1242f4b6ef9a7f6cd253729230',
    'caro_davy.safetensors': '19cf2360ffcd67cd68a9ada5105b4ffc697cc61d4df6542a6be6e65b3d02dd18',
    'peter_yearsley.safetensors': 'd8e6b03a3bb44b94fba94291f8ab59604bb2d50453ef29a0b85950beae1b27f7',
    'stuart_bell.safetensors': 'e844be6174d18fb8b4f098b44b7005bd1700146923dee4c4630fe977904e227c',
    'jane.safetensors': 'e159b02199a76e44623fd8e7a80f59ae6c0ada1af1cc30dff2f8aa45ea0f66c6',
    'anna.safetensors': '331272c9027cac45762a152832178d8963e411849d13dc4f235c76d421202e24',
    'azelma.safetensors': 'ff254408cd713f0e518f11899a79a4ccde58b04e30dbf7e4cf4d5caecef1da24',
    'charles.safetensors': 'af523af0bbc1e6f8c87ec4385f245adaf79b0d603a00c01da6b1de6987d8aa83',
    'eponine.safetensors': '91caf7f5984097a4c68a816d6005450cac342b33ee6e633e9e494c505c58ef74',
    'eve.safetensors': 'b734cfed90bfb86494f7f892b219bf9c85be1bc7dd3dde1ac6b997cd2a69cba7',
    'fantine.safetensors': '20aa560b847646490af3958a25740e57cee891155702bcfa04569edffcc193cf',
    'george.safetensors': '5a75006ce98936656c66d0450978ed20c44da5d26ad1674613faa6ed7d685531',
    'mary.safetensors': '7334fc1c997b77344f5d134d5b1182b801d46f26158d066cb4a47b6398a20391',
    'michael.safetensors': '3275ac3995f71261c13b114dd1ef57565982020638281778125428336d1d3896',
    'paul.safetensors': 'fd84ba4049bf2f6da4d2c11580527789c912a0d06fee2ed88f356ed584cc6d52',
    'vera.safetensors': '98dcdff9f51b6e8e087121dcb586ce9466637b4fd4708cb3834f19af58959abe',
  },
  'de': {
    'standard.gguf': 'd99a966c42026dbe119863ad8a8c96ddd3c8d2e800dfe2ab75a0caa579293268',
  },
  'de/embeddings': {
    'lola.safetensors': '4fdba576772c7b1c90e8e37ec0b9bd45d8b37d1d01b2060caea100e482b60394',
    'juergen.safetensors': '826efa0f02676cb34743e329ff3042f406b9aa05e6110e7ce9a342e289e5f29c',
    'rafael.safetensors': '0c8af3f86d3d90906ce4bfdc02179f2ff59457ef0fc20d7ca6f49745f5876213',
    'estelle.safetensors': '61285c542f94b345dae0f810a540d4baaca2b0ceb9cd741cd3bd1af993ec74f4',
    'giovanni.safetensors': '35127fade02a96edca0f0ff6ec9f129e935d39bc774d0245e6e3ea2da2276db9',
    'alba.safetensors': 'b5a1933388634f63f0f709d3139f64d3c78281160d4a3bf6ea3bd1abc3ba94b6',
    'bill_boerst.safetensors': 'b95ed4aab6539920466ed8b8ed1e4f3f21899079345d6f415f48b44faf0e18d3',
    'caro_davy.safetensors': 'caada25a417c0cbdf48a78ae4b00480e1dcd9d7487f41dcd569376e71b9cf245',
    'peter_yearsley.safetensors': '1cc888975274ecb60968e5c6ffd653f9bc3e9fe5b2527f71df52b1a7b3efba09',
    'stuart_bell.safetensors': '08d8f183ef1d300acad1b6018d102e862b90d4df64bc79c77e619b99f7a172ce',
    'jane.safetensors': '4572c0d06ce058ecb4f54d5059dcb872b3084d0cef95958faaf73bd4e1ccaf28',
    'anna.safetensors': '6aa8e46421e4a8a602976918ed407fde55e7603b313acbe2e4432905b8bee7bc',
    'azelma.safetensors': 'e8fab25e856720159754ecda80a8791d6da09f70cdda32be2eda887e0ff1dcf6',
    'charles.safetensors': 'c8bbc4a0e46cd0f16df2aaed7dfe811a0ca2d93799837ca4200851db906530b4',
    'eponine.safetensors': '111350eaf68881da45a08239541b445481756365ac03308234a863f070334f33',
    'eve.safetensors': '223f60a58a28236b27ca361e01f182fb919e72f0e3dceffb3bf18f006a0d0097',
    'fantine.safetensors': 'f0c2c0d22f5835c8cf8698cc7cb6ab93778229163eb1c55c86fe7e4ec512501a',
    'george.safetensors': 'bb0ecc9d5524fe64102f44c190be74d2dbee33bcf51f44dbb16e9b6b046496e1',
    'mary.safetensors': '476f100e38206c5dff2cb22d582857241b7b718376f65d0ac69b9b0ea9dc1ebb',
    'michael.safetensors': '6a491e111f277fab05bc05696691d621fd0847ae3b3be9271beb64453970d0f2',
    'paul.safetensors': '3f74b464af87e9f8ee59895d806d6a2a05b5e7c345491d03177a92bc66a0eede',
    'vera.safetensors': '53727005ebf05cac548aa372e26f93ca89b883210b904b58449c247a4f5444d1',
  },
  'it/hd': {
    'model.safetensors': 'b318edeec49ad67da6c3e6a78c667648ed893a51850c71e482b5f9e0c087525a',
    'tokenizer.model': '1ef32ed65d0264239fb9d9ecb36a089a637f6e6c5c5a1a8e7df37ce486ec21da',
  },
  'it/hd/embeddings': {
    'lola.safetensors': 'a74fee2b424b42842175aba0f2e65e28824ea2b5beacbd2f8a03ca95feda3543',
    'juergen.safetensors': '8fcdd5e4236bd2630c81e223e79e2800b68dff1dc4a2017d300f6049392537f8',
    'rafael.safetensors': '1386990aeb99da9ad1868b58d63b306a12676b87fd96a06f227cccb39697d9e7',
    'estelle.safetensors': '5efebf9626bfc05af7223d36f9332d4065b873c8d3ce1e7d1c66eec74b2d840f',
    'giovanni.safetensors': '5f393cc6b48c14dfacb7f802a02a72f4f5bb06bc8f07c11efc781b2ef68421ae',
    'daan.safetensors': 'c80b266e1b1269b085753eb9522fb669cc34dc16a5517819c68fe7d7c26a2cf5',
    'alba.safetensors': 'da86e31f7eddb045153834f67dea33818aa554b0e3e6dea8960ce093d6511219',
    'bill_boerst.safetensors': '1722c450b60d34ef2a8b831d6108d6e6eec868abed2764254883ede639c34149',
    'caro_davy.safetensors': '21f79e998711b41976d740c66dd2668d7859bed1038f89961d19835a35fb4fcb',
    'peter_yearsley.safetensors': '76dd430b9520b9516651ac9b193f896162e8cc76bd2dc3367e9024b135bd6220',
    'stuart_bell.safetensors': 'ea7c9ac1f7349340062d3afbe4352e79dd9d631c73d1d1a46661fb5f94f9dd92',
    'jane.safetensors': '8205fe94e961cdabb964cfb58ea4de9da4772d811c8d0327626c31d8c65d8c4e',
    'anna.safetensors': 'decec1e0627587dbb574ffe8e4ddd50eadeb746fa17c9ee779a44678db0ae47e',
    'azelma.safetensors': '85e7c771e24cb94d0af58d9e202b8c65213b9f07bcd018fd7fb367aa1a66c83b',
    'charles.safetensors': 'ac5a392b140e369f30fe80ba9928dc749f07da207eb3c8f542ded4cc52bd4a16',
    'eponine.safetensors': 'e101b3de303fed3f1bd99eeea010b6d8e21a92c2b6aca18752c07ca4fa70e1cd',
    'eve.safetensors': '5635abd23ac9536d9cf1e8b4998fe1af35aeacede8feb324bc453f9a2920981c',
    'fantine.safetensors': '7c7e9d90ecb2100ab4ed357b95749181e5301fdb0a7809a1a7a69c53b8b19d71',
    'george.safetensors': '06bc30b189fca3f115072e3d0ee7bbed9fb3b84f0d6162ed2334d4f7515a34a6',
    'mary.safetensors': '9b928b552e0759fa634da0b8dda4fc2920d4842bf56c43560278ab4994253dd5',
    'michael.safetensors': '2756f98a8806419b465fe2b99c9cdde8b466fbb694d27cfbde3111a73cc0a2e4',
    'paul.safetensors': '7ab62825e6398618063d851e54db6c99f72c79d235307d85746c2eeb683b429e',
    'vera.safetensors': '133c5ba285c5aef4973f984f26d3d1153009a8ff4533080b135d3447fd4cf0c1',
  },
  'it': {
    'standard.gguf': 'aa25eb6c0d73fa90a26c07ed5453f44c321ff483b33e96e5c3693b6f76ef9149',
  },
  'it/embeddings': {
    'lola.safetensors': '6c881871e4799a4927f97d1e2c75005f8bd4aebbcc772ab3b33cdb61fa376d49',
    'juergen.safetensors': 'ca2423a3a252f07ba86603f912bfac2adeca58d3c4e2e0ca4563add8f840334b',
    'rafael.safetensors': '9a192c24c3edd9eded30fbf73e5054533fb9682ee0c07067fee86d2c5b4c8b6d',
    'estelle.safetensors': '7c768f5234601c670917be9a8db2fa005f88d0dc97080fb415ea19c2154ddada',
    'giovanni.safetensors': 'e2b47d9d63ad18cfb2e98591b714a0464456a739b1b4316b6427fcf9d5ea671f',
    'alba.safetensors': '7d2bd2e5df41e5ede229857bcc2b56d41856725465260c330ba847e8a945442c',
    'bill_boerst.safetensors': 'fb5fc864bf42564a1362df9e37cc169b2570b40a0c7fc11a024b9009a89f5bc2',
    'caro_davy.safetensors': 'f13fb23a7c105ddeb5908483d6261ded35a2d8b053b97a77af6baf7a6ba4b78a',
    'peter_yearsley.safetensors': '74cabecedcaa39bafc75d4b8ccf9435c0bd6da0eeb5417d68bc68fb91c406a81',
    'stuart_bell.safetensors': 'c1438f5e99714fb10ccb1eae17bc00191b076ad753fb85d140575c396e5c1e2e',
    'jane.safetensors': '56bcf13e73c2143ab431e59be4d4b67ef0cb086ce63626f290a5edcbd1c3fa7f',
    'anna.safetensors': '2d1bb064780b6b3c4a77a336c51335fde6dd07b506ccf329d2d0872ad6327c5f',
    'azelma.safetensors': 'bbd40c3dd7d74434e5d274ab87a1e00ea1c06216a3242eec783a7b6c882cf3ba',
    'charles.safetensors': '1e4b6dafd17e0bb4489590f821f7083b598bd0dbe6d93bcabc8b72bb383881d5',
    'eponine.safetensors': '31259726243a19758b6ba2d6dfa80bae3db70eedd96a183f5ce05d496eff4cdb',
    'eve.safetensors': '6bd49ded51178b6a388bfad57360d4f3b795f89fa7155923efbd968405f01c9f',
    'fantine.safetensors': '88a60059c7bed630cb77de4787b473da747e20140dfb93a4ade353c176bae7f1',
    'george.safetensors': 'c54fd34b252255f61f007fda923d8cb33b3f960b4806335ace0a74c2227a878d',
    'mary.safetensors': '8cb071cafd9f2490094715ab3dc7c84a5f10b9c0539ab30526a1cce0416696b4',
    'michael.safetensors': '3a52c4eb205affd8da5b8d8d2e384328b258f6652f2ad170311bb28f5cdab714',
    'paul.safetensors': 'c0a1913b9bf224d61d15562c3f1ff778e6ecfb77432c998ce785b3c04a19d9a0',
    'vera.safetensors': 'e5e506fda84961dba96295915a9957c4e0c3db00a49f946cd9ec3f7a546a4583',
  },
  'nl/hd': {
    'model.safetensors': 'fad28cbfed470bbb44f52d9c2d2f8f42e5e03620bfd147ef315ecc7c0fc73e93',
    'tokenizer.model': '6f99bae414f08c9cb88a3370204afc5e860dbfa0e3df074be423c84f91990d6b',
  },
  'nl/hd/embeddings': {
    'lola.safetensors': '08e77cde00db928a2f5f83cdb42316486b98e84701087af37672c7e9e600e9e9',
    'juergen.safetensors': '333f8a3baa06c10dffc0943997b2868a16f2d0ecae91ec1969cdb372a83a69f1',
    'rafael.safetensors': 'a5adc38d92c82e4d672bbb89bde6d30bd5ed0fecffb715faa8472f86b03020b7',
    'estelle.safetensors': 'e4b146dcbcdb5e4d38f6218b115cd68e36fe016db1f10734f77c21fd2c925f5f',
    'giovanni.safetensors': 'cd44ca784de53525d839999de904b78fd9cc070611def369aa22064f315cb641',
    'daan.safetensors': '1502bb974230c33fbaa3cd0188f7654a227eed02638acc18395bc5522b749274',
    'alba.safetensors': 'd15b0604df5b796552f281cbf7429f43bb23b6db52aaa218706165b5d79c39b0',
    'bill_boerst.safetensors': '8058930b35beefb8315d57d4ffdecda44407c6344cdc60a0fbea4e7fd15e6db5',
    'caro_davy.safetensors': '536a0da77fd480eef480b9946b0ae55840493b24abefde44516cfd169dc4f3de',
    'peter_yearsley.safetensors': '34d84ed90d9a172585c983e9c0191bd8b8d4f0fea20373cc7667b2d7facb7164',
    'stuart_bell.safetensors': 'bd0b580e8f8b7b6727eae781261dcb5c2252702c51591341dcd1b7a624fd5570',
    'jane.safetensors': 'd2d0bc912024449981250e2a069437d633c81b6eb772ec2b740dbf99f62239dc',
    'anna.safetensors': '43e2b2834d0d0d4ed1970396ddb0bcaf0fa886ea7c5cd19663f83ae200285672',
    'azelma.safetensors': '8dc4e69b7cc23d18d39cc15f4375f1d4a5de329d9c7c4d3563a8aa55210a7edb',
    'charles.safetensors': 'b7ae74bcd9e6383707c82fb3dae4a8a6a35dc425ef1cd06f03130523ba621343',
    'eponine.safetensors': 'ba6f4b59be94a503fb9db08201e2c9cebf88d270a38c6b17a5ebbaaea439bad2',
    'eve.safetensors': '862dc233479b8d0490d4d2077511c3b88abe490608e4dc0efadfbb223c440c19',
    'fantine.safetensors': '82b51cc403c289199cfe45e07ce9abe9a1e24844e61852fb7465d8249ab2a271',
    'george.safetensors': 'b4e75a818fc6e4dfdf1b779e3db5cf3fb1fcae96072eb7ee4b626041cd2bea24',
    'mary.safetensors': '0327b1b5b91288877fa391f4bd8154878bec39a45419419c1a181ad04ffa85b6',
    'michael.safetensors': 'a01d22a2714cb07ccd31322f3994aaa8a8f378c81c8d71c602ea767b470cbe23',
    'paul.safetensors': '7aebe943d04f2fb3e402b301a3abcc43360b79d4b6da4d5278dd2fb75fd4941e',
    'vera.safetensors': '6e67731b67a27171ea9373f1548558385422005f02a76e8b21930701053c1718',
  },
  'nl/standard': {
    'model.safetensors': '5e46be1e5f94176a9db9fc2599857c8fce2851bd51cb27655a98a9d623b74baa',
    'tokenizer.model': '6f99bae414f08c9cb88a3370204afc5e860dbfa0e3df074be423c84f91990d6b',
  },
  'nl/standard/embeddings': {
    'lola.safetensors': '51f636257ed49587590608426cd77c91eef2bbbfa2c622d80c91291ecb8f376c',
    'juergen.safetensors': '046922b8ff4af1dbced25672472b96dfad8539886b599f2a46189c8bbc75eec3',
    'rafael.safetensors': 'f50bdd0dff7aa76e09b8d2f9a3229c76c3e6562fb53a9f59482780e7d8a38b79',
    'estelle.safetensors': 'c2f8d01e4b710d45b5c9da236d72540e1890c59ff09f0ac8907af6a43b2c28b3',
    'giovanni.safetensors': '35e65bbb455b97e0d1e969bce58918cf23983095ddaf9c7a09d6f8db2d7dfbaa',
    'daan.safetensors': 'be6b053e504c8345a9832c1e3676f539304a2921c416b7140ec5ebb5f95016c4',
    'alba.safetensors': '97382de7d9265cd3cbeb54dab54dd8b3db8e24bc12bdc540ac971be10f5e161a',
    'bill_boerst.safetensors': '3ba8d3197deab64a1be4753aff4b55ba7032fa053ca7238ecdf962c6caa1dacf',
    'caro_davy.safetensors': '4d7adabad1d66687c1dc59df2de36786da76827511941a4726a0219f6c2d11de',
    'peter_yearsley.safetensors': '6f6d99b59d97a37e6ad6591f09d80e358519f9a8b0c7507d419bde4aa93eaac9',
    'stuart_bell.safetensors': '2245b79ca7242a055ef42c9772efe6619fa6a0086812233279f903b0b2a4cb3c',
    'jane.safetensors': '36816d4767fe69a67eeb4d9778c71eea272f34d99d63c2af8c47cf772339b5c1',
    'anna.safetensors': 'ed10d118e1f2518b035ba01e8c2ed587cd4e0463c391038a067414f85d530494',
    'azelma.safetensors': 'b8a7ef6d1584ca3d0d329c6fc77efeb07c09ae9e51de871db2e98373699b80f9',
    'charles.safetensors': 'd7dfd18871ba1606420ac794b4eabb9d9f8ac6eebe79c4e3445810a4aa7e4248',
    'eponine.safetensors': 'c676647359421a79929ab7dce87ecfb5a475d1b153aacbe5fd8e7c2b1b7e6375',
    'eve.safetensors': '62ee832066e869fa890baa300270b3dcdd2d21e0e3aeba7da9335a3f61d0d7c9',
    'fantine.safetensors': '432e93e52dd344c22b8ddc7542976cb1f271b1848d1f1a213eff31081c4bc795',
    'george.safetensors': 'b988fd6b951b7dda0dbb08f71ce7f14cb4388854bd38c060a878284f86a3e79a',
    'mary.safetensors': '735421530482aa9376185e2e303af8d50d58595e90f98d0788c0d910f8e60bcd',
    'michael.safetensors': '4d2c7be46735a8c0d56b2995df4a25edd5185a0e678dc9ddd27ac0cff66e4b80',
    'paul.safetensors': '494c28306fe00a79225a2a7967dc236f734c1f69d2bbe27f4911e55e44c355ee',
    'vera.safetensors': 'b55621ad1fe1b361c199fea23a7f23b1b75b59996251805f6d14f445c2b5f104',
  },
};

export function voiceFiles() {
  const out = [];
  for (const l of VOICE_LANGS) {
    const add = (from, base, dir, name, as = name) => out.push({ file: `${l.id}/${dir}${as}`, ...VOICE_SOURCES[from], path: `${base}/${name}`,
      sha256: VOICE_SHA256[`${l.id}/${dir}${as}`.replace(/\/[^/]*$/, '')]?.[as.split('/').pop()] });
    const kyutai = (dir, name, hd) => {
      for (const f of ['model.safetensors', 'tokenizer.model']) add('kyutai', `languages/${name}`, dir, f);
      for (const v of VOICES) if (hasVoice(v.id, hd, l.id)) add('kyutai', `languages/${name}`, dir, `embeddings/${v.id}.safetensors`);
    };
    kyutai('hd/', l.hd, true);
    if (l.standardDir) { kyutai('standard/', l.standard, false); continue; }
    add('gguf', `PocketTTS-GGUF/${l.standard}`, '', `pocket-tts-${l.standard}-q8_0.gguf`, 'standard.gguf');
    for (const v of VOICES) if (hasVoice(v.id, false, l.id)) add('gguf', `PocketTTS-GGUF/${l.standard}`, '', `embeddings/${v.id}.safetensors`);
  }
  return out;
}
