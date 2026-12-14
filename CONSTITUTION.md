# Constituição do Door OS · 1.0

**Door OS — Your system. Your rules.**

Diretriz estratégica do proprietário, 14 de dezembro de 2026. Esta é a versão de engenharia, organizada nos 38 artigos da diretriz original. Registra obrigações e metas, não declara que elas já estejam implementadas. Em caso de divergência, vale a diretriz original. Consulte a [auditoria de adoção](docs/auditoria-constitucional-1.0.md), o [roadmap](ROADMAP.md) e a [identidade Nexus Flow](BRANDING.md).

## Produto e arquitetura

### 1. Missão
Construir um sistema operacional independente que possa se tornar uma alternativa real ao Windows, conciliando compatibilidade histórica, liberdade, segurança, privacidade, desempenho, robustez, simplicidade e longevidade. O computador pertence ao usuário. O Door não é uma distribuição Linux, um clone do Windows ou uma demonstração como propósito final.

### 2. Autoridade
Esta Constituição orienta arquitetura, dependências, testes, interface e prioridades. O roadmap serve à missão. Preservar o trabalho válido, auditar divergências e corrigi-las progressivamente, sem reescrita indiscriminada.

### 3. Filosofia de produto
O proprietário é a autoridade administrativa máxima. Não esconder atividades deliberadamente nem oferecer controles que não funcionam. Proteger integridade antes de aumentar escopo, preservar software histórico, não exigir serviços externos ou terminal para administrar, absorver a complexidade no sistema e documentar limites e evidências. O hardware trabalha para seu proprietário.

### 4. Referências
Investigar as melhores ideias de Windows, Linux, Android, OS/2 Warp, macOS, BeOS/Haiku, AmigaOS, FreeBSD, QNX e outras fontes: compatibilidade, isolamento, instalação, objetos, multimídia, eficiência, coerência e recuperação. Adaptar princípios sem copiar interfaces, recursos protegidos ou código sem direitos.

### 5. Independência tecnológica
O kernel próprio permanece principal. Não exigir um Windows hospedeiro nem transformar o Door em distribuição Linux. Linux e outros kernels, bibliotecas, emuladores, tradutores, VMs e hipervisores podem ser auxiliares se justificados e administráveis pelo Door, com falhas isoladas, recursos contabilizados, atividade observável, direitos verificados e sem administração manual de outro sistema. Registrar decisões e alternativas. Não reescrever uma tecnologia madura sem razão técnica, econômica ou jurídica.

### 6. Compatibilidade
A meta abrange DOS 16/32, Windows 1.x/2.x/3.x, Win16, 95/98/ME, NT/2000/XP, Vista/7/8, 10/11, Win32/Win64, Windows ARM quando viável, Linux, OS/2 quando viável, apps nativos e outros formatos pertinentes. Investigar EXE/COM/MSI/MSIX e outros pacotes, APIs Win32/NT, COM/OLE/ActiveX, DirectX, DirectDraw/Sound/Input, OpenGL, Vulkan, .NET, runtimes Visual C++, multimídia, jogos e expectativas de armazenamento/configuração. O Door deve selecionar o ambiente adequado de forma integrada, sem exigir DOSBox, prefixos, bibliotecas ou VMs configurados à mão para operações comuns. Usar tradução, emulação, virtualização ou reimplementação legítima. Manter matriz de aplicativos reais com versão, resultado e evidência. Não anunciar universalidade, drivers, DRM ou antitrapaça sem validação nem contornar mecanismos de proteção irregularmente.

### 7. Instalação de aplicativos
Abrir e instalar arquivos locais, mídia, repositórios e fontes externas, com central opcional e operação offline. Identificar formato, arquitetura, runtime, dependências, hardware, origem, assinatura e permissões; resolver dependências por fontes legítimas. Registrar alterações; oferecer atualização, reparo e desinstalação com proteção de componentes compartilhados e escolha sobre os dados pessoais. Não exigir terminal.

## Controle, transparência e defesa

### 8. Door Control Center
Central gráfica unificada, pesquisável e alimentada por uma fonte coerente de dados. Organizar visão geral, apps, processos, serviços, tarefas, inicialização, rede, firewall, antivírus, permissões, privacidade, hardware, drivers, CPU, memória, GPU, armazenamento, energia, usuários, subsistemas, VMs, atualizações, backup, histórico, diagnóstico e recuperação. Exibir o essencial primeiro e detalhes sob demanda.

### 9. Gerenciamento por aplicativo
Reunir origem, editor, versão, assinatura, arquivos, dependências, processos, serviços, tarefas, inicialização, configurações, permissões, rede, uso de CPU/RAM/GPU/VRAM/disco/energia, histórico, atualizações, segurança e ambiente de compatibilidade. Permitir controle por componente ou grupo. Distinguir atribuição comprovada, compartilhada e desconhecida.

### 10. Observabilidade
Registrar localmente eventos relevantes de processos, serviços, tarefas, inicialização, permissões, instalação, configuração, rede, recursos, dispositivos protegidos e segurança, inclusive ações do Door e de subsistemas. Responder o que, quem, quando, origem, recurso, destino e quais controles têm quais efeitos. Separar fato, declaração e inferência; não inventar finalidade. Declarar limites de firmware, hardware, criptografia e virtualização. Permitir pesquisa, exportação, exclusão, retenção e granularidade sem coleta invasiva ou consumo excessivo.

### 11. Soberania sobre recursos
Projetar cotas de RAM, memória virtual, CPU/afinidade/prioridade, GPU/VRAM, banda, I/O, armazenamento, cache, processos, threads, energia e atividade em segundo plano, com perfis e ajuste em execução quando possível. **Limite efetivo** impede exceder o orçamento; **capacidade virtual percebida** informa uma visão coerente (por exemplo, 8 GB e quatro CPUs num host de 32 GB e 16 CPUs). Uma não substitui a outra. Incluir descendentes, auxiliares e compartilhamento. Identificar o não suportado; nunca simular fiscalização.

### 12. Parada e recuperação de atividade
Permitir fechar normalmente, forçar encerramento sem cooperação, suspender/retomar, cancelar, recuperar recursos e reiniciar componentes ou subsistemas. Incluir grupos, serviços e conexões. Confirmar resultado real em vez de apenas sumir com a janela. Preservar operações críticas; quando parada imediata for impossível, explicar por quê e oferecer recuperação.

### 13. Robustez
Tratar isolamento de memória, privilégios, falhas de aplicativos, interface, drivers e subsistemas, exaustão, deadlocks, cancelamento, dados corrompidos, perda de energia, carga longa e atualizações reversíveis desde a fundação. Isolar falhas e reduzir dependências críticas. Não sacrificar integridade por falsa responsividade.

### 14. Administração de emergência
Planejar acesso independente da interface principal, com recursos reservados e caminho confiável sob sobrecarga. Permitir parar tarefas, recuperar memória, administrar conexões, reiniciar interface/serviços, diagnosticar e recuperar ou reiniciar com segurança. Não prometer recuperação de falha grave de kernel/hardware sem reiniciar.

### 15. Segurança integrada
Projetar proteção de memória, privilégios, controle de acesso, assinatura, boot seguro, credenciais, criptografia, firewall, antivírus, defesa comportamental, isolamento, histórico e recuperação. Integrar administração própria à Central. Segurança estrutural permanece ativa; políticas e intervenções são explícitas e administráveis pelo proprietário. Manter bloqueio e quarentena manuais por padrão; automação exige autorização. Isolar software antigo sem reduzir segurança em silêncio.

### 16. Rede
Atribuir, quando comprovável, app/processo/serviço, protocolo, IP, domínio, porta, direção, volume, velocidade, duração, histórico e dispositivo. Prever permissões, cotas, interrupção e controles por origem/destino/serviço. Explicar efeitos, não bloquear arbitrariamente nem alegar acesso a conteúdo cifrado ou finalidade desconhecida.

### 17. Privacidade
Telemetria desligada por padrão; sem coleta não autorizada, anúncios, apps promocionais, conta online ou nuvem obrigatória. IA e integração externa opcionais. Controle local de diagnóstico, retenção, exclusão e revogação de consentimento. Recursos locais continuam utilizáveis offline e após o fim de serviços externos.

## Experiência, distribuição e operação

### 18. Interface gráfica universal
Toda administração deve ter caminho gráfico compreensível. Não exigir comandos, registro interno ou edição manual para tarefas comuns. Pesquisa global por finalidade, sintoma ou nome; navegação essencial, avançada e especialista na mesma experiência. Terminal é opcional.

### 19. Identidade visual
Preservar Nexus Flow e seu ativo oficial. Legibilidade, clareza, responsividade, consistência, acessibilidade, personalização, claro/escuro e escalonamento valem mais que decoração. Investigar objetos e propriedades contextuais, modelos e referências persistentes do Workplace Shell sem copiar a interface.

### 20. Eficiência
Medir boot, latência, repouso, estabilidade sob carga e regressões. Investigar multicore, processadores híbridos, NUMA quando pertinente, cache, compressão/paginação, gráficos acelerados, térmica, energia, suspensão e hibernação. O Door contabiliza seu próprio consumo; não criar serviços permanentes sem benefício demonstrado.

### 21. Hardware
Manter matriz para CPU, chipsets, RAM, SATA/NVMe, USB/PCIe, GPU, áudio, Ethernet/Wi-Fi/Bluetooth, impressão, scanners, câmera, microfone, controles, monitores, toque, mídia e acessibilidade. Priorizar padrões abertos, isolamento e recuperação de drivers; não presumir que drivers de outros kernels rodem diretamente no Door.

### 22. Jogos e multimídia
Investigar DirectX, Vulkan, OpenGL, captura, HDR/VRR, frequências altas, múltiplos monitores, vídeo por hardware, áudio multicanal/profissional/de baixa latência, MIDI, controles, distribuição e perfis de recursos. Cobrir jogos históricos e modernos. Proteções proprietárias não são garantia de compatibilidade.

### 23. Armazenamento
Priorizar integridade, arquivos e partições, compatibilidade de formatos, journaling, snapshots, criptografia, recuperação, backup incremental, histórico, diagnóstico, saúde, busca, compartilhamento e cotas. Nunca executar formatação, exclusão definitiva, reparticionamento ou reparo destrutivo silenciosamente.

### 24. Atualização
Assinaturas e integridade, transações reversíveis, snapshots, histórico, correção de falhas, operação offline e agendamento sob controle do usuário. Não reiniciar inesperadamente. Oferecer recuperação gráfica e preservar dados em reparos/reinstalação quando viável.

### 25. Instalação do sistema
Planejar instalador gráfico UEFI e legado quando pertinente, teste antes de substituir sistema, VM, instalação limpa, multiboot, hardware, criptografia, backup e migração. Nunca alterar partições/dispositivos existentes sem autorização explícita.

### 26. Acessibilidade e idiomas
Integrar teclado, leitor de tela, ampliação, alto contraste, escala de fonte, alternativas ao puramente visual, dispositivos assistivos, ajustes motores, Unicode, formatos regionais e layouts de teclado. Não relegar acessibilidade a uma reescrita futura.

### 27. Ecossistema nativo
Evoluir SDK, APIs, empacotamento, permissões, integração com Central, interface, compatibilidade, automação, depuração, testes e exemplos. Oferecer apps essenciais coerentes sem inflar a base nem depender permanentemente de apps Windows para tudo.

## Engenharia, evidência e governança

### 28. Licenciamento
Separar dependências diretas/indiretas, host e distribuição. Registrar origem, versão, autor, licença, obrigações, modificações e integração. Avaliar MIT/BSD/Apache e GPL/LGPL/AGPL individualmente, inclusive vínculo e virtualização; copyleft não proíbe automaticamente vender. Proibir material vazado, origem desconhecida ou redistribuição não autorizada; usar reimplementação independente e clean room quando necessário. Não definir licença definitiva sem decisão do proprietário e análise adequada.

### 29. Maturidade e testes
Usar estados: planejada, em investigação, experimental, implementada, testada isoladamente, integrada, validada em execução real, estável, bloqueada ou descontinuada. Separar teste de host, fixture no convidado, aplicação real em VM e hardware físico. Progredir de unitários/integração a boot, regressão, desempenho, estresse, longa duração, segurança defensiva, fuzzing, falhas, recuperação, recursos, auditoria e reprodutibilidade. Mocks não provam execução.

### 30. Aceite de implementação
Avaliar necessidade, coerência, segurança, robustez, desempenho, usabilidade, transparência, controle, compatibilidade, licenças, testes, recuperação, manutenção e integração. Não trocar fundamento estável por expansão sem benefício verificável.

### 31. Ciclos autônomos
Investigar, planejar, implementar, compilar, testar, corrigir, documentar, versionar, validar e escolher o próximo passo. Não aguardar autorização para engenharia rotineira. Solicitar intervenção só para credenciais, despesas, publicação/distribuição não autorizada, licença final, decisões comerciais/identidade, mudanças estratégicas irreversíveis, operações destrutivas ou bloqueio realmente externo. Registrar bloqueio e avançar por frente independente. Não prometer execução permanente fora da capacidade real.

### 32. Repositório
GitHub é fonte oficial. Preservar histórico, main funcional, commits rastreáveis, branches de desenvolvimento e documentação sincronizada. Verificar regressões, segurança, CI e artefatos. Não mudar acesso, visibilidade ou propriedade. O fluxo atual usa PR em rascunho; este documento não autoriza merges ou releases.

### 33. Documentação permanente
Registrar arquitetura, compatibilidade, segurança, controle, cotas, observabilidade, usabilidade, hardware, licenças, evidências, roadmap, autonomia e branding em fontes versionadas sem duplicação. Ligar requisitos a código/testes/evidências e listar lacunas.

### 34. Planejamento
Ordenar por dependências: fundação, infraestrutura, experiência, compatibilidade, consolidação e maturidade. As frentes podem caminhar em paralelo quando não põem a base em risco. Atualizar prioridades conforme evidências.

### 35. Auditoria inicial
Antes de mudanças estruturais, mapear repositório, arquitetura, componentes, dependências/licenças, testes e execução. Classificar funcionalidade real, experimental ou simulada; registrar lacunas, riscos, prioridades e adequações. Preservar a base e prosseguir. O ponto de partida está na [auditoria](docs/auditoria-constitucional-1.0.md).

### 36. Melhoria contínua
Investigar sistemas, pesquisa, padrões e necessidades esquecidas. Adotar ideias somente se aumentarem liberdade, segurança, robustez, desempenho ou usabilidade com justificativa concreta. A Constituição não é teto de funcionalidades.

### 37. Relatórios
Relatar o que mudou, foi testado, funciona, não funciona, riscos, decisões, evidências e próximo passo. Não ocultar falhas nem usar porcentagens arbitrárias. Separar implementação, testes, compatibilidade e maturidade.

### 38. Diretriz final
Combinar liberdade, compatibilidade, simplicidade, consistência e alta confiabilidade sem herdar limitações por padrão. A tecnologia serve ao proprietário; a complexidade fica no sistema. A robustez é inegociável.

**DOOR OS — YOUR SYSTEM. YOUR RULES.**
