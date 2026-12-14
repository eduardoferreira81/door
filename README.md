<p align="center">
  <img src="assets/branding/logos/nexus-flow-gradient.svg" width="112" height="112" alt="Nexus Flow, marca oficial do Door OS">
</p>

# Door OS

**Your system. Your rules.**

**Um sistema operacional com kernel principal próprio.**

O Door é um projeto experimental para PCs x86-64 com UEFI. A ideia é construir uma área de trabalho com identidade própria: limpa, fácil de navegar e com mais controle sobre o que roda no computador e trafega na rede.

[**Acompanhar o desenvolvimento**](https://github.com/eduardoferreira81/door/pulls) · [Roadmap](ROADMAP.md) · [Como testar no QEMU](docs/testar-door.md) · [Testes no GitHub Actions](https://github.com/eduardoferreira81/door/actions)

[Constituição 1.0](CONSTITUTION.md) · [Diretriz 1.1](docs/diretriz-engenharia-1.1.md) · [Auditoria inicial](docs/auditoria-constitucional-1.0.md) · [Maturidade](docs/maturidade.md)

O Door não usa Linux nem Windows como kernel principal. Backends auxiliares só serão considerados com isolamento, controle pelo Door e licenciamento verificado.

## Prévia do desktop

![Desktop Nexus Flow do Door OS, com a Calculadora à frente do Terminal](docs/screenshots/door-two-windows.png)

*Captura real do Door OS em QEMU, na [validação da primeira prévia integrada](https://github.com/eduardoferreira81/door/actions/runs/48549796303). É uma prévia para máquina virtual, não uma versão para instalar.*

## Identidade visual

**Nexus Flow** é a identidade oficial do Door OS. Veja o [painel aprovado](assets/branding/reference/nexus-flow-approved.png), as [variações da marca](assets/branding/logos/), os [wallpapers](assets/branding/wallpapers/) e o [guia de uso](BRANDING.md).

## O que já funciona

A `main` contém a prévia testada abaixo. É código para experimentar em VM, não uma versão para instalar.

| Área | Estado da prévia |
| --- | --- |
| **Kernel** | Inicializa em UEFI no QEMU e já executa tarefas de teste isoladas. |
| **Desktop** | A prévia nativa tem o wallpaper Nexus Flow, menu Iniciar, Terminal e Calculadora em janelas móveis, teclado e mouse. A tela Sistema mostra a memória convencional do boot e a resolução. |
| **Win64** | O laboratório roda `.exe` próprios de teste e consulta atributos da unidade FAT16 virtual. O [SQLite CLI oficial](docs/windows-reference.md) ainda não roda no Door. |

## Para onde vai

- **Desktop fácil de usar:** janelas móveis, mais aplicativos nativos e navegação consistente por teclado.
- **Compatibilidade com Windows:** ampliar o conjunto de APIs aos poucos, comprovando o que roda em testes reais.
- **Transparência e controle:** mostrar quais processos usam recursos e fazem conexões. A meta é deixar bloqueios e quarentenas sob controle manual.

A prévia foi validada em **máquina virtual (QEMU)**, não em um PC físico. Para ver o que mudou, consulte o [histórico da main](https://github.com/eduardoferreira81/door/commits/main/); para saber o que já passou nos testes, veja [Actions](https://github.com/eduardoferreira81/door/actions).

No painel **Arquivos** da prévia em desenvolvimento, voltar de uma pasta com a seta para a esquerda, Backspace ou o botão de subir mantém a pasta de origem selecionada e preserva a posição da lista. O botão Raiz ou a tecla / retorna direto a D:/ e mantém a pasta de origem selecionada. A coluna **Modificado** mostra a data local gravada no FAT16, sem conversão de fuso; uma data ausente ou inválida aparece como traço. Um clique na lista só seleciona. Enter, seta para a direita ou o botão Abrir abre uma pasta ou a prévia em texto UTF-8 de arquivos TXT, LOG, MD, CSV e INI, limitada aos primeiros 1.024 bytes, com distinção entre maiúsculas e minúsculas e suporte a pontuação ASCII e acentos do português. A tabulação avança até a próxima marca de quatro colunas. F8 ou o botão Maior alterna o tamanho do texto, mantendo a área de leitura visível. O tamanho escolhido vale também para os próximos arquivos durante a sessão, sem gravação em disco. Setas, Page Up/Page Down, Home/End e os botões Anterior/Seguinte permitem ler o trecho carregado além da primeira tela. Esc, Backspace ou seta para a esquerda volta à mesma seleção. Não há edição, execução de arquivos ou acesso ao disco do host. O volume de teste permanece somente leitura.
