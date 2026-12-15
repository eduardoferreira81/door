# Testar o Door no QEMU

Sistema operacional experimental com kernel próprio, sem kernel Linux. A primeira entrega é uma ISO de teste que inicia via UEFI e executa código do Door depois que o firmware encerra os serviços de boot.

## Testar em Ubuntu 24.04 (máquina de compilação)

```sh
sudo apt-get update
sudo apt-get install -y clang lld xorriso dosfstools mtools qemu-system-x86 ovmf python3 python3-pil
bash scripts/build.sh
bash scripts/smoke.sh
```

A ISO fica em `out/door.iso`. O teste usa QEMU sem rede nem disco persistente, com firmware OVMF. Sucesso exige o marcador `DOOR_KERNEL_READY after ExitBootServices` na serial. O teste confirma que o kernel trocou para a própria pilha de 32 KiB e também exige que o alocador inicial de 16 páginas passe por alocação, reutilização e esgotamento. Ele opera só na região reservada pelo carregador; ainda não gerencia toda a RAM. A tabela inicial de exceções do Door trata dois breakpoints da CPU e retorna ao kernel; o temporizador local do APIC precisa entregar pelo menos três interrupções periódicas, reconhecidas pelo kernel. O teste usa xAPIC no QEMU e não calibra o relógio nem valida hardware real. Esta imagem não serve como instalador.

O kernel registra quantas páginas convencionais o firmware descreveu. A CI compara essa contagem com 256 e 768 MiB de RAM na VM. Além da reserva inicial de 16 páginas, o alocador testa uma região de 64 páginas de RAM convencional abaixo de 4 GiB. O kernel verifica se a região não se sobrepõe a outro descritor e se todas as páginas têm mapeamento de escrita por identidade antes de acessá-las.

O Door copia as estruturas de paginação do OVMF para uma reserva própria de 2.048 páginas e ativa a nova raiz. As traduções de boot e seus atributos são preservados, mas nenhuma tabela do firmware permanece ativa. O teste valida leitura e escrita pela primeira página virtual de 4 KiB. A CI também executa um programa mínimo em ring 3 com raiz de paginação separada, código somente leitura/executável, pilha não executável e páginas do kernel restritas. O programa verifica que entra com registradores gerais zerados e estado x87/SSE inicializado. O kernel restaura seu próprio estado ao retornar. Este teste ainda não oferece carregamento de programas externos nem suporte a estado vetorial estendido.

A ABI experimental usa `int 0x44`: `RAX=0` consulta a versão, `RAX=1` devolve o valor de 64 bits de `RDI`, e outros números retornam `-38` em `RAX`. A CI verifica os três casos, com retorno ao mesmo programa. A chamada não aceita ponteiros e só fica habilitada durante o teste.

O escalonador cooperativo de teste alterna duas tarefas com espaços de endereçamento separados. As tarefas cedem a vez um número diferente de vezes e confirmam a preservação de registradores gerais, flags, SSE e pilha. Outro cenário derruba uma tarefa agendada com uma instrução inválida e verifica que a outra termina normalmente. O temporizador APIC também interrompe duas tarefas que não cedem a vez. O teste confirma que o Door retoma cada tarefa no ponto em que parou. A mesma fila alterna uma tarefa interrompida pelo temporizador e outra que cede a vez. Em imagens de teste separadas, a CPU precisa negar leitura de uma página reservada ao kernel e execução da pilha de usuário. O kernel encerra apenas a tarefa que sofreu falha de página, instrução inválida ou divisão por zero, libera seus quadros e executa outro programa em ring 3. Essas falhas no próprio kernel continuam fatais.

A CI também inicia três imagens exclusivas de teste para verificar exceções reais da CPU (#UD, #NP e #PF). O teste #PF exige que a página seguinte à do novo mapeamento continue inacessível e confirma o endereço em CR2. O Door registra o vetor, o código de erro e o endereço da instrução pela serial, depois interrompe a execução. A ISO normal não provoca essas falhas. O Door carrega GDT e TSS próprias. A pilha de emergência de 16 KiB está configurada para falha dupla; a CI confirma a troca de pilha com uma interrupção de teste, sem provocar uma falha dupla.

## Imagem USB para teste em VM

No mesmo ambiente de compilação, instale também o pacote `gdisk` e rode:

```sh
bash scripts/build.sh
bash scripts/build_usb.sh
DOOR_BOOT_MEDIA=usb DOOR_SMOKE_LOGDIR=out/usb bash scripts/smoke.sh
sha256sum -c out/door-usb.img.sha256
```

O arquivo `out/door-usb.img` usa GPT e uma partição EFI FAT32 com o executável de boot removível x86-64. A CI usa esse mesmo arquivo como único dispositivo de boot USB, em modo somente leitura, e confere seu hash depois. O teste não usa pendrive, disco interno nem firmware com Secure Boot ativo. A imagem ainda não foi validada no Dell e não é instalador.

## Primeira tela do perfil padrão

A imagem padrão desenha a marca Nexus Flow depois que o Door assume o framebuffer UEFI. O console de diagnóstico continua disponível pela serial, mesmo se o framebuffer não for compatível. [Captura do boot no QEMU](https://github.com/eduardoferreira81/door/actions/runs/48459826305/artifacts/16359568760) · [Composição vetorial do boot](../assets/branding/boot/nexus-flow-preview.svg). A captura antiga da primeira tela está preservada como [registro histórico](door-first-frame.png).

## Testar o desktop nativo

Execute na raiz do repositório, no mesmo ambiente de compilação. O Pillow só é usado no build e na verificação de pixels, não dentro do Door.

```sh
DOOR_CASE=vm_desktop bash scripts/build.sh
/usr/bin/python3 scripts/graphics_test.py --desktop
```

Para testar sem compilar, abra uma [execução aprovada no GitHub Actions](https://github.com/eduardoferreira81/door/actions) que liste o artefato `door-desktop-vm-iso`. O ZIP contém a ISO do desktop usada no teste e a soma `SHA256SUMS`, verificável com `sha256sum -c SHA256SUMS` na pasta extraída. O download exige login no GitHub e expira em sete dias. Use como CD/DVD de uma VM UEFI, não como instalador.

O teste inicia a ISO em uma VM sem rede, verifica interação pelo teclado e mouse virtuais e salva capturas em `out/vm_desktop/`. A interface gráfica é um perfil experimental separado do boot padrão. A tela **Sistema** mostra a resolução efetiva do framebuffer e a RAM convencional declarada no mapa UEFI de boot, que não é a RAM livre no momento. Os dois cartões inferiores mostram a capacidade do alocador convencional e os quadros próprios usados pela paginação inicial, em páginas de 4 KiB. O console (`mem`) e a tela leem o mesmo registro de boot; esses números não medem consumo por tarefa nem cotas. O teste gráfico compara os quatro números renderizados com o registro serial e com as dimensões da captura.

O [wallpaper Nexus Flow Full HD](../assets/branding/wallpapers/nexus-flow-fhd.jpg) é incorporado em 1920×1080, com cores de 24 bits e recorte central. O boot usa a composição original 1280×720. O logo da interface vem do PNG transparente aprovado, sem redesenho. As imagens são preparadas no build; o kernel não precisa interpretar JPEG, PNG ou SVG.

**Histórico em Sistema:** abra com `H` e volte com `Esc`. Use as setas para
percorrer a sessão, `Home` para ir ao registro mais antigo ainda retido e
`End` para ir ao mais recente. A vista é somente leitura e mantém no máximo
oito resultados recentes em RAM. O diagnóstico de boot tem um cartão próprio:
continua visível quando a entrada original deixa esse histórico.

**Full HD opcional:** `DOOR_CASE=vm_desktop_fhd bash scripts/build.sh` gera `out/vm_desktop_fhd/door.iso`. O Door solicita 1920×1080 se o firmware UEFI anunciar um framebuffer compatível. Se não houver esse modo, mantém o modo anterior. Em QEMU, `/usr/bin/python3 scripts/graphics_test.py --desktop-fhd` verifica a resolução da captura, a tela Sistema e entrada PS/2. Não muda a escala dos elementos da interface nem configura o monitor do computador hospedeiro.

**VirtualBox:** selecione Mouse PS/2 nas configurações da VM. O Door prepara diretamente o teclado e o mouse PS/2; ainda não há suporte a Tablet USB. O boot já foi observado em VirtualBox, mas a interação deste build precisa ser confirmada também nessa VM. A visão geral mostra se teclado ou mouse não responderam durante o boot, mesmo sem conseguir clicar ou digitar. A tela Sistema mostra os dois estados. “Detectado” confirma a inicialização, não que a VM já capturou o teclado e o mouse.

- **Super** (tecla Windows), **F1** ou o símbolo Nexus Flow abrem o menu Iniciar, mesmo com um aplicativo em foco. **M** também abre no desktop sem janela em foco. Use ↑/↓ ou Tab/Shift+Tab para navegar, Enter para abrir e Esc para fechar o menu.
- **F2** abre ou restaura o Terminal; **F3** faz o mesmo com a Calculadora.
- **Teclado numérico PS/2:** Num Lock começa desligado no Door. Aperte uma vez para digitar números; desligado, o bloco assume funções de navegação quando disponíveis. Os operadores e Enter do bloco funcionam nos dois modos. A Calculadora permanece inteira; a tecla de ponto só é texto no Terminal. O LED não é sincronizado nesta prévia.
- No Terminal, **↑/↓** recuperam até oito comandos recentes. Voltar ao comando atual restaura o texto que você já tinha digitado. O histórico não é gravado no disco e some ao reiniciar.
- **F11** ou **Atalhos** no cabeçalho abre o guia de teclado da área de trabalho. **Esc**, **F11** ou **Fechar** volta ao aplicativo anterior, sem alterar seu conteúdo. Em Arquivos, F11 e o botão Atalhos mostram os comandos da lista e da prévia de texto, sem perder a seleção, a posição de leitura ou o tamanho do texto. Feche primeiro o menu Iniciar se estiver aberto.
- **Shift+Page Up/Page Down** revisitam até 64 linhas de saída que já saíram da tela. **Shift+Home** salta para a linha mais antiga ainda guardada e **Shift+End** volta à saída atual, sem editar o comando. A barra ciano aparece enquanto você está lendo linhas antigas. Digitar ou receber nova saída volta ao final; fechar o Terminal descarta o histórico da saída.
- **F4** minimiza a janela em foco, **F5** alterna entre as janelas visíveis e a área de trabalho e **F6** alterna a janela em foco.
- **F7** entra no modo de mover a janela em foco. Use as setas para mover, **Home** para centralizar e **Page Up/Page Down** para ir às bordas superior e inferior; **Enter** ou **F7** confirma. **Esc** ou um clique cancela o movimento sem fechar a janela.
- **F8** ou o botão de dois painéis na barra inferior coloca Terminal e Calculadora lado a lado, sem trocar o foco. Funciona com as duas janelas visíveis e espaço suficiente na tela.
- A barra inferior traz uma janela à frente, restaura uma minimizada ou minimiza a janela que já está à frente. O botão mais à direita faz o mesmo que **F5**.

## Abrir o console do Door

Depois de compilar a ISO no ambiente de build, execute `bash scripts/run.sh`. No prompt `door>`, use `help`, `info` ou `mem`. Com `ls` e `cat README.txt`, você acessa os arquivos incorporados à ISO e mantidos em memória. O arquivo de boot é somente leitura. Em QEMU, `sector <N>` lê um setor de 512 bytes de um disco virtio legado que anuncie somente leitura e mostra seus primeiros 16 bytes. A CI usa um disco sintético descartável. Não há driver de disco físico nem suporte a gravar setores. O comando `pci` lista os dispositivos PCI encontrados pelo kernel e não modifica configurações. Para fechar o QEMU com esse comando, pressione Ctrl+C no terminal. A VM não tem rede nem disco persistente. Esse é um console de diagnóstico pela serial, não uma área de trabalho gráfica.

Em um disco virtual virtio legado somente leitura com FAT16 diretamente no setor zero, `diskls` lista arquivos e pastas. Use `diskls PASTA` para listar uma pasta ou `diskcat PASTA/LEIA.TXT` para ler até 4 KiB de texto. `diskstat PASTA/LEIA.TXT` mostra tipo, tamanho e atributos sem ler o conteúdo; `diskstat` sem caminho consulta a raiz. O teste automatizado cria esse disco separadamente da ISO, com um arquivo que atravessa vários clusters. O leitor ainda não suporta partições, nomes longos ou outros formatos. Caminhos são relativos à raiz, com até quatro componentes curtos, sem `..`. Para detalhes do formato, consulte a [especificação FAT da Microsoft](https://www.pcjs.org/documents/papers/microsoft/MS_FAT_OVERVIEW_103-2000-12-06.pdf).

A variante de teste `DOOR_CASE=vm_keyboard` recebe pelo teclado PS/2 virtual comandos digitados no QEMU; a primeira tecla abre o console gráfico simples. As respostas aparecem na tela e na serial. A CI envia e edita `info` pelo dispositivo virtual e confirma os caracteres em uma captura da tela e testa que a serial continua respondendo. A ISO padrão não sonda esse controlador e não há suporte a teclados físicos.

## Inspeção de executáveis PE x64

`peinfo PASTA/PROBE.EXE` lê apenas os primeiros 4096 bytes de um arquivo no FAT16 e, se reconhecer o cabeçalho PE32+ AMD64, mostra o subsistema, as seções, a entrada, o tamanho do arquivo e o tamanho declarado dos diretórios de importação e relocação. A CI usa um arquivo de console PE produzido por `lld-link` maior que 4 KiB e confere também a rejeição de um cabeçalho truncado. `peimports PASTA/IMPORT.EXE` lê as tabelas e nomes por posição no FAT16, sem carregar o arquivo inteiro. Inspeciona até 16 DLLs e 192 importações por nome ou ordinal, e exibe as primeiras 64. `pecheck PASTA/IMPORT.EXE` conta os nomes que o laboratório oferece e os ausentes, exibindo até os oito primeiros ausentes. Nenhum dos dois confirma que o executável pode rodar nem carrega DLLs ou executa código. Referência: [formato PE da Microsoft](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format).

## Programa externo de teste

A variante de VM `DOOR_CASE=vm_user_file` inclui `run APPS/OK.APP`. O arquivo vem de um disco FAT16 virtual somente leitura e é compilado à parte com `bash scripts/build_test_apps.sh`; nenhum dos programas de teste é embutido no kernel. O formato interno DOORAPP1 aceita até 4 KiB no arquivo inteiro: oito bytes de assinatura, tamanho de código, deslocamento de entrada e flags zero (três campos de 32 bits em little-endian), seguidos de código x86-64 independente de posição. O kernel copia o código para uma página somente leitura/executável e inicia a tarefa em ring 3, com pilha separada não executável e uma única fatia do temporizador. A CI verifica um programa válido, um arquivo malformado, uma falha da tarefa, um prazo excedido e uma nova execução após esses casos. A extensão DOORAPP2 acrescenta dois campos de 32 bits (dados inicializados e área inicialmente zerada, BSS). Os primeiros bytes dessa página vêm do arquivo, após o código; o restante começa em zero. Código, pilha e dados ficam em páginas distintas. Os dados são graváveis, não executáveis e separados da pilha por uma página não mapeada. A CI executa `DATA.APP` duas vezes para checar os valores, a gravação e a limpeza entre execuções. Apenas nessa variante, o programa pode chamar `int 0x44` com `RAX=2` e um byte ASCII em `RDI`. O kernel aceita texto imprimível ou quebra de linha, limita a saída a 96 bytes e só a publica após uma saída válida. A operação retorna `0`, `-22` para byte inválido ou `-28` para limite atingido. Falha ou prazo excedido descartam a saída. `bash scripts/build_c_app.sh` compila `apps/hello.c`, vincula a entrada e empacota `HELLOC.APP` para a mesma VM. A função `door_main` retorna um inteiro que o código de entrada entrega em `EDI` ao encerrar; o console mostra seu valor sem sinal de 32 bits. O teste confirma texto, dados, limpeza da BSS e retorno 42. O ELF intermediário é apenas um arquivo de compilação; o kernel carrega DOORAPP2. Na mesma imagem, `runpe APPS/DOORPE.EXE` executa um PE32+ **feito para a ABI do Door**. O teste usa uma única seção de código somente leitura/executável no endereço fixo esperado, até 4 KiB no arquivo, e nenhum diretório PE. O kernel não mapeia cabeçalhos ou DLLs, nem implementa Win32, importações, relocação ou TLS. O exemplo imprime texto e retorna 73; a CI também rejeita um arquivo com outro endereço-base. Isso não executa aplicativos Windows comuns. Use esta imagem de laboratório apenas com os arquivos de teste. A ISO e a imagem USB padrão não incluem os comandos de teste.

[Roadmap](../ROADMAP.md)

### Prévia de Arquivos

Na área de trabalho, **F9**, o botão **Arquivos** ou a opção **Arquivos** no menu Iniciar abrem um painel somente leitura. Com um volume FAT16 virtual no primeiro disco VirtIO legado somente leitura, o painel lista nomes curtos e tamanhos em bytes. Use ↑/↓ para percorrer a lista, Page Up/Page Down ou os botões **Anterior** e **Seguinte** para navegar por páginas e Home/End para ir às extremidades. A–Z seleciona o próximo nome curto com essa inicial, voltando ao começo da lista quando necessário; repetir a letra percorre outros resultados. Sem correspondência, a seleção não muda. Enter (ou clique) entra em pastas ou exibe uma prévia de arquivos TXT em UTF-8 (até 1.024 bytes). A fonte compacta mantém os acentos portugueses pré-compostos e mostra `?` para caracteres sem glifo ou sem suporte a composição. O BOM inicial é ignorado; texto malformado e controles não são exibidos. Backspace sobe um nível; Esc fecha o painel. A seleção e a rolagem redesenham apenas o conteúdo do painel, sem redesenhar o papel de parede. Na prévia de texto, use ↑/↓ para rolar por linha, Page Up/Page Down para rolar por tela e Home/End para ir aos extremos do trecho carregado. O cabeçalho da prévia mostra o tamanho total do arquivo em bytes e a data local do FAT16, quando válida. O painel indica o intervalo de linhas visíveis e avisa quando o arquivo ultrapassa os 1.024 bytes da prévia. Esc ou Backspace retorna à lista. O painel não executa arquivos, não escreve no disco, não acessa arquivos do hospedeiro e limita a lista a 48 entradas por pasta e até quatro componentes de caminho. Sem volume compatível, exibe um aviso; a ISO por si só não inclui um disco de dados.

### Histórico de tarefas

O comando `tasks` lê o histórico de diagnóstico do kernel nesta sessão. O
boot registra seu teste ring 3 após a saída e a verificação da liberação das
páginas. No perfil `vm_user_file`, o mesmo histórico recebe os desfechos de
`run` e `runpe` após a recuperação de recursos. Entradas rejeitadas antes do
despacho não aparecem. Ao atingir oito registros, o mais antigo dá lugar ao
novo. IDs são de execuções, não de processos. Não há caminhos, argumentos,
persistência ou lista de atividades em andamento. A tela Sistema mostra o
desfecho do teste de boot se ele estiver no mesmo histórico; sem o registro,
a tela informa explicitamente essa ausência. O teste gráfico em QEMU compara
o texto renderizado e confirma que o boot executou o teste ring 3.

### Recuperação sob pressão de memória

O perfil `vm_user_file` ocupa temporariamente o alocador de laboratório
durante o boot para testar a criação do contexto isolado. De zero até cinco
páginas livres, a criação precisa falhar preservando as páginas que já
estavam reservadas e devolvendo quaisquer páginas alocadas parcialmente.
Com seis páginas livres, o mesmo teste precisa executar em ring 3 e sair
normalmente. Cada tentativa verifica o bitmap e a restauração da raiz de
paginação. Ao final, o bitmap precisa voltar ao estado inicial. A CI exige
o marcador serial `DOOR_TASK_PRESSURE_OK` antes de testar apps no console.
O mesmo teste monta uma imagem Door com dados inicializados e BSS: com seis
páginas livres, o mapeamento de dados falha sem deixar página ou permissão
residual; com sete, é possível conferir o conteúdo, o preenchimento com zeros
e a limpeza da página devolvida. Esse segundo teste não executa a imagem;
a execução do aplicativo com dados é coberta separadamente no console.
O carregador PE também passa por um teste de seção somente leitura, com duas
páginas e conteúdo sintético. Com sete páginas livres no alocador, só a
primeira página da seção cabe; o rollback remove seu mapeamento e a zera.
Com oito, a seção abre por completo, sem permissão de escrita ou execução,
e ambas as páginas são zeradas na devolução. O teste não executa essa seção;
a CI continua testando a execução dos fixtures PE em separado.
Não constitui teste de exaustão da RAM física, concorrência ou hardware real.


### Páginas na abertura de uma execução de laboratório

Em **Sistema → H**, o histórico pode mostrar **Páginas ao iniciar (4 KiB)**.
É a diferença observada na reserva de páginas do laboratório entre antes
do carregamento e antes do despacho, vinculada ao ID do registro. A medição
não inclui páginas já ocupadas pelo kernel, não indica pico de RAM ou cota, e
só é atribuível no fluxo serial atual. O diagnóstico de boot não tem esse
valor. A recuperação continua sendo verificada separadamente, por comparação
da reserva depois da saída, falha ou prazo.

O cenário gráfico `--desktop-lab` verifica a linha nas capturas de
`OK.APP` (6 páginas), falha e prazo, e de `DATA.APP` (7 páginas com dados/BSS).
A suíte de alocação verifica que páginas previamente ocupadas não entram na
contagem, inclusive em uma reserva que cruza dois blocos do bitmap.

No console, `tasks pages` apresenta a mesma medição por ID, sem alterar o
formato de `tasks`. O teste gráfico confere o mesmo registro antes de
fechar Sistema. Ausência de amostragem não é exibida como zero.
