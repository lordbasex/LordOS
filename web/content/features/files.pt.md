## Em poucas palavras

Arquivos é o navegador de arquivos próprio do LordOS. Tem abas, quatro visualizações (ícones, lista, colunas e galeria), Visualização rápida com a barra de espaço, a Lixeira, etiquetas, busca, arquivos compactados que abrem como pastas, os computadores e pastas compartilhadas da sua rede, pastas remotas por SFTP, FTP e WebDAV, e suas contas na nuvem. Toda mudança no disco passa por `lord.fs`, que só escreve na sua pasta pessoal e nos seus próprios discos.

[[shot:0]]

## Dois painéis lado a lado (desde a 0.8.10.3)

Aperte **F3**, ou escolha **Visualizar → Visualização dividida**, e a janela mostra dois painéis lado a lado. Cada painel tem sua própria pasta, seu próprio Voltar e Avançar, sua própria visualização e sua própria seleção. Uma faixa sobre cada painel diz qual pasta ele mostra, e o painel em que você está trabalhando fica sublinhado com a cor de destaque.

- **Tab** passa para o outro painel e volta. **Shift+Tab** leva você aos botões e campos da janela, e depois Tab os percorre como sempre. Um clique em qualquer lugar do outro painel faz o mesmo, e o item clicado fica selecionado, pronto para arrastar.
- **Arraste** arquivos de um painel para o outro, ou para uma pasta dentro dele. Como em todo o Arquivos, arrastar move e arrastar com ⌥ copia. Em desenvolvimento: para outro disco (um pendrive, uma pasta de rede, a nuvem) arrastar copia, e com Shift move.
- **F5** copia a seleção para a pasta do outro painel e **F6** a move. Os dois também estão no menu Editar e no menu do clique direito de um arquivo, ao lado de **Abrir no outro painel** para uma pasta. Se um nome já existe, o Arquivos pergunta, como sempre.
- Cada janela lembra sua própria divisão.
- Numa janela estreita, como um bloco do Workspaces, os painéis ficam um acima do outro.
- Nos idiomas da direita para a esquerda os painéis trocam de lado, e o texto fica à direita.
- A barra de menus de cada tema mostra os itens novos. Um tema que redesenha o Arquivos com uma skin de app pode ativar e trocar os painéis com as mesmas ações.

As cópias e movimentações entre painéis usam o mesmo motor de cópia que um arrasto, então vêm com as mesmas verificações: uma pasta que o Arquivos só navega diz por que não pode mudar, e o outro painel precisa mostrar uma pasta de verdade. Recentes, a Lixeira, a página Rede e o interior de um arquivo compactado não são pastas para onde se possa copiar.

[[shot:1]]

## Como continua seguro

O Arquivos nunca executa um comando. Copiar, mover, renomear e a Lixeira são chamadas a `lord.fs` verificadas pelo `lord-server`, que recusa as pastas que o sistema lê para iniciar ou instalar algo. A visualização dividida não acrescenta nenhuma permissão nova: o segundo painel usa as mesmas chamadas que o primeiro.
