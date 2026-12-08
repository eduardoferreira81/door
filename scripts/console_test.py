"""Exercise the interactive COM1 console in a disposable QEMU guest."""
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


def exercise(client, transcript):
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

    def command(data):
        client.sendall(data)
        return until(PROMPT)

    client.settimeout(5)
    until(b"DOOR_KERNEL_READY after ExitBootServices", timeout=45)
    until(PROMPT)
    assert b"Comandos: help info mem" in command(b"helpx\x08\r\n")
    assert b"Door x86-64 | kernel proprio | boot UEFI" in command(b"info\n")
    memory = command(b"mem\r")
    assert re.search(rb"Paginas convencionais \(4 KiB\): [1-9][0-9]*", memory)
    assert b"Paginas no alocador de RAM: 64\r\n" in memory
    pci = command(b"pci\r")
    assert re.search(rb"(?m)^00:00\.0 8086:[0-9a-f]{4} classe 0600\r?$", pci)
    listing = command(b"ls\r")
    assert b"README.txt\r\n" in listing and b"estado.txt\r\n" in listing
    assert b"somente leitura." in command(b"cat README.txt\r")
    assert b"Arquivo nao encontrado." in command(b"cat ausente.txt\r")
    assert b"Comando desconhecido." in command(b"nope\r")
    assert b"Linha longa demais." in command(b"x" * 80 + b"\r")


def main():
    out = ROOT / "out"
    with tempfile.TemporaryDirectory(prefix="door-serial-") as directory:
        endpoint = f"{directory}/console"
        vars_file = f"{directory}/vars.fd"
        shutil.copyfile(OVMF_VARS, vars_file)
        with (out / "console-serial.log").open("wb") as transcript, \
             (out / "console-qemu.log").open("wb") as errors:
            args = [
                "qemu-system-x86_64", "-machine", "q35,accel=tcg", "-m", "256M",
                "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
                "-drive", f"if=pflash,format=raw,file={vars_file}",
                "-cdrom", str(out / "door.iso"), "-boot", "order=d",
                "-display", "none", "-monitor", "none", "-nic", "none", "-no-reboot",
                "-serial", f"unix:{endpoint},server=on,wait=on",
            ]
            qemu = subprocess.Popen(args, stdin=subprocess.DEVNULL,
                                    stdout=subprocess.DEVNULL, stderr=errors)
            try:
                with connect(endpoint, qemu) as client:
                    exercise(client, transcript)
            finally:
                qemu.terminate()
                try:
                    qemu.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    qemu.kill()
                    qemu.wait()
    print("Console: help, info, mem, pci, ls, cat, backspace, unknown and overlong input passed.")


if __name__ == "__main__":
    main()
