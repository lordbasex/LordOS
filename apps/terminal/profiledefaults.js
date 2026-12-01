// profiledefaults.js — a profile's fields and their defaults (pure: profiles.js gives it out again; profilexport.js
// checks an imported profile against it).
export const DEFAULT_PROFILE = {
  id: 'default',
  name: '',                  // '' = "Predeterminado" en el idioma de la interfaz
  colors: 'lordos',          // id de PRESETS o 'custom'
  custom: null,              // esquema propio cuando colors === 'custom'
  fontSize: 13,
  lineSpacing: 1.0,
  padding: 8,
  cursorStyle: 'block',      // 'block' | 'underline' | 'beam'
  cursorBlink: false,
  cursorGuide: false,
  boldBright: true,
  useBoldFont: true,
  useItalic: true,
  blinkText: false,
  minimumContrast: 0,
  transparency: 0,
  blur: true,
  dimInactive: true,
  statusBar: true,
  scrollback: 10000,
  mouseReporting: true,
  copyOnSelect: true,
  alternateScroll: true,
  altSendsEscape: true,
  wordChars: '/-+\\~_.',
  workingDir: 'reuse',       // 'home' | 'reuse' | 'custom'
  customDir: '',
  badge: '',
  confirmClose: true,
  programExit: 'close',      // a program opened from the launcher (htop, mc…) exits: 'close' | 'closeIfOk' (only if it succeeded) | 'keep'
  bell: 'visual',            // 'visual' | 'none'
  triggers: [],              // [{ regex, action: 'notify' | 'bell' | 'send' | 'attention' | 'capture', param }]
  tabColor: '',
  rules: '',                 // cambio automático de perfil: una regla por línea (ver autoProfile en state.js)
  font: '',                  // familia ('' = JetBrains Mono incluida)
  nonAsciiFont: '',          // font for non-ASCII characters
  ligatures: false,
  bidi: true,          // árabe y hebreo en orden visual y con letras unidas
  keyMap: [],                // [{ combo, action: 'text'|'escape'|'hex'|'ignore'|<acción>, param }]
  initialText: '',           // se escribe en el shell al abrir la sesión
  startMode: 'command',      // how Preferences shows initialText: 'command' (the text) | 'form' (an ssh connection's fields, sshform.js)
  columns: 0, rows: 0,       // tamaño de ventanas nuevas (0 = el de la app)
  itermGuid: '',
  tags: [],                  // iTerm2's profile tags: the profile menus group by them
  forwards: [],              // [{ host, port, local ('' = automatic), enabled }]: opened when this profile's ssh connects (forwards.js)
};
