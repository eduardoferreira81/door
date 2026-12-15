#!/usr/bin/env python3
"""Build the Door desktop's compressed label masks from an official Inter archive."""
import argparse
import hashlib
import io
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SHA256 = "9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e"

# label, text, pixel size, weight: sizes fit the native component boxes.
LABELS = (
    ("brand", "Door", 19, "SemiBold"),
    ("session", "Sessão de teste", 13, "Regular"),
    ("workspace", "Área de trabalho", 13, "SemiBold"),
    ("overview", "Visão geral", 14, "SemiBold"),
    ("system", "Sistema", 14, "SemiBold"),
    ("eyebrow", "Seu espaço", 15, "SemiBold"),
    ("title", "Door", 60, "SemiBold"),
    ("tagline", "Um sistema próprio", 22, "Regular"),
    ("hint", "Abra o terminal com T", 15, "Regular"),
    ("page_system", "Sistema", 35, "SemiBold"),
    ("pool_capacity", "Alocador: capacidade no boot", 14, "Regular"),
    ("paging_frames", "Paginação no boot", 14, "Regular"),
    ("unit_kib_pages", "pág. de 4 KiB", 13, "Regular"),
    ("key_i", "I", 13, "SemiBold"),
    ("key_s", "S", 13, "SemiBold"),
    ("key_t", "T", 13, "SemiBold"),
    ("terminal", "Terminal", 14, "SemiBold"),
    ("calculator", "Calculadora", 14, "SemiBold"),
    ("files", "Arquivos", 14, "SemiBold"),
    ("key_f9", "F9", 12, "SemiBold"),
    ("calc_title", "Calculadora", 20, "SemiBold"),
    ("key_c", "C", 13, "SemiBold"),
    ("calc_error", "Erro", 26, "SemiBold"),
    ("calc_0", "0", 26, "SemiBold"),
    ("calc_1", "1", 26, "SemiBold"),
    ("calc_2", "2", 26, "SemiBold"),
    ("calc_3", "3", 26, "SemiBold"),
    ("calc_4", "4", 26, "SemiBold"),
    ("calc_5", "5", 26, "SemiBold"),
    ("calc_6", "6", 26, "SemiBold"),
    ("calc_7", "7", 26, "SemiBold"),
    ("calc_8", "8", 26, "SemiBold"),
    ("calc_9", "9", 26, "SemiBold"),
    ("calc_10", "+", 26, "SemiBold"),
    ("calc_11", "-", 26, "SemiBold"),
    ("calc_12", "×", 26, "SemiBold"),
    ("calc_13", "÷", 26, "SemiBold"),
    ("calc_14", "=", 26, "SemiBold"),
    ("calc_15", "C", 26, "SemiBold"),
    ("memory_boot", "RAM convencional no boot", 14, "Regular"),
    ("display_size", "Resolução", 14, "Regular"),
    ("boot_diagnostic", "Diagnóstico do boot", 13, "SemiBold"),
    ("boot_probe_verified", "Teste ring 3 verificado", 13, "Regular"),
    ("boot_probe_unavailable", "Teste ring 3 sem registro", 13, "Regular"),
    ("unit_mib", "MiB", 16, "Regular"),
    ("unit_gib", "GiB", 16, "Regular"),
    ("dock_show", "Mostrar área de trabalho · F5", 13, "SemiBold"),
    ("dock_restore", "Restaurar janelas · F5", 13, "SemiBold"),
    ("dock_arrange", "Lado a lado · F8", 13, "SemiBold"),
    ("dock_arrange_disabled", "Abra as duas janelas para alinhar", 13, "Regular"),
    ("task_recent", "Histórico em RAM", 11, "SemiBold"),
    ("task_latest", "Último registro da sessão", 12, "SemiBold"),
    ("task_boot", "Teste de boot", 14, "Regular"),
    ("task_native", "Lab Door", 14, "Regular"),
    ("task_pe", "Lab PE32+", 14, "Regular"),
    ("task_unknown_source", "Origem incerta", 14, "Regular"),
    ("task_verified", "Verificado", 14, "Regular"),
    ("task_exit", "Saída:", 14, "Regular"),
    ("task_fault", "Falha", 14, "Regular"),
    ("task_timeout", "Tempo limite", 14, "Regular"),
    ("task_yield", "Cessão", 14, "Regular"),
    ("task_cleanup", "Recuperação sem confirmação", 14, "Regular"),
    ("task_unconfirmed", "Resultado não confirmado", 14, "Regular"),
    ("task_missing", "Nenhum registro observado", 14, "Regular"),
    ("task_history_hint", "H · Histórico desta sessão", 12, "SemiBold"),
    ("task_history_title", "Histórico em memória · somente leitura", 18, "SemiBold"),
    ("task_history_keys", "↑ ↓ percorrem    Home mais antigo    End mais recente    Esc volta", 13, "Regular"),
    ("task_history_id", "Registro (não é PID)", 13, "Regular"),
    ("task_history_source", "Origem observada", 13, "Regular"),
    ("task_history_result", "Resultado observado", 13, "Regular"),
    ("task_history_scope", "Páginas da execução", 13, "Regular"),
    ("task_launch_pages", "Páginas ao iniciar (4 KiB)", 13, "Regular"),
    ("task_history_confirmed", "Recuperação verificada", 14, "Regular"),
    ("input_title", "Entrada PS/2", 12, "SemiBold"),
    ("input_kbd_ok", "Teclado detectado", 11, "Regular"),
    ("input_kbd_fail", "Teclado sem resposta", 11, "Regular"),
    ("input_mouse_ok", "Mouse detectado", 11, "Regular"),
    ("input_mouse_fail", "Mouse sem resposta", 11, "Regular"),
)


def mask_data(font_bytes, label, px):
    face = ImageFont.truetype(io.BytesIO(font_bytes), px, layout_engine=ImageFont.Layout.BASIC)
    l, t, r, b = face.getbbox(label)
    image = Image.new("L", (r - l, b - t))
    ImageDraw.Draw(image).text((-l, -t), label, fill=255, font=face)
    assert image.getbbox()
    image = image.crop(image.getbbox())
    data = [(alpha + 8) // 17 for alpha in image.tobytes()]
    assert max(data) == 15 and any(0 < value < 15 for value in data)
    packed = []
    i = 0
    while i < len(data):
        j = i + 1
        while j < len(data) and j - i < 16 and data[j] == data[i]:
            j += 1
        packed.append(((j - i - 1) << 4) | data[i])
        i = j
    assert sum((byte >> 4) + 1 for byte in packed) == len(data)
    return image.width, image.height, packed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("archive", type=Path, help="official Inter-4.1.zip")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    raw = args.archive.read_bytes()
    if hashlib.sha256(raw).hexdigest() != SHA256:
        raise SystemExit("Inter archive hash mismatch")
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        faces = {w: archive.read(f"extras/ttf/Inter-{w}.ttf") for w in ("Regular", "SemiBold")}
    lines = ["/* Generated by scripts/make_desktop_labels.py; do not edit.",
             " * Artwork derived from Inter 4.1, SIL OFL 1.1; see assets/door-labels/OFL.txt. */",
             "#ifndef DOOR_DESKTOP_LABELS_H", "#define DOOR_DESKTOP_LABELS_H",
             "typedef struct { unsigned width, height, length; const uint8_t *runs; } DeskLabel;"]
    for key, value, size, style in LABELS:
        w, h, runs = mask_data(faces[style], value, size)
        lines.append(f"static const uint8_t mask_{key}[] = {{")
        for start in range(0, len(runs), 20):
            lines.append("    " + ", ".join(f"0x{byte:02x}" for byte in runs[start:start+20]) + ",")
        lines.append("};")
        lines.append(f"static const DeskLabel label_{key} = {{{w}, {h}, sizeof mask_{key}, mask_{key}}};")
    lines.append("#endif")
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
