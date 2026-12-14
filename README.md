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

![Desktop Nexus Flow com a Calculadora e o Terminal em janelas móveis](docs/screenshots/door-two-windows.webp)

*Desktop do Door OS em QEMU, com a Calculadora à frente do Terminal.*

| Sistema | Arquivos |
| --- | --- |
| ![Tela Sistema com resolução, memória de boot e resultado do teste ring 3](docs/screenshots/door-system.webp) | ![Painel Arquivos exibindo uma prévia de texto e sua barra de rolagem](docs/screenshots/door-files-text-preview.webp) |
| Capacidade do alocador, quadros de paginação e diagnóstico de boot. | Navegação FAT16 e prévia de texto somente leitura. |

Capturas reais de 14/12/2026, do [build validado da `main`](https://github.com/eduardoferreira81/door/actions/runs/49282565332) (`41d4743`). As imagens de Sistema e Arquivos foram recortadas para leitura, sem alterar o conteúdo. Veja também as capturas completas em [resolução padrão](https://github.com/eduardoferreira81/door/actions/runs/49282565332/artifacts/16748559605) e [Full HD](https://github.com/eduardoferreira81/door/actions/runs/49282565332/artifacts/16748882794).

## Identidade visual

**Nexus Flow** é a identidade oficial do Door OS. Veja o [painel aprovado](assets/branding/reference/nexus-flow-approved.png), as [variações da marca](assets/branding/logos/), os [wallpapers](assets/branding/wallpapers/) e o [guia de uso](BRANDING.md).

## O que já funciona

A prévia é para experimentar em QEMU, não para instalar no computador principal.

| Área | Estado da prévia |
| --- | --- |
| **Kernel** | Inicializa em UEFI no QEMU e já executa tarefas de teste isoladas. |
| **Desktop** | A prévia nativa tem o wallpaper Nexus Flow, menu Iniciar, Terminal e Calculadora em janelas móveis, teclado e mouse. A tela Sistema exibe a memória convencional, a capacidade do alocador, os quadros de paginação no boot, a resolução e o diagnóstico ring 3. |
| **Arquivos** | Navega em um volume FAT16 virtual somente leitura, com metadados, ordenação e prévia de texto. Não acessa o disco do host. |
| **Win64** | O laboratório roda `.exe` próprios de teste e consulta atributos da unidade FAT16 virtual. O [SQLite CLI oficial](docs/windows-reference.md) ainda não roda no Door. |

## Para onde vai

- **Desktop fácil de usar:** janelas móveis, mais aplicativos nativos e navegação consistente por teclado.
- **Compatibilidade com Windows:** ampliar o conjunto de APIs aos poucos, comprovando o que roda em testes reais.
- **Transparência e controle:** mostrar quais processos usam recursos e fazem conexões. A meta é deixar bloqueios e quarentenas sob controle manual.

A prévia foi validada em **máquina virtual (QEMU)**, não em um PC físico. Para ver o que mudou, consulte o [histórico da main](https://github.com/eduardoferreira81/door/commits/main/); para saber o que já passou nos testes, veja [Actions](https://github.com/eduardoferreira81/door/actions).

Para os atalhos e limites de Arquivos, o procedimento de teste e os perfis experimentais, consulte [Como testar o Door](docs/testar-door.md).
