# Compatibilidade Win64: executáveis de referência

Leitura estática de três versões fixas para Windows x64. Os ZIPs conferem com o hash publicado por cada projeto. O leitor de diagnóstico do Door e o GNU objdump concordaram em todos os pares DLL/símbolo, inclusive ordinais. Nenhum executável foi rodado nem incluído neste repositório.

| Binário oficial | Bytes do EXE | DLLs / entradas | Primeiro bloqueio além do carregador |
| --- | ---: | ---: | --- |
| [SQLite CLI 3.55.0](https://www.sqlite.org/2026/sqlite-tools-win-x64-3550000.zip), `sqlite3.exe` | 4.392.960 | 1 / 147 | Só KERNEL32 na tabela direta, mas há linha de comando, heap, console, arquivos e resolução dinâmica. |
| [curl 8.23.0_11](https://curl.se/windows/dl-8.23.0_11/curl-8.23.0_11-win64-mingw.zip), `bin/curl.exe` | 3.959.400 | 22 / 277 | Runtime C e API sets já complicam `--version`; uma transferência ainda requer sockets, DNS e TLS. |
| [Notepad++ 8.9.4 portátil](https://github.com/notepad-plus-plus/notepad-plus-plus/releases/tag/v8.9.4), `notepad++.exe` | 8.425.984 | 19 / 594 | USER32, GDI32, controles comuns, recursos e TLS de threads; precisa da base gráfica. |

Os números contam importações estáticas diretas do EXE, não DLLs carregadas indiretamente, chamadas durante a inicialização ou a API necessária para um caminho específico. Os três usam PE32+ com seções alinhadas a 4 KiB; isso não é suficiente. No laboratório, o carregador lê código e dados somente leitura por página, com limites de 4 MiB e 2 MiB, respectivamente. A área gravável pode ter até 4 MiB. O carregador lê os dados iniciais por página e zera o restante; uma realocação inicializada além dos primeiros 128 KiB é coberta pela CI. As seções precisam caber juntas na reserva de 8 MiB, e a busca no FAT16 tem limite de 2048 clusters. O carregador ainda aceita um conjunto mínimo de seções, importações e realocações. Ele pode preservar até 256 KiB de [metadados `.pdata`](https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64) como dados somente leitura, sem processar as instruções de unwind ou oferecer exceções do Windows. No sistema, `pecheck` compara até 192 entradas de até 16 DLLs com a lista de APIs do laboratório e mostra os primeiros oito nomes ou ordinais ausentes. `peimports` mostra as primeiras 64 entradas; a busca continua limitada a 2048 clusters. O leitor offline tem limites maiores e não é um carregador.

## Primeiro alvo: SQLite CLI

Teste de aceite inicial em VM: `sqlite3.exe :memory: "SELECT 1;"` imprime `1` e sai com código 0, sem rede ou escrita no disco do host. SQLite é a melhor primeira aposta porque não exige interface gráfica nem rede nesse caminho e tem só uma DLL na tabela direta. O tamanho e as 147 entradas ainda o colocam muito além do laboratório atual. `GetStdHandle`, `WriteFile` e `ExitProcess` já têm versões de laboratório, mas assinaturas iguais não garantem comportamento idêntico. [`GetFileType`](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getfiletype) e [`GetConsoleMode`](https://learn.microsoft.com/en-us/windows/console/getconsolemode) reconhecem a saída padrão do laboratório como console com modo fixo, sem entrada, arquivos, pipes ou redirecionamento. [`WriteConsoleW`](https://learn.microsoft.com/en-us/windows/console/writeconsole) converte UTF-16 em UTF-8 na serial, limitado a texto sem controles, exceto LF, e ao mesmo orçamento de 96 bytes do console. Não implementa uma tela Unicode. Em seguida:

1. Mapear imagens com múltiplas páginas por seção, respeitar permissões e cobrir realocações em mais de uma página.
2. Preparar inicialização de processos e diagnosticar importações ainda não resolvidas. Medir quais APIs o caminho em memória usa, sem presumir que bastam as três atuais.
3. Implementar por partes linha de comando, heap e console, incluindo os retornos de erro necessários. Deixar acesso persistente a arquivos e módulos externos desligado até existir um teste separado.

As consultas [de identidade](https://learn.microsoft.com/en-us/windows/win32/procthread/process-handles-and-identifiers) e [de inicialização](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getstartupinfow) retornam pseudohandles, IDs locais estáveis e `STARTUPINFOW` padrão para a única tarefa Win64 do laboratório; não concedem controle sobre processos do host. [`GetSystemInfo`](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getsysteminfo) escreve o layout Win64 de 48 bytes de `SYSTEM_INFO`: x64, páginas de 4 KiB, alinhamento de 64 KiB, intervalo virtual do laboratório e CPU ativa da VM. O intervalo inclui endereços não mapeados e não promete suporte a `VirtualAlloc`. O laboratório usa UTF-8 como página de códigos única: `GetACP` e `GetOEMCP` retornam 65001. [`GetCPInfo`](https://learn.microsoft.com/en-us/windows/win32/api/winnls/nf-winnls-getcpinfo) aceita UTF-8 e seus aliases locais (ACP, OEMCP e ACP da thread), e [`MultiByteToWideChar`](https://learn.microsoft.com/en-us/windows/win32/api/stringapiset/nf-stringapiset-multibytetowidechar) converte até 4 KiB para UTF-16, inclusive pares substitutos, contagem sem escrita e modo estrito. Sem a flag estrita, sequências inválidas são substituídas por U+FFFD. [`WideCharToMultiByte`](https://learn.microsoft.com/en-us/windows/win32/api/stringapiset/nf-stringapiset-widechartomultibyte) oferece a conversão inversa, com até 4.096 unidades UTF-16 e os mesmos modos de contagem, substituição e validação estrita. Só UTF-8 é suportado. [`GetCommandLineA`](https://learn.microsoft.com/en-us/windows/win32/api/processenv/nf-processenv-getcommandlinea) retorna a mesma linha de `GetCommandLineW` em UTF-8, atualmente restrita à entrada ASCII de `runpe`, na mesma página privada somente leitura. [`GetEnvironmentStringsW`](https://learn.microsoft.com/en-us/windows/win32/api/processenv/nf-processenv-getenvironmentstringsw) e [`FreeEnvironmentStringsW`](https://learn.microsoft.com/en-us/windows/win32/api/processenv/nf-processenv-freeenvironmentstringsw) oferecem até 16 snapshots vazios por processo, com dois NULs UTF-16 e sem herdar dados do host. Não há alteração de variáveis. O teste rejeita liberações inválidas e verifica reutilização e isolamento entre execuções.

### O que ainda impede o SQLite oficial de rodar

Inspeção estática do mesmo `sqlite3.exe`, sem carregá-lo. A seção `.pdata` tem 147.240 bytes; o diretório de exceções é menor e aponta para 11.132 registros dentro dela. Os intervalos e referências desses registros respeitam as verificações externas do laboratório, mas o Door ainda não aplica as instruções de unwind.

O binário mantém as importações numa seção `.idata` própria. O laboratório já aceita esse layout em um PE sintético, mas ainda exige que todos os nomes sejam reconhecidos. Além de `.idata`, o SQLite usa `.00cfg`, `.fptable` e `.rsrc`. O laboratório já preserva [a seção de recursos e o diretório de depuração](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format) como dados inertes; ainda não carrega símbolos nem oferece APIs de recursos. O diretório de configuração continua fora do subconjunto. No SQLite de referência, ele traz o endereço do cookie de segurança, ponteiros em `.00cfg` e `GuardFlags = 0x100` (instrumentação CFG). Não tratar esses campos como metadados inertes só para aceitar o arquivo. O diretório de realocação contém 3.657 entradas DIR64 (2.275 em `.rdata`, 1.376 em `.data` e 6 em `.00cfg`), além do preenchimento. O carregador já ajusta até 4.096 entradas em dados inicializados. Aceita `.rdata` somente se `.idata` estiver separada e mantém os dados somente leitura após o ajuste. Ainda não aceita `.00cfg`. Do total de 147 importações, 26 nomes estão na lista experimental do Door; isso não mede quais delas serão chamadas durante a inicialização.

## Reproduzir a inspeção offline

Obtenha os ZIPs oficiais, confira os hashes antes de extrair e use o EXE indicado, sem executá-lo.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror \
  -DDOOR_PE_MAX_DLLS=32 -DDOOR_PE_MAX_SYMBOLS=1024 \
  src/pe_info.c scripts/pe_reference.c -o /tmp/door-pe-reference
/tmp/door-pe-reference sqlite3.exe
objdump -p sqlite3.exe
```

| ZIP | Hash publicado |
| --- | --- |
| SQLite | SHA3-256: `44f171f4e6a60b71f07863c30047862cf0a0d0dc980e9db2c11bb14ed447d890` ([download oficial](https://www.sqlite.org/download.html)) |
| curl | SHA-256: `95e9a72971c5e84ddf601884abdcc05e7eb6c2507100133283aa79e83c8cb610` ([build oficial](https://curl.se/windows/)) |
| Notepad++ | SHA-256: `1b336227c9384b42d1f287fa53965166cd1abaf7ccb82dd178ee5e9b3138b505` ([release oficial](https://github.com/notepad-plus-plus/notepad-plus-plus/releases/tag/v8.9.4)) |
