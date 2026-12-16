"""Exercise the interactive COM1 console in a disposable QEMU guest."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
OVMF_CODE = os.getenv("OVMF_CODE", "/usr/share/OVMF/OVMF_CODE_4M.fd")
OVMF_VARS = os.getenv("OVMF_VARS", "/usr/share/OVMF/OVMF_VARS_4M.fd")
PROMPT = b"door> "
FAULT_SECTOR = 4
FAULT_BYTES = b"DOOR-RETRY-PROBE"
FAT_PROBE = b"DOOR FAT16 read-only probe\n" * 40 + b"FIM DO ARQUIVO\n"


def connect(path, qemu):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if qemu.poll() is not None:
            raise RuntimeError(f"QEMU terminated before serial connect ({qemu.returncode})")
        client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            client.connect(path)
        except (FileNotFoundError, ConnectionRefusedError):
            client.close()
            time.sleep(0.05)
            continue
        return client
    raise TimeoutError("serial socket was not ready")


def exercise(client, transcript, fat, user_file, fault=False):
    seen = bytearray()

    def until(marker, timeout=5):
        deadline = time.monotonic() + timeout
        while True:
            index = seen.find(marker)
            if index >= 0:
                end = index + len(marker)
                answer = bytes(seen[:end])
                del seen[:end]
                return answer
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError(f"missing {marker!r}")
            client.settimeout(left)
            chunk = client.recv(4096)
            if not chunk:
                raise EOFError(f"serial closed while waiting for {marker!r}")
            transcript.write(chunk)
            transcript.flush()
            seen.extend(chunk)
            if len(seen) > 65536:
                raise RuntimeError("serial response exceeded 64 KiB")

    def command(data, timeout=5):
        client.sendall(data)
        return until(PROMPT, timeout=timeout)

    client.settimeout(5)
    boot = until(b"DOOR_KERNEL_READY after ExitBootServices", timeout=45)
    pressure = b"DOOR_TASK_PRESSURE_OK partial allocation reclaimed; user task recovered\r\n"
    assert (pressure in boot) == user_file, boot
    data_pressure = b"DOOR_APP_DATA_PRESSURE_OK data mapping rolled back and page cleared\r\n"
    assert (data_pressure in boot) == user_file, boot
    pe_pressure = b"DOOR_PE_SECTION_PRESSURE_OK partial section unmapped and pages cleared\r\n"
    assert (pe_pressure in boot) == user_file, boot
    short_read = b"DOOR_PE_SHORT_READ_OK dirty frames cleared; retry succeeded\r\n"
    assert (short_read in boot) == user_file, boot
    until(PROMPT)
    baseline = command(b"tasks\r")
    boot_export = command(b"tasks export\r")
    assert b"DOOR_TASKS_V1\r\nboot=verified id=1\r\ndoor> " in boot_export, boot_export
    assert b"task id=" not in boot_export, boot_export
    assert b"1 Boot teste ring3 verificado\r\n" in baseline, baseline
    boot_pages = command(b"tasks pages\r")
    assert b"1 Boot teste ring3 verificado\r\n" in boot_pages and b"ao iniciar=" not in boot_pages, boot_pages
    if user_file:
        assert b"Paginas no alocador de RAM: 2048\r\n" in command(b"mem\r")
        assert b"Teste VM: run" in command(b"help\r")
        assert b"Formato DOORAPP invalido." in command(b"run APPS/BAD.APP\r")
        assert b"Programa nao encontrado." in command(b"run APPS/MISSING.APP\r")
        assert command(b"tasks\r") == baseline
        assert b"DOOR_APP_EXIT programa concluiu." in command(b"run apps/ok.app\r")
        fault = command(b"run APPS/FAULT.APP\r")
        assert b"DOOR_APP_FAULT programa encerrado." in fault and b"~" not in fault
        spin = command(b"run APPS/SPIN.APP\r")
        assert b"DOOR_APP_TIMEOUT programa encerrado." in spin and b"~" not in spin
        trace = command(b"tasks\r")
        assert b"2 Door saida=" in trace, trace
        assert b"3 Door falha | paginas verificadas\r\n4 Door tempo limite | paginas verificadas\r\n" in trace, trace
        assert b"APPS/" not in trace, trace
        detailed = command(b"tasks pages\r")
        assert b"nao e pico de RAM" in detailed, detailed
        for row in (
            b"2 Door saida=0 | paginas verificadas | ao iniciar=6",
            b"3 Door falha | paginas verificadas | ao iniciar=6",
            b"4 Door tempo limite | paginas verificadas | ao iniciar=6",
        ):
            assert row+b"\r\n" in detailed, detailed
        exported = command(b"tasks export\r")
        assert b"DOOR_TASKS_V1\r\nboot=verified id=1\r\n" in exported, exported
        for row in (
            b"task id=2 scope=native exit status=0 launch-pages=6 cleanup=verified",
            b"task id=3 scope=native fault launch-pages=6 cleanup=verified",
            b"task id=4 scope=native timeout launch-pages=6 cleanup=verified",
        ):
            assert row+b"\r\n" in exported, exported
        assert b"APPS/" not in exported and b"task id=1 " not in exported, exported
        assert command(b"tasks\r") == trace
        for _ in range(2):
            data = command(b"run APPS/DATA.APP\r")
            assert b"DOOR DATA OK\r\nDOOR_APP_EXIT programa concluiu." in data
            assert b"\x1b" not in data
        assert b"DOOR_APP_EXIT programa concluiu." in command(b"run APPS/OK.APP\r")
        for _ in range(2):
            c_program = command(b"run APPS/HELLOC.APP\r")
            assert b"OLA DOOR, DE UM PROGRAMA EM C\r\n" in c_program
            assert b"Codigo de saida: 42\r\n" in c_program
        assert b"PE fora do subconjunto de laboratorio." in command(b"runpe APPS/BADBASE.EXE\r")
        assert b"PE fora do subconjunto de laboratorio." in command(b"runpe APPS/BADWX.EXE\r")
        assert b"PE fora do subconjunto de laboratorio." in command(b"runpe APPS/HELLOC.APP\r")
        for _ in range(2):
            assert b"DOOR_APP_EXIT" in command(b"run APPS/OK.APP\r")
        bounded = command(b"tasks\r")
        assert b"Diagnostico do boot: teste ring3 verificado.\r\n" in bounded, bounded
        assert b"1 Boot teste ring3 verificado\r\n" not in bounded, bounded
        exported = command(b"tasks export\r")
        export_rows = re.findall(rb"^task id=(\d+) ", exported, re.MULTILINE)
        assert [int(value) for value in export_rows] == list(range(4, 12)), exported
        assert b"boot=verified id=1\r\n" in exported, exported
        rows = [line for line in bounded.splitlines() if b" Door " in line]
        assert [int(line.split()[0]) for line in rows] == list(range(4, 12)), bounded
        assert b"8 Door saida=42 | paginas verificadas\r\n9 Door saida=42 | paginas verificadas\r\n" in bounded, bounded
        inspected = command(b"peinfo APPS/DOORPE.EXE\r")
        assert b"PE32+ x86-64\r\n" in inspected and b"Entrada RVA: 0x00010002\r\n" in inspected
        for _ in range(2):
            pe_app = command(b"runpe APPS/DOORPE.EXE\r")
            assert b"PE DE TESTE NO DOOR\r\n" in pe_app, pe_app
            assert b"Codigo de saida: 73\r\n" in pe_app, pe_app
        pe_trace = command(b"tasks\r")
        assert b"12 PE32+ saida=73 | paginas verificadas\r\n13 PE32+ saida=73 | paginas verificadas\r\n" in pe_trace, pe_trace
        listing = command(b"peimports APPS/WINEXIT.EXE\r")
        assert b"KERNEL32.dll!ExitProcess" in listing, listing
        for _ in range(2):
            win_exit = command(b"runpe APPS/WINEXIT.EXE\r")
            assert b"Codigo de saida: 305419896\r\n" in win_exit, win_exit
        standalone = command(b"pecheck APPS/WINIDATA.EXE\r")
        assert b"Nomes reconhecidos no laboratorio: 1\r\nAusentes: 0\r\n" in standalone
        for name in (b"WINIDATA", b"WINROFIX", b"WINRSRC"):
            for _ in range(2):
                standalone = command(b"runpe APPS/" + name + b".EXE\r")
                assert b"Codigo de saida: 24680\r\n" in standalone, standalone
        readonly = command(b"runpe APPS/ROWTF.EXE\r")
        assert b"DOOR_APP_FAULT programa encerrado." in readonly, readonly
        listing = command(b"peimports APPS/WINPRINT.EXE\r")
        symbols = (b"ExitProcess", b"GetStdHandle", b"WriteFile", b"GetCommandLineW",
                       b"GetProcessHeap", b"HeapAlloc", b"HeapFree", b"HeapSize", b"HeapReAlloc", b"HeapCompact", b"HeapValidate", b"GetLastError", b"SetLastError",
                       b"GetFileType", b"GetConsoleMode", b"WriteConsoleW",
                       b"GetCurrentProcess", b"GetCurrentThread", b"GetCurrentProcessId", b"GetExitCodeProcess",
                       b"GetCurrentThreadId", b"AreFileApisANSI", b"IsThreadAFiber", b"IsProcessorFeaturePresent", b"GetUserDefaultLCID", b"GetLocaleInfoW", b"IsValidLocale", b"GetStartupInfoW", b"GetSystemInfo", b"GetACP", b"GetOEMCP", b"GetConsoleOutputCP", b"IsValidCodePage", b"GetCPInfo", b"MultiByteToWideChar", b"WideCharToMultiByte",
                       b"GetCommandLineA", b"GetEnvironmentStringsW", b"FreeEnvironmentStringsW",
                       b"GetCurrentDirectoryW", b"GetModuleFileNameW", b"GetModuleHandleW", b"GetModuleHandleExW", b"GetFileAttributesW", b"GetFileAttributesExW")
        for symbol in symbols:
            assert b"KERNEL32.dll!" + symbol in listing, listing
        check = command(b"pecheck APPS/WINPRINT.EXE\r")
        assert f"Nomes reconhecidos no laboratorio: {len(symbols)}\r\nAusentes: 0\r\n".encode() in check
        assert b"nao confirma que o PE pode executar" in check and b"DOOR_APP_EXIT" not in check
        bad_api = command(b"pecheck APPS/BADAPI.EXE\r")
        assert b"Ausente: KERNEL32.dll!StopProcess\r\n" in bad_api
        assert b"Nomes reconhecidos no laboratorio: 0\r\nAusentes: 1\r\n" in bad_api
        normal = command(b"peinfo APPS/WIN4K.EXE\r")
        assert b"Entrada RVA: 0x00001000\r\n" in normal, normal
        assert b"PE excede o limite do laboratorio." in command(b"runpe APPS/HUGE.EXE\r")
        with_args = command(b'runpe APPS/WINPRINT.EXE  :memory: "SELECT 1;"\r')
        assert b"Codigo de saida: 75\r\n" in with_args, with_args
        for name in (b"WINPRINT", b"WIN4K", b"WINRELOC", b"WINMETA", b"WINFAR"):
            for _ in range(2):
                printed = command(b"runpe APPS/" + name + b".EXE\r")
                assert printed.count(b"OLA PELA INTERFACE WIN32\r\n") == 1, printed
                assert "OLÁ € 😀\r\n".encode() in printed, printed
                assert printed.count("€".encode()) == 1 and b"ZOL" not in printed
                assert b"NAO IMPRIMIR" not in printed and b"Codigo de saida: 74\r\n" in printed, printed
        print("Door Win64 console code page: explicit UTF-8, unsupported IDs and unchanged last error verified.")
        print("Door Win64 launch: narrow and wide arguments, empty environment ownership and process reset verified.")
        print("Door Win64 paths: virtual volume root, image path, truncation and argument separation verified.")
        print("Door Win64 file metadata: 4097 bytes, leap-day FILETIMEs, root defaults and per-run budget verified.")
        for _ in range(3):
            handles = command(b"runpe APPS/HANDLES.EXE\r")
            assert b"Codigo de saida: 82\r\n" in handles, handles
        print("Door Win64 file handles: disk vs console, stale handles, read-only open and cleanup verified.")
        for _ in range(2):
            data = command(b"runpe APPS/READ.EXE\r")
            assert b"Codigo de saida: 90\r\n" in data, data
        print("Door Win64 ReadFile: checked binary sequence across sectors, short EOF, bounds and cursor reset.")
        for _ in range(2):
            seek = command(b"runpe APPS/SEEK.EXE\r")
            assert b"Codigo de saida: 98\r\n" in seek, seek
        print("Door Win64 file seek: size, three origins, cross-sector reads, EOF and checked 64-bit arithmetic verified.")
        for _ in range(2):
            times = command(b"runpe APPS/TIME.EXE\r")
            assert b"Codigo de saida: 104\r\n" in times, times
        print("Door Win64 GetFileTime: FAT dates, optional outputs, unchanged cursor; UTC calendar in both directions, weekday handling, leap years, ordering across low-word rollover, fixed UTC zone, fixed-offset conversion and invalid inputs verified.")
        for _ in range(2):
            path = command(b"runpe APPS/PATH.EXE\r")
            assert b"Codigo de saida: 112\r\n" in path, path
        print("Door Win64 paths and modules: root, exact sizes, main image base/name/path, missing DLLs and virtual-drive boundaries verified.")
        for _ in range(2):
            size = command(b"runpe APPS/SIZE.EXE\r")
            assert b"Codigo de saida: 120\r\n" in size, size
        print("Door Win64 GetFileSize: optional high word, empty files, invalid handles and cursor preservation verified.")
        for _ in range(2):
            info = command(b"runpe APPS/FILEINFO.EXE\r")
            assert b"Codigo de saida: 128\r\n" in info, info
        print("Door Win64 FileBasicInfo and FileStandardInfo: dates, attributes, FAT allocation, EOF and error bounds verified.")
        for _ in range(2):
            identity = command(b"runpe APPS/IDENTITY.EXE\r")
            assert b"Codigo de saida: 136\r\n" in identity, identity
        print("Door Win64 file identity: real volume serial, stable directory slots and distinct empty files verified.")
        for _ in range(2):
            drives = command(b"runpe APPS/DRIVES.EXE\r")
            assert b"Codigo de saida: 144\r\n" in drives, drives
        print("Door Win64 virtual drives: only D: is exposed, with exact UTF-16 sizing and root-only drive type.")
        for _ in range(2):
            found = command(b"runpe APPS/FIND.EXE\r")
            assert b"Codigo de saida: 152\r\n" in found, found
        print("Door Win64 file search: FAT16 wildcards, both Ex info levels, unsupported options, metadata, EOF and cleanup verified.")
        for _ in range(2):
            big = command(b"runpe APPS/WINBIG.EXE\r", timeout=20)
            assert big.count(b"OLA PELA INTERFACE WIN32\r\n") == 1, big
            assert "OLÁ € 😀\r\n".encode() in big, big
            assert b"Codigo de saida: 74\r\n" in big, big
        for invalid in (b"BADAPI", b"BADIAT", b"BADRDAT", b"BADWRIT", b"BADOVLP", b"BADREL", b"BADPAGE", b"BADDUP", b"BADMETA", b"BADIDATA", b"BADRSRC", b"BADDEBUG", b"BIGDATA"):
            result = command(b"runpe APPS/" + invalid + b".EXE\r")
            assert b"PE fora do subconjunto de laboratorio." in result, result
        assert b"Door x86-64 | kernel proprio" in command(b"info\r")
        return
    if fat and fault:
        cat = b"diskcat leia.txt\r"
        listing = command(b"diskls\r")
        assert b"LEIA.TXT\r\n" in listing, listing
        failed = command(cat)
        assert b"Falha de leitura no disco FAT16.\r\n" in failed, failed
        for unexpected in (b"DOOR FAT16 read-only probe", b"FIM DO ARQUIVO",
                           b"Volume FAT16 ou cadeia invalida.", b"Arquivo FAT16 nao encontrado."):
            assert unexpected not in failed, failed
        assert command(b"diskls\r") == listing
        assert b"FIM DO ARQUIVO\r\n" in command(b"diskcat pasta/interna/nested.txt\r")
        assert b"Arquivo FAT16 nao encontrado." in command(b"diskcat AUSENTE.TXT\r")
        recovered = command(cat)
        assert recovered.endswith(FAT_PROBE.replace(b"\n", b"\r\n") + PROMPT), recovered
        assert recovered.count(b"DOOR FAT16 read-only probe\r\n") == 40, recovered
        assert b"Falha de leitura" not in recovered, recovered
        print("QEMU FAT16: EIO on second data sector, no partial payload, explicit retry and independent reads passed.")
        return
    if fat:
        listing = command(b"diskls\r")
        assert b"LEIA.TXT\r\n" in listing and b"GRANDE.TXT\r\n" in listing
        assert b"PASTA/\r\n" in listing
        subdir = command(b"diskls pasta\r")
        assert b"INTERNA/\r\n" in subdir
        assert b"NESTED.TXT\r\n" in command(b"diskls pasta/interna\r")
        assert b"FIM DO ARQUIVO\r\n" in command(b"diskcat pasta/interna/nested.txt\r")
        assert b"Caminho FAT16 nao e uma pasta." in command(b"diskls LEIA.TXT\r")
        matching = command(b"diskfind *.txt\r")
        assert b"LEIA.TXT\r\n" in matching and b"GRANDE.TXT\r\n" in matching
        assert b"PASTA/\r\n" not in matching
        assert b"PASTA/\r\n" in command(b"diskfind *.*\r")
        exact = command(b"diskfind pAsTa\r")
        assert b"PASTA/\r\n" in exact and b"LEIA.TXT\r\n" not in exact, exact
        nested = command(b"diskfind pasta/interna/n?st*.t?t\r")
        assert b"NESTED.TXT\r\n" in nested, nested
        assert b"Arquivo FAT16 nao encontrado." in command(b"diskfind *.ZZZ\r")
        assert b"Use um caminho curto" in command(b"diskfind pasta/../*.txt\r")
        print("Door FAT16 search: exact short paths, wildcard matches and traversal rejection passed in QEMU.")
        content = command(b"diskcat leia.txt\r")
        assert content.count(b"DOOR FAT16 read-only probe\r\n") == 40
        assert b"FIM DO ARQUIVO\r\n" in content
        assert b"Arquivo FAT16 nao encontrado." in command(b"diskcat AUSENTE.TXT\r")
        assert b"Arquivo FAT16 excede 4096 bytes." in command(b"diskcat GRANDE.TXT\r")
        for path in (b"", b" pasta/interna"):
            stat = command(b"diskstat" + path + b"\r")
            assert b"Tipo FAT16: pasta\r\nBytes: 0\r\nAtributos FAT16: 0x10\r\n" in stat, stat
        stat = command(b"diskstat GRANDE.TXT\r")
        assert b"Tipo FAT16: arquivo\r\nBytes: 4097\r\nAtributos FAT16: 0x21\r\n" in stat, stat
        stat = command(b"diskstat pasta/interna/nested.txt\r")
        assert b"Tipo FAT16: arquivo\r\nBytes: 15\r\n" in stat, stat
        assert b"Arquivo FAT16 nao encontrado." in command(b"diskstat AUSENTE.TXT\r")
        assert b"Caminho FAT16 nao e uma pasta." in command(b"diskstat LEIA.TXT/NO.TXT\r")
        assert b"Use um caminho curto" in command(b"diskstat PASTA/../LEIA.TXT\r")
        print("Door FAT16 stat: root, nested directory, sizes and attributes verified in QEMU.")
        metadata = command(b"peinfo PASTA/PROBE.EXE\r")
        assert b"PE32+ x86-64\r\n" in metadata and b"Subsistema: 3\r\n" in metadata
        assert b"Entrada RVA: 0x00001000\r\n" in metadata
        assert b"Bytes de diretorio de importacoes: 0\r\n" in metadata
        size = re.search(rb"Bytes do arquivo: ([0-9]+)\r\n", metadata)
        assert size and int(size[1]) > 4096
        assert b"Cabecalho PE32+ x86-64 invalido" in command(b"peinfo PASTA/BAD.EXE\r")
        assert b"Arquivo PE nao encontrado." in command(b"peinfo AUSENTE.EXE\r")
        assert b"Importacoes PE: 0\r\n" in command(b"peimports PASTA/PROBE.EXE\r")
        for name in (b"IMPORT", b"FARIMP"):
            imports = command(b"peimports PASTA/" + name + b".EXE\r").lower()
            assert b"doortest.dll!doornotice\r\n" in imports, imports
            assert b"doortest.dll!#7\r\n" in imports, imports
            assert b"importacoes pe: 2\r\n" in imports, imports
        assert b"Importacoes PE invalidas" in command(b"peimports PASTA/BAD.EXE\r")
        check = command(b"pecheck PASTA/MANY.EXE\r", timeout=15).lower()
        assert b"ausente: doortest.dll!#1\r\n" in check
        assert check.count(b"ausente: ") == 8 and b"ausente: doortest.dll!#9\r\n" not in check
        assert b"importacoes pe: 147\r\nnomes reconhecidos no laboratorio: 0\r\nausentes: 147\r\n" in check
        assert b"linhas adicionais nao exibidas: 139\r\n" in check
        clipped = command(b"peimports PASTA/MANY.EXE\r", timeout=15).lower()
        assert b"doortest.dll!#64\r\n" in clipped and b"doortest.dll!#65\r\n" not in clipped
        assert b"importacoes pe: 147\r\nlinhas adicionais nao exibidas: 83\r\n" in clipped
        return
    assert b"Comandos: help info mem" in command(b"helpx\x08\r\n")
    assert b"Door x86-64 | kernel proprio | boot UEFI" in command(b"info\n")
    memory = command(b"mem\r")
    assert re.search(rb"Paginas convencionais \(4 KiB\): [1-9][0-9]*", memory)
    assert b"Paginas no alocador de RAM: 64\r\n" in memory
    pci = command(b"pci\r")
    assert re.search(rb"(?m)^00:00\.0 8086:[0-9a-f]{4} classe 0600\r?$", pci)
    assert b"Setor 0 (primeiros 16 bytes): 444f4f522d424c4f434b2d50524f4245" in command(b"sector 0\r")
    assert b"Setor 1 (primeiros 16 bytes): 000102030405060708090a0b0c0d0e0f" in command(b"sector 1\r")
    if fault:
        read_fault_sector = f"sector {FAULT_SECTOR}\r".encode()
        failed = command(read_fault_sector)
        assert b"Falha de leitura no disco virtio.\r\n" in failed, failed
        assert b"primeiros 16 bytes" not in failed, failed
        assert b"Setor 1 (primeiros 16 bytes): 000102030405060708090a0b0c0d0e0f" in command(b"sector 1\r")
        expected = f"Setor {FAULT_SECTOR} (primeiros 16 bytes): {FAULT_BYTES.hex()}\r\n".encode()
        recovered = command(read_fault_sector)
        assert expected in recovered and b"Falha de leitura" not in recovered, recovered
        print("QEMU VirtIO: single EIO reported without payload; neighboring read and retry passed.")
    assert b"Volume FAT16 ou cadeia invalida." in command(b"diskls\r")
    assert b"Setor fora da capacidade." in command(b"sector 8\r")
    assert b"Uso: sector" in command(b"sector 18446744073709551616\r")
    listing = command(b"ls\r")
    assert b"README.txt\r\n" in listing and b"estado.txt\r\n" in listing
    assert b"somente leitura." in command(b"cat README.txt\r")
    assert b"Arquivo nao encontrado." in command(b"cat ausente.txt\r")
    assert b"Comando desconhecido." in command(b"nope\r")
    assert b"Comando desconhecido." in command(b"runpe APPS/DOORPE.EXE\r")
    assert b"Linha longa demais." in command(b"x" * 80 + b"\r")


def run_guest(out, directory, disk, fat, user_file=False, fault_config=None):
    # Fault rules apply only to disposable read-only data fixtures, never to boot media.
    backend = f"blkdebug:{fault_config}:{disk}" if fault_config else str(disk)
    endpoint = f"{directory}/console"
    vars_file = f"{directory}/vars.fd"
    shutil.copyfile(OVMF_VARS, vars_file)
    with (out / "console-serial.log").open("ab") as transcript, \
         (out / "console-qemu.log").open("ab") as errors:
        args = [
            "qemu-system-x86_64", "-machine", "q35,accel=tcg", "-m", "256M",
            "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
            "-drive", f"if=pflash,format=raw,file={vars_file}",
            "-cdrom", str(out / "door.iso"), "-boot", "order=d",
            "-display", "none", "-monitor", "none", "-nic", "none", "-no-reboot",
            "-serial", f"unix:{endpoint},server=on,wait=on",
            "-drive", f"if=none,id=doordisk,file={backend},format=raw,readonly=on,rerror=report",
            "-device", "virtio-blk-pci,drive=doordisk,disable-modern=on,disable-legacy=off",
        ]
        qemu = subprocess.Popen(args, stdin=subprocess.DEVNULL,
                                stdout=subprocess.DEVNULL, stderr=errors)
        try:
            with connect(endpoint, qemu) as client:
                exercise(client, transcript, fat, user_file, fault=fault_config is not None)
        finally:
            qemu.terminate()
            try:
                qemu.wait(timeout=3)
            except subprocess.TimeoutExpired:
                qemu.kill()
                qemu.wait()
        Path(endpoint).unlink(missing_ok=True)


def second_probe_sector(disk):
    # Locate LEIA.TXT's second cluster in this 512-byte, one-sector-cluster
    # fixture. Check known bytes so a bogus location cannot pass the test.
    image = disk.read_bytes()
    def word(offset):
        return int.from_bytes(image[offset:offset + 2], "little")

    assert word(11) == 512 and image[13] == 1
    fat_start = word(14)
    root = fat_start + image[16] * word(22)
    entries = word(17)
    data_start = root + (entries * 32 + 511) // 512
    entry, = [i for i in range(root * 512, root * 512 + entries * 32, 32)
              if image[i:i + 11] == b"LEIA    TXT"]
    first = word(entry + 26)
    second = word(fat_start * 512 + first * 2)
    assert 2 <= first < 0xfff0 and 2 <= second < 0xfff0 and first != second
    sector = data_start + second - 2
    assert image[sector * 512:(sector + 1) * 512] == FAT_PROBE[512:1024]
    return sector


def eio_rule(directory, sector, *, persistent_sector=None, once=True):
    config = Path(directory) / "read-eio.conf"
    # Linux/QEMU CI: EIO is errno 5. Never target boot or user media.
    def rule(lba, once):
        return ('[inject-error]\nevent = "read_aio"\nerrno = "5"\n'
                f'sector = "{lba}"\nonce = "{once}"\n')
    rules = rule(sector, "on" if once else "off")
    if persistent_sector is not None:
        assert persistent_sector != sector
        rules += "\n" + rule(persistent_sector, "off")
    config.write_text(rules, encoding="ascii")
    return config


def pin_metadata_dates(disk):
    # Deterministic FAT timestamps on the test image only; no host timezone.
    with disk.open("r+b") as image:
        bpb = image.read(512)
        u16 = lambda off: int.from_bytes(bpb[off:off + 2], "little")
        assert u16(11) == 512
        root = u16(14) + bpb[16] * u16(22)
        image.seek(root * 512)
        for i in range(u16(17)):
            row = bytearray(image.read(32))
            if row[:11] != b"GRANDE  TXT":
                continue
            row[13] = 123  # 1.23 s past the even second.
            for off, val in ((14, (12 << 11) | (34 << 5) | 28),
                             (16, (44 << 9) | (2 << 5) | 29),
                             (18, (44 << 9) | (3 << 5) | 1),
                             (22, 1), (24, (40 << 9) | (1 << 5) | 2)):
                row[off:off + 2] = val.to_bytes(2, "little")
            image.seek(root * 512 + i * 32)
            image.write(row)
            return
    raise AssertionError("GRANDE.TXT missing from the FAT16 fixture")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--user-file", action="store_true")
    user_file = parser.parse_args().user_file
    out = ROOT / "out" / ("vm_user_file" if user_file else "")
    for name in ("console-serial.log", "console-qemu.log"):
        (out / name).unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="door-serial-") as directory:
        disk = Path(directory) / "probe.raw"
        if not user_file:
            fixture = bytearray(8 * 512)
            fixture[:16] = b"DOOR-BLOCK-PROBE"
            fixture[512:528] = bytes(range(16))
            start = FAULT_SECTOR * 512
            fixture[start:start + len(FAULT_BYTES)] = FAULT_BYTES
            disk.write_bytes(fixture)
            run_guest(out, directory, disk, fat=False, fault_config=eio_rule(directory, FAULT_SECTOR))
            assert disk.read_bytes() == fixture

        with disk.open("wb") as image:
            image.truncate(16 * 1024 * 1024)
        subprocess.run(["mkfs.vfat", "-F", "16", "-s", "4" if user_file else "1", "-i", "2468ACE0",
                        "-n", "DOOR_TEST", disk], check=True)
        text = Path(directory) / "fixture.txt"
        text.write_bytes(FAT_PROBE)
        subprocess.run(["mcopy", "-i", disk, text, "::LEIA.TXT"], check=True)
        if user_file:
            text.write_bytes(bytes((i * 29 + 7) & 255 for i in range(530)))
            subprocess.run(["mcopy", "-i", disk, text, "::READTEST.BIN"], check=True)
            text.write_bytes(b"")
            subprocess.run(["mcopy", "-i", disk, text, "::EMPTY.BIN"], check=True)
            subprocess.run(["mcopy", "-i", disk, text, "::EMPTY2.BIN"], check=True)
        text.write_bytes(b"x" * 4097)
        subprocess.run(["mcopy", "-i", disk, text, "::GRANDE.TXT"], check=True)
        subprocess.run(["mattrib", "-i", disk, "+a", "+r", "::GRANDE.TXT"], check=True)
        pin_metadata_dates(disk)
        subprocess.run(["mmd", "-i", disk, "::PASTA", "::PASTA/INTERNA"], check=True)
        text.write_bytes(b"FIM DO ARQUIVO\n")
        subprocess.run(["mcopy", "-i", disk, text, "::PASTA/INTERNA/NESTED.TXT"], check=True)
        if not user_file:
            obj, exe = Path(directory) / "probe.obj", Path(directory) / "probe.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-c",
                            ROOT / "apps/pe_fixture.S", "-o", obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console",
                            "/entry:pe_probe", "/nodefaultlib", f"/out:{exe}", obj], check=True)
            source = ROOT / "apps/pe_fixture.S"
            work = Path(directory)
            provider, library = work / "provider.obj", work / "provider.lib"
            imported, import_exe = work / "import.obj", work / "import.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc",
                            "-DDOOR_PE_PROVIDER", "-c", source, "-o", provider], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/dll", "/noentry", "/nodefaultlib",
                            "/export:DoorNotice", "/export:DoorOrdinal,@7,NONAME",
                            f"/out:{work / 'DOORTEST.dll'}", f"/implib:{library}", provider], check=True)
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc",
                            "-DDOOR_PE_WITH_IMPORTS", "-c", source, "-o", imported], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:pe_probe",
                            "/nodefaultlib", f"/out:{import_exe}", imported, library], check=True)
            host_reader = ROOT / "out" / "pe_reference"
            if host_reader.is_file():
                report = subprocess.check_output([host_reader, import_exe], text=True).lower()
                assert report.splitlines() == ["doortest.dll!doornotice", "doortest.dll!#7",
                                                "imports: 2"], report
                coverage = subprocess.check_output([host_reader, "--coverage", import_exe], text=True).lower()
                assert coverage.splitlines() == ["missing\tdoortest.dll!doornotice", "missing\tdoortest.dll!#7",
                                                  "imports: 2", "coverage: 0 recognized, 2 missing (inspection only; no execution)."], coverage
                print("Offline Door PE reader matched the named and ordinal fixture.")
            subprocess.run(["mcopy", "-i", disk, import_exe, "::PASTA/IMPORT.EXE"], check=True)
            # Keep linker-generated RVAs, but move the entire import section on disk.
            far = bytearray(import_exe.read_bytes())
            hdr = int.from_bytes(far[60:64], "little")
            table = hdr + 24 + int.from_bytes(far[hdr + 20:hdr + 22], "little")
            count = int.from_bytes(far[hdr + 6:hdr + 8], "little")
            section, = [s for s in range(table, table + 40 * count, 40)
                        if far[s:s + 6] == b".rdata"]
            length = int.from_bytes(far[section + 16:section + 20], "little")
            old = int.from_bytes(far[section + 20:section + 24], "little")
            offset = 512 * 1024
            assert length and old + length <= len(far) < offset
            far[section + 20:section + 24] = offset.to_bytes(4, "little")
            payload = far[old:old + length]
            far[old:old + length] = bytes(length)
            far.extend(bytes(offset - len(far)))
            far.extend(payload)
            text.write_bytes(far)
            subprocess.run(["mcopy", "-i", disk, text, "::PASTA/FARIMP.EXE"], check=True)
            # Large import-only test, without copying an official Windows binary.
            # Reuse the valid descriptor and DLL name; put the new ILT and IAT
            # after the original raw extent, in the same read-only section.
            many = bytearray(far)
            rva = int.from_bytes(many[section + 12:section + 16], "little")
            opt = hdr + 24
            imp_rva = int.from_bytes(many[opt + 120:opt + 124], "little")
            desc = offset + imp_rva - rva
            thunks = b"".join(((1 << 63) | k).to_bytes(8, "little") for k in range(1, 148))
            thunks += bytes(8)
            used = length + 2 * len(thunks)
            alignment = int.from_bytes(many[opt + 36:opt + 40], "little")
            raw = (used + alignment - 1) // alignment * alignment
            assert rva % 4096 == 0 and raw <= 4096 and offset + length == len(many)
            assert int.from_bytes(many[opt + 56:opt + 60], "little") == rva + 4096
            lookup, iat = rva + length, rva + length + len(thunks)
            many[desc:desc+4] = lookup.to_bytes(4, "little")
            many[desc+16:desc+20] = iat.to_bytes(4, "little")
            iat_dir = opt + 112 + 12 * 8
            many[iat_dir:iat_dir+4] = iat.to_bytes(4, "little")
            many[iat_dir+4:iat_dir+8] = len(thunks).to_bytes(4, "little")
            many[section+8:section+12] = used.to_bytes(4, "little")
            many[section+16:section+20] = raw.to_bytes(4, "little")
            many.extend(thunks + thunks + bytes(raw - used))
            text.write_bytes(many)
            subprocess.run(["mcopy", "-i", disk, text, "::PASTA/MANY.EXE"], check=True)
            assert exe.stat().st_size > 4096
            subprocess.run(["mcopy", "-i", disk, exe, "::PASTA/PROBE.EXE"], check=True)
            text.write_bytes(exe.read_bytes()[:96])
            subprocess.run(["mcopy", "-i", disk, text, "::PASTA/BAD.EXE"], check=True)
        if user_file:
            subprocess.run(["mmd", "-i", disk, "::APPS"], check=True)
            for name in ("OK", "SPIN", "FAULT", "DATA", "HELLOC"):
                subprocess.run(["mcopy", "-i", disk, out / "apps" / f"{name}.APP",
                                f"::APPS/{name}.APP"], check=True)
            for name in ("DOORPE.EXE", "BADBASE.EXE"):
                subprocess.run(["mcopy", "-i", disk, out / "apps" / name,
                                f"::APPS/{name}"], check=True)
            writable_pe = bytearray((out / "apps" / "DOORPE.EXE").read_bytes())
            pe = int.from_bytes(writable_pe[60:64], "little")
            opt_size = int.from_bytes(writable_pe[pe + 20:pe + 22], "little")
            writable_pe[pe + 24 + opt_size + 39] |= 0x80  # Mark .text writable.
            text.write_bytes(writable_pe)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADWX.EXE"], check=True)
            work = Path(directory)
            source = ROOT / "apps/win_exit_fixture.S"
            provider, library = work / "win-provider.obj", work / "kernel32.lib"
            imported, win = work / "win-exit.obj", work / "win-exit.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc",
                            "-DDOOR_WIN_IMPORT_PROVIDER", "-c", source, "-o", provider], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/dll", "/noentry", "/nodefaultlib",
                            "/export:ExitProcess", f"/out:{work / 'KERNEL32.dll'}",
                            f"/implib:{library}", provider], check=True)
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc",
                            "-c", source, "-o", imported], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_probe",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f7fffff0000",
                            "/align:65536", "/filealign:512", f"/out:{win}", imported, library],
                           check=True)
            host_reader = ROOT / "out" / "pe_reference"
            if host_reader.is_file():
                coverage = subprocess.check_output([host_reader, "--coverage", win], text=True).lower()
                assert coverage.splitlines() == ["recognized\tkernel32.dll!exitprocess", "imports: 1",
                                                  "coverage: 1 recognized, 0 missing (inspection only; no execution)."], coverage
                print("Offline PE coverage agreed with the Win64 lab registry.")
            subprocess.run(["mcopy", "-i", disk, win, "::APPS/WINEXIT.EXE"], check=True)
            for id_name, id_flags in (("WINIDATA", []), ("WINROFIX", ["-DDOOR_PE_RO_FIXUP"]),
                                      ("ROWTF", ["-DDOOR_PE_RO_FIXUP", "-DDOOR_PE_RO_WRITE"]),
                                      ("WINRSRC", ["-DDOOR_PE_RO_FIXUP", "-DDOOR_PE_RESOURCE"])):
                id_obj, id_pe = work / "win-idata.obj", work / "win-idata.exe"
                subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-c", *id_flags,
                                ROOT / "apps/win_idata_fixture.S", "-o", id_obj], check=True)
                base = [] if id_flags else ["/fixed", "/dynamicbase:no", "/base:0x7f8000000000"]
                subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_idata_probe",
                                "/nodefaultlib", *base, f"/out:{id_pe}", id_obj], check=True)
                idata = bytearray(id_pe.read_bytes())
                hdr = int.from_bytes(idata[60:64], "little")
                opt = hdr + 24
                table = opt + int.from_bytes(idata[hdr+20:hdr+22], "little")
                assert idata[table+40:table+46] == b".rdata"
                imports = table + 80
                assert idata[imports:imports+8] == b".zzimp\0\0"
                idata[imports:imports+8] = b".idata\0\0"
                rva = int.from_bytes(idata[imports+12:imports+16], "little")
                raw = int.from_bytes(idata[imports+20:imports+24], "little")
                assert int.from_bytes(idata[raw+16:raw+20], "little") == rva + 56
                for index, addr, size in ((1, rva, 40), (12, rva + 56, 16)):
                    start = opt + 112 + index * 8
                    idata[start:start+4] = addr.to_bytes(4, "little")
                    idata[start+4:start+8] = size.to_bytes(4, "little")
                if id_flags:
                    rel = imports + 40
                    if id_name == "WINRSRC":
                        assert idata[rel:rel+8] == b".zzzres\0"
                        idata[rel:rel+8] = b".rsrc\0\0\0"
                        ro_rva = int.from_bytes(idata[table+52:table+56], "little")
                        res_rva = int.from_bytes(idata[rel+12:rel+16], "little")
                        res_raw = int.from_bytes(idata[rel+20:rel+24], "little")
                        assert idata[res_raw+16] == 83
                        for index, addr, size in ((2, res_rva, 17), (6, ro_rva + 16, 28)):
                            start = opt + 112 + index * 8
                            idata[start:start+4] = addr.to_bytes(4, "little")
                            idata[start+4:start+8] = size.to_bytes(4, "little")
                        rel += 40
                    assert idata[rel:rel+6] == b".reloc"
                    loc = int.from_bytes(idata[rel+20:rel+24], "little")
                    assert idata[loc:loc+4] == idata[table+52:table+56]
                    assert idata[loc+9] >> 4 == 10
                text.write_bytes(idata)
                subprocess.run(["mcopy", "-i", disk, text, f"::APPS/{id_name}.EXE"], check=True)
                if id_name == "WINRSRC":
                    bad = bytearray(idata)
                    bad[res_raw+14] = 1  # The root's declared entry does not fit.
                    text.write_bytes(bad)
                    subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADRSRC.EXE"], check=True)
                    bad = bytearray(idata)
                    bad[opt+116+6*8] = 27  # An incomplete debug record.
                    text.write_bytes(bad)
                    subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADDEBUG.EXE"], check=True)
                if not id_flags:
                    idata[imports+39] |= 0x20  # The import section must not be executable.
                    text.write_bytes(idata)
                    subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADIDATA.EXE"], check=True)
            stdlib, stdobj, stdexe = work / "stdio.lib", work / "stdio.obj", work / "stdio.exe"
            ro_obj = work / "win-ro.obj"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-c",
                            ROOT / "apps/win_ro_fixture.S", "-o", ro_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/dll", "/noentry", "/nodefaultlib",
                            "/export:ExitProcess", "/export:GetStdHandle", "/export:WriteFile",
                            "/export:GetCommandLineW", "/export:GetProcessHeap",
                            "/export:HeapAlloc", "/export:HeapFree", "/export:HeapSize", "/export:HeapReAlloc", "/export:HeapCompact", "/export:HeapValidate", "/export:GetLastError",
                            "/export:SetLastError", "/export:GetFileType", "/export:GetConsoleMode", "/export:WriteConsoleW",
                            "/export:GetCurrentProcess", "/export:GetCurrentProcessId", "/export:GetExitCodeProcess", "/export:GetCurrentThread", "/export:GetCurrentThreadId", "/export:AreFileApisANSI", "/export:IsThreadAFiber", "/export:IsProcessorFeaturePresent", "/export:GetUserDefaultLCID", "/export:GetLocaleInfoW", "/export:IsValidLocale", "/export:GetStartupInfoW", "/export:GetSystemInfo", "/export:GetACP", "/export:GetOEMCP", "/export:GetConsoleOutputCP", "/export:IsValidCodePage", "/export:GetCPInfo", "/export:MultiByteToWideChar", "/export:WideCharToMultiByte",
                            "/export:GetCommandLineA", "/export:GetEnvironmentStringsW", "/export:FreeEnvironmentStringsW",
                            "/export:GetCurrentDirectoryW", "/export:GetModuleFileNameW", "/export:GetFileAttributesW", "/export:GetFileAttributesExW", "/export:CreateFileW", "/export:CloseHandle", "/export:ReadFile",
                            "/export:GetFileSizeEx", "/export:SetFilePointerEx", "/export:GetFileTime",
                            "/export:FileTimeToSystemTime", "/export:SystemTimeToFileTime", "/export:CompareFileTime", "/export:GetTimeZoneInformation", "/export:SystemTimeToTzSpecificLocalTime", "/export:GetDateFormatW", "/export:GetTimeFormatW",
                            "/export:GetFullPathNameW", "/export:GetModuleHandleW", "/export:GetModuleHandleExW", "/export:GetFileSize",
                            "/export:GetFileInformationByHandleEx", "/export:GetFileInformationByHandle",
                            "/export:GetDriveTypeW", "/export:GetLogicalDrives", "/export:GetLogicalDriveStringsW",
                            "/export:FindFirstFileW", "/export:FindFirstFileExW", "/export:FindNextFileW", "/export:FindClose",
                            f"/out:{work / 'KERNEL32.dll'}", f"/implib:{stdlib}", provider], check=True)
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_stdout_fixture.c",
                            "-o", stdobj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_print",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f7fffff0000",
                            "/align:65536", "/filealign:512", f"/out:{stdexe}", stdobj, ro_obj, stdlib],
                           check=True)
            subprocess.run(["mcopy", "-i", disk, stdexe, "::APPS/WINPRINT.EXE"], check=True)
            handles_obj, handles_exe = work / "win-handles.obj", work / "win-handles.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_handles_fixture.c",
                            "-o", handles_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_handles",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{handles_exe}", handles_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, handles_exe, "::APPS/HANDLES.EXE"], check=True)
            read_obj, read_exe = work / "win-read.obj", work / "win-read.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_read_fixture.c",
                            "-o", read_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_read",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{read_exe}", read_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, read_exe, "::APPS/READ.EXE"], check=True)
            seek_obj, seek_exe = work / "win-seek.obj", work / "win-seek.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_seek_fixture.c",
                            "-o", seek_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_seek",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{seek_exe}", seek_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, seek_exe, "::APPS/SEEK.EXE"], check=True)
            time_obj, time_exe = work / "win-time.obj", work / "win-time.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_time_fixture.c",
                            "-o", time_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_time",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{time_exe}", time_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, time_exe, "::APPS/TIME.EXE"], check=True)
            path_obj, path_exe = work / "win-path.obj", work / "win-path.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_path_fixture.c",
                            "-o", path_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_path",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{path_exe}", path_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, path_exe, "::APPS/PATH.EXE"], check=True)
            size_obj, size_exe = work / "win-size.obj", work / "win-size.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_size_fixture.c",
                            "-o", size_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_size",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{size_exe}", size_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, size_exe, "::APPS/SIZE.EXE"], check=True)
            file_info_obj, file_info_exe = work / "win-file_info.obj", work / "win-file_info.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_file_info_fixture.c",
                            "-o", file_info_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_file_info",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{file_info_exe}", file_info_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, file_info_exe, "::APPS/FILEINFO.EXE"], check=True)
            identity_obj, identity_exe = work / "win-identity.obj", work / "win-identity.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_identity_fixture.c",
                            "-o", identity_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_identity",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{identity_exe}", identity_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, identity_exe, "::APPS/IDENTITY.EXE"], check=True)
            drives_obj, drives_exe = work / "win-drives.obj", work / "win-drives.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_drives_fixture.c",
                            "-o", drives_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_drives",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{drives_exe}", drives_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, drives_exe, "::APPS/DRIVES.EXE"], check=True)
            find_obj, find_exe = work / "find.obj", work / "find.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-c", ROOT / "apps/win_find_fixture.c",
                            "-o", find_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_find",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{find_exe}", find_obj, stdlib], check=True)
            subprocess.run(["mcopy", "-i", disk, find_exe, "::APPS/FIND.EXE"], check=True)
            compact = work / "win4k.exe"
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_print",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{compact}", stdobj, ro_obj, stdlib], check=True)
            compact_header = compact.read_bytes()
            nt = int.from_bytes(compact_header[60:64], "little")
            assert int.from_bytes(compact_header[nt + 56:nt + 60], "little") == 4096
            subprocess.run(["mcopy", "-i", disk, compact, "::APPS/WIN4K.EXE"], check=True)
            big_obj, big_exe = work / "win-big.obj", work / "win-big.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-DDOOR_WIN_BIG_TEXT", "-c",
                            ROOT / "apps/win_ro_fixture.S", "-o", big_obj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_print",
                            "/nodefaultlib", "/fixed", "/dynamicbase:no", "/base:0x7f8000000000",
                            f"/out:{big_exe}", stdobj, big_obj, stdlib], check=True)
            big_pe = big_exe.read_bytes()
            nt = int.from_bytes(big_pe[60:64], "little")
            first = nt + 24 + int.from_bytes(big_pe[nt+20:nt+22], "little")
            assert big_pe[first:first+5] == b".text"
            assert int.from_bytes(big_pe[first+8:first+12], "little") > 2 * 1024 * 1024
            ro = first + 40
            assert big_pe[ro:ro+6] == b".rdata"
            ro_size = int.from_bytes(big_pe[ro+8:ro+12], "little")
            ro_addr = int.from_bytes(big_pe[ro+12:ro+16], "little")
            directories = nt + 24 + 112
            iat = int.from_bytes(big_pe[directories+12*8:directories+12*8+4], "little")
            assert 128 * 1024 <= iat - ro_addr < ro_size
            subprocess.run(["mcopy", "-i", disk, big_exe, "::APPS/WINBIG.EXE"], check=True)
            relocobj, relocexe = work / "winrel.obj", work / "winrel.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-DDOOR_WIN_RELOC_TEST", "-c",
                            ROOT / "apps/win_stdout_fixture.c", "-o", relocobj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_print",
                            "/nodefaultlib", f"/out:{relocexe}", relocobj, ro_obj, stdlib],
                           check=True)
            reloc_image = relocexe.read_bytes()
            nt = int.from_bytes(reloc_image[60:64], "little")
            table = nt + 24 + int.from_bytes(reloc_image[nt + 20:nt + 22], "little")
            assert int.from_bytes(reloc_image[nt+48:nt+56], "little") == 0x140000000
            assert reloc_image[table + 120:table + 126] == b".reloc"
            loc = int.from_bytes(reloc_image[table + 140:table + 144], "little")
            assert int.from_bytes(reloc_image[loc:loc+4], "little") == int.from_bytes(
                reloc_image[table+92:table+96], "little")
            assert reloc_image[loc + 9] >> 4 == 10
            first_block_size = int.from_bytes(reloc_image[loc+4:loc+8], "little")
            second_block = loc + first_block_size
            assert first_block_size == 12
            first_page = int.from_bytes(reloc_image[loc:loc+4], "little")
            second_page = int.from_bytes(reloc_image[second_block:second_block+4], "little")
            assert second_page == first_page + 4096
            assert reloc_image[second_block + 9] >> 4 == 10
            subprocess.run(["mcopy", "-i", disk, relocexe, "::APPS/WINRELOC.EXE"], check=True)
            changed = bytearray(reloc_image)
            changed[loc + 9] = (changed[loc + 9] & 15) | 0x30
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADREL.EXE"], check=True)
            changed = bytearray(reloc_image)
            changed[loc:loc+4] = (0x1000).to_bytes(4, "little")
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADPAGE.EXE"], check=True)
            changed[loc:loc+4] = first_page.to_bytes(4, "little")
            changed[second_block:second_block+4] = first_page.to_bytes(4, "little")
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADDUP.EXE"], check=True)
            metaobj, metaexe = work / "win-meta.obj", work / "win-meta.exe"
            subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-DDOOR_WIN_PDATA", "-c",
                            ROOT / "apps/win_ro_fixture.S", "-o", metaobj], check=True)
            subprocess.run(["lld-link", "/machine:x64", "/subsystem:console", "/entry:win_print",
                            "/nodefaultlib", f"/out:{metaexe}", relocobj, metaobj, stdlib], check=True)
            meta = metaexe.read_bytes()
            nt = int.from_bytes(meta[60:64], "little")
            opt = nt + 24
            table = opt + int.from_bytes(meta[nt+20:nt+22], "little")
            pdata = table + 3 * 40
            assert meta[pdata:pdata+6] == b".pdata" and meta[pdata+40:pdata+46] == b".reloc"
            size = int.from_bytes(meta[pdata+8:pdata+12], "little")
            raw = int.from_bytes(meta[pdata+20:pdata+24], "little")
            assert size == 12501 * 12 and size > 147240
            writable_meta = table + 2 * 40
            assert meta[writable_meta:writable_meta+5] == b".data"
            assert int.from_bytes(meta[writable_meta+16:writable_meta+20], "little") > 128 * 1024
            reloc_table = pdata + 40
            reloc_raw = int.from_bytes(meta[reloc_table+20:reloc_table+24], "little")
            next_fix = reloc_raw + int.from_bytes(meta[reloc_raw+4:reloc_raw+8], "little")
            data_rva = int.from_bytes(meta[writable_meta+12:writable_meta+16], "little")
            far_page = int.from_bytes(meta[next_fix:next_fix+4], "little")
            assert far_page - data_rva >= 128 * 1024 and meta[next_fix+9] >> 4 == 10
            reloc_dir_size = int.from_bytes(meta[opt+116+5*8:opt+120+5*8], "little")
            assert reloc_dir_size > 4096
            pos, total = reloc_raw, 0
            while pos < reloc_raw + reloc_dir_size:
                block = int.from_bytes(meta[pos+4:pos+8], "little")
                assert block >= 12
                total += sum(meta[at+1] >> 4 == 10 for at in range(pos+8, pos+block, 2))
                pos += block
            assert pos == reloc_raw + reloc_dir_size and total == 3802
            assert meta[opt+112+3*8:opt+116+3*8] == meta[pdata+12:pdata+16]
            assert int.from_bytes(meta[raw+4:raw+8], "little") > int.from_bytes(meta[raw:raw+4], "little")
            # The PE exception directory may be shorter than its section.
            partial = bytearray(meta)
            dir_size = opt + 116 + 3 * 8
            partial[dir_size:dir_size+4] = (size - 12).to_bytes(4, "little")
            text.write_bytes(partial)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/WINMETA.EXE"], check=True)
            bad = bytearray(partial)
            bad[raw+4:raw+8] = bad[raw:raw+4]  # Empty function range.
            text.write_bytes(bad)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADMETA.EXE"], check=True)
            writable = stdexe.read_bytes()
            h = int.from_bytes(writable[60:64], "little")
            table = h + 24 + int.from_bytes(writable[h + 20:h + 22], "little")
            data = table + 80
            assert writable[data:data + 5] == b".data"
            assert int.from_bytes(writable[table+8:table+12], "little") > 8192
            ro_rva = int.from_bytes(writable[table+52:table+56], "little")
            iat_rva = int.from_bytes(writable[h+24+112+12*8:h+24+116+12*8], "little")
            assert iat_rva - ro_rva >= 8192
            # A small linked fixture can cross a 512-byte boundary as imports grow.
            # Keep it below 64 KiB and separate from the relocated code at 512 KiB.
            assert 4096 < len(writable) <= 64 * 1024, len(writable)
            far = bytearray(writable)
            address = int.from_bytes(far[table+20:table+24], "little")
            length = int.from_bytes(far[table+16:table+20], "little")
            code = far[address:address+length]
            far[address:address+length] = bytes(length)
            offset = 512 * 1024
            far[table+20:table+24] = offset.to_bytes(4, "little")
            far.extend(bytes(offset - len(far)))
            far.extend(code)
            text.write_bytes(far)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/WINFAR.EXE"], check=True)
            text.write_bytes(writable + bytes(8 * 1024 * 1024 + 1 - len(writable)))
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/HUGE.EXE"], check=True)
            assert int.from_bytes(writable[data + 8:data + 12], "little") > 2 * 1024 * 1024
            assert int.from_bytes(writable[data + 16:data + 20], "little") < 4096
            changed = bytearray(writable)
            too_big = 4 * 1024 * 1024 + 1
            changed[data+8:data+12] = too_big.to_bytes(4, "little")
            data_rva = int.from_bytes(writable[data+12:data+16], "little")
            end = data_rva + ((too_big + 65535) // 65536) * 65536
            changed[h+80:h+84] = end.to_bytes(4, "little")
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BIGDATA.EXE"], check=True)
            changed = bytearray(writable)
            changed[data + 39] |= 0x20  # Never map writable bytes as executable.
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADWRIT.EXE"], check=True)
            changed = bytearray(writable)
            changed[data + 20:data + 24] = writable[table + 20:table + 24]
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADOVLP.EXE"], check=True)
            image = win.read_bytes()
            changed = image.replace(b"ExitProcess\x00", b"StopProcess\x00", 1)
            assert changed != image
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADAPI.EXE"], check=True)
            win_pe = int.from_bytes(image[60:64], "little")
            opt = win_pe + 24
            iat_dir = opt + 112 + 12 * 8
            changed = bytearray(image)
            changed[iat_dir:iat_dir + 8] = bytes.fromhex("0000010010000000")
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADIAT.EXE"], check=True)
            sections = opt + int.from_bytes(image[win_pe + 20:win_pe + 22], "little")
            changed = bytearray(image)
            assert changed[sections + 40:sections + 46] == b".rdata"
            changed[sections + 40 + 39] |= 0x80
            text.write_bytes(changed)
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BADRDAT.EXE"], check=True)
            text.write_bytes(b"DOORAPP1")
            subprocess.run(["mcopy", "-i", disk, text, "::APPS/BAD.APP"], check=True)
        before = hashlib.sha256(disk.read_bytes()).digest()
        run_guest(out, directory, disk, fat=True, user_file=user_file)
        assert hashlib.sha256(disk.read_bytes()).digest() == before
        if not user_file:
            sector = second_probe_sector(disk)
            run_guest(out, directory, disk, fat=True, fault_config=eio_rule(directory, sector))
            assert hashlib.sha256(disk.read_bytes()).digest() == before
    if user_file:
        print("External FAT16 programs passed: Door C app returned 42; isolated PE fixture returned 73; Win64 ExitProcess returned 305419896; Win64 executed code past 2 MiB, read data and bound its IAT past 128 KiB in RO/NX pages streamed from FAT16, relocated pointers on separate writable pages, verified stdout type and mode, validated a .pdata directory at SQLite's scale without unwinding, emitted validated UTF-16 as UTF-8 on serial, streamed initialized data with a relocation beyond 128 KiB, bound a separate read-only .idata section, applied 3802 streamed writable DIR64 relocations, applied a read-only relocation without allowing guest writes, mapped inert resource and debug metadata, verified process, thread, startup guest system information and UTF-8 code page queries and bidirectional UTF-8/UTF-16 conversion, and cleaned up repeated runs.")
    else:
        print("Console and read-only FAT16 passed; PE32+ named and ordinal imports found at 512 KiB; pecheck counted all 147 missing symbols without executing the fixture.")


if __name__ == "__main__":
    main()
