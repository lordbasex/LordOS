---
title: Arquivos
app: files
section: apps
order: 20
keywords: arquivos, pastas, lixeira, gerenciador, finder, compactar, etiquetas, cofre, criptografado
---
# Arquivos

O gerenciador de arquivos.

## O básico

- **Barra lateral:** Recentes, Aplicativos, suas pastas (Área de trabalho, Documentos, Downloads,
  Música, Imagens, Vídeos), os discos conectados, as etiquetas e a Lixeira.
- **Visualizações:** ícones (❖1), lista (❖2), colunas (❖3) e galeria (❖4). Também dá para agrupar
  por tipo, data ou tamanho.
- **Abas** (❖T) e **novas janelas** (❖N).
- **Visualização rápida:** Espaço mostra a imagem, o texto, o PDF ou o vídeo sem abrir; as setas
  passam para o próximo.
- **Propriedades** (❖I): tamanho, local, datas, permissões e “Abrir com”.

## Trabalhar com arquivos

- **Copiar, recortar e colar** (❖C, ❖X, Ctrl+V) e **arrastar** para outra pasta, para a barra
  lateral ou para uma aba. As cópias grandes rodam em segundo plano, com o progresso embaixo.
- **Arrastar** move no mesmo disco e copia para outro (um pendrive, uma pasta de rede, a nuvem): o + junto ao ponteiro
  quer dizer que copia. Com ⌥ copia sempre e com Shift move.
- **Renomear:** Enter. **Nova pasta:** ❖⇧N. **Duplicar:** ❖D.
- **Lixeira:** ❖⌫ ou Delete. Na Lixeira você restaura ou apaga de vez.
- **Arquivos compactados:** clique duplo em um `.zip`, `.tar.gz`, `.7z`… abre como uma pasta; no
  botão direito estão “Extrair aqui” e “Compactar”.
- **Etiquetas coloridas:** botão direito → uma etiqueta. Depois elas aparecem na barra lateral.
- **Atualizar** (❖R, F5 ou o ↻ ao lado de Nova pasta): lista a pasta de novo na hora, para ver o que outro computador acabou
  de colocar numa pasta de rede ou da nuvem. Num servidor aberto com sftp, ftp ou WebDAV pode levar cerca de 15 segundos.
- **Pastas da nuvem:** a marca verde é o que fica neste computador; a cinza, uma cópia que o LordOS pode remover quando
  precisa de espaço. Ao deixar de manter algo, o LordOS oferece **Liberar espaço** para as cópias que continuam aqui; o que
  ainda não subiu fica.
- **Ocultos:** ❖⇧. mostra.

## Cofres

Um **cofre** é um arquivo criptografado que abre como um disco no Arquivos. Botão direito em uma pasta → **Novo cofre…**, ou
use **Cofres** no Senhas.

- Ele abre com uma senha, uma chave de segurança ou a sua **chave de recuperação**. O LordOS não guarda nenhuma cópia dessa
  chave: anote-a. Sem nenhuma das três, ninguém consegue abrir o cofre.
- **Ele fecha** com ⏏, quando você sai da sessão e quando o computador é suspenso. Também pode fechar quando a tela é
  bloqueada ou depois de um tempo sem uso.
- Enquanto está aberto, os programas que você usa podem lê-lo como qualquer outro disco.
- Feche-o antes de um backup: um cofre aberto não é copiado.
- **Ajustes do cofre…**, no menu de um cofre ou com o **i** embaixo da janela dele, é onde você muda com o que ele abre (a senha, a
  chave de segurança ou qualquer uma das duas), quando ele fecha, o nome e o lugar. Sempre é pedido que você o abra antes, e o que
  havia só é removido no fim, quando o novo já abriu o cofre.
- **Perdeu a chave de recuperação?** Em Ajustes do cofre → Chaves e senha → **Criar uma nova…**. A antiga deixa de funcionar. Se
  alguém pode estar com ela, isso não basta: ela ainda abre cópias anteriores do arquivo, então passe tudo para um cofre novo.
- O que abre um cofre só é mudado no próprio computador, não de um desktop remoto.
- Uma chave que ganhou um PIN depois continua abrindo o cofre só com um toque. Para mudar isso: Ajustes do cofre → a chave →
  **Pedir também o PIN dela…**. Esse PIN é o da chave, não a senha do cofre. Se um programa apaga uma chave, ela passa a ser outra: não abre mais nada de antes.

## Atalhos

| Atalho | O que faz |
|---|---|
| ❖[ · ❖] · ❖↑ | Voltar · avançar · pasta de cima |
| ❖↓ ou clique duplo | Abrir |
| ❖A | Selecionar tudo |
| ⇧clique · ❖clique | Selecionar um intervalo · adicionar à seleção |

Os apps só podem escrever na sua pasta pessoal e nos discos que você conectar.
