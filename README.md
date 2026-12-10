<p align="center">
  <img src="assets/branding/logos/nexus-flow-gradient.svg" width="112" height="112" alt="Nexus Flow, marca oficial do Door OS">
</p>

# Door OS

**Your system. Your rules.**

**Um sistema operacional com kernel próprio. Sem kernel Linux.**

O Door é um projeto experimental para PCs x86-64 com UEFI. A ideia é construir uma área de trabalho com identidade própria: limpa, fácil de navegar e com mais controle sobre o que roda no computador e trafega na rede.

[**Acompanhar o desenvolvimento**](https://github.com/eduardoferreira81/door/pull/1) · [Roadmap](ROADMAP.md) · [Como testar no QEMU](docs/testar-door.md) · [Testes no GitHub Actions](https://github.com/eduardoferreira81/door/actions)

## Identidade visual

**Nexus Flow** é a identidade oficial do Door OS. Veja o [painel aprovado](assets/branding/reference/nexus-flow-approved.png), as [variações da marca](assets/branding/logos/), os [wallpapers](assets/branding/wallpapers/) e o [guia de uso](BRANDING.md).

## O que já funciona

A `main` contém a prévia testada abaixo. É código para experimentar em VM, não uma versão para instalar.

| Área | Estado da prévia |
| --- | --- |
| **Kernel** | Inicializa em UEFI no QEMU e já executa tarefas de teste isoladas. |
| **Desktop** | A prévia nativa tem o wallpaper Nexus Flow, menu Iniciar, Terminal e Calculadora em janelas móveis, teclado e mouse. A tela Sistema mostra a memória convencional do boot e a resolução. Veja as [capturas em QEMU](https://github.com/eduardoferreira81/door/actions/runs/48532429292/artifacts/16399098248). |
| **Win64** | O laboratório roda `.exe` próprios de teste e consulta atributos da unidade FAT16 virtual. O [SQLite CLI oficial](docs/windows-reference.md) ainda não roda no Door. |

## Para onde vai

- **Desktop fácil de usar:** janelas móveis, mais aplicativos nativos e navegação consistente por teclado.
- **Compatibilidade com Windows:** ampliar o conjunto de APIs aos poucos, comprovando o que roda em testes reais.
- **Transparência e controle:** mostrar quais processos usam recursos e fazem conexões. A meta é deixar bloqueios e quarentenas sob controle manual.

A prévia foi validada em **máquina virtual (QEMU)**, não em um PC físico. Para ver o que mudou, consulte o [histórico da main](https://github.com/eduardoferreira81/door/commits/main/); para saber o que já passou nos testes, veja [Actions](https://github.com/eduardoferreira81/door/actions).
