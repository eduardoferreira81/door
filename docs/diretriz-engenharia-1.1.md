# Door OS · Diretriz complementar de engenharia 1.1

14 de dezembro de 2026. Complementa e não substitui a [Constituição 1.0](../CONSTITUTION.md). Os controles futuros descritos aqui não são funcionalidades entregues.

## Integração responsável

- Integrar mudanças rotineiras sem aguardar autorização repetida, depois de revisão de escopo, CI e testes aplicáveis no head exato, base verde e sem regressões conhecidas ou pedidos de alteração em aberto. Se a base mudou, revalidar a integração. Usar proteção por SHA esperado, respeitar proteções do GitHub e verificar a CI da main após o merge. Não fazer push direto na main.
- Preservar o histórico e um único PR ativo por fluxo quando mudanças afetarem a mesma base; não deixá-lo em rascunho por rotina depois do aceite. Isolar mudanças de alto risco. Publicar uma versão, gastar, mudar licença definitiva, agir sobre hardware/dados reais ou assumir um compromisso comercial continua fora da autorização rotineira.
- Revisão do PR #2: head `38fc93c`, base `ab64303`, sem revisões bloqueantes retornadas; sete suítes GCC/UBSan passaram, diff sem erros de whitespace, Nexus Flow/ativos intactos e [CI pré-merge verde](https://github.com/eduardoferreira81/door/actions/runs/49228228150). Integrado com preservação de histórico em [`ab0aef1`](https://github.com/eduardoferreira81/door/commit/ab0aef142f36c86fb9afd2fcb95dd51079d895ab). A revisão não certifica o SO, a licença ou hardware físico.

## Três frentes, prioridades por desbloqueio

1. **Fundação e robustez:** processos/threads, concorrência, IPC, drivers, memória, escalonamento, armazenamento, recuperação e segurança. A primeira entrega que sustenta as outras é uma identidade de execução confiável, com saída, falha e recuperação verificáveis.
2. **Compatibilidade:** APIs e backends genéricos, do DOS/Win16 ao Win32/64, Linux auxiliar, gráficos, áudio e jogos. SQLite em memória permanece teste reproduzível, não a prioridade central. Um novo recurso precisa justificar-se pelo contrato genérico e ganhar cobertura por fixtures diferentes quando aplicável. [Estratégias comparadas](estrategias-compatibilidade.md).
3. **Experiência:** Nexus Flow, Central, apps nativos, instalação e administração gráfica, acessibilidade, transparência e cotas. Uma interface nunca deve alegar mais do que seu provedor consegue demonstrar. Pode avançar usando dados reais mesmo enquanto outras áreas ainda estão em projeto.

Não impor quotas de esforço iguais entre as frentes. Quando uma área estiver bloqueada, avançar em outra sem sacrificar a fundação.

## Central de Controle: uma fonte, várias vistas

**Modelo conceitual**, não esquema persistente já implementado:

| Grupo | Identidade / relacionamento requerido |
| --- | --- |
| App instalado e versão | ID estável local, origem e ambiente; manifesto de arquivos, dependências e permissões. Diferenciar software identificado de executável avulso e editor autodeclarado de assinatura verificada. |
| Instância, processo e thread | ID de instância de execução mais identidade do boot/geração para evitar confundir PIDs reutilizados; vínculo com app, ancestral ou subsistema quando demonstrado. |
| Serviço, agenda e inicialização | IDs persistentes, unidade responsável, configuração e resultado de execução; vínculos exclusivos, compartilhados ou sem atribuição. |
| Recursos, arquivos e conexões | Medição ou alocação com unidade, intervalo e origem. Responsável observado, declarado ou inferido, com campo desconhecido representável. Não atribuir toda a rede ou o cache compartilhado a um app por conveniência. |
| Eventos e comandos | Eventos versionados de criação, mudança, falha, parada e recuperação. Separar solicitação, aceitação, aplicação e resultado observado de um comando. Retenção e exportação locais e controláveis. |

Primeiro provar ciclo de vida em memória com armazenamento limitado, snapshots honestos e UI gráfica somente leitura. Provar gravação transacional, recuperação e migração antes de manter o histórico em disco. A Central consulta o mesmo inventário que os demais caminhos de administração; não adotar bancos ou contadores separados por tela. Ausência de fonte vira “indisponível”, não zero. A operação administrativa deve validar autorização, efeito e erro, inclusive sob cancelamento e corrida.

## Soberania e robustez

Separar **orçamento efetivo** do **hardware percebido**. Exemplo: em máquina de 32 GB, um perfil de 8 GB deve ter prova de imposição do limite no grupo e prova independente da quantidade apresentada ao aplicativo. Fazer o mesmo para vCPUs, e avaliar CPU/afinidade, GPU/VRAM, rede, armazenamento e grupos. Contabilizar descendentes e serviços compartilhados; não prometer a mesma granularidade em todos os backends. Antes de anunciar parada forçada, confirmar a saída real e a devolução dos recursos; uma janela fechada não basta.

Validar progressivamente exaustão, concorrência, interrupção, duração prolongada, falhas de apps/drivers/subsistemas, integridade e responsividade. Identificar ambientes, repetições, medições e limitações. Uma CI verde não prova segurança ou robustez de produção. Veja a [matriz de maturidade](maturidade.md).

## Proveniência e investigação

Manter o [inventário inicial](auditoria-constitucional-1.0.md#inventário-inicial-de-dependências-e-ativos) e ampliar por artefato, versão, autor, direitos e processo de build. Repositório público não é concessão de licença. Não importar código, ativos, firmware, imagens de convidados ou bibliotecas restritas sem examinar componentes e direitos; não fixar a licença do Door unilateralmente. Novas ideias de OS modernos e históricos entram pela utilidade comprovável e pela decisão documentada, não por semelhança com um produto líder.
