# Door

Sistema operacional experimental com kernel próprio, sem kernel Linux. A primeira entrega é uma ISO de teste que inicia via UEFI e executa código do Door depois que o firmware encerra os serviços de boot.

## Testar em Ubuntu 24.04 (máquina de compilação)

```sh
sudo apt-get update
sudo apt-get install -y clang lld xorriso dosfstools mtools qemu-system-x86 ovmf
bash scripts/build.sh
bash scripts/smoke.sh
```

A ISO fica em `out/door.iso`. O teste usa QEMU sem rede nem disco persistente, com firmware OVMF. Sucesso exige o marcador `DOOR_KERNEL_READY after ExitBootServices` na serial. O teste confirma que o kernel trocou para a própria pilha de 32 KiB e também exige que o alocador inicial de 16 páginas passe por alocação, reutilização e esgotamento. Ele opera só na região reservada pelo carregador; ainda não gerencia toda a RAM. A tabela inicial de exceções do Door trata dois breakpoints da CPU e retorna ao kernel; o temporizador local do APIC precisa entregar pelo menos três interrupções periódicas, reconhecidas pelo kernel. O teste usa xAPIC no QEMU e não calibra o relógio nem valida hardware real. Esta imagem não serve como instalador.

[Roadmap](ROADMAP.md)
