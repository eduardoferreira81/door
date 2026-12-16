# Histórico de execução: contrato proposto de exportação e recuperação

Estado: **exportação local validada em QEMU**. Persistência ainda é proposta, sem mudança no volume ou no comportamento de Sistema.
O histórico atual guarda até oito ocorrências em RAM; o ID só vale no boot.
A vista gráfica e `tasks pages` consultam a mesma medição. A exportação serial exige o comando explícito `tasks export`. Nenhum arquivo é gravado.

## Exportação explícita em memória

- Capturar um único snapshot do histórico e formatá-lo fora da região de
  captura. Se o anel avançar durante a formatação, a saída ainda representa
  aquele snapshot, não uma combinação de duas leituras.
- Formato de diagnóstico V1, curto e versionado. Incluir a ordem da sessão,
  o escopo observado, resultado, código de saída somente se confirmado,
  páginas antes do despacho somente se medidas e estado separado da
  recuperação. Diagnóstico de boot não é tarefa. Ausência de medição não
  é zero; reserva de lançamento não é pico de RAM nem cota.
- Não incluir caminho, argumento, conteúdo, nome de usuário, identificador
  de hardware nem horário civil não verificado. Proteger dados no ponto
  de coleta; não depender de remoção posterior de campos no relatório.
- Usar buffer com limite comprovável e uma representação por snapshot.
  Capacidade insuficiente retorna erro, não uma exportação truncada
  apresentada como completa. Sem upload, arquivo ou serviço em segundo plano.

## Persistência futura: condição para abrir a implementação

Usar backend isolado e descartável de teste antes de aceitar qualquer volume
real. O FAT16 atual permanece **somente leitura**. A exportação em memória
não depende de persistência e não deve passar por dispositivo de escrita.

O candidato persistente precisa de dois slots independentes, versão de
formato, tamanho limitado, geração monotônica, checksum e uma regra de
publicação que não invalide o último slot confirmado. O checksum detecta
corrupção, não prova autenticidade. Se o backend não garantir a ordem e a
durabilidade das escritas, mantenha o recurso indisponível. Na leitura,
selecione a geração confirmada mais recente que passe toda a validação.
Se nenhuma passar, sinalize histórico indisponível sem reparo automático.
Não misture identificadores de boots distintos; dados sem identidade de
sessão verificável não retornam ao histórico ativo. Retenção e exclusão
serão escolhas do usuário, não pré-requisitos de inicialização.

### Seleção e publicação a provar em host

1. Classificar cada slot antes de comparar gerações: tamanho permitido,
   versão conhecida, identidade de sessão válida, checksum correto e
   confirmação vinculada à mesma geração e ao mesmo conteúdo. Um slot
   estruturalmente inválido nunca ganha por ter uma geração maior.
2. Só substituir o slot inativo. Gravar e sincronizar o registro inteiro;
   depois publicar e sincronizar a confirmação. A confirmação anterior no
   próprio slot não deve validar a carga nova nem uma carga parcial.
3. Em reinício, escolher o maior número de geração entre os slots válidos.
   Se ambos tiverem a mesma geração e conteúdo idêntico, a seleção é
   indiferente. Se divergirem, indicar conflito sem reescrever nenhum slot.
   Não fazer a geração voltar a zero ao atingir seu limite: recusar a
   próxima gravação até haver um procedimento de recuperação explícito.
4. Separar seleção de registro e apresentação. Uma edição de outro boot
   nunca entra no anel ativo; se o produto oferecer consulta a sessões
   anteriores, mostrá-las separadamente e somente por ação explícita.

A primeira prova deve simular o desligamento reiniciando o leitor a partir
dos bytes **duráveis**, sem estruturas em memória do gravador. Com somente
uma edição confirmada, qualquer interrupção antes da confirmação durável
deve recuperar aquela edição. Depois da confirmação durável, a nova edição
deve ser recuperada. Quando uma sincronização falhar, o teste deve aceitar
qualquer um desses dois resultados íntegros, pois a confirmação pode ter
chegado ao suporte antes do erro. Não aceitar carga parcial nem combinação
entre slots. Em caso de confirmação incompleta, versão desconhecida ou
metadados corrompidos, o teste deve verificar a escolha do outro slot
válido ou a ausência de histórico, conforme o caso.

Esta especificação não comprova durabilidade de um dispositivo real. Um
protótipo em memória pode validar a seleção e as falhas simuladas sem
introduzir nenhum caminho de escrita na imagem do Door.

### Prova de host, sem armazenamento

`python3 tests/history_recovery_test.py` exercita o leitor com dois slots de
bytes descartáveis: todos os prefixos da carga e da confirmação, inclusive
cauda antiga, mutação de um bit em cada posição, versão desconhecida,
conflitos de geração, limite de 1 KiB e identificação de sessão. A amostra
usa SHA-256 para ligar a confirmação ao conteúdo; não é formato de disco
homologado, implementação de kernel ou substituto de testar durabilidade,
falta de espaço e recuperação em um backend real. Nenhum arquivo ou volume
é aberto pelos testes.

### Falha ao ler um slot

Distinguir um slot explicitamente vazio de um slot inválido, e ambos de
uma leitura que não terminou. Se o outro slot ainda oferecer um registro
confirmado, ele pode servir como referência de diagnóstico, mas não pode
ser anunciado como a edição mais recente: a leitura que falhou pode
esconder uma geração posterior. Não reintroduzir o registro no histórico
ativo, nem selecionar slot para sobrescrever ou alocar nova geração com
base nessa resposta parcial. Uma nova leitura completa pode estabelecer o
estado; não reparar ou apagar automaticamente.

Para o protótipo, alocar geração 1 exige que ambos os slots tenham sido
lidos e sejam explicitamente vazios. Leitura incompleta sem outro registro
válido, corrupção sem par válido e conflito não equivalem a volume novo.
O teste injeta falhas no leitor em memória nas duas ordens de slots. Isso
não prova recuperação de dispositivo real.

### Falha de capacidade e sincronização simuladas

O fixture de host modela buffers separados de preparação e confirmação.
A atualização, com um único gravador, seleciona somente o slot inativo e sincroniza a carga
inteira antes de gravar o marcador. Falta de espaço simulada durante
uma gravação curta, na carga ou no marcador, não altera o último registro
confirmado. A próxima tentativa deve começar com uma leitura completa.
Se a sincronização do marcador reporta erro depois de efetivar a escrita,
somente a releitura pode confirmar qual das duas edições integrais ficou
disponível; a chamada não relata sucesso.

A capacidade e os erros aqui são injetados em RAM, não medidos em um
dispositivo, e não comprovaram falta de espaço real, tolerância física ou
persistência no FAT16. Nenhum gravador é incluído no Door.

### Contenção entre publicações no modelo

A exclusão pertence ao backend e começa **antes** da primeira leitura.
Permanece ativa durante a seleção e as duas sincronizações. Um segundo
pedido retorna ocupado, sem ler, reservar geração ou escrever. A tentativa
posterior sempre relê ambos os slots. Um erro durante a confirmação nunca
vira sucesso; mesmo assim, a trava é liberada e a releitura decide qual
geração durável ficou visível. O teste força uma tentativa concorrente
nos quatro pontos em um único processo, sem depender de escalonamento ou
esperas. A trava Python é apenas da instância do fixture, não prova
exclusão entre processos, escritores externos ou dispositivos.

## Evidências exigidas

| Ambiente | Provar |
| --- | --- |
| Host, sem dispositivo de escrita | Ordenação e rotação; saída/falha/prazo distintos; ausência de medição; capacidade exata e insuficiente; estabilidade do snapshot enquanto novas ocorrências entram. |
| QEMU, imagem descartável somente leitura | Exportação explícita e compatibilidade com a saída anterior; o mesmo registro visível em Sistema; SHA-256 da imagem antes e depois idêntico. |
| Backend de persistência futuro, descartável | Falha antes/depois de cada etapa de gravação, escrita parcial, checksum incorreto, versão desconhecida, slots igualmente recentes e armazenamento cheio. Recuperar somente um snapshot confirmado ou indicar indisponibilidade. |
| Hardware | Ainda não testado. Nenhum resultado de host ou QEMU autoriza escrita em disco do usuário. |
