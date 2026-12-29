## Em poucas palavras

Senhas é o gerenciador de senhas do LordOS, e a mesma engrenagem é o **chaveiro do sistema**: o lugar onde os apps guardam segredos como senhas de Wi-Fi, credenciais de VPN e senhas de contas de e-mail. Tudo fica num arquivo de cofre criptografado, e tudo o que toca seus segredos em texto puro roda num único processo pequeno e trancado, o `lord-vault`.

[[shot:0]]

Pense na sala de cofres de um banco. A janela de Senhas é o balcão onde você conversa; o `lord-vault` é o cofre atrás da parede. O atendente (`lord-server`) passa os documentos por uma fresta, mas nunca segura a chave. Só sai o que você pede para ver, um item por vez.

[[diagram:vault]]

## O que ele faz

- **Itens para tudo:** sites, cartões, Wi-Fi (com um QR code para entrar pelo celular), servidores e chaves SSH, licenças com seus arquivos, documentos de identidade com fotos, carteiras de cripto com um aviso extra, notas seguras. Dezesseis categorias de fábrica, mais as suas, em árvore, com tags.
- **Códigos 2FA** (TOTP e HOTP) com contagem regressiva ao vivo. Dá para adicionar um a partir de uma imagem de QR; o segredo nunca sai do `lord-vault`, e a janela só recebe o código atual.
- **Um gerador** de senhas e de frases-senha a partir de uma lista de 7.776 palavras.
- **Um relatório de segurança** com senhas fracas, reutilizadas, antigas e vazadas. "Vazada" é verificado **só offline**: contra uma lista incluída de 10.000 senhas comuns e, se você fornecer, um arquivo local de hashes de senhas vazadas. Nada é consultado online; o `lord-vault` não tem rede nenhuma.
- **Importação** de arquivos KDBX (versões 3.1 e 4), de exportações CSV de navegadores e de exportações CSV e JSON de outros gerenciadores, com leitores próprios do LordOS. **Exportação** para uma cópia criptografada, ou para CSV depois de um aviso em vermelho.

[[shot:3]]

## Como você desbloqueia

O cofre tem uma chave aleatória de 32 bytes. Ela nunca é derivada da sua senha. Em vez disso, cada forma de desbloqueio embrulha essa mesma chave:

- **uma senha mestra**, reforçada com Argon2id, com o custo medido na sua máquina para levar cerca de 0,7 s;
- **uma chave de segurança FIDO2** com a extensão `hmac-secret`, pelo cliente CTAP2 próprio do LordOS;
- **um arquivo-chave**, por exemplo num pendrive;
- **uma senha mais um arquivo-chave**, como dois fatores;
- **uma chave de recuperação imprimível** de 40 caracteres.

Vários métodos podem conviver. Por padrão, o cofre se tranca sozinho depois de 5 minutos sem uso, quando você bloqueia a tela e quando troca de usuário.

[[shot:1]]

## Como ele protege seus segredos

**O arquivo.** Um único arquivo `.lvault`, criptografado com XChaCha20-Poly1305. O cabeçalho é autenticado junto com o corpo, então alterar qualquer byte, trocar um método de desbloqueio ou truncar o arquivo é detectado. A suíte de testes inverte cada byte de um cofre e confere se cada alteração é pega: 1.165 de 1.165. O salvamento é atômico, com um `.bak` da versão anterior.

**O processo.** O `lord-vault` é iniciado pelo `lord-server` a partir de um caminho fixo e sem argumentos, e se tranca antes de ler qualquer coisa: sem rede, sem sockets novos, sem executar programas, sem arquivos além da pasta do cofre que ele recebe já aberta. Ele não pode ser depurado nem ter a memória despejada por outros processos do seu usuário, e os segredos ficam em memória travada (`mlock`), excluída dos core dumps e apagada ao ser liberada.

**A janela.** A própria janela de Senhas roda como um processo em sandbox próprio (`lord-server --app passwords`), fora do JavaScript do desktop. Os valores revelados nunca entram na memória do desktop. As listas mostram títulos e nomes de usuário, nunca segredos; um valor só trafega quando você clica em revelar, copiar ou editar.

**A tela.** A janela de Senhas é protegida: sai como um quadro cinza com um cadeado (preta até a 0.8.9.5) em capturas de tela, gravações de tela, na área de trabalho remota e, desde a 0.8.8.8, no compartilhamento de tela ou de uma janela com apps Linux.

**A área de transferência.** Um segredo copiado fica fora do histórico da área de transferência, é marcado como sensível para os apps Linux que respeitam essa convenção e é apagado depois de 30 segundos (configurável), se ainda estiver lá.

[[shot:2]]

## Seu cofre em um arquivo seu (desde a 0.8.10.5)

O Senhas pode guardar o cofre em um arquivo `.kdbx` padrão, na pasta que você escolher, em vez da pasta do LordOS.

- **Outros gerenciadores de senhas o abrem** com a sua senha. Uma chave de segurança, um arquivo-chave e a chave de recuperação continuam abrindo no LordOS.
- **As mudanças de outro programa ou de outro computador são unidas,** na hora se o Senhas estiver aberto e ao desbloqueá-lo se estava bloqueado. Se os dois lados mudaram o mesmo item, você escolhe, e a outra versão fica no histórico. Nenhum relógio decide, então um computador com a data errada não desfaz nada.
- **Uma segunda cópia deixada por um serviço de sincronização** pode ser unida quando você a escolhe. Essa cópia não é alterada nem apagada.
- **O cofre de hoje continua igual até você convertê-lo.** O arquivo novo é comparado item por item antes de ser usado, e dá para voltar atrás.
- **Se o disco não está conectado**, ele avisa, e as suas mudanças esperam aqui, cifradas.
- **Nenhum outro app do LordOS pode tocar no arquivo,** e os apps Flatpak não podem abrir a pasta onde ele está, então um que a sincroniza o deixa de fora. O melhor é uma pasta só para o cofre. Os outros programas de Linux que você executa podem lê-lo ou apagá-lo, como qualquer arquivo seu; sem a sua senha, não conseguem abri-lo.

Os arquivos novos são KDBX 4.1 com AES-256 e Argon2id. Nos nossos testes, outros quatro programas e bibliotecas os abriram, alteraram e salvaram. Ainda não foi testado nenhum app de celular nem uma chave de segurança real.

**Um arquivo que você já tem continua como está** (0.8.10.6, em desenvolvimento). Ele mantém a versão, a criptografia e o que outros programas guardaram nele; mudar uma coisa em um item não toca no resto, nem nos códigos de dois fatores. Na 0.8.10.5, qualquer mudança em um item podia deixar o código dele em uma forma que alguns programas não mostram; a 0.8.10.6 o devolve ao lugar sozinha. [O que funciona com cada programa, e o que não funciona](https://github.com/lordbasex/LordOS/blob/main/docs/PASSWORDS-COMPAT.md).

As chaves privadas do E-mail ficam em um cofre pequeno próprio do LordOS, então não estão no `.kdbx`: se você levar só esse arquivo para outro computador, exporte essas chaves à parte.

## Vários cofres (em desenvolvimento)

Um seu, um do trabalho, um da família: cada um é um arquivo próprio, com sua própria senha e suas próprias chaves.

- **Cada um abre e bloqueia por si,** e até oito podem ficar abertos ao mesmo tempo. *Bloquear todos* bloqueia todos juntos.
- **Adicione um que você já tem.** Um `.kdbx` feito com outro programa é aberto onde está, e adicioná-lo não muda nem um byte dele.
- **Se você tem um cofre só, nada muda:** os outros aparecem só quando você adiciona um.
- **O nome, a cor e o ícone** são escolhidos em *Ajustes dos cofres…*, no menu acima da busca. Com o cofre aberto, vão no arquivo dele: os outros programas mostram o nome e os seus outros computadores acompanham. Só adicionar um cofre ou olhar para ele não grava nada.
- **Separados também por dentro.** Cada cofre aberto é um processo próprio que não alcança a pasta de outro nem o chaveiro da sessão.
- **Remover um da lista nunca apaga o arquivo dele.**
- **Clique duas vezes em um `.kdbx`** e o Senhas abre: com esse cofre se ele já está na lista, ou perguntando se você quer adicioná-lo e com que nome. Adicioná-lo não muda nada no arquivo. Em Ajustes → Apps padrão você pode dar esses arquivos a outro programa.
- **Mova um item para outro cofre,** ou copie, com os anexos, o histórico, os códigos de uso único e as chaves de acesso. Ele sai do primeiro só depois que o outro o salvou e leu de novo: um corte no meio pode deixá-lo nos dois, nunca em nenhum.
- **Mantenha um também em uma conta,** para abrir o mesmo cofre em outro computador ou no celular. Você escolhe a conta, para cada cofre separadamente. O serviço recebe o arquivo cifrado e não vê o que há nele. Você sempre usa o arquivo do seu computador, também sem internet, e se ele mudou dos dois lados as alterações são juntadas. Um arquivo chave nunca é enviado. Foi testado com um serviço simulado e com o rclone sobre pastas locais; nenhuma conta real foi testada ainda.

Ainda não foi testada uma chave de segurança real em dois cofres.

## Uma senha e uma chave de segurança juntas (em desenvolvimento)

Um cofre em um `.kdbx` pode pedir as duas, todas as vezes: a senha e um toque em uma das suas chaves de segurança. Só com uma delas ele não abre.

- **O que isso custa, dito antes de você escolher:** nenhum outro programa de senhas conhece esta forma do LordOS, então eles, e os telefones, abrem esse cofre só com a chave de recuperação. Guarde-a bem. Nunca é o que se oferece primeiro.
- **Se um cofre deixa de pedir as duas,** ou aparece uma chave que você não adicionou, um computador que já o conhecia avisa antes de você digitar qualquer coisa. Até você dizer que foi você, dá para olhar e nada é salvo nele.
- **As janelas conhecem sua chave:** se está conectada, se tem PIN ou não tem, com um botão para colocar um. Não leem nenhum número de série.
- **Uma chave que você guarda em outro lugar continua servindo** depois de trocar a senha, a chave de recuperação ou suas chaves: não é preciso tocá-la. Se uma foi perdida ou roubada, *Remover esta chave* a deixa de fora.
- **A chave de recuperação pode ser trocada** quando você quiser, e é dito o que a antiga ainda abre.
- **O que ninguém pode evitar:** uma cópia anterior do arquivo continua abrindo com o que a abria antes.

Foi testado só com uma chave de software: uma real ainda não foi usada.

## O chaveiro do sistema

- **Aberto no login.** O `lord-sessiond` confere sua senha de login, entrega-a uma única vez ao `lord-vault` para abrir o chaveiro da sessão e apaga a própria cópia.
- **Os apps do LordOS** guardam seus segredos com o `keyring` do SDK. Cada app vê só os próprios itens. Para os apps `.lpk` instalados, o `lord-server` define o dono a partir da identidade verificada do app, então um app não consegue se passar por outro. Se um app pede um item de outro app, o sistema pergunta a você antes.
- **Os apps Linux** usam o Secret Service padrão do freedesktop sobre D-Bus, servido por código próprio do LordOS. O Chromium foi testado de ponta a ponta: salvou um login, reiniciou, buscou a chave dele no chaveiro do LordOS e preencheu o login. Desde a 0.8.5 uma sessão iniciada com o computador espera o seu barramento de sessão, então com o login automático o chaveiro do LordOS tem o Secret Service desde o início, e se um app traz o gnome-keyring, só a parte PKCS#11 dele roda; na VM de teste o Chrome então pediu pelo aviso do chaveiro do próprio LordOS.

[[shot:4]]

## No Terminal (0.8.8.6)

- **Preencher a senha que um programa pede.** Quando ssh, sudo, git ou gpg pedem uma senha, uma barra embaixo do prompt oferece seus logins do Senhas (primeiro os daquele host) ou **Digitar**. A senha que você escolhe vai do `lord-vault` ao terminal no código C do `lord-server`, por um canal privado: nunca passa pelo JavaScript, pela tela nem pelo registro da sessão, e só é escrita enquanto o programa ainda está pedindo. A barra aparece quando o terminal está em modo senha (sem eco) e o prompt nomeia uma senha, e diz qual programa está pedindo, então um script que imprime um prompt falso aparece como ele mesmo.
- **Salvar uma senha que você digitou.** Quando você digita ou cola uma senha para ssh, sftp, scp, rsync, mysql, psql, redis-cli, mongosh ou git e o programa a aceita, o LordOS oferece salvá-la, com host, porta e usuário, na categoria certa. Até você responder, ela espera numa página de memória travada que é apagada em toda saída (recusada, Ctrl+C, declinada, salva, fechada, ou após 60 segundos). Sua própria senha de login (sudo, su, passwd, pkexec) nunca é capturada, e nada é capturado enquanto o programa está sendo rastreado.

As duas são exceções aprovadas no regulamento do projeto (`AGENTS.md`), testadas num pseudoterminal real (`build/term-secret-test`, `build/term-capture-test` com 28 verificações, também com ASan e UBSan).

## Em todo o LordOS (0.8.8.7)

- **Preencher e salvar logins em outros apps.** Os campos de senha de Ajustes → Nuvem, o login em pastas compartilhadas do Arquivos e Conectar ao servidor, o Remote Desk e o Bancos de dados têm a 🔑 do Senhas, como o Wi-Fi já tinha. Para um servidor ele lista só as entradas cujo campo de host ou site é exatamente o endereço para onde vai a senha, nunca um palpite a partir de um título nem o nome que uma máquina anuncia na rede local, então um dispositivo não pode tomar o nome de um servidor guardado e receber a senha dele. A senha só sai do Senhas quando você escolhe uma.
- **Salvar o que um servidor aceitou.** Quando um servidor aceita uma senha que você digitou no formulário, o app pergunta se deve salvá-la no Senhas; nada é salvo até você escolher Salvar, e a senha nunca vai para um arquivo ou um log.
- **Copie qualquer coisa e saiba o que aconteceu com ela.** Títulos e notas também têm botão de copiar, um clique direito num item copia qualquer campo ou o código 2FA, e uma senha copiada mostra os segundos que faltam para ser apagada, com Manter. O LordOS diz ao Senhas só se a própria cópia ainda está na área de transferência, nunca o que a área de transferência contém.
- **Colar funciona nos apps isolados.** Mail, Calendário, Contatos, Lembretes e Senhas podem ler a área de transferência uma vez, em até 2 segundos, depois de uma colagem que você pede na janela deles; qualquer outra leitura ainda precisa da permissão.
- **Um ícone novo:** uma chave dourada sobre grafite.
- **Desde a 0.8.8.8, todo campo de senha do LordOS tem um olho e um aviso de Caps Lock:** a tela de login e de bloqueio, Wi-Fi e VPN, o desbloqueio do cofre e do chaveiro, Usuários, E-mail, Bancos de dados, Arquivos e a área de trabalho remota, entre outros. O olho mostra o texto, que volta a ficar oculto quando o campo perde o foco e com Enter; se o campo tem o foco com o Caps Lock ligado, ele avisa. Desde a 0.8.10, os campos secretos mais abaixo não têm olho.

## Campos secretos (0.8.10)

Desde a 0.8.10, a maioria dos campos de senha do LordOS são *campos secretos*: o que você digita vai para uma página bloqueada da memória do próprio `lord-server`, em C, e nunca existe em JavaScript, nem mesmo no código da própria janela. A janela só recebe um identificador e quantos caracteres há; o `lord-server` monta o pedido que o app enviava antes e entrega a senha direto aonde ela vai, então com ela não se alcança nada novo.

- **Onde:** a tela de login e de bloqueio, o instalador e a conta do primeiro início, Ajustes → Usuários e Compartilhamento, o aviso para desbloquear o chaveiro, a frase do Backups, o `sudo` no modo Arquivos do Terminal, os logins de Wi-Fi, VPN e da rede do Arquivos, E-mail e Senhas, Nuvem, Remote Desk, Bancos de dados, as transmissões de rede, um PDF protegido, as senhas e a chave de recuperação de uma máquina, o Imager e o próprio aviso de senha do Mãos.
- **Uma senha guardada também fica fora da vista:** um formulário lista as entradas do seu chaveiro pelo nome, e o `lord-server` lê a que você escolhe direto para o pedido, nunca de volta para o formulário.
- **Colar** (Ctrl+V ou o menu) é feito pelo `lord-server` a partir da sua própria cópia do que foi copiado: um app não consegue puxar a área de transferência para um campo por conta própria, nada secreto é colado enquanto há um agente de IA conectado, e as teclas de um agente nunca chegam a um campo secreto.
- **Sem olho:** mostrar o texto exigiria tê-lo em JavaScript, então um campo secreto não pode mostrar o que foi digitado; o campo de repetição pega um erro de digitação. Alguns campos de senha continuam comuns de propósito e mantêm o olho: o campo de senha próprio de um formulário PDF, os campos do editor do Senhas e uma senha que veio dentro de um endereço de transmissão colado.
- **Limite honesto:** quando não dá para digitar num campo secreto (o teclado na tela, alguém na área de trabalho remota ou uma tela compartilhada, nenhum teclado deste computador), o campo volta a ser um campo de senha comum, que envia o que sempre enviou.

## As perguntas do leitor cético

**Quem pode ler o chaveiro da sessão?** Dentro do LordOS, cada app só os próprios itens, a menos que você compartilhe algum. Pelo Secret Service, a regra de acesso é a do freedesktop: qualquer app Linux da sua sessão que alcance o barramento da sessão pode ler a coleção desbloqueada, como acontece com outros chaveiros de desktop. Os apps `.lpk` isolados não alcançam o barramento.

**O app Senhas pode ler a chave de segurança diretamente?** Não. Usar uma chave de segurança passa pelo aviso da permissão `usb`; depois o `lord-server` abre o dispositivo e o entrega direto ao `lord-vault`. Nem a janela do app nem o JavaScript dela chegam a segurá-lo.

## Limites honestos

- **Chaves de segurança reais não foram testadas.** O caminho FIDO2 foi testado só contra um autenticador em software. Chaves que verificam apenas com leitor de digital embutido, e o protocolo de PIN 2, mais novo, não são suportados.
- **O Secret Service é mínimo:** uma coleção, sem regras de acesso por app, sem avisos de exclusão.
- **A grande área de trabalho do Argon2 não pode ser travada na memória** com o limite padrão do Debian; ela é excluída dos dumps e apagada após cada uso.
- **Algumas variantes de KDBX não são suportadas:** Argon2 versão 0x10, o formato antigo `.kdb` e os arquivos que precisam de uma chave de segurança configurada em outro gerenciador de senhas. Twofish funciona a partir da 0.8.10.6, em desenvolvimento.

## Leia o código

- [server/src/vault/vault.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/vault.c): o processo `lord-vault` e seu sandbox
- [server/src/vault/vfile.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/vfile.c): o formato `.lvault` e os métodos de desbloqueio
- [server/src/vault/smem.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/smem.c): a área de memória travada e apagada
- [server/src/vault/keyring.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/keyring.c) e [server/src/vault/secretsvc.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/secretsvc.c): o chaveiro e o Secret Service
- [server/src/vault/ctap2.c](https://github.com/lordbasex/LordOS/blob/main/server/src/vault/ctap2.c): o cliente FIDO2
- [server/src/sec/brokerkr.c](https://github.com/lordbasex/LordOS/blob/main/server/src/sec/brokerkr.c): o chaveiro para apps isolados
- [apps/passwords](https://github.com/lordbasex/LordOS/tree/main/apps/passwords): o app
- [docs/PASSWORDS.md](https://github.com/lordbasex/LordOS/blob/main/docs/PASSWORDS.md)
