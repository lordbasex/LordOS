## En pocas palabras

Contraseñas es el gestor de contraseñas de LordOS, y la misma maquinaria es el **llavero del sistema**: el lugar donde las apps guardan secretos como contraseñas de Wi-Fi, credenciales de VPN y contraseñas de cuentas de correo. Todo se guarda en un archivo de bóveda cifrado, y todo lo que toca tus secretos en claro corre en un único proceso chico y encerrado, `lord-vault`.

[[shot:0]]

Pensalo como el sector de cajas de seguridad de un banco. La ventana de Contraseñas es el mostrador donde hablás; `lord-vault` es la bóveda detrás de la pared. El empleado (`lord-server`) pasa documentos por una ranura, pero nunca tiene la llave. Solo sale lo que pedís ver, de a un ítem por vez.

[[diagram:vault]]

## Qué hace

- **Ítems para todo:** sitios web, tarjetas, Wi-Fi (con un código QR para conectarse desde un teléfono), servidores y claves SSH, licencias con sus archivos, documentos de identidad con fotos, billeteras cripto con una advertencia extra, notas seguras. Dieciséis categorías incluidas, más las tuyas, en árbol, con etiquetas.
- **Códigos 2FA** (TOTP y HOTP) con cuenta regresiva en vivo. Podés agregar uno desde una imagen QR; el secreto nunca sale de `lord-vault` y la ventana solo recibe el código actual.
- **Un generador** de contraseñas y de frases de contraseña a partir de una lista de 7776 palabras.
- **Un informe de seguridad** con contraseñas débiles, repetidas, viejas y filtradas. "Filtradas" se revisa **solo sin conexión**: contra una lista incluida de las 10.000 contraseñas más comunes y, si le das uno, un archivo local de hashes de contraseñas filtradas. Nunca se consulta nada en línea; `lord-vault` no tiene red en absoluto.
- **Importación** desde archivos KDBX (versiones 3.1 y 4), desde exportaciones CSV de navegadores y desde exportaciones CSV y JSON de otros gestores, con lectores propios de LordOS. **Exportación** a una copia cifrada, o a CSV después de una advertencia en rojo.

[[shot:3]]

## Cómo la desbloqueás

La bóveda tiene una única clave aleatoria de 32 bytes. Nunca se deriva de tu contraseña. En cambio, cada forma de desbloqueo envuelve esa misma clave:

- **una contraseña maestra**, estirada con Argon2id, con su costo medido en tu máquina para que tarde unos 0,7 s;
- **una llave de seguridad FIDO2** con la extensión `hmac-secret`, a través del cliente CTAP2 propio de LordOS;
- **un archivo llave**, por ejemplo en un pendrive;
- **una contraseña más un archivo llave**, como dos factores;
- **una clave de recuperación imprimible** de 40 caracteres.

Varios métodos pueden convivir. Por defecto, la bóveda se cierra sola después de 5 minutos sin uso, cuando bloqueás la pantalla y cuando cambiás de usuario.

[[shot:1]]

## Cómo protege tus secretos

**El archivo.** Un único archivo `.lvault`, cifrado con XChaCha20-Poly1305. El encabezado se autentica junto con el cuerpo, así que cambiar cualquier byte, intercambiar una ranura de desbloqueo o truncar el archivo se detecta. La batería de pruebas invierte cada byte de una bóveda y verifica que se detecte cada uno: 1165 de 1165. El guardado es atómico, con un `.bak` de la versión anterior.

**El proceso.** `lord-server` arranca `lord-vault` desde una ruta fija y sin argumentos, y se encierra antes de leer nada: sin red, sin sockets nuevos, sin ejecutar programas, sin archivos salvo la carpeta de la bóveda que recibe ya abierta. Otros procesos de tu usuario no pueden depurarlo ni volcar su memoria, y los secretos viven en memoria bloqueada (`mlock`) que queda fuera de los volcados de memoria y se borra al liberarse.

**La ventana.** La propia ventana de Contraseñas corre como su propio proceso aislado (`lord-server --app passwords`), no en el JavaScript del escritorio. Los valores revelados nunca entran en la memoria del escritorio. Las listas muestran títulos y nombres de usuario, nunca secretos; un valor viaja solo cuando tocás revelar, copiar o editar.

**La pantalla.** La ventana de Contraseñas está protegida: sale como un recuadro gris con un candado (en negro hasta la 0.8.9.5) en las capturas, las grabaciones de pantalla, el escritorio remoto y, desde la 0.8.8.8, al compartir pantalla o una ventana con apps de Linux.

**El portapapeles.** Un secreto copiado queda fuera del historial del portapapeles, se marca como sensible para las apps de Linux que respetan esa convención, y se borra a los 30 segundos (configurable) si todavía sigue ahí.

[[shot:2]]

## Tu bóveda en un archivo tuyo (desde la 0.8.10.5)

Contraseñas puede guardar la bóveda en un archivo `.kdbx` estándar, en la carpeta que elijas, en lugar de la carpeta de LordOS.

- **Otros gestores de contraseñas lo abren** con tu contraseña. Una llave de seguridad, un archivo llave y la clave de recuperación lo siguen abriendo en LordOS.
- **Los cambios de otro programa o de otra computadora se unen,** enseguida si Contraseñas está abierta y al desbloquearla si estaba bloqueada. Si los dos lados cambiaron el mismo elemento, elegís vos, y la otra versión queda en su historial. No decide ningún reloj, así que una computadora con la fecha mal no deshace nada.
- **Una segunda copia que dejó un servicio de sincronización** se puede unir cuando la elegís. Esa copia no se cambia ni se borra.
- **La bóveda de hoy sigue igual hasta que la conviertas.** El archivo nuevo se compara elemento por elemento antes de usarse, y podés volver atrás.
- **Si el disco no está conectado**, te lo dice, y tus cambios esperan acá, cifrados.
- **Ninguna otra app de LordOS puede tocar el archivo,** y las apps Flatpak no pueden abrir la carpeta donde está, así que una que la sincroniza no lo incluye. Lo mejor es una carpeta solo para la bóveda. Los demás programas de Linux que corrés pueden leerlo o borrarlo, como a cualquier archivo tuyo; sin tu contraseña no lo pueden abrir.

Los archivos nuevos son KDBX 4.1 con AES-256 y Argon2id. En nuestras pruebas los abrieron, modificaron y guardaron otros cuatro programas y bibliotecas. Todavía no se probó ninguna app de teléfono ni una llave de seguridad real.

**Un archivo que ya tenés sigue como está** (0.8.10.6, en desarrollo). Conserva su versión, su cifrado y lo que otros programas guardaron en él; cambiar una cosa de un elemento no toca lo demás, tampoco los códigos de dos factores. En la 0.8.10.5 cualquier cambio en un elemento podía dejar su código en una forma que algunos programas no muestran; la 0.8.10.6 lo devuelve a su lugar sola. [Qué funciona con cada programa y qué no](https://github.com/lordbasex/LordOS/blob/main/docs/PASSWORDS-COMPAT.md).

Las claves privadas de Correo quedan en una bóveda chica propia de LordOS, así que no están en el `.kdbx`: si te llevás solo ese archivo a otra computadora, exportá esas claves aparte.

## Varias bóvedas (en desarrollo)

Una tuya, una del trabajo, una de la familia: cada una es un archivo aparte, con su propia contraseña y sus propias llaves.

- **Cada una se abre y se bloquea por su lado,** y puede haber hasta ocho abiertas a la vez. *Bloquear todas* las bloquea juntas.
- **Agregá una que ya tengas.** Un `.kdbx` hecho con otro programa se abre donde está, y agregarlo no le cambia ni un byte.
- **Si tenés una sola bóveda, no cambia nada:** las demás aparecen solo cuando agregás una.
- **El nombre, el color y el ícono** se eligen en *Ajustes de las bóvedas…*, en el menú de arriba de la búsqueda. Con la bóveda abierta van en su archivo: los otros programas muestran el nombre y tus otras computadoras lo siguen. Solo agregar una bóveda o mirarla no escribe nada.
- **Separadas también por dentro.** Cada bóveda abierta es un proceso aparte que no llega a la carpeta de otra ni al llavero de la sesión.
- **Quitar una de la lista nunca borra su archivo.**
- **Hacé doble clic en un `.kdbx`** y se abre Contraseñas: con esa bóveda si ya está en la lista, o preguntándote si querés agregarla y con qué nombre. Agregarla no cambia nada del archivo. En Ajustes → Apps por defecto podés darle estos archivos a otro programa.
- **Mové una entrada a otra bóveda,** o copiala, con sus adjuntos, su historial, sus códigos de un solo uso y sus llaves de acceso. Sale de la primera solo después de que la otra la guardó y la volvió a leer: un corte en el medio puede dejarla en las dos, nunca en ninguna.
- **Tené una también en una cuenta,** para abrir la misma bóveda en otra computadora o en el teléfono. La cuenta la elegís vos, para cada bóveda por separado. El servicio recibe el archivo cifrado y no ve lo que tiene. Siempre usás el archivo de tu computadora, también sin internet, y si cambió de los dos lados los cambios se unen. Un archivo llave no se manda nunca. Se probó con un servicio simulado y con rclone sobre carpetas locales; todavía no se probó ninguna cuenta real.

Todavía no se probó una llave de seguridad real en dos bóvedas.

## Una contraseña y una llave de seguridad juntas (en desarrollo)

Una bóveda en un `.kdbx` puede pedir las dos, cada vez: la contraseña y un toque de una de tus llaves de seguridad. Con una sola no se abre.

- **Lo que cuesta, dicho antes de elegir:** ningún otro programa de contraseñas conoce esta forma de LordOS, así que ellos, y los teléfonos, abren esa bóveda solo con la clave de recuperación. Guardala bien. Nunca es lo primero que se ofrece.
- **Si una bóveda deja de pedir las dos,** o aparece una llave que no agregaste, una computadora que ya la conocía lo dice antes de que escribas nada. Hasta que digas que fuiste vos, podés mirar y no se guarda nada en ella.
- **Las ventanas conocen tu llave:** si está conectada, si tiene PIN o no tiene, con un botón para ponerle uno. No leen ningún número de serie.
- **Una llave que guardás en otro lado sigue sirviendo** después de cambiar la contraseña, la clave de recuperación o tus llaves: no hace falta tocarla. Si perdiste una o te la robaron, *Quitar esta llave* la deja afuera.
- **La clave de recuperación se puede cambiar** cuando quieras, y se dice qué abre todavía la anterior.
- **Lo que nadie puede evitar:** una copia anterior del archivo se sigue abriendo con lo que la abría entonces.

Se probó solo con una llave de software: todavía no se usó una real.

## El llavero del sistema

- **Se abre al ingresar.** `lord-sessiond` verifica tu contraseña de ingreso, se la pasa una sola vez a `lord-vault` para abrir el llavero de la sesión y borra su copia.
- **Las apps de LordOS** guardan sus secretos con el `keyring` del SDK. Cada app ve solo sus propios ítems. Para las apps `.lpk` instaladas, `lord-server` fija el dueño a partir de la identidad verificada de la app, así que una app no puede hacerse pasar por otra. Si una app pide un ítem de otra app, el sistema primero te pregunta a vos.
- **Las apps de Linux** usan el Secret Service estándar de freedesktop por D-Bus, servido por código propio de LordOS. Chromium se probó de punta a punta: guardó un login, se reinició, buscó su clave en el llavero de LordOS y completó el login. Desde 0.8.5 una sesión que arranca con el equipo espera a su bus de sesión, así que con el ingreso automático el llavero de LordOS tiene el Secret Service desde el principio, y si una app trae gnome-keyring, solo corre su parte PKCS#11; en la VM de prueba Chrome pidió entonces la clave por el aviso del llavero de LordOS.

[[shot:4]]

## En la Terminal (0.8.8.6)

- **Completar la contraseña que pide un programa.** Cuando ssh, sudo, git o gpg piden una contraseña, una barra debajo del mensaje ofrece tus accesos de Contraseñas (primero los de ese host) o **Escribirla**. La contraseña que elegís va de `lord-vault` a la terminal en el código C de `lord-server`, por un canal privado: nunca pasa por JavaScript, la pantalla ni el registro de la sesión, y se escribe solo mientras el programa sigue pidiéndola. La barra aparece cuando la terminal está en modo contraseña (sin eco) y el mensaje nombra una contraseña, y dice qué programa la pide, así un script que imprime un mensaje falso se muestra como lo que es.
- **Guardar una contraseña que escribiste.** Cuando escribís o pegás una contraseña para ssh, sftp, scp, rsync, mysql, psql, redis-cli, mongosh o git y el programa la acepta, LordOS ofrece guardarla, con su host, puerto y usuario, en la categoría que corresponde. Hasta que respondas, espera en una página de memoria bloqueada que se borra en toda salida (rechazada, Ctrl+C, declinada, guardada, cerrada, o a los 60 segundos). Tu propia contraseña de inicio de sesión (sudo, su, passwd, pkexec) nunca se captura, y no se captura nada mientras el programa está siendo trazado.

Las dos son excepciones aprobadas en el reglamento del proyecto (`AGENTS.md`), probadas en una pseudoterminal real (`build/term-secret-test`, `build/term-capture-test` con 28 verificaciones, también con ASan y UBSan).

## En todo LordOS (0.8.8.7)

- **Completar y guardar inicios de sesión en otras apps.** Los campos de contraseña de Ajustes → Nube, el inicio de sesión en carpetas compartidas de Archivos y Conectarse al servidor, Remote Desk y Bases de datos tienen la 🔑 de Contraseñas, como ya la tenía el Wi-Fi. Para un servidor solo lista las entradas cuyo campo de host o sitio es exactamente la dirección a la que va la contraseña, nunca una suposición a partir de un título ni el nombre que una máquina anuncia en la red local, así que un dispositivo no puede tomar el nombre de un servidor guardado y recibir su contraseña. La contraseña sale de Contraseñas solo cuando elegís una.
- **Guardar lo que un servidor aceptó.** Cuando un servidor acepta una contraseña que escribiste en el formulario, la app pregunta si guardarla en Contraseñas; no se guarda nada hasta que elegís Guardar, y la contraseña nunca va a un archivo ni a un registro.
- **Copiá cualquier cosa y sabé qué pasó con ella.** Los títulos y las notas también tienen botón de copiar, un clic derecho en un ítem copia cualquier campo o su código 2FA, y una contraseña copiada muestra los segundos que faltan para borrarla, con Mantener. LordOS le dice a Contraseñas solo si su propia copia sigue en el portapapeles, nunca lo que tiene el portapapeles.
- **Pegar funciona en las apps aisladas.** Mail, Calendario, Contactos, Recordatorios y Contraseñas pueden leer el portapapeles una vez, dentro de 2 segundos, después de un pegado que pedís en su ventana; cualquier otra lectura sigue necesitando el permiso.
- **Un ícono nuevo:** una llave dorada sobre grafito.
- **Desde la 0.8.8.8, cada campo de contraseña de LordOS tiene un ojo y un aviso de Bloq Mayús:** la pantalla de inicio y de bloqueo, Wi-Fi y VPN, el desbloqueo de la bóveda y del llavero, Usuarios, Mail, Bases de datos, Archivos y el escritorio remoto, entre otros. El ojo muestra el texto, que se vuelve a ocultar cuando el campo pierde el foco y con Enter; si el campo tiene el foco con Bloq Mayús activado, te avisa. Desde la 0.8.10, los campos secretos de más abajo no tienen ojo.

## Campos secretos (0.8.10)

Desde la 0.8.10, la mayoría de los campos de contraseña de LordOS son *campos secretos*: lo que escribís va a una página bloqueada de la memoria propia de `lord-server`, en C, y nunca existe en JavaScript, ni siquiera en el código de la propia ventana. La ventana solo recibe un identificador y cuántos caracteres hay; `lord-server` arma el pedido que antes enviaba la app y entrega la contraseña directo a donde va, así que con ella no se puede llegar a nada nuevo.

- **Dónde:** la pantalla de inicio de sesión y de bloqueo, el instalador y la cuenta del primer inicio, Ajustes → Usuarios y Compartir, el aviso para desbloquear el llavero, la frase de Copias de seguridad, `sudo` en el modo Archivos de la Terminal, los inicios de sesión de Wi-Fi, VPN y la red de Archivos, Correo y Contraseñas, Nube, Remote Desk, Bases de datos, las transmisiones de red, un PDF protegido, las contraseñas y la clave de recuperación de una máquina, el Imager y el propio aviso de contraseña de Manos.
- **Una contraseña guardada también queda fuera de la vista:** un formulario lista las entradas de tu llavero por nombre, y `lord-server` lee la que elegís directo al pedido, nunca de vuelta al formulario.
- **Pegar** (Ctrl+V o el menú) lo hace `lord-server` desde su propia copia de lo copiado: una app no puede traer el portapapeles a un campo por su cuenta, no se pega nada secreto mientras hay un agente de IA conectado, y las teclas de un agente nunca llegan a un campo secreto.
- **Sin ojo:** mostrar el texto requeriría tenerlo en JavaScript, así que un campo secreto no puede mostrar lo que se escribió; el campo de repetición atrapa un error de tipeo. Algunos campos de contraseña siguen siendo comunes a propósito y conservan su ojo: el campo de contraseña propio de un formulario PDF, los campos del editor de Contraseñas y una contraseña que vino dentro de una dirección de transmisión pegada.
- **Límite honesto:** cuando no se puede escribir en un campo secreto (el teclado en pantalla, alguien en el escritorio remoto o una pantalla compartida, ningún teclado de esta computadora), el campo vuelve a ser un campo de contraseña común, que envía lo que siempre envió.

## Las preguntas del lector escéptico

**¿Quién puede leer el llavero de la sesión?** Dentro de LordOS, cada app solo sus propios ítems, salvo que compartas uno. Por el Secret Service, la regla de acceso es la de freedesktop: cualquier app de Linux de tu sesión que llegue al bus de la sesión puede leer la colección desbloqueada, como con otros llaveros de escritorio. Las apps `.lpk` aisladas no llegan al bus.

**¿La app Contraseñas puede leer la llave de seguridad directamente?** No. Usar una llave de seguridad pasa por el aviso del permiso `usb`; después `lord-server` abre el dispositivo y se lo pasa directo a `lord-vault`. Ni la ventana de la app ni su JavaScript lo tienen nunca.

## Límites honestos

- **No se probaron llaves de seguridad reales.** El camino FIDO2 se probó solo contra un autenticador por software. Las llaves que solo verifican con un lector de huellas incorporado, y el protocolo de PIN 2 más nuevo, no están soportados.
- **El Secret Service es mínimo:** una sola colección, sin reglas de acceso por app, sin avisos al borrar.
- **El área de trabajo grande de Argon2 no se puede bloquear en memoria** con el límite predeterminado de Debian; queda fuera de los volcados y se borra después de cada uso.
- **Algunas variantes de KDBX no están soportadas:** Argon2 versión 0x10, el formato viejo `.kdb` y los archivos que necesitan una llave de seguridad configurada con otro gestor de contraseñas. Twofish funciona desde la 0.8.10.6, en desarrollo.

## Leé el código

- [server/src/vault/vault.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/vault.c): el proceso `lord-vault` y su caja de arena
- [server/src/vault/vfile.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/vfile.c): el formato `.lvault` y las ranuras de desbloqueo
- [server/src/vault/smem.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/smem.c): la zona de memoria bloqueada y borrada
- [server/src/vault/keyring.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/keyring.c) y [server/src/vault/secretsvc.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/secretsvc.c): el llavero y el Secret Service
- [server/src/vault/ctap2.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/ctap2.c): el cliente FIDO2
- [server/src/sec/brokerkr.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokerkr.c): el llavero para apps aisladas
- [apps/passwords](https://github.com/lordbasex/LordOS/tree/main/apps/passwords): la app
- [docs/PASSWORDS.md](https://github.com/lordbasex/LordOS/blob/main/docs/PASSWORDS.md)
