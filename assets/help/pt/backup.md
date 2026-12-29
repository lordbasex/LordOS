---
title: Backups
app: backup
section: apps
order: 44
keywords: backup, cópia de segurança, restaurar, time machine, recuperar arquivos, tarefa, destino, disco externo, horário, criptografar, senha
---
# Backups

Copia a sua pasta pessoal, ou as partes dela que você escolher, para um ou mais discos, sozinho.

## Tarefas e destinos

Uma **tarefa** diz o que é copiado e onde. A primeira, *Pessoal*, copia toda a sua pasta pessoal. Você pode ter outras: uma para o
trabalho, uma para as fotos. Se você já usava o Backups, as suas cópias são essa primeira tarefa, com o mesmo disco e o mesmo horário.

Um **destino** é um disco ou uma pasta onde uma tarefa é guardada. Uma tarefa pode ter vários, e cada um tem o seu horário. Em cada um
você pode guardar tudo o que a tarefa tem ou só algumas pastas e arquivos.

## Começar

1. Em **Tarefas**, clique em **+ Adicionar destino…** e escolha um disco (de preferência externo, em ext4) ou uma pasta de outro disco.
2. Escolha a **frequência**: a cada hora, a cada dia, a cada semana ou manual. As de cada dia e cada semana podem ter um horário. Se o
   computador estiver desligado nesse horário, a cópia é feita quando você o ligar.
3. Escolha se as cópias são abertas **sem senha** ou **com senha**.
4. **Copiar tudo agora** faz a primeira.

Para outra tarefa, clique em **+ Nova tarefa…**: primeiro o que é copiado, depois onde.

Se você tem um só destino, o app lembra você: quando esse disco quebra ou se perde, essa cópia vai junto. Ele também avisa quando um
destino está no mesmo disco que os seus arquivos.

## Como funciona

- Cada cópia é uma foto completa do que a tarefa copia naquele momento, mas **só ocupa o que mudou**: os arquivos iguais aos da cópia
  anterior não são guardados de novo. Elas ficam em `LordOS-Backups`, em cada disco.
- **Cada destino é copiado separadamente**, um de cada vez. Se um disco não está conectado, está cheio ou falha, os outros continuam. Se ele
  para de responder no meio de uma cópia, os outros esperam por ele, e o app avisa.
- **São mantidas, em cada destino,** todas as cópias das últimas 24 horas, uma por dia do último mês e uma por semana
  antes disso. Se o disco encher, as mais antigas desse disco são apagadas.
- **Não deixa o desktop lento:** roda com a menor prioridade de processador e de disco, e pausa
  sozinho quando o computador está na bateria (dá para desligar em **Ajustes**).
- Se for interrompida (o disco é desconectado, o computador desliga), a próxima continua de onde parou.
- **O que não é copiado:** em **Alterar…**, ao lado do que a tarefa copia, você escolhe as pastas que ficam de fora. O cache e a Lixeira
  nunca são copiados.
- **Pastas de outros discos:** em **Alterar…**, pressione **+ Adicionar de outro disco…** e escolha pastas ou arquivos. O LordOS só os lê. Se o disco não
  estiver conectado, o resto é copiado e essa pasta mantém a cópia que tinha; o app avisa, e de que dia ela é. Se uma pasta aparecer vazia de repente,
  o app pergunta antes de aceitar. Se ao restaurar esse disco não estiver conectado, você escolhe onde colocá-la.
- **Cofres:** o que está aberto não é copiado, porque é um disco em uso. O app diz quais são e de quando é a última cópia
  de cada um. Feche-o antes da próxima cópia. O que está dentro de um cofre aberto também não é copiado.
- Roda com o seu usuário: não precisa de senha de administrador.

**Remover tarefa…** e **Remover destino…** param de copiar. As cópias já feitas ficam nos seus discos: nada é apagado.

**Se um disco já tem cópias**, de uma tarefa que você removeu ou de outro computador, o destino avisa: clique em **Ver…**, escolha-as e clique em
**Continuar com elas**. Depois você pode restaurar a partir delas em **Restaurar**, e as novas se somam. Se têm senha, é preciso a que tinham quando
foram feitas. Se não têm, continue com elas só se souber de onde vêm: qualquer pessoa que tenha tido o disco pode tê-las alterado. Em um computador
novo, crie uma tarefa, adicione esse disco como destino e faça o mesmo.

## Restaurar

Em **Restaurar** escolha a tarefa, o destino e a data, e navegue como no Arquivos. Você pode **restaurar** um arquivo, uma pasta, vários
de uma vez ou **tudo**. Se o arquivo já existir, os dois são mantidos (com “(restaurado)” no nome), a
menos que você escolha substituir. Um cofre aberto nunca é substituído: o restaurado fica ao lado.
Se a cópia também tem pastas de outros discos, elas ficam no topo, em **De outros discos**.

Se nesse destino você escolheu guardar só algumas coisas, o app diz: o que não está ali pode estar em outro.

Ao terminar, um [aviso](help:notifications) conta como foi.

## Com senha

- Ela é escolhida ao adicionar o destino, ou depois em **Proteção**, enquanto ele ainda não tem cópias. Cada destino tem a sua. Se um já
  tem cópias sem senha, deixe sem senha ou adicione outra pasta desse disco como destino.
- Ela é digitada **uma vez por sessão**. Até lá, nada é copiado ali.
- **Se você a perder, ninguém consegue abrir essas cópias**, nem o LordOS. Anote-a em um lugar seguro.
- O que está dentro dos arquivos é criptografado. Os nomes dos arquivos e das pastas ainda podem ser lidos.
- **Elas são verificadas** cada vez que você as desbloqueia. Se o app disser que algumas não têm proteção (as
  versões até a 0.8.10.4 podiam deixá-las assim), faça uma cópia nova, restaure das que ele indica o que precisar e exclua-as.
  Ao restaurar, os arquivos que não estavam protegidos ficam de fora, e o app oferece recuperá-los em uma pasta separada:
  verifique-os antes de usar.

## Na barra de menus

Com **Ajustes → Mostrar na barra de menus**, um relógio com uma seta circular mostra cada tarefa, quando foi copiada pela última vez e o
que precisa da sua atenção. Dali você pode copiar tudo agora, pausar ou parar.
