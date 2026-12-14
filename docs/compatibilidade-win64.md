# Compatibilidade Win64: referência SQLite CLI

**O executável oficial ainda não roda no Door.** O alvo inicial é executar
`sqlite3.exe :memory: "SELECT 1;"` e retornar `1`, sem tocar em arquivos do
hospedeiro. A referência é o SQLite CLI 3.55.0 para Windows x64.

## Medição do laboratório

O binário importa **147 entradas de KERNEL32.dll**: o registro do Door
reconhece **63** delas e ainda não reconhece **84**. São
entradas da tabela de importação, não uma porcentagem da compatibilidade. Uma
API reconhecida pode ter comportamento limitado: por exemplo, `CreateFileW`
só abre arquivos existentes na unidade virtual D: em modo de leitura.

Além das lacunas na API, a imagem inclui seções `.00cfg` e `.fptable`
fora do subconjunto aceito pelo carregador. Contar todos os nomes não basta
para iniciar o binário. O teste de referência não o executa e não publica
cópias dele no repositório nem nos artefatos de CI.

`FileTimeToSystemTime` converte um FILETIME para campos UTC de SYSTEMTIME
inteiramente em modo usuário. Não lê o relógio, o fuso do hospedeiro ou o
disco. O teste usa uma data do FAT16 e instantes sintéticos, inclusive
2000 bissexto e 2100 não bissexto, truncando frações de milissegundo.
[Contrato de FILETIME para calendário](https://learn.microsoft.com/en-us/windows/win32/api/timezoneapi/nf-timezoneapi-filetimetosystemtime).
`SystemTimeToFileTime` faz o caminho inverso, limitado a anos de 1601 a
30827, com a validação gregoriana dos campos. Ignora o dia da semana e
preserva a saída ao rejeitar uma data. Não consulta o relógio e não
interpreta fuso ou horário de verão.
[Contrato de calendário para FILETIME](https://learn.microsoft.com/en-us/windows/win32/api/timezoneapi/nf-timezoneapi-systemtimetofiletime).

[`GetTimeZoneInformation`](https://learn.microsoft.com/en-us/windows/win32/api/timezoneapi/nf-timezoneapi-gettimezoneinformation)
informa apenas UTC, o fuso fixo do convidado: viés zero e sem regras de
horário de verão. Preenche os 172 bytes de `TIME_ZONE_INFORMATION` em
modo usuário, preserva o último erro em sucesso e não lê a configuração
do hospedeiro.
[`SystemTimeToTzSpecificLocalTime`](https://learn.microsoft.com/en-us/windows/win32/api/timezoneapi/nf-timezoneapi-systemtimetotzspecificlocaltime)
aceita UTC padrão ou um deslocamento fixo explícito de até 24 horas, sem
ajustes sazonais. Recalcula o dia da semana e não altera a saída em falha.
Mantém o intervalo de 1601 a 30827 e não consulta relógio ou fuso do
hospedeiro. Não aplica regras de horário de verão.

[`GetDateFormatW`](https://learn.microsoft.com/en-us/windows/win32/api/datetimeapi/nf-datetimeapi-getdateformatw)
formata uma data explícita no perfil fixo en-US e aliases, de 1601 a
30827, como `M/d/yyyy` (flags zero ou `DATE_SHORTDATE`). Ignora dia da
semana e horário, usa calendário gregoriano e conta o NUL em WCHARs.
Aceita consulta de tamanho, preserva a saída em falhas de validação e
não lê relógio ou configuração do hospedeiro. Não aceita formatação
personalizada, outros idiomas ou data implícita.

[`GetTimeFormatW`](https://learn.microsoft.com/en-us/windows/win32/api/datetimeapi/nf-datetimeapi-gettimeformatw)
formata uma hora explícita como `h:mm:ss AM/PM`, só no perfil en-US
e aliases, com flags zero. Ignora data e milissegundos; conta o NUL
no tamanho e preserva a saída em falhas de validação. Não oferece
modelos personalizados, outros idiomas ou hora implícita.

[AreFileApisANSI](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-arefileapisansi)
informa a seleção fixa da página de código da aplicação (ACP). O laboratório
não permite alternar para a página OEM e não adiciona APIs de caminhos `A`.
[IsThreadAFiber](https://learn.microsoft.com/en-us/windows/win32/api/fibersapi/nf-fibersapi-isthreadafiber)
retorna falso para a única thread Win64, que não é convertida em fibra.
As duas consultas preservam o último erro e não consultam o hospedeiro.

[`IsProcessorFeaturePresent`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-isprocessorfeaturepresent)
expõe apenas o perfil garantido ao aplicativo Win64: SSE, SSE2, PAE e NX.
Outros identificadores retornam falso, mesmo se a CPU oferecer o recurso.
A consulta não examina o hospedeiro nem altera o último erro. Não implica
suporte a AVX, XSAVE ou extensões opcionais.

Focos seguintes:

1. A leitura FAT16 já permite pausar e retomar uma enumeração de nomes curtos
   com metadados, sem ler o conteúdo dos arquivos. O console `diskfind`
   já exercita o mesmo cursor filtrando nomes exatos ou curingas simples
   em QEMU. `FindFirstFileW`, `FindNextFileW` e `FindClose` usam o mesmo
   cursor na unidade virtual D:, com metadados básicos em `WIN32_FIND_DATAW`.
   Só o último componente aceita `*` e `?`, sem nomes longos nem todas as
   regras DOS. Há uma busca ativa por tarefa, até 128 chamadas de busca por
   execução e até 160 leituras de setor por busca. O identificador de busca
   não pode ser fechado via `CloseHandle`. A variante `FindFirstFileExW`
   aceita informações Standard ou Basic com busca por nome, filtro nulo e
   flags zero. Não altera uma busca em curso ao rejeitar parâmetros.
   [Contrato da variante Ex](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-findfirstfileexw).
   [Contrato Win32 de referência](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-findfirstfilew).
2. `HeapSize` devolve o tamanho pedido, não a capacidade de 256 bytes do
   bloco. Só aceita a base de um bloco vivo do heap privado, com flags zero;
   em falha devolve `SIZE_T(-1)` sem alterar o último erro. O alocador continua
   limitado a quinze blocos por tarefa, sem outros heaps ou sincronização.
   `HeapReAlloc` redimensiona o bloco vivo no lugar até 256 bytes; preserva
   os dados retidos, pode zerar a extensão e não altera o bloco em falha.
   Aceita flags zero, `HEAP_ZERO_MEMORY` e `HEAP_REALLOC_IN_PLACE_ONLY`;
   não move blocos, não gera exceções Win32 e não altera o último erro.
   `HeapValidate` verifica os metadados do heap padrão privado, com flags
   zero: ponteiro nulo verifica o conjunto de blocos; um endereço verifica um
   bloco vivo. Não lê o conteúdo dos blocos nem altera o último erro.
   `HeapCompact` consulta o maior bloco disponível do heap padrão: 256 bytes
   se houver um slot livre, zero e `NO_ERROR` quando estiver cheio. Os blocos
   são fixos e não se unem; não há movimentação de dados. Apenas flags zero.
   [Contrato de consulta](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapcompact).
   [Contrato de validação](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapvalidate).
   [Contrato de redimensionamento](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heaprealloc).
   [Contrato Win32 de referência](https://learn.microsoft.com/en-us/windows/win32/api/heapapi/nf-heapapi-heapsize).
3. `GetExitCodeProcess` escreve `STILL_ACTIVE` para a única tarefa em
   execução no laboratório, identificada pelo pseudohandle de
   `GetCurrentProcess`. Não enumera processos, não consulta o hospedeiro e
   não guarda históricos de tarefas encerradas.
   [Contrato Win32 de referência](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getexitcodeprocess).
4. Medir lacunas de inicialização em relógio, sincronização e resolução de
   módulos, sem declarar suporte para operações que o Door não oferece.
5. Estender o modelo do carregador separadamente e manter a recusa de
   metadados de segurança não suportados. Só chamar o marco de concluído
   após executar o binário oficial e conferir saída e código de retorno.

## Repetir a inspeção

Baixe `sqlite-tools-win-x64-3550000.zip` da [página oficial do SQLite](https://www.sqlite.org/download.html)
e extraia `sqlite3.exe` fora do repositório.

- SHA3-256 do ZIP, publicado pelo SQLite: `44f171f4e6a60b71f07863c30047862cf0a0d0dc980e9db2c11bb14ed447d890`
- SHA3-256 de `sqlite3.exe` extraído: `88fec85a3870d168af6c0ef357730437eb149fafbe63854b258f6a12080e2bcc`

Na raiz do Door, execute em um ambiente de build:

```sh
mkdir -p out
cc -std=c11 -O2 -DDOOR_PE_MAX_DLLS=32 -DDOOR_PE_MAX_SYMBOLS=1024 \
  src/pe_info.c scripts/pe_reference.c -o out/pe_reference
out/pe_reference --coverage /caminho/para/sqlite3.exe
```

`recognized` significa que o registro conhece a combinação DLL e nome;
`missing` inclui importações por ordinal não aceitas pelo laboratório.
O utilitário apenas lê o arquivo e imprime os metadados.

### Perfil regional fixo da tarefa Win64

[`GetUserDefaultLCID`](https://learn.microsoft.com/en-us/windows/win32/api/winnls/nf-winnls-getuserdefaultlcid)
devolve `0x0409` (en-US) para a tarefa de laboratório.
[`GetLocaleInfoW`](https://learn.microsoft.com/en-us/windows/win32/api/winnls/nf-winnls-getlocaleinfow)
consulta apenas esse perfil e seus aliases padrão de usuário e sistema: nome,
identificador, separadores decimal e de milhares e a página efetiva UTF-8 já
usada pelo Door. O perfil é do convidado Win64, não da interface em português
nem da máquina hospedeira. A consulta retorna o comprimento incluindo NUL
(ou dois WCHARs para o DWORD numérico). Buffers nulos com tamanho não zero,
curtos ou com parâmetros inválidos são rejeitados; não há comparação, ordenação
nem dados regionais completos ou configuráveis.
[`IsValidLocale`](https://learn.microsoft.com/en-us/windows/win32/api/winnls/nf-winnls-isvalidlocale)
aceita apenas `LCID_SUPPORTED` para en-US e os mesmos aliases. Não declara
`LCID_INSTALLED`, que implica suporte completo ao idioma, nem aceita o locale
invariante ou a flag histórica 0x39. A consulta não altera o último erro
nem acessa o hospedeiro. Isso não executa o SQLite oficial.

[`GetModuleHandleExW`](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getmodulehandleexw)
aceita `UNCHANGED_REFCOUNT` para o executável atual (nome, caminho ou nulo),
com ou sem `FROM_ADDRESS`. Para consulta por endereço, considera apenas os
intervalos efetivamente atribuídos às seções do executável. Pilha, heap,
thunks, origens sem cabeçalho mapeado e espaços entre seções não pertencem
ao executável. Não carrega DLLs, não implementa contagem de referências
ou pinning e não consulta o hospedeiro.
