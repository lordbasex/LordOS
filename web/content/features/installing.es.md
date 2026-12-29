**Desde la 0.8.0; el modo Avanzado y el cambio de tamaño en Discos, desde la 0.8.10; Avanzado en un disco en blanco y en tablas de cfdisk, fdisk o sfdisk, desde la 0.8.10.1.**

## En pocas palabras

La ISO live arranca LordOS desde un pendrive sin tocar tus discos, y su instalador lo pone en un disco cuando estés listo. Vos elegís cómo: borrar un disco entero, sumar LordOS al lado de lo que ya hay o, desde la 0.8.10, abrir **Avanzado** y decidir cada partición. Elijas lo que elijas, el instalador primero muestra la lista exacta de lo que va a escribir, en orden, y no escribe nada hasta que tocás Instalar y confirmás.

Pensalo como una empresa de mudanzas que primero recorre la casa con vos: anota qué habitaciones quedan como están, cuáles se vacían y qué va adónde, y vos firmás esa lista antes de que se mueva una sola caja.

## Tres formas de instalar

- **Borrar el disco.** LordOS ocupa el disco entero. Lo confirmás, con el disco nombrado, antes de que se escriba nada.
- **Junto a lo que hay.** LordOS va al espacio libre más grande del disco como una partición nueva, y cada partición existente queda exactamente como estaba. Desde la 0.8.8 en una computadora iniciada por UEFI; desde la 0.8.10, también en una iniciada en modo **BIOS heredado**, en un disco GPT: GRUB va entonces al primer sector del disco y a una partición de arranque BIOS de 1 MB, y los dos se guardan antes y se reponen si algo falla. Desde la 0.8.10.3, en UEFI: una copia del cargador de arranque de LordOS va también a la carpeta de respaldo del firmware, `EFI/BOOT`, solo cuando esa carpeta no existe, así la computadora sigue arrancando LordOS si se pierde su entrada de arranque; el `EFI/BOOT` de otro sistema nunca se toca.
- **Avanzado** (desde la 0.8.10). Elegís qué particiones usa, borra, formatea o crea LordOS.

## Avanzado: empezá de una plantilla y cambiá lo que quieras

Avanzado puede empezar de una plantilla que llena la lista para el espacio que elegiste (una zona libre, una partición o el disco entero):

- **Simple**: `/` usa todo el espacio, con un archivo de intercambio.
- **/home separado**: `/` para el sistema, `/home` para tus archivos, y swap.
- **Servidor**: `/`, swap, `/var/log`, `/home` y `/var/lib` en sus propias particiones.

O empezá con la lista vacía. En los dos casos, después se puede cambiar cada fila: su tamaño, su punto de montaje (de una lista fija: `/`, `/boot`, `/boot/efi`, `/home`, `/var`, `/var/lib`, `/var/log`, `/srv`, `/opt`, swap y arranque BIOS), su sistema de archivos (**ext4**, **XFS** o **Btrfs**, cada uno con una nota de una línea), si una `/home` existente conserva sus archivos. Una plantilla es solo una forma de llenar la lista: lo que se envía es un plan común, y la parte del instalador que corre como root lo revisa como a cualquier otro.

## Un disco en blanco, y tablas de otras herramientas

Desde la 0.8.10.1, un **disco en blanco** (un disco nuevo, o el de una máquina virtual nueva, que aparece como "vacío (sin particiones)") también tiene Avanzado y sus plantillas, no solo Borrar. El instalador parte de una tabla de particiones GPT nueva (nunca MBR) con todo el disco libre, suma la partición EFI en UEFI o la pequeña partición de arranque BIOS en BIOS heredado, y escribe la tabla y las particiones en un solo paso. Antes, el lado root comprueba que el disco de verdad está en blanco, y si algo falla lo deja en blanco otra vez.

También desde la 0.8.10.1 se aceptan los discos particionados con **cfdisk, fdisk o sfdisk** (GitHub [#361](https://github.com/lordbasex/LordOS/issues/361)): antes se rechazaban con "la tabla de particiones tiene problemas". En todo lo demás la comprobación es igual de estricta, y cuando una tabla de verdad no está sana el instalador ahora dice qué comprobación falló: el disco no se puede leer, una cabecera está dañada, el disco se agrandó después de particionarlo, etc. Una partición FAT a la que le quedó el tipo "Linux filesystem" (el que cfdisk pone por defecto) se señala como el problema: cambiá su tipo a **EFI System** en tu herramienta de particiones y abrí el instalador de nuevo.

## Qué Mac con Intel (en desarrollo)

La próxima versión, después de la 0.8.10.5-beta, busca andar en la mayoría de las Mac con Intel y procesador de 64 bits, de 2006 a 2020 y sin chip T2. **La mayoría no la probó nadie.** De 115 modelos, el proyecto no probó ninguno en una Mac real; hubo quienes informaron que LordOS anda en tres (MacBookAir4,2, #694; MacBookPro11,4, #136; MacBookPro12,1, #155), y un informe dice que un cuarto, MacBookPro7,1, se congela al arrancar desde el pendrive (#383). El resto debería andar en parte o del todo, según sus chips.

- Para arrancar: mantené apretada **Option** al encender la Mac y elegí el pendrive.
- Las Mac con **chip T2** (la iMac Pro y casi todas desde 2018) están planeadas para más adelante. Las que tienen un Core Solo o un Core Duo, de 2006, no pueden usar LordOS.
- El mínimo son 4 procesadores, contados como los cuenta el sistema (2 núcleos con 4 hilos alcanzan), y 4 GB de memoria. Llegan 84 de los 115 modelos, pero 16 de esos tienen chip T2 y todavía no se pueden usar. [Fijate en la tuya: todas las Mac con soporte y qué necesita cada una](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-SUPPORT.md) (en inglés).
- Si tenés una, necesitamos que la pruebes y nos cuentes. Revisamos LordOS en máquinas virtuales y con pruebas automáticas; si todo anda en una Mac de verdad, solo lo puede decir la tuya. Si LordOS arranca, usá **Información del sistema → Informe → Compartir en GitHub**; si no arranca, abrí un [informe de error](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) con el modelo y lo que ves. Los chips y los controladores de cada modelo están en [la lista técnica](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-INTEL.md) (en inglés).

## Computadoras de 64 bits con un EFI de 32 bits (en desarrollo)

Algunas computadoras tienen un procesador de 64 bits y un EFI de 32 bits, el firmware que las arranca: once Mac con Intel de 2006 a 2008 (iMac5,1, 5,2 y 6,1, MacBook2,1, MacBookPro2,1 y 2,2, MacPro1,1 y 2,1, Macmini2,1, MacBookAir1,1 y Xserve1,1) y algunas PC y tablets. La ISO actual no arranca en ellas.

En la próxima versión, la ISO también trae el cargador de 32 bits de GRUB, que arranca el mismo LordOS de 64 bits, y el instalador pone ese cargador en esas computadoras y lo mantiene al día. Si querés instalar junto a otro sistema que ya tiene sus archivos de arranque donde busca ese firmware, el instalador no los toca y te dice, antes de escribir nada, que ahí no se puede. En todas las demás no cambia nada. **No es una versión de 32 bits:** LordOS necesita un procesador de 64 bits, y no hay ni va a haber una para procesadores de 32 bits, ni programas propios de 32 bits.

Se probó en máquinas virtuales, todavía no en una de estas computadoras real. Ahí, con más de 2 GB de memoria, muchos arranques se detenían por dos fallas de Linux; LordOS las evita con un ajuste que solo reciben estas computadoras, y así 319 de 320 arranques de prueba llegaron al escritorio. Si tenés una, [la guía para dueños](https://github.com/lordbasex/LordOS/blob/main/docs/ISO.md) (en inglés) dice cómo probarla desde un pendrive y qué contarnos.

## MacBook Pro con Touch Bar (en desarrollo)

En cuatro modelos (MacBookPro13,2, 13,3, 14,2 y 14,3, de 2016 y 2017), la Touch Bar, con la tecla Escape y las teclas F1 a F12, la cámara y el sensor de luz arrancan con unos archivos guardados en una parte chica del disco, la partición EFI. Si una instalación la borra, dejan de funcionar hasta que se vuelva a instalar macOS y se inicie una vez.

En la próxima versión, el instalador lo dice antes de borrar nada en esas computadoras, ofrece primero **Junto a lo que hay**, que no toca esa partición, y sigue solo después de un tilde aparte. Todavía no se probó en una de estas computadoras real, así que hacé antes una copia de seguridad.

## Sonido, Bluetooth, Touch Bar y cámara en Mac con Intel (en desarrollo)

Debian no tiene un controlador para el sonido de varias Mac con Intel de 2015 a 2019, ni para las teclas de la Touch Bar de cuatro de ellas, ni uno que inicie siempre el Bluetooth en otras cuatro, ni para la cámara FaceTime HD de 15 modelos de 2013 a 2017. Estamos haciendo paquetes opcionales para eso. Todavía no están en ninguna versión publicada y **no los probamos en una Mac real**, solo en una máquina virtual con hardware simulado: quien instale uno lo va a estar probando, así que hacé antes una copia de seguridad y contanos cómo te fue. En cualquier otra computadora no hacen nada. La cámara necesita además su firmware, un archivo de Apple que LordOS no tiene, no comparte ni descarga. Los modelos están en [docs/MAC-DRIVERS.md](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-DRIVERS.md).

## Windows en el mismo disco

Antes de que elijas, el instalador lee el disco, sin escribir en él, y te avisa de lo que podría costarte datos o impedir que Windows arranque:

- una partición cifrada con **BitLocker** (tené a mano tu clave de recuperación);
- Windows que puede **activar el cifrado solo**;
- Windows **hibernado o cerrado con Inicio rápido** (inicialo y apagalo del todo antes);
- un volumen NTFS que **necesita una revisión de disco** (corré `chkdsk` en Windows antes).

Cada advertencia nombra sus particiones y tiene su propio interruptor, e Instalar queda apagado hasta que las leas todas. Un estado que el instalador no puede revisar cuenta como la advertencia, nunca como «está bien».

## Nada se escribe antes de que lo veas

- **Una prueba en seco.** El lado root revisa tu plan con cada comprobación de una instalación real y lista cada escritura: la tabla de particiones, cada formateo, la copia, los puntos de montaje, el código de arranque, GRUB y la entrada de arranque. En ese momento no se escribió nada.
- **Nombres escritos.** Cada partición existente que el plan borra, eliminada o formateada, hay que escribirla por su nombre, como `sda3`, antes de que se encienda Instalar.
- **El mismo disco.** El plan queda atado a la tabla de particiones que viste: si algo cambió la tabla desde entonces, la instalación se detiene antes de escribir.
- **Se repone si falla.** La tabla de particiones, el primer sector del disco y la partición de arranque BIOS se guardan antes y se reponen si un paso falla.

Un USB live hecho con **Ventoy** funciona: el disco que está debajo del sistema live queda fuera de los destinos, y cuando un disco está ocupado el instalador dice qué partición y qué la tiene (GitHub #333). El sistema instalado recibe además el paquete propio de GRUB de Debian para su firmware, así las actualizaciones de seguridad de GRUB llegan al cargador de arranque del disco.

## Hacé lugar con Discos

Desde la 0.8.10, **Discos** puede cambiar el tamaño de particiones en discos GPT: ext4 y NTFS se achican y se agrandan, Btrfs de un solo dispositivo se achica y se agranda, y XFS se agranda. **Cambiar tamaño…** muestra el tamaño mínimo y máximo y lo que va a pasar; los cambios esperan en una lista de cambios pendientes, y **Aplicar…** primero hace una prueba en seco que muestra cada comando y cada escritura. Las particiones con BitLocker siempre se rechazan, y una partición de Windows hibernada o no cerrada limpiamente se rechaza diciendo qué hacer en Windows. La tabla de particiones se guarda antes, y los programas que leen la partición nunca corren con los poderes de root. Después de achicar una partición de Windows, corré `chkdsk C: /f` una vez en Windows antes de volver a cambiarle el tamaño.

## Instalaciones desatendidas

Las mismas opciones funcionan sin nadie en el teclado, desde un archivo `lordos-auto.conf`: un plan `manual`, `boot`, `dry_run = yes` para detenerse después de la prueba en seco, y `accept_warnings`, que tiene que listar exactamente las advertencias de Windows que tiene el disco (mirá `docs/UNATTENDED.md`).

## Lo que todavía falta

- El modo Avanzado se comprobó con sus pruebas y con un banco de pruebas del instalador en máquinas virtuales (una BIOS, una UEFI con Windows, BitLocker y un NTFS hibernado armados para la prueba); todavía no se reportó una instalación junto a un Windows real en una computadora real. Hacé una copia de seguridad antes.
- Btrfs se instala sin subvolúmenes, y todavía no hay cifrado del sistema instalado.
- El cambio de tamaño de Discos es una primera fase: solo discos GPT (MBR está planeado), solo se mueve el final de una partición, XFS no se puede achicar y FAT no se cambia de tamaño.
- Por ahora hay que desactivar Secure Boot.
- Algunas Mac de 2007 a 2015 tienen una placa Wi-Fi Broadcom que necesita el controlador cerrado de Broadcom. En desarrollo: la ISO lo va a traer y LordOS va a preguntar antes de instalarlo, solo en esas Mac; todavía no se probó en una Mac real.
- El aviso para las MacBook Pro con Touch Bar está en desarrollo: todavía no está en ninguna versión publicada y no se probó en una real.
- El arranque en computadoras de 64 bits con un EFI de 32 bits está en desarrollo: todavía no está en ninguna versión publicada y no se probó en una real.
