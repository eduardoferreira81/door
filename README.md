<p align="center">
  <img src="assets/branding/logos/nexus-flow-gradient.svg" width="112" height="112" alt="Nexus Flow, marca oficial do Door OS">
</p>

# Door OS

**Your system. Your rules.**

**Um sistema operacional com kernel próprio. Sem kernel Linux.**

O Door é um projeto experimental para PCs x86-64 com UEFI. A ideia é construir uma área de trabalho com identidade própria: limpa, fácil de navegar e com mais controle sobre o que roda no computador e trafega na rede.

[**Acompanhar o desenvolvimento**](https://github.com/eduardoferreira81/door/pull/1) · [Roadmap](https://github.com/eduardoferreira81/door/blob/door/m0-uefi/ROADMAP.md) · [Testes no GitHub Actions](https://github.com/eduardoferreira81/door/actions)

## Identidade visual

**Nexus Flow** é a identidade oficial do Door OS. Veja o [painel aprovado](assets/branding/reference/nexus-flow-approved.png), as [variações da marca](assets/branding/logos/), os [wallpapers](assets/branding/wallpapers/) e o [guia de uso](BRANDING.md).

## O que já funciona

As novidades abaixo estão na branch [`door/m0-uefi`](https://github.com/eduardoferreira81/door/tree/door/m0-uefi), em desenvolvimento no PR #1. A `main` apresenta o projeto; ainda não é uma versão para instalar.

| Área | Estado da prévia |
| --- | --- |
| **Kernel** | Inicializa em UEFI no QEMU e já executa tarefas de teste isoladas. |
| **Desktop** | A prévia nativa aceita teclado e mouse, tem foco visível e abre um terminal e uma calculadora. O [PR #1](https://github.com/eduardoferreira81/door/pull/1) reúne as capturas. |
| **Win64** | O laboratório carrega e executa alguns `.exe` construídos para teste. O primeiro alvo real é o SQLite CLI, que ainda não roda no Door. |

## Para onde vai

- **Desktop fácil de usar:** janelas móveis, mais aplicativos nativos e navegação consistente por teclado.
- **Compatibilidade com Windows:** ampliar o conjunto de APIs aos poucos, comprovando o que roda em testes reais.
- **Transparência e controle:** mostrar quais processos usam recursos e fazem conexões. A meta é deixar bloqueios e quarentenas sob controle manual.

A prévia foi validada em **máquina virtual (QEMU)**, não em um PC físico. Para ver o que mudou, consulte os [commits do PR](https://github.com/eduardoferreira81/door/pull/1/commits); para saber o que já passou nos testes, veja [Actions](https://github.com/eduardoferreira81/door/actions).
