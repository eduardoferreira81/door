# Door: roadmap inicial

**Decisão:** sistema próprio com kernel x86-64, sem kernel Linux. O sistema de compilação e o runner podem usar Linux; o código que inicializa na ISO não depende dele.

| Marco | Entrega | Critério de aceite |
| --- | --- | --- |
| M0 | ISO live mínima e boot automatizado | QEMU/OVMF chega a código do Door após `ExitBootServices`. CI registra tempo, SHA-256 e log. |
| M1 | Núcleo inicial | Primeiro incremento: mapa UEFI validado, alocador de 16 páginas e pilha própria de 32 KiB testados. A tabela inicial de exceções trata um breakpoint e retorna ao kernel. O temporizador local do APIC entrega interrupções periódicas em QEMU. O kernel registra falhas fatais com vetor, código e endereço da instrução, e inicializa GDT e TSS próprias com pilha de emergência. O kernel valida o mapa UEFI e usa uma região separada de 64 páginas de RAM convencional. O kernel copia a hierarquia inicial de paginação para memória própria e testa um mapeamento novo de 4 KiB. Depois: expandir essa reserva para múltiplas regiões e definir mapeamentos independentes para processos. |
| M2 | Sistema mínimo | Primeiro programa mínimo em modo usuário, com memória separada e retorno ao kernel testados em QEMU. A primeira chamada de sistema retorna a versão da ABI, um valor escalar ou erro para uma operação desconhecida. Falhas de página, instrução inválida e divisão por zero encerram apenas a tarefa de usuário afetada. Duas tarefas já se alternam por escalonamento cooperativo; uma pode terminar ou falhar sem impedir a outra. O temporizador APIC interrompe e permite retomar duas tarefas que não cedem a vez. A fila de teste combina tarefas interrompidas e cooperativas. O console de diagnóstico interativo responde pela serial e lê o arquivo de boot em memória. O console enumera PCI e lê setores de um disco virtio virtual somente leitura. O console lista e lê arquivos curtos na raiz de um volume FAT16 externo em modo somente leitura. Depois: iniciar a interface gráfica e ampliar os recursos de armazenamento. |
| M3 | Compatibilidade Windows | Escolher três aplicações reais, classificar dependências e provar uma execução em ambiente isolado antes de ampliar escopo. Suporte Win32, gráficos, drivers e anti-cheat não vêm com o kernel. |
| M4 | Transparência e defesa | Listar processos e conexões; regras e quarentena exclusivamente manuais, com auditoria local. |
| M5 | Hardware de referência | Validar em pendrive antes de instalar; testar vídeo, áudio, rede e recuperação do sistema. |

M0 não é uma distribuição nem um sistema de uso diário. Ele não tem drivers, interface, apps Windows, Secure Boot ou instalador. Uma VM comprova o boot, não a compatibilidade com hardware real.
