**Desde a 0.8.0; o modo Avançado e o redimensionamento no Discos, desde a 0.8.10; o Avançado num disco em branco e em tabelas do cfdisk, fdisk ou sfdisk, desde a 0.8.10.1.**

## Em poucas palavras

A ISO live inicia o LordOS de um pendrive sem mexer nos seus discos, e o instalador dela o coloca num disco quando você estiver pronto. Você escolhe como: apagar um disco inteiro, adicionar o LordOS ao lado do que já existe ou, desde a 0.8.10, abrir **Avançado** e decidir cada partição. Seja qual for a escolha, o instalador primeiro mostra a lista exata do que vai escrever, em ordem, e não escreve nada até você tocar Instalar e confirmar.

Pense numa empresa de mudanças que primeiro percorre a casa com você: anota quais cômodos ficam como estão, quais são esvaziados e o que vai para onde, e você assina essa lista antes que uma única caixa saia do lugar.

## Três formas de instalar

- **Apagar o disco.** O LordOS ocupa o disco inteiro. Você confirma, com o disco nomeado, antes que qualquer coisa seja escrita.
- **Ao lado do que existe.** O LordOS vai para o maior espaço livre do disco como uma partição nova, e cada partição existente fica exatamente como estava. Desde a 0.8.8 num computador iniciado por UEFI; desde a 0.8.10, também num iniciado em modo **BIOS legada**, num disco GPT: o GRUB vai então para o primeiro setor do disco e para uma partição de boot BIOS de 1 MB, e os dois são salvos antes e restaurados se algo falhar. Desde a 0.8.10.3, em UEFI: uma cópia do carregador de boot do LordOS vai também para a pasta de reserva do firmware, `EFI/BOOT`, só quando essa pasta não existe, assim o computador continua iniciando o LordOS se a entrada de boot dele se perder; o `EFI/BOOT` de outro sistema nunca é tocado.
- **Avançado** (desde a 0.8.10). Você escolhe quais partições o LordOS usa, apaga, formata ou cria.

## Avançado: comece de um modelo e mude o que quiser

O Avançado pode começar de um modelo que preenche a lista para o espaço que você escolheu (uma área livre, uma partição ou o disco inteiro):

- **Simples**: `/` usa todo o espaço, com um arquivo de swap.
- **/home separado**: `/` para o sistema, `/home` para os seus arquivos, e swap.
- **Servidor**: `/`, swap, `/var/log`, `/home` e `/var/lib` em partições próprias.

Ou comece com a lista vazia. Nos dois casos, depois cada linha pode ser mudada: o tamanho, o ponto de montagem (de uma lista fixa: `/`, `/boot`, `/boot/efi`, `/home`, `/var`, `/var/lib`, `/var/log`, `/srv`, `/opt`, swap e boot BIOS), o sistema de arquivos (**ext4**, **XFS** ou **Btrfs**, cada um com uma nota de uma linha), se uma `/home` existente mantém os arquivos. Um modelo é só uma forma de preencher a lista: o que é enviado é um plano comum, e a parte do instalador que roda como root o verifica como qualquer outro.

## Um disco em branco, e tabelas de outras ferramentas

Desde a 0.8.10.1, um **disco em branco** (um disco novo, ou o de uma máquina virtual nova, mostrado como "vazio (sem partições)") também tem o Avançado e seus modelos, não só Apagar. O instalador parte de uma tabela de partições GPT nova (nunca MBR) com o disco inteiro livre, acrescenta a partição EFI no UEFI ou a pequena partição de boot BIOS na BIOS legada, e escreve a tabela e as partições num só passo. Antes, o lado root confere que o disco está mesmo em branco, e se algo falhar o deixa em branco de novo.

Também desde a 0.8.10.1 são aceitos os discos particionados com **cfdisk, fdisk ou sfdisk** (GitHub [#361](https://github.com/lordbasex/LordOS/issues/361)): antes eram recusados com "a tabela de partições tem problemas". Em todo o resto a verificação é igualmente rigorosa, e quando uma tabela realmente não está sã o instalador agora diz qual verificação falhou: o disco não pode ser lido, um cabeçalho está danificado, o disco foi aumentado depois de particionado, e assim por diante. Uma partição FAT que ficou com o tipo "Linux filesystem" (o padrão do cfdisk) é apontada como o problema: mude o tipo dela para **EFI System** na sua ferramenta de partições e abra o instalador de novo.

## Quais Macs com Intel (em desenvolvimento)

A próxima versão, depois da 0.8.10.5-beta, busca funcionar na maioria dos Macs com Intel e processador de 64 bits, de 2006 a 2020 e sem chip T2. **A maioria não foi testada por ninguém.** De 115 modelos, o projeto não testou nenhum num Mac de verdade; houve quem relatasse que o LordOS funciona em três (MacBookAir4,2, #694; MacBookPro11,4, #136; MacBookPro12,1, #155), e um relato diz que um quarto, MacBookPro7,1, trava ao iniciar pelo pendrive (#383). O resto deveria funcionar em parte ou por completo, a julgar pelos chips.

- Para iniciar: segure **Option** ao ligar o Mac e escolha o pendrive.
- Os Macs com **chip T2** (o iMac Pro e quase todos a partir de 2018) estão planejados para mais adiante. Os que têm Core Solo ou Core Duo, de 2006, não podem usar o LordOS.
- O mínimo são 4 processadores, contados como o sistema os conta (2 núcleos com 4 threads bastam), e 4 GB de memória. 84 dos 115 modelos chegam lá, mas 16 deles têm chip T2 e ainda não podem ser usados. [Confira o seu: todos os Macs com suporte e o que cada um precisa](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-SUPPORT.md) (em inglês).
- Se você tem um, precisamos que teste e nos conte. Verificamos o LordOS em máquinas virtuais e com testes automáticos; se tudo funciona num Mac de verdade, só o seu pode dizer. Se o LordOS iniciar, use **Informações do sistema → Relatório → Compartilhar no GitHub**; se não iniciar, abra um [relato de erro](https://github.com/lordbasex/LordOS/issues/new?template=bug_report.yml) com o modelo e o que você vê. Os chips e os drivers de cada modelo estão na [lista técnica](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-INTEL.md) (em inglês).

## Computadores de 64 bits com EFI de 32 bits (em desenvolvimento)

Alguns computadores têm um processador de 64 bits e um EFI de 32 bits, o firmware que os inicia: onze Macs com Intel de 2006 a 2008 (iMac5,1, 5,2 e 6,1, MacBook2,1, MacBookPro2,1 e 2,2, MacPro1,1 e 2,1, Macmini2,1, MacBookAir1,1 e Xserve1,1) e alguns PCs e tablets. A ISO atual não inicia neles.

Na próxima versão, a ISO também traz o carregador de 32 bits do GRUB, que inicia o mesmo LordOS de 64 bits, e o instalador coloca esse carregador nesses computadores e o mantém atualizado. Se você quiser instalar ao lado de outro sistema que já tem os arquivos de inicialização onde esse firmware procura, o instalador não mexe neles e diz, antes de gravar qualquer coisa, que ali não é possível. Em todos os outros nada muda. **Não é uma versão de 32 bits:** o LordOS precisa de um processador de 64 bits, e não há nem haverá uma para processadores de 32 bits, nem programas próprios de 32 bits.

Foi testado em máquinas virtuais, ainda não num desses computadores de verdade. Ali, com mais de 2 GB de memória, muitas inicializações paravam por duas falhas do Linux; o LordOS as evita com um ajuste que só esses computadores recebem, e assim 319 de 320 inicializações de teste chegaram à área de trabalho. Se você tem um, [o guia para donos](https://github.com/lordbasex/LordOS/blob/main/docs/ISO.md) (em inglês) diz como testar a partir de um pendrive e o que nos contar.

## MacBook Pro com Touch Bar (em desenvolvimento)

Em quatro modelos (MacBookPro13,2, 13,3, 14,2 e 14,3, de 2016 e 2017), a Touch Bar, com a tecla Escape e as teclas F1 a F12, a câmera e o sensor de luz iniciam com arquivos guardados numa pequena parte do disco, a partição EFI. Se uma instalação a apagar, eles param de funcionar até que o macOS seja instalado de novo e iniciado uma vez.

Na próxima versão, o instalador avisa isso antes de apagar qualquer coisa nesses computadores, oferece primeiro **Ao lado do que existe**, que não mexe nessa partição, e só continua depois de uma confirmação própria. Ainda não foi testado num desses computadores de verdade, então faça um backup antes.

## Som, Bluetooth, Touch Bar e câmera em Macs com Intel (em desenvolvimento)

O Debian não tem um driver para o som de vários Macs com Intel de 2015 a 2019, nem para as teclas da Touch Bar de quatro deles, nem um que sempre inicie o Bluetooth em outros quatro, nem para a câmera FaceTime HD de 15 modelos de 2013 a 2017. Estamos fazendo pacotes opcionais para isso. Eles ainda não estão em nenhuma versão publicada e **não os testamos num Mac de verdade**, só numa máquina virtual com hardware simulado: quem instalar um estará testando, então faça um backup antes e conte para nós como foi. Em qualquer outro computador eles não fazem nada. A câmera também precisa do seu firmware, um arquivo da Apple que o LordOS não tem, não compartilha nem baixa. Os modelos estão em [docs/MAC-DRIVERS.md](https://github.com/lordbasex/LordOS/blob/main/docs/MAC-DRIVERS.md).

## Windows no mesmo disco

Antes de você escolher, o instalador lê o disco, sem escrever nele, e avisa sobre o que poderia custar dados ou impedir o Windows de iniciar:

- uma partição criptografada com **BitLocker** (tenha a sua chave de recuperação);
- um Windows que pode **ligar a criptografia sozinho**;
- o Windows **hibernado ou fechado com Inicialização rápida** (inicie e desligue por completo antes);
- um volume NTFS que **precisa de verificação de disco** (rode `chkdsk` no Windows antes).

Cada aviso nomeia as suas partições e tem a sua própria chave, e Instalar fica desligado até você ler todos. Um estado que o instalador não consegue verificar conta como o aviso, nunca como “está tudo bem”.

## Nada é escrito antes de você ver

- **Um teste a seco.** O lado root verifica o seu plano com cada verificação de uma instalação real e lista cada escrita: a tabela de partições, cada formatação, a cópia, os pontos de montagem, o código de boot, o GRUB e a entrada de boot. Nesse momento nada foi escrito.
- **Nomes digitados.** Cada partição existente que o plano apaga, excluída ou formatada, tem de ser digitada pelo nome, como `sda3`, antes de Instalar ligar.
- **O mesmo disco.** O plano fica preso à tabela de partições que você viu: se algo mudou a tabela desde então, a instalação para antes de escrever.
- **Restaurado se falhar.** A tabela de partições, o primeiro setor do disco e a partição de boot BIOS são salvos antes e restaurados se um passo falhar.

Um USB live feito com o **Ventoy** funciona: o disco que está embaixo do sistema live fica fora dos destinos, e quando um disco está ocupado o instalador diz qual partição e o que a segura (GitHub #333). O sistema instalado também recebe o pacote próprio do GRUB do Debian para o seu firmware, assim as atualizações de segurança do GRUB chegam ao carregador de boot do disco.

## Abra espaço com o Discos

Desde a 0.8.10, o **Discos** pode redimensionar partições em discos GPT: ext4 e NTFS diminuem e aumentam, Btrfs de um só dispositivo diminui e aumenta, e XFS aumenta. **Redimensionar…** mostra o tamanho mínimo e máximo e o que vai acontecer; as mudanças esperam numa lista de mudanças pendentes, e **Aplicar…** primeiro faz um teste a seco que mostra cada comando e cada escrita. Partições com BitLocker são sempre recusadas, e uma partição do Windows hibernada ou não fechada corretamente é recusada dizendo o que fazer no Windows. A tabela de partições é salva antes, e os programas que leem a partição nunca rodam com os poderes do root. Depois de diminuir uma partição do Windows, rode `chkdsk C: /f` uma vez no Windows antes de redimensioná-la de novo.

## Instalações desassistidas

As mesmas opções funcionam sem ninguém no teclado, a partir de um arquivo `lordos-auto.conf`: um plano `manual`, `boot`, `dry_run = yes` para parar depois do teste a seco, e `accept_warnings`, que tem de listar exatamente os avisos do Windows que o disco tem (veja `docs/UNATTENDED.md`).

## O que ainda falta

- O modo Avançado foi verificado pelos seus testes e por uma bancada de testes do instalador em máquinas virtuais (uma BIOS, uma UEFI com Windows, BitLocker e um NTFS hibernado montados para o teste); uma instalação ao lado de um Windows real num computador real ainda não foi relatada. Faça um backup antes.
- O Btrfs é instalado sem subvolumes, e ainda não há criptografia do sistema instalado.
- O redimensionamento do Discos é uma primeira fase: só discos GPT (MBR está planejado), só o fim de uma partição se move, XFS não pode diminuir e FAT não é redimensionado.
- Por enquanto o Secure Boot precisa estar desligado.
- Alguns Macs de 2007 a 2015 têm uma placa Wi-Fi Broadcom que precisa do driver fechado da Broadcom. Em desenvolvimento: a ISO vai trazê-lo e o LordOS vai perguntar antes de instalá-lo, só nesses Macs; ainda não foi testado em um Mac real.
- O aviso para os MacBook Pro com Touch Bar está em desenvolvimento: ainda não está em nenhuma versão lançada e não foi testado num de verdade.
- A inicialização em computadores de 64 bits com EFI de 32 bits está em desenvolvimento: ainda não está em nenhuma versão lançada e não foi testada num de verdade.
