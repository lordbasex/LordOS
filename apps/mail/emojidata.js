// emojidata.js — the emoji of the compose ribbon's picker: our own short list of the common ones (Unicode characters;
// nothing downloaded), each with its name in English, Spanish and Portuguese for the search. A line is
// "emoji|english|español|português"; a category is a t() key under mail.ribbon.insert.emoji.cat and its lines.
// No skin tones and no sequences that need a joiner, so every entry draws as one glyph in the emoji font.
// A character below U+1F000 is text by default: the variation selector U+FE0F asks for its emoji drawing (the text
// engine picks the color font on it). © ® ™ stay text.
const TEXT = '©®™';
const vs = (e) => (e.length === 1 && !TEXT.includes(e) ? `${e}\ufe0f` : e);
const S = (s) => s.trim().split('\n').map((l) => { const [e, en, es, pt] = l.trim().split('|'); return { e: vs(e), en, es: es || en, pt: pt || es || en }; });

export const EMOJI = [
  { id: 'smileys', list: S(`
😀|grinning face|cara sonriente|rosto sorridente
😃|grinning face with big eyes|cara sonriente ojos grandes|rosto sorridente olhos grandes
😄|smiling face happy|cara feliz sonrisa|rosto feliz sorriso
😁|beaming face grin|sonrisa amplia|sorriso largo
😆|laughing squinting|riendo carcajada|rindo gargalhada
😅|sweat smile relief|sonrisa sudor alivio|sorriso suor alívio
🤣|rolling on the floor laughing|muerto de risa|morrendo de rir
😂|tears of joy laugh|lágrimas de risa|lágrimas de riso
🙂|slightly smiling|sonrisa leve|sorriso leve
🙃|upside down|cara al revés|rosto de cabeça para baixo
😉|wink|guiño|piscadela
😊|smiling blush|sonrisa sonrojada|sorriso corado
😇|angel halo|ángel aureola|anjo auréola
🥰|smiling hearts love|enamorado corazones|apaixonado corações
😍|heart eyes love|ojos de corazón|olhos de coração
🤩|star struck|deslumbrado estrellas|deslumbrado estrelas
😘|blowing a kiss|beso|beijo
😋|yum delicious|rico delicioso|delicioso gostoso
😛|tongue out|lengua afuera|língua de fora
😜|winking tongue|guiño con lengua|piscadela com língua
🤪|zany crazy|loco alocado|maluco doido
🤗|hug hugging|abrazo|abraço
🤭|hand over mouth oops|mano en la boca ups|mão na boca ops
🤫|shush quiet|silencio shh|silêncio shh
🤔|thinking|pensando|pensando
🤐|zipper mouth|boca cerrada|boca fechada
🤨|raised eyebrow doubt|ceja levantada duda|sobrancelha levantada dúvida
😐|neutral|neutral serio|neutro sério
😑|expressionless|sin expresión|sem expressão
😶|no mouth|sin boca|sem boca
😏|smirk|sonrisa pícara|sorriso maroto
😒|unamused|desganado molesto|aborrecido
🙄|rolling eyes|ojos en blanco|revirando os olhos
😬|grimace|mueca|careta
😌|relieved|aliviado|aliviado
😔|pensive sad|pensativo triste|pensativo triste
😪|sleepy|con sueño|com sono
😴|sleeping|durmiendo|dormindo
😷|mask sick|barbijo mascarilla enfermo|máscara doente
🤒|thermometer fever|fiebre termómetro|febre termômetro
🤕|bandage hurt|vendado herido|enfaixado machucado
🤢|nauseated|náuseas|enjoado
🤧|sneezing|estornudo|espirro
🥵|hot|calor acalorado|calor
🥶|cold freezing|frío congelado|frio congelado
😵|dizzy|mareado|tonto
🤯|mind blown exploding head|cabeza explotando|cabeça explodindo
🤠|cowboy|vaquero|caubói
🥳|party celebrate|fiesta festejo|festa comemoração
😎|sunglasses cool|anteojos de sol canchero|óculos de sol legal
🤓|nerd glasses|nerd anteojos|nerd óculos
😕|confused|confundido|confuso
😟|worried|preocupado|preocupado
🙁|slightly frowning|algo triste|um pouco triste
😮|open mouth surprise|sorpresa boca abierta|surpresa boca aberta
😲|astonished|asombrado|espantado
😳|flushed embarrassed|avergonzado|envergonhado
🥺|pleading puppy eyes|ojos de súplica|olhos suplicantes
😦|frowning open mouth|desconcertado|desconcertado
😨|fearful|con miedo|com medo
😰|anxious sweat|ansioso sudor|ansioso suor
😥|sad relieved|triste aliviado|triste aliviado
😢|crying tear|llorando lágrima|chorando lágrima
😭|sobbing loudly crying|llanto fuerte|choro forte
😱|screaming fear|grito de miedo|grito de medo
😖|confounded|frustrado|frustrado
😣|persevering|aguantando|aguentando
😞|disappointed|decepcionado|decepcionado
😓|downcast sweat|agobiado|abatido
😩|weary|agotado|exausto
😫|tired|cansado|cansado
🥱|yawning|bostezo|bocejo
😤|huffing triumph|resoplando|bufando
😡|pouting angry red|enojado furioso|bravo furioso
😠|angry|enojado|bravo
🤬|cursing swearing|insultando|xingando
😈|smiling devil|diablito sonriente|diabinho sorridente
💀|skull|calavera|caveira
💩|poo|caca|cocô
🤡|clown|payaso|palhaço
👻|ghost|fantasma|fantasma
👽|alien|extraterrestre|alienígena
🤖|robot|robot|robô
😺|smiling cat|gato sonriente|gato sorridente
🙈|see no evil monkey|mono no ve|macaco não vê
🙉|hear no evil monkey|mono no oye|macaco não ouve
🙊|speak no evil monkey|mono no habla|macaco não fala`) },
  { id: 'people', list: S(`
👋|waving hand hello bye|saludo hola chau|aceno olá tchau
🤚|raised back of hand|dorso de la mano|dorso da mão
✋|raised hand stop|mano alzada alto|mão levantada pare
🖖|vulcan salute|saludo vulcano|saudação vulcana
👌|ok hand|ok perfecto|ok perfeito
🤏|pinching small|poquito pellizco|pouquinho
✌|victory peace|victoria paz|vitória paz
🤞|crossed fingers luck|dedos cruzados suerte|dedos cruzados sorte
🤟|love you gesture|te quiero gesto|te amo gesto
🤘|rock horns|rock cuernos|rock chifres
🤙|call me shaka|llamame|me liga
👈|point left|señalar izquierda|apontar esquerda
👉|point right|señalar derecha|apontar direita
👆|point up|señalar arriba|apontar para cima
👇|point down|señalar abajo|apontar para baixo
☝|index up one|índice arriba uno|indicador para cima um
👍|thumbs up like yes|pulgar arriba me gusta sí|joinha curtir sim
👎|thumbs down dislike no|pulgar abajo no me gusta|polegar para baixo não
✊|raised fist|puño en alto|punho erguido
👊|fist bump punch|puño choque|soquinho
👏|clapping applause|aplauso|aplauso palmas
🙌|raising hands hooray|manos arriba hurra|mãos para cima viva
👐|open hands|manos abiertas|mãos abertas
🤲|palms up together|palmas juntas hacia arriba|palmas para cima
🤝|handshake deal|apretón de manos trato|aperto de mão acordo
🙏|folded hands please thanks pray|por favor gracias rezar|por favor obrigado rezar
✍|writing hand|mano escribiendo|mão escrevendo
💪|flexed biceps strong|fuerza músculo|força músculo
👀|eyes look|ojos mirar|olhos olhar
👁|eye|ojo|olho
🧠|brain|cerebro|cérebro
👂|ear|oreja|orelha
👃|nose|nariz|nariz
👄|mouth lips|boca labios|boca lábios
👶|baby|bebé|bebê
🧒|child|niño|criança
👦|boy|nene chico|menino
👧|girl|nena chica|menina
🧑|person adult|persona|pessoa
👨|man|hombre|homem
👩|woman|mujer|mulher
🧓|older person|persona mayor|pessoa idosa
👴|old man grandfather|abuelo|vovô
👵|old woman grandmother|abuela|vovó
🙅|no gesture|gesto de no|gesto de não
🙆|ok gesture|gesto de ok|gesto de ok
🙋|raising hand question|levantar la mano pregunta|levantar a mão pergunta
🤦|facepalm|facepalm qué desastre|facepalm
🤷|shrug|encogerse de hombros ni idea|dar de ombros sei lá
👮|police officer|policía|policial
👷|construction worker|obrero|operário
🕵|detective|detective|detetive
🎅|santa claus|papá noel|papai noel
🧙|mage wizard|mago|mago
🧟|zombie|zombi|zumbi
💃|woman dancing|bailarina bailando|dançarina dançando
🕺|man dancing|bailarín bailando|dançarino dançando
🏃|running|corriendo|correndo
🚶|walking|caminando|caminhando
👫|couple holding hands|pareja de la mano|casal de mãos dadas
👪|family|familia|família
👣|footprints|huellas|pegadas`) },
  { id: 'nature', list: S(`
🐶|dog|perro|cachorro
🐱|cat|gato|gato
🐭|mouse|ratón|rato
🐹|hamster|hámster|hamster
🐰|rabbit|conejo|coelho
🦊|fox|zorro|raposa
🐻|bear|oso|urso
🐼|panda|panda|panda
🐨|koala|koala|coala
🐯|tiger|tigre|tigre
🦁|lion|león|leão
🐮|cow|vaca|vaca
🐷|pig|cerdo chancho|porco
🐸|frog|rana|sapo
🐵|monkey|mono|macaco
🐔|chicken|gallina|galinha
🐧|penguin|pingüino|pinguim
🐦|bird|pájaro|pássaro
🦆|duck|pato|pato
🦅|eagle|águila|águia
🦉|owl|búho lechuza|coruja
🐴|horse|caballo|cavalo
🦄|unicorn|unicornio|unicórnio
🐝|bee|abeja|abelha
🦋|butterfly|mariposa|borboleta
🐌|snail|caracol|caracol
🐞|ladybug|vaquita de san antonio mariquita|joaninha
🐢|turtle|tortuga|tartaruga
🐍|snake|serpiente víbora|cobra
🐙|octopus|pulpo|polvo
🐠|tropical fish|pez|peixe
🐬|dolphin|delfín|golfinho
🐳|whale|ballena|baleia
🦈|shark|tiburón|tubarão
🐘|elephant|elefante|elefante
🦒|giraffe|jirafa|girafa
🌵|cactus|cactus|cacto
🎄|christmas tree|árbol de navidad|árvore de natal
🌲|evergreen tree pine|pino|pinheiro
🌳|tree|árbol|árvore
🌴|palm tree|palmera|palmeira
🌱|seedling sprout|brote|broto
🍀|four leaf clover luck|trébol suerte|trevo sorte
🍂|fallen leaves autumn|hojas otoño|folhas outono
🌷|tulip|tulipán|tulipa
🌹|rose|rosa|rosa
🌻|sunflower|girasol|girassol
🌸|cherry blossom|flor de cerezo|flor de cerejeira
💐|bouquet flowers|ramo de flores|buquê de flores
🌍|earth globe world|tierra mundo|terra mundo
🌙|crescent moon|luna|lua
⭐|star|estrella|estrela
🌟|glowing star|estrella brillante|estrela brilhante
✨|sparkles|destellos brillos|brilhos
⚡|lightning high voltage|rayo|raio
🔥|fire flame|fuego|fogo
🌈|rainbow|arcoíris|arco-íris
☀|sun sunny|sol|sol
⛅|sun behind cloud|parcialmente nublado|parcialmente nublado
☁|cloud|nube|nuvem
🌧|rain cloud|lluvia|chuva
⛈|thunderstorm|tormenta|tempestade
❄|snowflake snow|copo de nieve|floco de neve
☃|snowman|muñeco de nieve|boneco de neve
💧|droplet water|gota agua|gota água
🌊|wave sea|ola mar|onda mar`) },
  { id: 'food', list: S(`
🍎|red apple|manzana|maçã
🍐|pear|pera|pera
🍊|orange tangerine|naranja mandarina|laranja tangerina
🍋|lemon|limón|limão
🍌|banana|banana|banana
🍉|watermelon|sandía|melancia
🍇|grapes|uvas|uvas
🍓|strawberry|frutilla fresa|morango
🍒|cherries|cerezas|cerejas
🍑|peach|durazno|pêssego
🍍|pineapple|ananá piña|abacaxi
🥑|avocado|palta aguacate|abacate
🍅|tomato|tomate|tomate
🥕|carrot|zanahoria|cenoura
🌽|corn|choclo maíz|milho
🥔|potato|papa|batata
🍞|bread|pan|pão
🥐|croissant|medialuna|croissant
🧀|cheese|queso|queijo
🥚|egg|huevo|ovo
🥓|bacon|panceta|bacon
🥩|cut of meat steak|carne bife asado|carne bife
🍗|poultry leg chicken|pata de pollo|coxa de frango
🍔|hamburger|hamburguesa|hambúrguer
🍟|french fries|papas fritas|batata frita
🍕|pizza|pizza|pizza
🌭|hot dog|pancho|cachorro-quente
🥪|sandwich|sándwich|sanduíche
🌮|taco|taco|taco
🥗|salad|ensalada|salada
🍝|spaghetti pasta|fideos pasta|macarrão
🍜|noodles ramen|ramen sopa|lámen sopa
🍣|sushi|sushi|sushi
🍦|ice cream|helado|sorvete
🍩|doughnut|dona rosquilla|rosquinha
🍪|cookie|galletita|biscoito
🎂|birthday cake|torta de cumpleaños|bolo de aniversário
🍰|cake slice|porción de torta|fatia de bolo
🍫|chocolate|chocolate|chocolate
🍬|candy|caramelo|bala doce
🍿|popcorn|pochoclo palomitas|pipoca
☕|coffee hot drink|café|café
🍵|tea|té|chá
🧉|mate|mate|chimarrão mate
🥤|soft drink cup|gaseosa|refrigerante
🍺|beer|cerveza|cerveja
🍻|clinking beers cheers|brindis cervezas|brinde cervejas
🥂|clinking glasses toast|brindis copas|brinde taças
🍷|wine|vino|vinho
🍸|cocktail|cóctel trago|coquetel
🍾|champagne bottle|champán|champanhe
🍴|fork and knife|cubiertos|talheres`) },
  { id: 'activities', list: S(`
⚽|soccer football|fútbol pelota|futebol bola
🏀|basketball|básquet|basquete
🏈|american football|fútbol americano|futebol americano
⚾|baseball|béisbol|beisebol
🎾|tennis|tenis|tênis
🏐|volleyball|vóley|vôlei
🏉|rugby|rugby|rúgbi
🎱|pool billiards|pool billar|sinuca
🏓|ping pong|ping pong|pingue-pongue
🥊|boxing glove|guante de boxeo|luva de boxe
🏆|trophy winner|trofeo copa ganador|troféu vencedor
🥇|first place gold medal|medalla de oro primero|medalha de ouro primeiro
🥈|second place silver medal|medalla de plata|medalha de prata
🥉|third place bronze medal|medalla de bronce|medalha de bronze
🏅|sports medal|medalla|medalha
🎯|bullseye target|blanco diana objetivo|alvo objetivo
🎮|video game|videojuego joystick|videogame
🎲|dice game|dado|dado
🧩|puzzle piece|rompecabezas|quebra-cabeça
🎨|artist palette art|paleta arte|paleta arte
🎬|clapper board movie|claqueta película|claquete filme
🎤|microphone|micrófono|microfone
🎧|headphones|auriculares|fones de ouvido
🎵|musical note|nota musical|nota musical
🎶|musical notes|notas musicales|notas musicais
🎸|guitar|guitarra|guitarra violão
🎹|piano keyboard|piano teclado|piano teclado
🥁|drum|tambor batería|tambor bateria
🎉|party popper celebration|festejo fiesta|comemoração festa
🎊|confetti ball|confeti|confete
🎈|balloon|globo|balão
🎁|gift present|regalo|presente
🎓|graduation cap|graduación birrete|formatura capelo
🎭|theater masks|teatro máscaras|teatro máscaras
🎫|ticket|entrada ticket|ingresso`) },
  { id: 'travel', list: S(`
🚗|car|auto|carro
🚕|taxi|taxi|táxi
🚌|bus|colectivo autobús|ônibus
🚑|ambulance|ambulancia|ambulância
🚒|fire engine|autobomba bomberos|caminhão de bombeiros
🚓|police car|patrullero|viatura
🚚|delivery truck|camión reparto|caminhão entrega
🚜|tractor|tractor|trator
🚲|bicycle|bicicleta|bicicleta
🏍|motorcycle|moto|moto
🚂|train locomotive|tren|trem
🚇|metro subway|subte metro|metrô
✈|airplane flight|avión vuelo|avião voo
🚀|rocket launch|cohete lanzamiento|foguete lançamento
🚁|helicopter|helicóptero|helicóptero
⛵|sailboat|velero|veleiro
🚢|ship|barco|navio
⚓|anchor|ancla|âncora
⛽|fuel pump|nafta combustible|combustível
🚦|traffic light|semáforo|semáforo
🗺|world map|mapa|mapa
🏠|house home|casa|casa
🏢|office building|oficina edificio|escritório prédio
🏥|hospital|hospital|hospital
🏦|bank|banco|banco
🏨|hotel|hotel|hotel
🏫|school|escuela|escola
🏭|factory|fábrica|fábrica
⛪|church|iglesia|igreja
🏖|beach umbrella|playa|praia
🏔|snowy mountain|montaña nevada|montanha nevada
⛺|tent camping|carpa camping|barraca camping
🌋|volcano|volcán|vulcão
🗽|statue of liberty|estatua de la libertad|estátua da liberdade
🌅|sunrise|amanecer|nascer do sol
🌃|night city stars|noche ciudad|noite cidade`) },
  { id: 'objects', list: S(`
⌚|watch|reloj pulsera|relógio de pulso
📱|mobile phone|celular teléfono|celular telefone
💻|laptop computer|notebook computadora|notebook computador
⌨|keyboard|teclado|teclado
🖥|desktop computer monitor|computadora monitor|computador monitor
🖨|printer|impresora|impressora
🖱|computer mouse|mouse ratón|mouse
💾|floppy disk save|disquete guardar|disquete salvar
📷|camera|cámara|câmera
🎥|movie camera video|cámara de video|câmera de vídeo
📞|telephone receiver call|teléfono llamada|telefone ligação
📺|television|televisor|televisão
⏰|alarm clock|despertador|despertador
⏳|hourglass time|reloj de arena tiempo|ampulheta tempo
🔋|battery|batería|bateria
🔌|electric plug|enchufe|tomada
💡|light bulb idea|lamparita idea|lâmpada ideia
🔦|flashlight|linterna|lanterna
💰|money bag|bolsa de dinero plata|saco de dinheiro
💵|dollar banknote money|billete dólar plata|nota dólar dinheiro
💳|credit card|tarjeta de crédito|cartão de crédito
🧾|receipt|recibo factura|recibo nota
✉|envelope mail|sobre correo|envelope correio
📧|e-mail|correo electrónico mail|e-mail
📨|incoming envelope|correo entrante|correio recebido
📩|envelope with arrow send|enviar correo|enviar correio
📦|package box|paquete caja|pacote caixa
📝|memo note|nota apunte|nota anotação
📁|folder|carpeta|pasta
📂|open folder|carpeta abierta|pasta aberta
📅|calendar date|calendario fecha|calendário data
📆|tear off calendar|almanaque|calendário de folha
📈|chart increasing up|gráfico subiendo|gráfico subindo
📉|chart decreasing down|gráfico bajando|gráfico caindo
📊|bar chart|gráfico de barras|gráfico de barras
📋|clipboard|portapapeles|prancheta
📌|pushpin|chinche|tachinha
📍|round pushpin location|ubicación pin|localização pino
📎|paperclip attachment|clip adjunto|clipe anexo
📏|ruler|regla|régua
✂|scissors cut|tijera cortar|tesoura cortar
🔒|locked padlock|candado cerrado|cadeado fechado
🔓|unlocked padlock|candado abierto|cadeado aberto
🔑|key|llave|chave
🔨|hammer|martillo|martelo
🔧|wrench|llave inglesa|chave inglesa
⚙|gear settings|engranaje ajustes|engrenagem ajustes
🧲|magnet|imán|ímã
🔬|microscope|microscopio|microscópio
🔭|telescope|telescopio|telescópio
💊|pill medicine|pastilla remedio|comprimido remédio
💉|syringe vaccine|jeringa vacuna|seringa vacina
🧹|broom|escoba|vassoura
🛒|shopping cart|carrito de compras|carrinho de compras
🎒|backpack|mochila|mochila
👓|glasses|anteojos|óculos
👔|necktie|corbata|gravata
👕|t-shirt|remera camiseta|camiseta
👟|running shoe|zapatilla|tênis calçado
👑|crown|corona|coroa
💍|ring|anillo|anel
💎|gem diamond|diamante gema|diamante gema
📚|books|libros|livros
📖|open book|libro abierto|livro aberto
🔔|bell notification|campana notificación|sino notificação
🔕|bell with slash mute|campana silenciada|sino silenciado
📣|megaphone|megáfono|megafone
🔍|magnifying glass search|lupa buscar|lupa buscar
🗑|wastebasket trash|papelera basura|lixeira lixo`) },
  { id: 'symbols', list: S(`
❤|red heart love|corazón rojo amor|coração vermelho amor
🧡|orange heart|corazón naranja|coração laranja
💛|yellow heart|corazón amarillo|coração amarelo
💚|green heart|corazón verde|coração verde
💙|blue heart|corazón azul|coração azul
💜|purple heart|corazón violeta|coração roxo
🖤|black heart|corazón negro|coração preto
🤍|white heart|corazón blanco|coração branco
💔|broken heart|corazón roto|coração partido
💕|two hearts|dos corazones|dois corações
💖|sparkling heart|corazón brillante|coração brilhante
💯|hundred points perfect|cien perfecto|cem perfeito
💢|anger symbol|enojo símbolo|raiva símbolo
💥|collision boom|explosión bum|explosão bum
💫|dizzy star|estrella mareo|estrela tontura
💤|zzz sleep|zzz sueño|zzz sono
💬|speech balloon comment|globo de diálogo comentario|balão de fala comentário
💭|thought balloon|globo de pensamiento|balão de pensamento
✅|check mark done ok|hecho listo tilde|feito pronto certo
✔|check mark|tilde|marca de verificação
❌|cross mark no wrong|cruz no mal|xis não errado
❎|cross mark button|botón cruz|botão xis
❓|question mark|signo de pregunta|ponto de interrogação
❗|exclamation mark important|signo de exclamación importante|ponto de exclamação importante
‼|double exclamation|doble exclamación|dupla exclamação
⚠|warning|advertencia cuidado|aviso cuidado
🚫|prohibited forbidden|prohibido|proibido
⛔|no entry|no pasar|entrada proibida
🔴|red circle|círculo rojo|círculo vermelho
🟠|orange circle|círculo naranja|círculo laranja
🟡|yellow circle|círculo amarillo|círculo amarelo
🟢|green circle|círculo verde|círculo verde
🔵|blue circle|círculo azul|círculo azul
🟣|purple circle|círculo violeta|círculo roxo
⚫|black circle|círculo negro|círculo preto
⚪|white circle|círculo blanco|círculo branco
🔺|red triangle up|triángulo rojo arriba|triângulo vermelho para cima
🔻|red triangle down|triángulo rojo abajo|triângulo vermelho para baixo
➡|right arrow|flecha derecha|seta direita
⬅|left arrow|flecha izquierda|seta esquerda
⬆|up arrow|flecha arriba|seta para cima
⬇|down arrow|flecha abajo|seta para baixo
↩|return arrow reply|flecha volver responder|seta voltar responder
🔄|refresh arrows sync|actualizar sincronizar|atualizar sincronizar
➕|plus add|más agregar|mais adicionar
➖|minus remove|menos quitar|menos remover
✖|multiply times|por multiplicar|vezes multiplicar
➗|divide|dividir|dividir
♻|recycling|reciclaje|reciclagem
©|copyright|copyright derechos|direitos autorais
®|registered|marca registrada|marca registrada
™|trade mark|marca comercial|marca comercial
ℹ|information|información|informação
🆗|ok button|botón ok|botão ok
🆕|new button|botón nuevo|botão novo
🆘|sos help|sos ayuda|sos ajuda
🔝|top arrow|arriba de todo|topo
🏁|chequered flag finish|bandera a cuadros meta|bandeira quadriculada chegada
🚩|red flag|bandera roja|bandeira vermelha
🏳|white flag|bandera blanca|bandeira branca`) },
];
