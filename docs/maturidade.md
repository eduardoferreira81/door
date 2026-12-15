# Maturidade por subsistema

Estado inicial pós-integração da Constituição em 14/12/2026. Refere-se ao snapshot de código integrado pelo [PR #2](https://github.com/eduardoferreira81/door/pull/2) e à [auditoria inicial](auditoria-constitucional-1.0.md); não equivale a declaração de release. Atualizar com evidência a cada mudança relevante.

**Escala:** planejado (P); experimental (E); testado isoladamente (I); integrado (G); validado no cenário em VM (V); validado no cenário em hardware físico (H); estável para um escopo declarado (S); maturidade de produção (M). Registrar bloqueios à parte. A coluna indica o nível sustentado pelo cenário citado, não uma nota de qualidade. Nenhum item alcançou H, S ou M nesta auditoria.

| Subsistema | Nível aferido | Evidência e limite | Próxima validação |
| --- | --- | --- | --- |
| Boot UEFI, alocador e mapa de memória | V | CI em QEMU/OVMF e sete suítes de host; boot USB virtual. Não valida mídia ou firmware físico. | Matriz de hardware, entrada, recuperação e memória sob carga. |
| Ring 3, interrupções e escalonamento | V | Fixtures de falha, alternância e preempção. Não prova processos gerais, grupos ou SMP. | Lifecycle confiável, concorrência e exaustão, contagem de recursos devolvidos. |
| IPC, serviços, inventário e auditoria | P | Chamadas de sistema e logs de teste não constituem IPC geral, serviços ou histórico. | Identidade, eventos limitados, instantâneo comum e recuperação. |
| Desktop, Terminal, Calculadora, Arquivos | V | Capturas e interações de QEMU em resoluções padrão e Full HD; dados de boot e FAT16 são reais no convidado; a tela Sistema e o console compartilham os valores de memória do boot. O diário volátil usa resultados próprios, sem expor os códigos internos do executor: saída confirmada (com código), falha, limite de tempo, cessão ou resultado não confirmado. O console registra em separado se a liberação da imagem e a recuperação do alocador de páginas local (base, capacidade e ocupação) foram verificadas; isso não atesta o restante do sistema. O console e a tela Sistema leem cópias limitadas e separadas do diário; cada leitura preserva a ordem e os dados daquela captura. A cópia não é sincronização entre CPUs ou interrupções. O identificador de execução, válido apenas nesta sessão, é reservado antes da entrada em modo usuário. Só a conclusão correspondente publica o registro após a verificação de recuperação. O identificador não é PID nem identidade persistente de aplicativo. O diagnóstico de boot vem do mesmo diário volátil; permanece disponível mesmo após o giro das oito entradas recentes. O painel apresenta a origem e o resultado do último registro observado, com código apenas para saída confirmada, e a quantidade de registros recentes em memória; não é uma contagem de processos ativos. O console mostra o diagnóstico de boot separadamente da lista recente. | expandir a Central somente leitura com eventos reais de início, saída e falha de tarefas; acessibilidade além das ações atuais. |
| FAT16 e disco virtual | V | Leitura limitada por VirtIO legado; nenhuma gravação. | Falha/reconexão virtual; projeto transacional antes de ampliar para escrita. |
| DOORAPP2 / SDK mínimo | V | Fixtures executam e devolvem código e saída. | Contrato versionado com dois clientes independentes; documentação. |
| Win64 / PE32+ parcial | V para fixtures, bloqueado para binários oficiais | Fixtures validadas; SQLite oficial apenas inspecionado, sem execução. | Contratos genéricos e casos equivalentes, aceite apenas com repetição observável. |
| DOS / Win16 / Linux e backends auxiliares | P | Pesquisa; nenhuma entrega integrada. | Estudo comparativo em ambiente autorizado e isolamento. |
| Hardware, drivers e periféricos | V para GOP/PS2/APIC/PCI/VirtIO de VM | VirtualBox: boot observado apenas; entrada não confirmada. Sem Dell físico, VMware ou drivers modernos confirmados. | Matriz por versão, host/convidado e dispositivo; boot de teste sem modificar disco. |
| Segurança, rede e quotas | V no isolamento básico; P para defesa/quotas | NX, permissões de página e falha de usuário nos testes. Sem firewall, antivírus, criptografia ou contabilidade efetiva por app. | Provas separadas de isolamento, encerramento, limite imposto e capacidade apresentada. |
| Instalação universal, atualização e recuperação persistente | P | Nenhuma execução de instalação transacional ou rollback. | Manifesto de leitura, simulação claramente marcada, depois transações reais em VM descartável. |
| Robustez longa e produção | P | CI cobre regressões delimitadas, sem certificação. | Estresse e soak, falhas, interrupção, integridade, latência e hardware documentados. |

**Referência da versão:** [CI do PR #2](https://github.com/eduardoferreira81/door/actions/runs/49228228150), [artefato desktop](https://github.com/eduardoferreira81/door/actions/runs/49228228150/artifacts/16722507095) e [roteiro de reprodução](testar-door.md).

O perfil de laboratório também exercita falha de leitura simulada após escrita parcial da segunda página de uma seção PE, sob pressão no alocador. O teste usa mapeamento e liberação reais no convidado, confere páginas zeradas, tabela de páginas e alocador, e repete o carregamento com sucesso. Não simula defeito físico do armazenamento.

### FAT16: recuperação de leitura no host
O leitor de faixas foi testado com erro injetado no callback de setor do volume
somente leitura. A falha no setor de dados após a cópia de um prefixo devolveu
erro sem tornar o setor parcialmente preenchido válido no cache. Outro handle
manteve seu cache independente. A falha ao buscar uma tabela FAT não fez avançar
o índice. Repetir a mesma leitura no mesmo handle funcionou nos dois casos após
restaurar o callback. A saída de uma leitura com erro deve ser descartada; este
teste não comprova recuperação do dispositivo virtio, falha física, nem mudança
de mídia. A integração QEMU permanece uma prova separada de operação normal.

### Disco virtual: recuperação de um erro EIO no QEMU
O teste do console usa um disco bruto descartável, somente leitura, e
[blkdebug do QEMU](https://www.qemu.org/docs/master/devel/testing/blkdebug.html)
para retornar EIO uma única vez no setor de teste. Exige erro sem exibir
payload, leitura normal de outro setor, nova tentativa no setor afetado com
os bytes exatos e imagem final idêntica à inicial. O firmware e a ISO não
passam pelo injetor. Esta prova não cobre reconexão, falha permanente,
time-out de DMA, recuperação de mídia física ou escrita. Os testes de
FAT16 no host e de leitura FAT16 normal em QEMU continuam separados.

### FAT16: erro de dispositivo durante a leitura de um arquivo no QEMU

O cenário `scripts/console_test.py` deriva do FAT16 descartável o setor do
segundo bloco de `LEIA.TXT` e verifica seus bytes antes de configurar um EIO
único pelo `blkdebug`. Pelo console serial, exige erro de I/O sem imprimir o
prefixo nem o final do arquivo, listagem inalterada, leitura de outro arquivo
e diagnóstico distinto para um nome ausente. A repetição explícita valida o
conteúdo integral, em ordem, e o SHA-256 do disco deve permanecer igual. O
teste separado de volume inválido e a prova de disco bruto continuam ativos.
Esses critérios se limitam a uma falha transitória em dados somente leitura;
não abrangem a prévia gráfica, falha permanente, gravação ou hardware físico.

### Arquivos: retomada da prévia após erro de leitura virtual

O teste gráfico da resolução padrão injeta um EIO único somente nos dados de
`PROJETOS/NOTAS.LOG` em uma imagem descartável. A suíte exige o diagnóstico
visual de leitura, voltar à mesma lista e seleção (comparação de pixels) e
reabrir explicitamente a prévia com texto e metadados verificados. A leitura
prévia de outro arquivo e a comparação final do SHA-256 continuam na suíte.
As capturas mostram erro e recuperação no QEMU; não há gravação, recuperação
automática, teste de persistência ou validação em hardware físico.

A mesma suíte inclui um EIO persistente no setor de dados de
`ARQUIVO/ANTIGO.TXT`, separado da falha única de `NOTAS.LOG`. Exige duas
tentativas explícitas com o mesmo diagnóstico, que Esc permita fechar a
prévia e Arquivos, e que Sistema abra pelo menu Iniciar em seguida.
O cenário sem volume continua separado. EIO retornado pelo dispositivo não
equivale a dispositivo desconectado ou I/O sem resposta.

### Arquivos: diagnósticos de montagem

Arquivos distingue disco virtual indisponível de um setor inicial legível
sem FAT16 compatível e de falha de leitura ao montar. Não exibe `D:/` antes
de montar o volume. A CI verifica as três apresentações em QEMU, a saída
com Esc, o acesso a Sistema e a integridade das duas imagens descartáveis.
O estado indisponível também pode significar interface não suportada:
não confirma ausência física. Não há reparo ou gravação.

O cenário transitório usa FAT16 válido em um disco descartável. O primeiro
acesso ao último setor declarado do volume falha; fechar e reabrir Arquivos
deve montar o mesmo volume, voltar a mostrar `D:/`, listar o arquivo
sintético selecionado e abrir sua prévia. O teste verifica o SHA-256 depois
da execução. Não há remontagem automática, reparo ou gravação.

A leitura da raiz ocorre depois da montagem. A CI compara um disco com EIO
persistente no primeiro setor do diretório raiz com outro disco FAT16
realmente vazio. Ambos conservam `D:/`; só o segundo mostra “PASTA VAZIA”.
O primeiro não expõe linhas incompletas e registra a falha de leitura da
raiz separadamente na serial. Nos dois casos Esc fecha Arquivos, Sistema
continua disponível e o disco conserva seu SHA-256.

A CI também injeta uma falha transitória na leitura dos dados de uma
subpasta. Valida o aviso gráfico, a distinção na serial e a volta à mesma
seleção pelo teclado, com tela anterior idêntica. A reabertura explícita
lista a subpasta e abre o arquivo de teste sem alterar o disco virtual.

### Histórico gráfico de execução

Em **Sistema**, `H` abre os oito registros recentes disponíveis na RAM,
um por vez. Use ↑/↓ para percorrer os registros e Esc para voltar.
O código de saída aparece apenas em saídas observadas. O resultado da
execução e a verificação da recuperação de páginas do carregamento
são separados. O identificador vale na sessão de boot e não é PID.
A seleção é relativa à ocorrência mais recente; o painel não é uma
lista de processos ativos, não modifica tarefas e não grava em disco.
O teste gráfico de laboratório percorre quatro registros observados
em boot de VM e verifica os rótulos, os valores e a volta ao painel.
