## Em poucas palavras

Arquivos é o navegador de arquivos próprio do LordOS. Tem abas, quatro visualizações (ícones, lista, colunas e galeria), Visualização rápida com a barra de espaço, a Lixeira, etiquetas, busca, arquivos compactados que abrem como pastas, os computadores e pastas compartilhadas da sua rede, pastas remotas por SFTP, FTP e WebDAV, e suas contas na nuvem. Toda mudança no disco passa por `lord.fs`, que só escreve na sua pasta pessoal e nos seus próprios discos.

[[shot:0]]

## Dois painéis lado a lado (desde a 0.8.10.3)

Aperte **F3**, ou escolha **Visualizar → Visualização dividida**, e a janela mostra dois painéis lado a lado. Cada painel tem sua própria pasta, seu próprio Voltar e Avançar, sua própria visualização e sua própria seleção. Uma faixa sobre cada painel diz qual pasta ele mostra, e o painel em que você está trabalhando fica sublinhado com a cor de destaque.

- **Tab** passa para o outro painel e volta. **Shift+Tab** leva você aos botões e campos da janela, e depois Tab os percorre como sempre. Um clique em qualquer lugar do outro painel faz o mesmo, e o item clicado fica selecionado, pronto para arrastar.
- **Arraste** arquivos de um painel para o outro, ou para uma pasta dentro dele. Como em todo o Arquivos, arrastar move e arrastar com ⌥ copia. Desde a 0.8.10.5, para outro disco (um pendrive, uma pasta de rede, a nuvem) arrastar copia, e com Shift move.
- **F5** copia a seleção para a pasta do outro painel e **F6** a move. Os dois também estão no menu Editar e no menu do clique direito de um arquivo, ao lado de **Abrir no outro painel** para uma pasta. Se um nome já existe, o Arquivos pergunta, como sempre.
- Cada janela lembra sua própria divisão.
- Numa janela estreita, como um bloco do Workspaces, os painéis ficam um acima do outro.
- Nos idiomas da direita para a esquerda os painéis trocam de lado, e o texto fica à direita.
- A barra de menus de cada tema mostra os itens novos. Um tema que redesenha o Arquivos com uma skin de app pode ativar e trocar os painéis com as mesmas ações.

As cópias e movimentações entre painéis usam o mesmo motor de cópia que um arrasto, então vêm com as mesmas verificações: uma pasta que o Arquivos só navega diz por que não pode mudar, e o outro painel precisa mostrar uma pasta de verdade. Recentes, a Lixeira, a página Rede e o interior de um arquivo compactado não são pastas para onde se possa copiar.

[[shot:1]]

## Um cofre para o que é privado (desde a 0.8.10.5)

Um cofre é um único arquivo criptografado que abre como um disco no Arquivos. Clique com o botão direito em uma pasta e escolha **Novo cofre…**, ou use **Cofres** no Senhas.

- **Abre com** uma senha, uma chave de segurança FIDO2 ou as duas. Você também recebe uma chave de recuperação: o LordOS não guarda nenhuma cópia, então sem nenhuma das três ninguém consegue abri-lo.
- **Ajustes do cofre** (*em desenvolvimento, depois da 0.8.10.5*): uma só janela para o que abre o cofre, quando ele fecha, o nome e o lugar, e as cópias. Você pode passar da senha para uma chave de segurança, ou para qualquer uma das duas, passo a passo: o que havia é removido no fim, quando o novo já abriu o cofre. Se você perder a chave de recuperação, pode criar outra ali. Quando você tira a chave que o abriu, o LordOS pergunta se deve fechar o cofre, ou faz o que você escolheu. O que abre um cofre só é mudado no próprio computador, nunca por um agente de IA nem de um desktop remoto.
- **Fecha** com ⏏, sempre que você encerra a sessão e quando o computador suspende. Se você escolher para esse cofre, também quando a tela é bloqueada ou depois de 5, 15 ou 60 minutos sem uso. Se um programa está com um arquivo aberto, o cofre continua aberto e diz qual é. Ao encerrar a sessão, ele fecha mesmo assim.
- **Não depende do LordOS.** É uma imagem LUKS2 padrão (AES-256, com ext4 dentro), e qualquer Linux com `cryptsetup` o abre com a sua senha.
- **"Até" é o máximo que ele pode guardar.** Nos discos do computador e em pendrives ext4, Btrfs ou XFS, o arquivo ocupa só o que você coloca. Em FAT32 e exFAT, como vem a maioria dos pendrives, ele ocupa o tamanho inteiro desde o início. *Em desenvolvimento, depois da 0.8.10.5:* o arquivo tem só o tamanho do que está dentro, algumas centenas de MB quando é novo, e cresce conforme você o enche, em qualquer disco, também em FAT32 e exFAT, como vem a maioria dos pendrives. Copiá-lo para outro disco ou para uma nuvem leva o que está dentro, não o máximo. Se você apagar muita coisa, **Diminuir…** faz ao lado uma cópia mais curta e compara cada arquivo. Em um pendrive lento, uma cópia grande para por alguns segundos de vez em quando enquanto o arquivo cresce, e o LordOS avisa.
- **O que está dentro fica dentro:** fora dele não ficam miniaturas, Recentes nem histórico da área de transferência, e os registros do LordOS não citam os arquivos dele.
- **Os backups pulam um cofre enquanto ele está aberto** e avisam, então feche-o de vez em quando.

O que ele não faz:

- **Enquanto está aberto, não protege nada dos programas que você executa.** Eles podem lê-lo como qualquer disco, e um administrador também. Abra-o só pelo tempo necessário.
- **Remover uma senha não é trocar a fechadura.** Uma cópia anterior do arquivo continua abrindo com a senha removida. Se uma senha ou uma chave foi perdida, crie um cofre novo e passe tudo para ele.
- **Ele esconde o que tem dentro, mas não prova que ninguém alterou o arquivo fechado.**
- Não pode ser aberto de uma pasta de rede ou da nuvem, nem de dentro de outro cofre.

Foi testado em máquinas virtuais, com 40 quedas de energia incluídas, e com uma chave de segurança feita por software. Depois foi testada à mão uma chave de segurança real, sem PIN, e funciona. **Ainda não foi testado com PIN em uma chave real, com uma segunda chave, com uma suspensão real nem em arm64.**

## Cópias que dizem a verdade (desde a 0.8.10.5)

- **Arrastar para outro disco copia.** No mesmo disco move, como sempre. O **+** junto ao ponteiro diz qual das duas será; ⌥ sempre copia e Shift sempre move.
- **O progresso é real.** Em um disco conectado, a barra acompanha o que já foi gravado, e cancelar leva segundos em vez de minutos.
- **Uma cópia que não pode funcionar é recusada antes de começar:** um arquivo de 4 GB ou mais em um disco FAT32, ou sem espaço suficiente, com os tamanhos.
- **Um erro fica na tela** até você fechá-lo.
- **Mover para outro disco apaga o original só quando a cópia já está mesmo nesse disco.** Pastas de rede e a nuvem não são esperadas.

**Na 0.8.10.4-beta e nas anteriores, copie para o pendrive em vez de mover.** Essas versões apagam o original quando parte da cópia ainda pode estar na memória, então um pendrive retirado cedo demais pode perder os dois. Copie, ejete o pendrive e só depois apague o original.

## As teclas, Atualizar e a nuvem (desde a 0.8.10.5)

- **As teclas seguem o que você vê.** As setas, Shift, Home, End e Shift + clique percorrem as linhas da tela, também dentro de uma pasta desdobrada, e o item a que chegam fica à vista. Na 0.8.10.4-beta e nas anteriores, Shift+↓ dentro de uma pasta desdobrada podia selecionar uma pasta que você não escolheu. (#600)
- **Atualizar**, ↻ ao lado de Nova pasta ou **F5**, lista a pasta de novo na hora: serve para o que outro computador acabou de pôr em uma pasta de rede ou da nuvem. Com a visualização dividida, F5 continua copiando para o outro painel. Os servidores abertos por sftp, ftp ou WebDAV mostram isso em cerca de 15 segundos. Um caso demora mais: um arquivo criado no próprio servidor de uma pasta compartilhada, até um minuto. (#602)
- **Em uma conta da nuvem, verde quer dizer “mantido neste computador”.** Uma cópia que pode ser liberada a qualquer momento tem uma marca cinza. Quando você deixa de manter algo, o Arquivos diz quanto ainda está aqui e oferece **Liberar espaço**. (#598)
- **Salvar em um disco lento não trava a área de trabalho,** e os apps dizem “salvo” só quando o arquivo está no disco. O mesmo vale para exportar uma imagem, uma gravação, um PDF ou um e-mail.

## Como continua seguro

O Arquivos nunca executa um comando. Copiar, mover, renomear e a Lixeira são chamadas a `lord.fs` verificadas pelo `lord-server`, que recusa as pastas que o sistema lê para iniciar ou instalar algo. A visualização dividida não acrescenta nenhuma permissão nova: o segundo painel usa as mesmas chamadas que o primeiro.
