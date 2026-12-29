// words.mjs — Rioplatense Spanish (es, voseo) → peninsular Spanish (es-ES, tú), word by word (#405). Lowercase keys; the
// converter (tools/es-es/convert.mjs) keeps the word's case. tools/voseo-check.mjs reads the same lists.
//
// VOSEO: verb forms of vos (imperatives, present tense, with their clitics) → the tú form, with its stem change and
// written accent ("volvé" → "vuelve", "apagala" → "apágala"). RIOPLATENSE: words Spain says differently.
// STANDARD: words that end like a vos form but are the same in Spain (está, más, futures, nationalities…).
export const VOSEO = {
  'elegí': 'elige', 'podés': 'puedes', 'escribí': 'escribe', 'probá': 'prueba', 'volvé': 'vuelve', 'usá': 'usa',
  'revisá': 'revisa', 'agregá': 'añade', 'arrastrá': 'arrastra', 'hacé': 'haz', 'escribís': 'escribes', 'ejecutá': 'ejecuta',
  'soltá': 'suelta', 'usás': 'usas', 'abrí': 'abre', 'instalá': 'instala', 'iniciá': 'inicia', 'guardá': 'guarda',
  'hacés': 'haces', 'creá': 'crea', 'elegís': 'eliges', 'abrís': 'abres', 'poné': 'pon', 'copiá': 'copia',
  'reiniciá': 'reinicia', 'querés': 'quieres', 'tenés': 'tienes', 'apagá': 'apaga', 'buscá': 'busca', 'activá': 'activa',
  'tocá': 'toca', 'conectá': 'conecta', 'pegá': 'pega', 'esperá': 'espera', 'desactivá': 'desactiva', 'ingresá': 'introduce',
  'presioná': 'pulsa', 'iniciás': 'inicias', 'confiá': 'confía', 'volvés': 'vuelves', 'pedís': 'pides', 'leé': 'lee',
  'activás': 'activas', 'desactivás': 'desactivas', 'apretá': 'pulsa', 'enchufá': 'enchufa', 'desenchufá': 'desenchufa', 'quedás': 'quedas', 'conectalo': 'conéctalo', 'unilos': 'únelos', 'dejalos': 'déjalos', 'ponésela': 'pónsela', 'editá': 'edita', 'prendas': 'enciendas', 'cerrá': 'cierra', 'dejá': 'deja', 'cambiá': 'cambia',
  'borrá': 'borra', 'seleccioná': 'selecciona', 'tocás': 'tocas', 'mantené': 'mantén', 'perdés': 'pierdes', 'copiás': 'copias',
  'sabés': 'sabes', 'conectás': 'conectas', 'pedí': 'pide', 'quitá': 'quita', 'seguí': 'sigue', 'mirá': 'mira',
  'suspendé': 'suspende', 'empezá': 'empieza', 'confiás': 'confías', 'enviás': 'envías', 'decí': 'di', 'actualizá': 'actualiza',
  'traé': 'trae', 'detené': 'detén', 'desbloqueá': 'desbloquea', 'liberá': 'libera', 'quitás': 'quitas', 'completá': 'completa',
  'borrás': 'borras', 'respondé': 'responde', 'compartí': 'comparte', 'permití': 'permite', 'cerrás': 'cierras', 'entrá': 'entra',
  'apagás': 'apagas', 'dibujá': 'dibuja', 'decidís': 'decides', 'hablá': 'habla', 'bloqueá': 'bloquea', 'compartís': 'compartes',
  'entrás': 'entras', 'compará': 'compara', 'esperás': 'esperas', 'seguís': 'sigues', 'presionás': 'pulsas', 'desmarcá': 'desmarca',
  'cancelá': 'cancela', 'guardás': 'guardas', 'achicá': 'reduce', 'importá': 'importa', 'conservá': 'conserva', 'movés': 'mueves',
  'confirmá': 'confirma', 'creás': 'creas', 'insertá': 'inserta', 'llevá': 'lleva', 'ejecutás': 'ejecutas', 'tené': 'ten',
  'respondés': 'respondes', 'descargá': 'descarga', 'permitís': 'permites', 'corregí': 'corrige', 'navegás': 'navegas',
  'necesitás': 'necesitas', 'terminá': 'termina', 'conocés': 'conoces', 'prendés': 'enciendes', 'describí': 'describe',
  'pasás': 'pasas', 'administrás': 'administras', 'terminás': 'terminas', 'marcá': 'marca', 'vinculá': 'vincula',
  'dejás': 'dejas', 'cambiás': 'cambias', 'encendé': 'enciende', 'reinstalá': 'reinstala', 'mové': 'mueve', 'sacá': 'saca',
  'ponés': 'pones', 'repetí': 'repite', 'encontrá': 'encuentra', 'resolvé': 'resuelve', 'reanudá': 'reanuda',
  'comprobá': 'comprueba', 'aplicá': 'aplica', 'consultá': 'consulta', 'obtené': 'obtén', 'afiná': 'afina', 'acabás': 'acabas',
  'enviá': 'envía', 'nombrás': 'nombras', 'pulsá': 'pulsa', 'personalizá': 'personaliza', 'vivís': 'vives', 'mezclá': 'mezcla',
  'evitá': 'evita', 'presionés': 'pulses', 'acotá': 'acota', 'corré': 'ejecuta', 'tomá': 'toma', 'avanzás': 'avanzas',
  'redirigí': 'redirige', 'soltás': 'sueltas', 'eliminá': 'elimina', 'forzá': 'fuerza', 'salí': 'sal', 'andá': 've',
  'desbloqueás': 'desbloqueas', 'configurá': 'configura', 'pasá': 'pasa', 'preguntá': 'pregunta', 'archivá': 'archiva',
  'firmá': 'firma', 'insertás': 'insertas', 'exportá': 'exporta', 'mostrá': 'muestra', 'recordás': 'recuerdas',
  'olvidás': 'olvidas', 'agregás': 'añades', 'cargá': 'carga', 'desconectás': 'desconectas', 'ajustá': 'ajusta',
  'alejás': 'alejas', 'escuchás': 'escuchas', 'apretás': 'pulsas', 'grabá': 'graba', 'decís': 'dices', 'leés': 'lees',
  'pegás': 'pegas', 'solés': 'sueles', 'fijá': 'fija', 'encontrás': 'encuentras', 'agrandá': 'amplía', 'medí': 'mide',
  'adjuntás': 'adjuntas', 'sincronizás': 'sincronizas', 'reintentá': 'reintenta', 'separá': 'separa', 'juntá': 'junta',
  'editás': 'editas', 'descargás': 'descargas', 'sos': 'eres', 'instalás': 'instalas', 'navegá': 'navega', 'anclás': 'anclas',
  'deslizá': 'desliza', 'preferís': 'prefieres', 'contá': 'cuenta', 'manejás': 'controlas', 'grabás': 'grabas',
  'prendelo': 'enciéndelo', 'exportalos': 'expórtalos', 'arrastrala': 'arrástrala', 'abrilos': 'ábrelos',
  'ponele': 'ponle', 'apagala': 'apágala', 'activala': 'actívala', 'instalalo': 'instálalo', 'desbloqueala': 'desbloquéala',
  'pegalo': 'pégalo', 'dejalo': 'déjalo', 'guardalo': 'guárdalo', 'guardala': 'guárdala', 'apagalo': 'apágalo',
  'asegurate': 'asegúrate', 'iniciala': 'iníciala', 'desbloquealo': 'desbloquéalo', 'desmontalo': 'desmóntalo',
  'activalo': 'actívalo', 'permitilo': 'permítelo', 'copialo': 'cópialo', 'elegilo': 'elígelo', 'ajustalo': 'ajústalo', 'probalo': 'pruébalo',
  'importala': 'impórtala', 'conectate': 'conéctate', 'usalo': 'úsalo', 'fijate': 'fíjate', 'buscalas': 'búscalas',
  'escribilo': 'escríbelo', 'cambialo': 'cámbialo', 'hacela': 'hazla', 'desmontala': 'desmóntala', 'cambiale': 'cámbiale',
  'leelo': 'léelo', 'pasala': 'pásala', 'movela': 'muévela', 'abrilo': 'ábrelo', 'abrila': 'ábrela', 'decile': 'dile',
  'encendelo': 'enciéndelo', 'encontrala': 'encuéntrala', 'reanudala': 'reanúdala', 'soltalo': 'suéltalo', 'quitalo': 'quítalo',
  'exportala': 'expórtala', 'pegala': 'pégala', 'pedile': 'pídele', 'envialo': 'envíalo', 'quitalos': 'quítalos',
  'arrastralo': 'arrástralo', 'hacelo': 'hazlo', 'repetila': 'repítela', 'comparala': 'compárala', 'miralas': 'míralas',
  'mandalo': 'mándalo', 'usala': 'úsala', 'instalalas': 'instálalas', 'quitala': 'quítala', 'revisalas': 'revísalas',
  'comparalas': 'compáralas', 'conservalo': 'consérvalo', 'contanos': 'cuéntanos', 'comprobalo': 'compruébalo',
  'comprobala': 'compruébala', 'conectala': 'conéctala', 'tenelo': 'tenlo', 'dejala': 'déjala', 'escribila': 'escríbela',
  'importalos': 'impórtalos', 'editala': 'edítala', 'reemplazalo': 'reemplázalo', 'formatealo': 'formatéalo',
  'sacalas': 'sácalas', 'desbloquealas': 'desbloquéalas', 'reinicialo': 'reinícialo', 'sacalos': 'sácalos', 'miralo': 'míralo',
  'comentalas': 'coméntalas', 'actualizala': 'actualízala', 'desinstalala': 'desinstálala', 'agregala': 'añádela',
  'formateala': 'formatéala', 'borrala': 'bórrala', 'compartila': 'compártela', 'expulsalo': 'expúlsalo', 'detenelo': 'detenlo',
  'nombrala': 'nómbrala', 'recuperala': 'recupérala', 'restauralos': 'restáuralos', 'elegila': 'elígela', 'agregalo': 'añádelo',
  'traela': 'tráela', 'enviala': 'envíala', 'respondele': 'respóndele', 'mantenela': 'mantenla', 'expulsala': 'expúlsala',
  'encendela': 'enciéndela', 'descargalo': 'descárgalo', 'configurala': 'configúrala', 'ingresala': 'introdúcela',
  'avisanos': 'avísanos', 'desactivala': 'desactívala', 'liberala': 'libérala', 'achicala': 'redúcela', 'agrandala': 'amplíala',
  'tocala': 'tócala', 'tenela': 'tenla', 'llenás': 'llenas', 'confirmás': 'confirmas', 'destruí': 'destruye',
  'descartala': 'descártala', 'configuralas': 'configúralas', 'cerrala': 'ciérrala', 'instalalos': 'instálalos',
  'descargala': 'descárgala', 'pegalos': 'pégalos', 'actualizalas': 'actualízalas', 'restablecelo': 'restablécelo',
  'agregalos': 'añádelos', 'creala': 'créala', 'mandales': 'mándales', 'acortalo': 'acórtalo', 'preguntale': 'pregúntale',
  'programalo': 'prográmalo', 'revisala': 'revísala', 'escribile': 'escríbele', 'mandale': 'mándale', 'cambiales': 'cámbiales',
  'ponelo': 'ponlo', 'corregilos': 'corrígelos', 'quitalas': 'quítalas', 'imprimila': 'imprímela', 'escanealo': 'escanéalo',
  'borralo': 'bórralo', 'borralos': 'bórralos', 'movelas': 'muévelas', 'importalas': 'impórtalas', 'revisalo': 'revísalo', 'descargalas': 'descárgalas',
  'quedate': 'quédate', 'alejate': 'aléjate', 'leela': 'léela', 'haceme': 'hazme', 'contale': 'cuéntale', 'guardalos': 'guárdalos',
  'giralo': 'gíralo', 'instalala': 'instálala', 'enchufala': 'enchúfala', 'anotala': 'anótala', 'conseguilo': 'consíguelo',
  'corregilo': 'corrígelo', 'ponelas': 'ponlas', 'conseguilas': 'consíguelas', 'pedíselo': 'pídeselo', 'pedísela': 'pídesela',
  'mandásela': 'mándasela', 'desuscribite': 'date de baja',
};

export const RIOPLATENSE = {
  'acá': 'aquí', 'computadora': 'ordenador', 'computadoras': 'ordenadores', 'video': 'vídeo', 'videos': 'vídeos',
  'mouse': 'ratón', 'mouses': 'ratones', 'celular': 'móvil', 'parlante': 'altavoz', 'parlantes': 'altavoces',
  'agregar': 'añadir', 'agrega': 'añade', 'agregado': 'añadido', 'agregada': 'añadida', 'agregados': 'añadidos',
  'agregadas': 'añadidas', 'agregando': 'añadiendo', 'agregó': 'añadió', 'agregaste': 'añadiste', 'agregues': 'añadas',
  'agregue': 'añada', 'agregan': 'añaden', 'agregarlo': 'añadirlo', 'agregarla': 'añadirla', 'agregarlos': 'añadirlos',
  'agregarse': 'añadirse', 'agregará': 'añadirá', 'agregaron': 'añadieron',
  'presionar': 'pulsar', 'presiona': 'pulsa', 'presionadas': 'pulsadas', 'presionada': 'pulsada', 'presionado': 'pulsado',
  'presionados': 'pulsados', 'presiones': 'pulses', 'presione': 'pulse',
  'apretar': 'pulsar', 'apretado': 'pulsado', 'apretada': 'pulsada', 'apretaste': 'pulsaste', 'apretando': 'pulsando', 'prender': 'encender', 'prendido': 'encendido', 'prendida': 'encendida', 'prende': 'enciende',
  'achicar': 'reducir', 'achicarse': 'reducirse', 'achica': 'reduce', 'achicó': 'redujo', 'achicando': 'reduciendo',
  'agrandar': 'ampliar', 'agranda': 'amplía', 'agrandada': 'ampliada', 'agrandando': 'ampliando',
  'ingresar': 'introducir', 'ingresa': 'introduce',
  'chico': 'pequeño', 'chica': 'pequeña', 'chicos': 'pequeños', 'chicas': 'pequeñas',
  'maneja': 'gestiona', 'manejar': 'gestionar', 'manejo': 'gestión', 'manejan': 'gestionan',
  'notebook': 'portátil',
  'anda': 'funciona', 'andan': 'funcionan', 'liviano': 'ligero', 'liviana': 'ligera', 'livianos': 'ligeros', 'livianas': 'ligeras',
  'reporte': 'informe', 'reportes': 'informes',
};

export const WORDS = { ...VOSEO, ...RIOPLATENSE };

export const STANDARD = new Set(('está más así después qué ahí esté demás aquí atrás través sí caché cachés inglés relé detrás allí dé país ' +
  'además podrá borrará allá quizás será reiniciará apagará inscribirá tendrá necesitará bengalí tailandés mí estará verá ' +
  'encontrará ejecutará hará guardará usará café pensé grabé escribirá volverá japonés portugués francés neerlandés estás estés ' +
  'revisé descargué pagué guardé encontré á é í leí imprimí quizá también allí aún según jamás sofá menú ' +
  'adiós algún ningún común interés través anís bebé maní ají holandés danés finlandés irlandés escocés galés islandés ' +
  'revés israelí iraquí iraní marroquí saudí paquistaní cortés mamá papá champú').split(/\s+/).filter(Boolean));
