---
title: Copias de seguridad
app: backup
section: apps
order: 44
keywords: copia de seguridad, backup, restaurar, time machine, recuperar archivos, tarea, destino, disco externo, horario, cifrar, contraseña
---
# Copias de seguridad

Copia tu carpeta personal, o las partes que elijas, a uno o más discos, sola.

## Tareas y destinos

Una **tarea** dice qué se copia y dónde. La primera, *Personal*, copia toda tu carpeta personal. Podés tener otras: una para el
trabajo, una para las fotos. Si ya usabas Copias de seguridad, tus copias son esa primera tarea, con el mismo disco y el mismo horario.

Un **destino** es un disco o una carpeta donde se guarda una tarea. Una tarea puede tener varios, y cada uno tiene su horario. En cada
uno podés guardar todo lo de la tarea o solo algunas carpetas y archivos.

## Empezar

1. En **Tareas**, tocá **+ Agregar destino…** y elegí un disco (mejor uno externo, en ext4) o una carpeta de otro disco.
2. Elegí **cada cuánto**: cada hora, cada día, cada semana o a mano. Las de cada día y cada semana pueden tener una hora. Si a esa hora
   el equipo está apagado, la copia se hace cuando lo prendas.
3. Elegí si las copias se abren **sin contraseña** o **con contraseña**.
4. **Copiar todo ahora** hace la primera.

Para otra tarea, tocá **+ Nueva tarea…**: primero qué se copia, después dónde.

Si tenés un solo destino, la app te lo recuerda: cuando ese disco se rompe o se pierde, esa copia se va con él. También avisa cuando un
destino está en el mismo disco que tus archivos.

## Cómo funciona

- Cada copia es una foto completa de lo que copia la tarea en ese momento, pero **solo ocupa lo que cambió**: los archivos iguales a la
  copia anterior no se vuelven a guardar. Están en `LordOS-Backups`, en cada disco.
- **Cada destino se copia por separado**, de a uno. Si un disco no está conectado, está lleno o falla, los demás siguen. Si deja de
  responder en medio de una copia, los demás lo esperan, y la app lo dice.
- **Se conservan, en cada destino,** todas las copias de las últimas 24 horas, una por día del último mes y una por
  semana de antes. Si el disco se llena, se borran las más viejas de ese disco.
- **No frena el escritorio:** corre con la prioridad más baja de procesador y de disco, y se pausa sola cuando la computadora usa la
  batería (se puede apagar en **Ajustes**).
- Si se corta en el medio (se desconecta el disco, se apaga la computadora), la próxima sigue desde donde quedó.
- **Lo que no se copia:** en **Cambiar…**, al lado de lo que copia la tarea, elegís las carpetas que no van. La caché y la Papelera
  nunca se copian.
- **Carpetas de otros discos:** en **Cambiar…**, apretá **+ Agregar de otro disco…** y elegí carpetas o archivos. LordOS solo los lee. Si el disco no
  está conectado, se copia lo demás y esa carpeta conserva la copia que tenía; la app lo dice, y de qué día es. Si una carpeta aparece vacía de golpe,
  la app te pregunta antes de darlo por bueno. Si al restaurar ese disco no está conectado, elegís dónde dejarla.
- **Cajas fuertes:** la que está abierta no se copia, porque es un disco en uso. La app dice cuáles son y de cuándo es la
  última copia de cada una. Cerrala antes de la próxima copia. Lo que hay dentro de una caja fuerte abierta tampoco se copia.
- Corre con tu usuario: no hace falta contraseña de administrador.

**Quitar tarea…** y **Quitar destino…** dejan de copiar. Las copias que ya están hechas quedan en sus discos: no se borra nada.

**Si un disco ya tiene copias**, de una tarea que quitaste o de otra computadora, su destino lo dice: tocá **Verlas…**, elegí cuáles y tocá
**Seguir con ellas**. Después podés restaurar desde ellas en **Restaurar**, y las nuevas se suman. Si tienen contraseña, hace falta la que tenían cuando se
hicieron. Si no tienen, seguí con ellas solo si sabés de dónde vienen: cualquiera que haya tenido el disco pudo cambiarlas. Si cambiaste de computadora,
creá una tarea, agregá ese disco como destino y hacé lo mismo.

## Restaurar

En **Restaurar** elegí la tarea, el destino y la fecha, y navegá como en Archivos. Podés **restaurar** un archivo, una carpeta, varios a
la vez o **todo**. Si el archivo ya existe, se guardan los dos (con «(restaurado)» en el nombre),
salvo que elijas reemplazar. Una caja fuerte abierta nunca se reemplaza: la restaurada queda al lado.
Si la copia también tiene carpetas de otros discos, las encontrás arriba, en **De otros discos**.

Si en ese destino elegiste guardar solo algunas cosas, la app lo dice: lo que no está ahí puede estar en otro.

Al terminar, un [aviso](help:notifications) te cuenta cómo fue.

## Con contraseña

- Se elige al agregar el destino, o después en **Protección**, mientras todavía no tenga copias. Cada destino tiene la suya. Si uno ya
  tiene copias sin contraseña, dejalo sin contraseña o agregá otra carpeta de ese disco como destino.
- Se escribe **una vez por sesión**. Hasta entonces, ahí no se copia nada.
- **Si la perdés, nadie puede abrir esas copias**, tampoco LordOS. Anotala en un lugar seguro.
- Se cifra lo que hay dentro de los archivos. Los nombres de los archivos y las carpetas se pueden leer igual.
- **Se revisan** cada vez que las desbloqueás. Si la app dice que algunas no tienen protección (las versiones
  hasta la 0.8.10.4 podían dejarlas así), hay que hacer una copia nueva, restaurar de las que nombra lo necesario y eliminarlas.
  Al restaurar quedan afuera los archivos que no estaban protegidos, y la app ofrece recuperarlos en una carpeta aparte: hay que
  mirarlos antes de usarlos.

## En la barra de menús

Con **Ajustes → Mostrar en la barra de menús**, un reloj con una flecha circular muestra cada tarea, cuándo se copió por última vez y qué
necesita tu atención. Desde ahí podés copiar todo ahora, pausar o detener.
