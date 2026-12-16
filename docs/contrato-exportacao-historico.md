# Histórico de execução: contrato proposto de exportação e recuperação

Estado: **experimental no ramo**, com exportação local no console, sem mudança no volume ou no comportamento de Sistema.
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

## Evidências exigidas

| Ambiente | Provar |
| --- | --- |
| Host, sem dispositivo de escrita | Ordenação e rotação; saída/falha/prazo distintos; ausência de medição; capacidade exata e insuficiente; estabilidade do snapshot enquanto novas ocorrências entram. |
| QEMU, imagem descartável somente leitura | Exportação explícita e compatibilidade com a saída anterior; o mesmo registro visível em Sistema; SHA-256 da imagem antes e depois idêntico. |
| Backend de persistência futuro, descartável | Falha antes/depois de cada etapa de gravação, escrita parcial, checksum incorreto, versão desconhecida, slots igualmente recentes e armazenamento cheio. Recuperar somente um snapshot confirmado ou indicar indisponibilidade. |
| Hardware | Ainda não testado. Nenhum resultado de host ou QEMU autoriza escrita em disco do usuário. |
