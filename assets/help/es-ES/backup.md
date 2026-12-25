---
title: Copias de seguridad
app: backup
section: apps
order: 44
keywords: copia de seguridad, backup, restaurar, time machine, recuperar archivos
---
# Copias de seguridad

Copias automáticas de tu carpeta personal.

## Empezar

1. En **Ajustes** de la app elige el **destino**: un disco externo (mejor en ext4) o una carpeta.
   Las copias se guardan en `LordOS-Backups`.
2. Elige la **frecuencia**: cada hora, cada día, cada semana o a mano.
3. **Copiar ahora** hace la primera.

## Cómo funciona

- Cada copia es una foto completa de tu carpeta personal en ese momento, pero **solo ocupa lo que
  cambió**: los archivos iguales a la copia anterior no se vuelven a guardar.
- **Se conservan** todas las copias de las últimas 24 horas, una por día del último mes y una por
  semana de antes. Si el disco se llena, se borran las más viejas.
- **No frena el escritorio:** corre con la prioridad más baja de procesador y de disco, y se pausa
  sola cuando el equipo usa la batería (se puede apagar).
- Si se corta en el medio (se desconecta el disco, se apaga el equipo), la próxima sigue desde
  donde quedó.
- **Exclusiones:** carpetas que no quieres copiar. La caché y la Papelera nunca se copian.
- **Las copias cifradas se revisan** cada vez que las desbloqueas. Si la app dice que algunas no tienen protección (las versiones
  hasta la 0.8.10.4 podían dejarlas así), hay que hacer una copia nueva, restaurar de las que nombra lo necesario y eliminarlas.
  Al restaurar quedan afuera los archivos que no estaban protegidos, y la app ofrece recuperarlos en una carpeta aparte: hay que
  mirarlos antes de usarlos.
- **Cajas fuertes:** la que está abierta no se copia, porque es un disco en uso. La app dice cuáles son y de cuándo es la
  última copia de cada una. Ciérrala antes de la próxima copia. Lo que hay dentro de una caja fuerte abierta tampoco se copia.
- Corre con tu usuario: no hace falta contraseña de administrador.

## Restaurar

En **Copias** elige la fecha y navega como en Archivos. Puedes **restaurar** un archivo, una
carpeta o **todo**. Si el archivo ya existe, se guardan los dos (con «(restaurado)» en el nombre),
salvo que elijas reemplazar. Una caja fuerte abierta nunca se reemplaza: la restaurada queda al lado.

Al terminar, un [aviso](help:notifications) te cuenta cómo fue.

Las copias se pueden cifrar con una frase: **Ajustes → Cifrado**, antes de la primera copia en ese destino.
