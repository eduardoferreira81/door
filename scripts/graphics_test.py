"""Capture pixels drawn by the Door kernel, not the UEFI console."""
import argparse
import hashlib
import json
import os
import re
import select
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

from PIL import Image

from console_test import OVMF_CODE, OVMF_VARS, ROOT, connect, eio_rule


def await_serial(client, transcript, marker, timeout):
    deadline = time.monotonic() + timeout
    seen = bytearray()
    while marker not in seen:
        left = deadline - time.monotonic()
        if left <= 0 or not select.select([client], [], [], left)[0]:
            raise TimeoutError(f"serial did not produce {marker!r}")
        block = client.recv(4096)
        if not block:
            raise EOFError(f"QEMU serial closed before {marker!r}")
        transcript.write(block)
        transcript.flush()
        seen.extend(block)
        if len(seen) > 65536:
            raise RuntimeError("serial output exceeded 64 KiB")
        if b"DOOR_GFX_SKIPPED" in seen:
            raise RuntimeError("guest rejected the virtual framebuffer")
    return bytes(seen)


def execute(channel, command, arguments=None):
    request = {"execute": command}
    if arguments is not None:
        request["arguments"] = arguments
    channel.write((json.dumps(request) + "\n").encode())
    while True:
        message = json.loads(channel.readline())
        if "return" in message:
            return
        if "error" in message:
            raise RuntimeError(f"{command}: {message['error']}")


def sample_rgb(image, x, y, width, height):
    sx = x * (((image.width - 1) << 16) // (width - 1))
    sy = y * (((image.height - 1) << 16) // (height - 1))
    ix, iy = sx >> 16, sy >> 16
    fx, fy = (sx >> 8) & 255, (sy >> 8) & 255
    nx, ny = min(ix + 1, image.width - 1), min(iy + 1, image.height - 1)
    a, b, c, d = (image.getpixel(p) for p in ((ix, iy), (nx, iy), (ix, ny), (nx, ny)))

    def mix(left, right, weight):
        return (left*(256-weight) + right*weight + 128) >> 8

    return tuple(mix(mix(j, k, fx), mix(l, m, fx), fy) for j, k, l, m in zip(a, b, c, d))


def check_pixels(path):
    with Image.open(path) as capture:
        assert capture.format == "PNG"
        image = capture.convert("RGB")
        w, h = image.size
        assert 320 <= w <= 4096 and 240 <= h <= 2160
        width, height = w, w*9//16
        if height > h:
            width, height = h*16//9, h
        left, top = (w-width)//2, (h-height)//2
        source = ROOT / "assets" / "branding" / "boot" / "nexus-flow-preview.png"
        with Image.open(source) as preview:
            expected = preview.convert("RGB")
        # Sample across the official mark, its opening and the surrounding composition.
        for y in range(4, height - 4, 13):
            for x in range(4, width - 4, 11):
                p = image.getpixel((left+x, top+y))
                q = sample_rgb(expected, x, y, width, height)
                assert p == q, ((x,y), p, q)
        print(f"Door Nexus Flow boot: 24-bit source pixels validated at {w}x{h}.")


def check_keyboard(channel, serial, transcript):
    keys = [("i", b"i"), ("n", b"n"), ("f", b"f"), ("x", b"x"),
            ("backspace", b"\b \b"), ("o", b"o")]
    for key, echo in keys:
        send_key(channel, key)
        assert await_serial(serial, transcript, echo, 5) == echo
    send_key(channel, "ret")
    response = await_serial(serial, transcript, b"door> ", 5)
    assert b"Door x86-64 | kernel proprio | boot UEFI\r\n" in response, response
    # The normal serial channel still works in the keyboard-enabled image.
    serial.sendall(b"mem\r")
    response = await_serial(serial, transcript, b"door> ", 5)
    assert b"Paginas no alocador de RAM: 64\r\n" in response, response
    print("PS/2 keyboard edited and submitted a command; serial console still passed.")


def check_files(channel, serial, transcript, out, w, h, has_disk, mouse=None):
    send_key(channel, "f9")
    await_serial(serial, transcript, b"DOOR_FILES_ROOT\r\n" if has_disk else
                 b"DOOR_FILES_NO_VOLUME\r\n", 5)
    if has_disk:
        root = out / "door-files.png"
        execute(channel, "screendump", {"filename": str(root), "format": "png"})
        # Root row 0 is a folder and row 1 is a file, with distinguishable icons.
        left, top = (w-696)//2, (h-376)//2
        with Image.open(root) as frame:
            frame = frame.convert("RGB")
            assert frame.getpixel((left+42, top+133)) == (0x79, 0xdc, 0xff)
            assert frame.getpixel((left+42, top+163)) == (0x98, 0xae, 0xf8)
            # The test file contains 16 bytes; match the two dynamic glyphs.
            digits = [[4, 12, 4, 4, 4, 4, 14], [14, 16, 16, 30, 17, 17, 14]]
            for col, glyph in enumerate(digits):
                for row, bits in enumerate(glyph):
                    for pixel in range(5):
                        expected = (0xf3, 0xef, 0xff) if bits & (16 >> pixel) else (0x1b, 0x31, 0x54)
                        assert frame.getpixel((left+511+col*6+pixel, top+161+row)) == expected
            # Fixed leap-day mtime from the image, not a clock in the guest.
            marks = {
                '0': [14,17,19,21,25,17,14],
                '2': [14,17,1,2,4,8,31],
                '4': [2,6,10,18,31,2,2],
                '1': [4,12,4,4,4,4,14],
                '6': [14,16,16,30,17,17,14],
                '9': [14,17,17,15,1,1,14],
                '/': [1,2,4,8,16,16,16],
            }
            for col, char in enumerate("29/02/2024"):
                for row, bits in enumerate(marks[char]):
                    for pixel in range(5):
                        expected = (0xf3, 0xef, 0xff) if bits & (16 >> pixel) else (0x1b, 0x31, 0x54)
                        assert frame.getpixel((left+376+col*6+pixel, top+161+row)) == expected
        send_key(channel, "f11")
        await_serial(serial, transcript, b"DOOR_SHORTCUTS_OPEN\r\n", 5)
        help_frame = out / "door-files-shortcuts.png"
        execute(channel, "screendump", {"filename": str(help_frame), "format": "png"})
        with Image.open(help_frame) as picture:
            rgb = picture.convert("RGB")
            x, y = (w-548)//2, (h-322)//2
            # Exact first glyph of the list column title: L of LISTA E PASTAS.
            for row, bits in enumerate((16,16,16,16,16,16,31)):
                for px in range(5):
                    assert rgb.getpixel((x+20+px,y+68+row)) == (
                        (0x79,0xdc,0xff) if bits & (16 >> px) else (0x11,0x1e,0x37))
        send_key(channel, "pgdn")  # Modal: cannot scroll the directory.
        send_key(channel, "ret")   # Modal: cannot open the selected item.
        send_key(channel, "esc")
        await_serial(serial, transcript, b"DOOR_SHORTCUTS_CLOSED\r\n", 5)
        restored_help = out / "door-files-shortcuts-closed.png"
        execute(channel, "screendump", {"filename": str(restored_help), "format": "png"})
        with Image.open(root) as before, Image.open(restored_help) as after:
            assert before.convert("RGB").tobytes() == after.convert("RGB").tobytes()
        send_key(channel, "pgdn")
        await_serial(serial, transcript, b"DOOR_FILES_PAGE_DOWN\r\n", 5)
        paged = out / "door-files-page-down.png"
        execute(channel, "screendump", {"filename": str(paged), "format": "png"})
        with Image.open(paged) as frame:
            frame = frame.convert("RGB")
            # Move by seven entries: entry 7 is selected at the bottom;
            # entry 1 (the first file) has replaced the folder at the top.
            assert frame.getpixel((left+28, top+120+6*30+10)) == (0, 0xc8, 0xff)
            assert frame.getpixel((left+42, top+133)) == (0x98, 0xae, 0xf8)
        send_key(channel, "pgup")
        await_serial(serial, transcript, b"DOOR_FILES_PAGE_UP\r\n", 5)
        returned = out / "door-files-page-up.png"
        execute(channel, "screendump", {"filename": str(returned), "format": "png"})
        area = (left+20, top+110, left+670, top+328)
        with Image.open(root) as initial, Image.open(returned) as frame:
            assert frame.convert("RGB").crop(area).tobytes() == initial.convert("RGB").crop(area).tobytes()
        assert mouse is not None
        last_page = (left+520, top+354)
        next_page = (left+622, top+354)
        # Both input routes share the page movement. A click on the first
        # page's disabled Previous button leaves the list exactly as it is.
        for cursor, target, signal, expected in (
            (mouse, last_page, b"UP", root),
            (last_page, next_page, b"DOWN", paged),
            (next_page, last_page, b"UP", root),
        ):
            click_at(channel, cursor, target)
            await_serial(serial, transcript, b"DOOR_FILES_PAGE_"+signal+b"\r\n", 5)
            actual = out / ("door-files-mouse-page-"+signal.decode().lower()+".png")
            execute(channel, "screendump", {"filename": str(actual), "format": "png"})
            with Image.open(expected) as before, Image.open(actual) as after:
                assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        # A row click must not open its file. Confirm selection and then
        # activate a different row through the visible Open control.
        file_row = (left+170, top+162)
        folder_row = (left+170, top+132)
        open_button = (left+458, top+76)
        click_at(channel, last_page, file_row)
        await_serial(serial, transcript, b"DOOR_FILES_MOUSE_SELECTED\r\n", 5)
        selected = out / "door-files-mouse-selected.png"
        execute(channel, "screendump", {"filename": str(selected), "format": "png"})
        with Image.open(selected) as seen:
            rgb = seen.convert("RGB")
            assert rgb.getpixel((left+28, top+160)) == (0, 0xc8, 0xff)
            assert rgb.getpixel((left+434, top+70)) == (0x23, 0x48, 0x79)
        # The original TXT still opens and returns to the same row.
        click_at(channel, file_row, open_button)
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        send_key(channel, "left")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        click_at(channel, open_button, folder_row)
        await_serial(serial, transcript, b"DOOR_FILES_MOUSE_SELECTED\r\n", 5)
        click_at(channel, folder_row, open_button)
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        send_key(channel, "left")
        await_serial(serial, transcript, b"DOOR_FILES_PARENT\r\n", 5)
        move_at(channel, open_button, last_page)
        with Image.open(root) as start, Image.open(out / "door-files-mouse-page-down.png") as after:
            sample = (left+482, top+347)
            assert start.convert("RGB").getpixel(sample) == (0x1b, 0x31, 0x54)
            assert after.convert("RGB").getpixel(sample) == (0x23, 0x48, 0x79)
        # The scrollbar is proportional to the loaded entries, does not open
        # a row, and leaves keyboard selection within the new viewport.
        bottom = (left+653, top+319)
        first = (left+653, top+120)
        thumb = (left+653, top+308)
        cyan = (0x79, 0xdc, 0xff)
        track = (0x14, 0x25, 0x45)
        with Image.open(root) as frame:
            rgb = frame.convert("RGB")
            assert rgb.getpixel((left+653, top+131)) == cyan
            assert rgb.getpixel(thumb) == track
        click_at(channel, last_page, bottom)
        await_serial(serial, transcript, b"DOOR_FILES_LIST_SCROLL\r\n", 5)
        move_at(channel, bottom, last_page)
        last_frame = out / "door-files-list-scroll.png"
        execute(channel, "screendump", {"filename": str(last_frame), "format": "png"})
        with Image.open(last_frame) as frame:
            rgb = frame.convert("RGB")
            assert rgb.getpixel((left+653, top+131)) == track
            assert rgb.getpixel(thumb) == cyan
            assert rgb.getpixel((left+28, top+130)) == (0, 0xc8, 0xff)
            assert rgb.getpixel((left+42, top+313)) == cyan  # Last entry is ARQUIVO.
        click_at(channel, last_page, first)
        await_serial(serial, transcript, b"DOOR_FILES_LIST_SCROLL\r\n", 5)
        move_at(channel, first, last_page)
        send_key(channel, "home")
        await_serial(serial, transcript, b"DOOR_FILES_FIRST\r\n", 5)
        restored = out / "door-files-list-top.png"
        execute(channel, "screendump", {"filename": str(restored), "format": "png"})
        with Image.open(root) as before, Image.open(restored) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        # Drag from the track, leave it, and clamp to the list end. A
        # subsequent hover without the button must not continue scrolling.
        outside_bottom = (left+620, top+338)
        drag_at(channel, last_page, first, outside_bottom)
        await_serial(serial, transcript, b"DOOR_FILES_LIST_SCROLL\r\n", 5)
        move_at(channel, outside_bottom, first)
        move_at(channel, first, last_page)
        dragged = out / "door-files-list-scroll-drag.png"
        execute(channel, "screendump", {"filename": str(dragged), "format": "png"})
        with Image.open(dragged) as frame:
            rgb = frame.convert("RGB")
            assert rgb.getpixel(thumb) == cyan
            assert rgb.getpixel((left+42, top+313)) == cyan
        send_key(channel, "home")
        await_serial(serial, transcript, b"DOOR_FILES_FIRST\r\n", 5)
        # E starts at EX00.TXT, then cycles to EX01.TXT. Z has no match
        # and must leave the selected row and viewport exactly as they were.
        area = (left+20, top+110, left+670, top+328)
        for selected in (2, 3):
            send_key(channel, "e")
            await_serial(serial, transcript, b"DOOR_FILES_LETTER_MATCH\r\n", 5)
            jumped = out / "door-files-letter-jump.png"
            execute(channel, "screendump", {"filename": str(jumped), "format": "png"})
            with Image.open(jumped) as frame:
                assert frame.convert("RGB").getpixel((left+28, top+120+selected*30+10)) == (0, 0xc8, 0xff)
        send_key(channel, "z")
        await_serial(serial, transcript, b"DOOR_FILES_LETTER_MISS\r\n", 5)
        missed = out / "door-files-letter-miss.png"
        execute(channel, "screendump", {"filename": str(missed), "format": "png"})
        with Image.open(jumped) as before, Image.open(missed) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        send_key(channel, "end")
        await_serial(serial, transcript, b"DOOR_FILES_LAST\r\n", 5)
        send_key(channel, "e")
        await_serial(serial, transcript, b"DOOR_FILES_LETTER_MATCH\r\n", 5)
        wrapped = out / "door-files-letter-wrap.png"
        execute(channel, "screendump", {"filename": str(wrapped), "format": "png"})
        with Image.open(wrapped) as frame:
            # The previous viewport ends at ARQUIVO. From there E wraps to EX00.TXT.
            assert frame.convert("RGB").getpixel((left+28, top+120+10)) == (0, 0xc8, 0xff)
        send_key(channel, "end")
        await_serial(serial, transcript, b"DOOR_FILES_LAST\r\n", 5)
        scrolled = out / "door-files-scrolled.png"
        execute(channel, "screendump", {"filename": str(scrolled), "format": "png"})
        with Image.open(scrolled) as frame:
            frame = frame.convert("RGB")
            # The last row is selected after scrolling; the first visible row is a file.
            assert frame.getpixel((left+28, top+120+6*30+10)) == (0, 0xc8, 0xff)
            assert frame.getpixel((left+42, top+133)) == (0x98, 0xae, 0xf8)
        # Last entry is itself a folder. Returning to root must preserve
        # both the selection and the viewport, not jump to the first page.
        send_key(channel, "right")
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        send_key(channel, "left")
        await_serial(serial, transcript, b"DOOR_FILES_PARENT\r\n", 5)
        via_parent = out / "door-files-via-parent.png"
        execute(channel, "screendump", {"filename": str(via_parent), "format": "png"})
        with Image.open(scrolled) as before, Image.open(via_parent) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        # Open the last root folder's nested directory and skip both levels.
        send_key(channel, "end")
        await_serial(serial, transcript, b"DOOR_FILES_LAST\r\n", 5)
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        # Open a third level, then jump over SUBPASTA to ARQUIVO via the
        # first highlighted component. The child must be selected again.
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        crumb = (left+62, top+67)
        deep = out / "door-files-breadcrumbs.png"
        execute(channel, "screendump", {"filename": str(deep), "format": "png"})
        with Image.open(deep) as frame:
            assert frame.convert("RGB").getpixel(crumb) == (0x23, 0x48, 0x79)
        click_at(channel, last_page, crumb)
        await_serial(serial, transcript, b"DOOR_FILES_ANCESTOR\r\n", 5)
        move_at(channel, crumb, last_page)
        ancestor = out / "door-files-ancestor.png"
        execute(channel, "screendump", {"filename": str(ancestor), "format": "png"})
        with Image.open(ancestor) as frame:
            rgb = frame.convert("RGB")
            assert rgb.getpixel((left+28, top+160)) == (0, 0xc8, 0xff)
            assert rgb.getpixel(crumb) == (0x20, 0x36, 0x5a)  # Current name is not a link.
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        send_key(channel, "slash")
        await_serial(serial, transcript, b"DOOR_FILES_TO_ROOT\r\n", 5)
        root_jump = out / "door-files-root-jump.png"
        execute(channel, "screendump", {"filename": str(root_jump), "format": "png"})
        with Image.open(scrolled) as before, Image.open(root_jump) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        for key, signal in (("ret", b"DIRECTORY"), ("end", b"LAST"), ("ret", b"DIRECTORY")):
            send_key(channel, key)
            await_serial(serial, transcript, b"DOOR_FILES_"+signal+b"\r\n", 5)
        root_button = (left+550, top+76)
        click_at(channel, last_page, root_button)
        await_serial(serial, transcript, b"DOOR_FILES_TO_ROOT\r\n", 5)
        back_to_folder = out / "door-files-back-to-folder.png"
        execute(channel, "screendump", {"filename": str(back_to_folder), "format": "png"})
        with Image.open(scrolled) as before, Image.open(back_to_folder) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        send_key(channel, "home")
        await_serial(serial, transcript, b"DOOR_FILES_FIRST\r\n", 5)
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_DIRECTORY\r\n", 5)
        nested = out / "door-files-folder.png"
        execute(channel, "screendump", {"filename": str(nested), "format": "png"})
        with Image.open(nested) as frame:
            assert frame.convert("RGB").getpixel((left+42, top+133)) == (0x98, 0xae, 0xf8)
        send_key(channel, "right")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_ERROR\r\n", 5)
        failed = out / "door-files-preview-read-error.png"
        execute(channel, "screendump", {"filename": str(failed), "format": "png"})
        with Image.open(failed) as frame:
            rgb = frame.convert("RGB")
            # First glyph of "NAO FOI POSSIVEL LER O ARQUIVO" at 2x scale.
            for row, bits in enumerate((17, 25, 21, 19, 17, 17, 17)):
                for px in range(5):
                    expected = (0xf3, 0xef, 0xff) if bits & (16 >> px) else (0x20, 0x36, 0x5a)
                    assert rgb.getpixel((left+38+px*2, top+127+row*2)) == expected
        send_key(channel, "left")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        retriable = out / "door-files-preview-retry-selection.png"
        execute(channel, "screendump", {"filename": str(retriable), "format": "png"})
        with Image.open(nested) as before, Image.open(retriable) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        send_key(channel, "right")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        print("Door Files: read error shown, selection retained, and explicit preview retry succeeded.")
        text_preview = out / "door-files-text-preview.png"
        execute(channel, "screendump", {"filename": str(text_preview), "format": "png"})
        with Image.open(text_preview) as frame:
            frame = frame.convert("RGB")
            # Header must preserve metadata from the selected FAT16 row.
            for start, text in ((217, '261'), (425, "29/02/2024")):
                for col, char in enumerate(text):
                    for row, bits in enumerate(marks[char]):
                        for pixel in range(5):
                            expected = (0xf3, 0xef, 0xff) if bits & (16 >> pixel) else (0x20, 0x36, 0x5a)
                            assert frame.getpixel((left+start+col*6+pixel, top+71+row)) == expected

            # Check case and punctuation at 2x scale, not only that UTF-8 opens.
            for col, glyph in ((0, [30,17,17,17,17,17,30]), (1, [0,0,14,17,17,17,14]),
                               (4, [0,0,0,0,4,4,8]), (5, [14,8,8,8,8,8,14]),
                               (7, [0,0,31,0,31,0,0]), (11, [14,2,2,2,2,2,14])):
                for row, bits in enumerate(glyph):
                    for pixel in range(5):
                        expected = (0xf3, 0xef, 0xff) if bits & (16 >> pixel) else (0x20, 0x36, 0x5a)
                        assert frame.getpixel((left+38+col*12+pixel*2, top+127+row*2)) == expected
            # "Bounded scroll" occupies 14 columns. The tab fills columns
            # 14 and 15; lowercase t starts at the next four-column stop.
            for col, glyph in ((14, [0]*7), (15, [0]*7), (16, [8,8,30,8,8,9,6])):
                for row, bits in enumerate(glyph):
                    for pixel in range(5):
                        expected = (0xf3, 0xef, 0xff) if bits & (16 >> pixel) else (0x20, 0x36, 0x5a)
                        assert frame.getpixel((left+38+col*12+pixel*2, top+144+row*2)) == expected
        def expect_first_glyph(key, glyph, destination):
            send_key(channel, key)
            await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_SCROLL\r\n", 5)
            execute(channel, "screendump", {"filename": str(destination), "format": "png"})
            with Image.open(destination) as screenshot, Image.open(text_preview) as first:
                rgb = screenshot.convert("RGB")
                original = first.convert("RGB")
                # Keyboard scroll must retain the header, shadow and desktop
                # pixel for pixel, including the stationary PS/2 pointer.
                for rect in ((0, 0, w, top+100), (0, top+367, w, h),
                             (0, top+100, left+24, top+367),
                             (left+672, top+100, w, top+367)):
                    assert rgb.crop(rect).tobytes() == original.crop(rect).tobytes()
                for row, bits in enumerate(glyph):
                    for pixel in range(5):
                        expected = (0xf3, 0xef, 0xff) if bits & (16 >> pixel) else (0x20, 0x36, 0x5a)
                        assert rgb.getpixel((left+38+pixel*2, top+127+row*2)) == expected

        def check_track(capture, end):
            with Image.open(capture) as screenshot:
                p = screenshot.convert("RGB")
                cyan, track = (0x79, 0xdc, 0xff), (0x14, 0x25, 0x45)
                assert p.getpixel((left+653, top+131)) == (track if end else cyan)
                assert p.getpixel((left+653, top+308)) == (cyan if end else track)

        check_track(text_preview, False)
        letter_d = [30,17,17,17,17,17,30]
        letter_b = [30,17,17,30,17,17,30]
        letter_z = [31,1,2,4,8,16,31]
        capture_scroll = out / "door-files-preview-scroll.png"
        normal_line = out / "door-files-preview-line.png"
        expect_first_glyph("down", letter_b, normal_line)
        send_key(channel, "f8")
        await_serial(serial, transcript, b"DOOR_FILES_ZOOM_LARGE\r\n", 5)
        large = out / "door-files-preview-mouse-zoom.png"
        execute(channel, "screendump", {"filename": str(large), "format": "png"})
        with Image.open(large) as picture:
            rgb = picture.convert("RGB")
            for row, bits in enumerate(letter_b):
                for px in range(5):
                    expected = (0xf3,0xef,0xff) if bits & (16 >> px) else (0x20,0x36,0x5a)
                    assert rgb.getpixel((left+38+px*3,top+127+row*3)) == expected
        # Open the same guide from the preview with the pointer. F8, Home
        # and Esc are owned by the guide until it closes, not by the preview.
        help_button = (left+550, top+31)
        click_at(channel, root_button, help_button)
        await_serial(serial, transcript, b"DOOR_SHORTCUTS_OPEN\r\n", 5)
        send_key(channel, "f8")
        send_key(channel, "home")
        send_key(channel, "esc")
        await_serial(serial, transcript, b"DOOR_SHORTCUTS_CLOSED\r\n", 5)
        move_at(channel, help_button, root_button)
        preview_restored = out / "door-files-shortcuts-preview-restored.png"
        execute(channel, "screendump", {"filename": str(preview_restored), "format": "png"})
        with Image.open(large) as before, Image.open(preview_restored) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        # The pointer is still on the previous root button, now over Zoom.
        click_at(channel, root_button, root_button)
        await_serial(serial, transcript, b"DOOR_FILES_ZOOM_NORMAL\r\n", 5)
        normal_again = out / "door-files-preview-normal-again.png"
        execute(channel, "screendump", {"filename": str(normal_again), "format": "png"})
        with Image.open(normal_again) as after, Image.open(normal_line) as before:
            assert after.convert("RGB").crop(area).tobytes() == before.convert("RGB").crop(area).tobytes()
        expect_first_glyph("pgdn", letter_z, capture_scroll)
        check_track(capture_scroll, True)
        expect_first_glyph("pgdn", letter_z, out / "door-files-preview-clamped.png")
        expect_first_glyph("home", letter_d, out / "door-files-preview-top.png")
        expect_first_glyph("end", letter_z, out / "door-files-preview-end.png")
        # The preview controls use the same page operation without acting
        # on the underlying directory. Compare visible text with keyboard pages.
        cursor = root_button
        prev_sample, next_sample = (left+482, top+347), (left+585, top+347)
        bright, muted = (0x23, 0x48, 0x79), (0x1b, 0x31, 0x54)
        for idx, (target, enabled, expected, fills) in enumerate((
            (last_page, True, text_preview, (muted, bright)),
            (last_page, False, text_preview, (muted, bright)),
            (next_page, True, capture_scroll, (bright, muted)),
            (next_page, False, capture_scroll, (bright, muted)),
        )):
            click_at(channel, cursor, target)
            if enabled:
                await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_SCROLL\r\n", 5)
            after_click = out / f"door-files-preview-mouse-{idx}.png"
            execute(channel, "screendump", {"filename": str(after_click), "format": "png"})
            with Image.open(after_click) as after, Image.open(expected) as before:
                rgb = after.convert("RGB")
                assert rgb.crop(area).tobytes() == before.convert("RGB").crop(area).tobytes()
                assert tuple(rgb.getpixel(pt) for pt in (prev_sample, next_sample)) == fills
            cursor = target
        # The end points of the scrollbar jump to the same pages as Home/End.
        for idx, (target, expected) in enumerate((
            ((left+654, top+120), text_preview),
            ((left+654, top+319), capture_scroll),
        )):
            click_at(channel, cursor, target)
            await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_SCROLL\r\n", 5)
            capture = out / f"door-files-preview-track-{idx}.png"
            execute(channel, "screendump", {"filename": str(capture), "format": "png"})
            clean = (left+24, top+111, left+646, top+329)
            with Image.open(capture) as seen, Image.open(expected) as wanted:
                assert seen.convert("RGB").crop(clean).tobytes() == wanted.convert("RGB").crop(clean).tobytes()
            cursor = target
        outside_top = (left+620, top+94)
        drag_at(channel, cursor, cursor, outside_top)
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_SCROLL\r\n", 5)
        clean = (left+24, top+111, left+646, top+329)
        # Keep the software cursor outside the text crop, and prove that
        # hovering over the track after release does not scroll it back.
        released = (left+656, top+319)
        move_at(channel, outside_top, released)
        capture = out / "door-files-preview-mouse-track-drag.png"
        execute(channel, "screendump", {"filename": str(capture), "format": "png"})
        with Image.open(capture) as seen, Image.open(text_preview) as wanted:
            assert seen.convert("RGB").crop(clean).tobytes() == wanted.convert("RGB").crop(clean).tobytes()
        move_at(channel, released, next_page)
        send_key(channel, "left")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        preview_closed = out / "door-files-preview-closed.png"
        execute(channel, "screendump", {"filename": str(preview_closed), "format": "png"})
        with Image.open(nested) as before, Image.open(preview_closed) as after:
            assert before.convert("RGB").crop(area).tobytes() == after.convert("RGB").crop(area).tobytes()
        send_key(channel, "down")
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_UNSUPPORTED\r\n", 5)
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        send_key(channel, "down")
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        utf8 = out / "door-files-preview-utf8.png"
        execute(channel, "screendump", {"filename": str(utf8), "format": "png"})
        with Image.open(utf8) as picture:
            p = picture.convert("RGB")
            x, y = left+38, top+127
            # A at column 0 (not a BOM), cedilla under C, tilde above A.
            assert p.getpixel((x+2,y)) == (0xf3,0xef,0xff)
            assert p.getpixel((x+12+4,y+14)) == (0xf3,0xef,0xff)
            assert p.getpixel((x+24+2,y-2)) == (0xf3,0xef,0xff)
            assert p.getpixel((x+24+4,y-2)) == (0x20,0x36,0x5a)
            # Lowercase ç retains its x-height and cedilla after the space.
            assert p.getpixel((x+72+4,y)) == (0x20,0x36,0x5a)
            assert p.getpixel((x+72+4,y+4)) == (0xf3,0xef,0xff)
            assert p.getpixel((x+72+4,y+14)) == (0xf3,0xef,0xff)
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        # Large text is a session preference, not a property of the
        # current document. Open a different file and verify actual glyph
        # size (and the initial reading position), not just a flag.
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        send_key(channel, "f8")
        await_serial(serial, transcript, b"DOOR_FILES_ZOOM_LARGE\r\n", 5)
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        send_key(channel, "up")
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_UNSUPPORTED\r\n", 5)
        send_key(channel, "f8")  # An unavailable preview must not change the preference.
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        send_key(channel, "up")
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        inherited = out / "door-files-preview-mouse-zoom-next-file.png"
        execute(channel, "screendump", {"filename": str(inherited), "format": "png"})
        with Image.open(inherited) as picture:
            rgb = picture.convert("RGB")
            for row, bits in enumerate(letter_d):
                for px in range(5):
                    expected = (0xf3,0xef,0xff) if bits & (16 >> px) else (0x20,0x36,0x5a)
                    assert rgb.getpixel((left+38+px*3,top+127+row*3)) == expected
        send_key(channel, "f8")
        await_serial(serial, transcript, b"DOOR_FILES_ZOOM_NORMAL\r\n", 5)
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        send_key(channel, "down")
        send_key(channel, "down")
        # In the subfolder BAD.CSV sorts first alphabetically, while
        # NOTAS.LOG is largest. UTF8.MD remains selected in both orders.
        size_head = (left+552, top+109)
        for by_name, glyph, marker, filename in (
            (True, [30,17,17,30,17,17,30], b"NAME", "door-files-sort-name.png"),
            (False, [17,25,21,19,17,17,17], b"SIZE", "door-files-sort-size.png"),
        ):
            if by_name:
                send_key(channel, "f10")
            else:
                click_at(channel, next_page, size_head)
            await_serial(serial, transcript, b"DOOR_FILES_SORT_"+marker+b"\r\n", 5)
            sorted_frame = out / filename
            execute(channel, "screendump", {"filename": str(sorted_frame), "format": "png"})
            with Image.open(sorted_frame) as frame:
                rgb = frame.convert("RGB")
                for row, bits in enumerate(glyph):
                    for px in range(5):
                        expected = (0xf3,0xef,0xff) if bits & (16 >> px) else (0x1b,0x31,0x54)
                        assert rgb.getpixel((left+68+px*2, top+127+row*2)) == expected
                # The mixed-case fixture is smaller than NOTAS, but larger than BAD.
                selected_row = 2 if by_name else 1
                assert rgb.getpixel((left+28,top+120+selected_row*30+10)) == (0,0xc8,0xff)
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        send_key(channel, "f10")
        await_serial(serial, transcript, b"DOOR_FILES_SORT_DATE\r\n", 5)
        recent = out / "door-files-sort-date.png"
        execute(channel, "screendump", {"filename": str(recent), "format": "png"})
        with Image.open(recent) as frame:
            rgb = frame.convert("RGB")
            # UTF8.MD has the latest date and stays selected after moving from row 2 to row 1.
            assert rgb.getpixel((left+28,top+130)) == (0,0xc8,0xff)
            for row, bits in enumerate((17,17,17,17,17,17,14)):  # U
                for px in range(5):
                    expected = (0xf3,0xef,0xff) if bits & (16 >> px) else (0x24,0x48,0x78)
                    assert rgb.getpixel((left+68+px*2, top+127+row*2)) == expected
            assert rgb.getpixel((left+376,top+104)) == (0x79,0xdc,0xff)  # M in MAIS RECENTE
        date_head = (left+415, top+109)
        click_at(channel, size_head, date_head)
        await_serial(serial, transcript, b"DOOR_FILES_SORT_DISK\r\n", 5)
        click_at(channel, date_head, date_head)
        await_serial(serial, transcript, b"DOOR_FILES_SORT_DATE\r\n", 5)
        send_key(channel, "ret")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        send_key(channel, "f10")
        await_serial(serial, transcript, b"DOOR_FILES_SORT_DISK\r\n", 5)
        move_at(channel, date_head, next_page)
        print("Door Files: date ordering by header and F10 preserves the selected file.")
        send_key(channel, "backspace")
        await_serial(serial, transcript, b"DOOR_FILES_PARENT\r\n", 5)
        # ARQUIVO holds the separate persistent EIO fixture. Test explicit
        # retries without conflating the failure with an absent volume.
        for key, marker in (("end", b"LAST"), ("ret", b"DIRECTORY"), ("home", b"FIRST")):
            send_key(channel, key)
            await_serial(serial, transcript, b"DOOR_FILES_" + marker + b"\r\n", 5)
        failures = []
        for attempt in range(2):
            send_key(channel, "ret")
            await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_ERROR\r\n", 5)
            frame = out / f"door-files-persistent-error-{attempt}.png"
            execute(channel, "screendump", {"filename": str(frame), "format": "png"})
            with Image.open(frame) as image:
                failures.append(image.convert("RGB").crop(area).tobytes())
            send_key(channel, "esc")
            await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
        assert failures[0] == failures[1]
        print("Door Files: two explicit attempts reported the same persistent read error.")
        print("Door Files: LOG and Markdown rendered as plain UTF-8; binary CSV still rejected.")
        print("Door Files: read-only FAT16 root, file sizes and dates, letter jump, Home/End and Page Up/Down, folder navigation and Backspace restored the selected folder and viewport pixel-for-pixel.")
    else:
        print("Door Files: missing virtual volume reported without a crash.")
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_FILES_CLOSED\r\n", 5)
    if has_disk:
        # The calculator or terminal can regain focus when Files closes.
        # Use the global Start menu, not a character that the app can consume.
        send_key(channel, "f1")
        await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
        send_key(channel, "ret")  # System is the first Start menu entry.
        await_serial(serial, transcript, b"DOOR_DESKTOP_SYSTEM\r\n", 5)
        print("Door Files: returned to the desktop and opened System after persistent EIO.")


def send_key(channel, key):
    execute(channel, "input-send-event", {"events": [
        {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": key}}}
        for down in (True, False)
    ]})


def check_focus(channel, serial, transcript, path):
    for marker in (b"OVERVIEW", b"SYSTEM", b"FILES", b"TERMINAL", b"CALCULATOR", b"SHORTCUTS", b"OVERVIEW"):
        send_key(channel, "tab")
        await_serial(serial, transcript, b"DOOR_DESKTOP_FOCUS_" + marker + b"\r\n", 5)
    for marker in (b"SHORTCUTS", b"CALCULATOR", b"TERMINAL"):
        execute(channel, "input-send-event", {"events": [
            {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": key}}}
            for key, down in (("shift", True), ("tab", True), ("tab", False), ("shift", False))
        ]})
        await_serial(serial, transcript, b"DOOR_DESKTOP_FOCUS_" + marker + b"\r\n", 5)
    send_key(channel, "ret")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL\r\n", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n", 5)
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as capture:
        frame = capture.convert("RGB")
        x, y = (frame.width-768)//2, (frame.height-472)//2
        assert frame.getpixel((x+420, y+430)) == (0x00, 0xc8, 0xff)
        assert frame.getpixel((x+70, y+113)) == (0x11, 0x1e, 0x37)
        assert frame.getpixel((x+17, y+183)) == (0x24, 0x48, 0x78)
    execute(channel, "input-send-event", {"events": [
        {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": key}}}
        for key, down in (("shift", True), ("tab", True), ("tab", False), ("shift", False))
    ]})
    await_serial(serial, transcript, b"DOOR_DESKTOP_FOCUS_FILES\r\n", 5)
    send_key(channel, "ret")
    await_serial(serial, transcript, b"DOOR_FILES_ROOT\r\n", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_FILES_CLOSED\r\n", 5)
    restored = path.with_name("door-focus-files.png")
    execute(channel, "screendump", {"filename": str(restored), "format": "png"})
    with Image.open(restored) as capture:
        frame = capture.convert("RGB")
        x, y = (frame.width-768)//2, (frame.height-472)//2
        assert frame.getpixel((x+40, y+311)) == (0x00, 0xc8, 0xff)
        assert frame.getpixel((x+420, y+430)) != (0x00, 0xc8, 0xff)
    print("Door desktop focus: Tab, Shift+Tab, Enter, and restored focus verified in QEMU.")


def check_calc(channel, serial, transcript, path, mouse, w, h):
    def display(value):
        await_serial(serial, transcript, b"DOOR_CALC_DISPLAY " + value + b"\r\n", 5)

    x, y = (w-380)//2, (h-368)//2
    send_key(channel, "c")
    display(b"0")
    send_key(channel, "7")
    display(b"7")
    plus = (x+16+3*89+40, y+128+3*58+24)
    click_at(channel, mouse, plus)
    display(b"7")
    send_key(channel, "5")
    display(b"5")
    send_key(channel, "ret")
    display(b"12")
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as capture:
        frame = capture.convert("RGB")
        assert frame.getpixel((x+190, y)) == (0x4d, 0x86, 0xff)
        assert frame.getpixel((x+16+2*89+8, y+128+3*58+8)) == (0x79, 0xdc, 0xff)
        # Result glyphs are inside the app display, with anti-aliased edges.
        result = frame.crop((x+303, y+63, x+352, y+104)).convert("RGB")
        palette = set(result.getdata())
        assert (0xf3, 0xef, 0xff) in palette and (0x18, 0x15, 0x25) in palette
        assert len(palette) >= 12
        columns = [any(result.getpixel((col, row)) == (0xf3, 0xef, 0xff)
                       for row in range(result.height)) for col in range(result.width)]
        assert sum(v and not (i and columns[i-1]) for i, v in enumerate(columns)) == 2
    for key, value in (("9", b"9"), ("slash", b"9"), ("0", b"0"), ("ret", b"Erro"),
                       ("c", b"0")):
        send_key(channel, key)
        display(value)
    send_key(channel, "num_lock")
    for key, value in (("kp_8", b"8"), ("kp_add", b"8"), ("kp_2", b"2"), ("kp_enter", b"10"),
                       ("kp_divide", b"10"), ("kp_5", b"5"), ("kp_enter", b"2"), ("c", b"0")):
        send_key(channel, key)
        display(value)
    send_key(channel, "num_lock")
    print("Door numeric keypad: Num Lock, digits, operators and keypad Enter passed in QEMU.")
    click_at(channel, plus, (x+350, y+24))
    await_serial(serial, transcript, b"DOOR_CALC_CLOSED\r\n", 5)
    send_key(channel, "c")
    display(b"0")
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_CALC_CLOSED\r\n", 5)
    print("Door calculator: keyboard and pointer, 7 + 5 = 12, divide-by-zero, and close verified in QEMU.")


def check_window_drag(channel, serial, transcript, directory, out, w, h):
    def capture(path):
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as picture:
            return picture.convert("RGB")

    moved = b"DOOR_WINDOW_MOVED\r\n"
    display = b"DOOR_CALC_DISPLAY "
    tx, ty = (w-608)//2, (h-316)//2
    cx, cy = (w-380)//2, (h-368)//2
    mouse = cx+350, cy+24  # Calculator close in the previous test.
    background = capture(directory / "before-terminal.png")
    send_key(channel, "t")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL\r\n", 5)
    send_key(channel, "i")
    await_serial(serial, transcript, b"i", 5)
    before = capture(directory / "before-drag.png")

    def move_key(key, result):
        send_key(channel, key)
        await_serial(serial, transcript, f"DOOR_KEY_MOVE_{result}\r\n".encode(), 5)

    # F7 moves the window, not the text at the prompt. Esc restores every pixel.
    move_key("f7", "STARTED")
    move_key("right", "STEP")
    move_key("up", "STEP")
    send_key(channel, "x")
    preview = capture(out / "door-keyboard-move.png")
    mx, my = tx+24, ty-24
    assert preview.getpixel((mx+304, my)) == (0x00, 0xc8, 0xff)
    assert preview.getpixel((mx+608-204+8, my+14)) == (0x19, 0x44, 0x66)
    move_key("esc", "CANCELLED")
    assert capture(directory / "keyboard-cancel.png").tobytes() == before.tobytes()

    # Enter commits; reversing the movement and pressing F7 again also commits.
    move_key("f7", "STARTED")
    move_key("left", "STEP")
    move_key("down", "STEP")
    move_key("ret", "CONFIRMED")
    saved = capture(directory / "keyboard-confirm.png")
    assert saved.getpixel((tx-24+304, ty+24)) == (0x4d, 0x86, 0xff)
    send_key(channel, "f5")
    await_serial(serial, transcript, b"DOOR_WORKSPACE_REVEALED\r\n", 5)
    send_key(channel, "f5")
    await_serial(serial, transcript, b"DOOR_WORKSPACE_RESTORED\r\n", 5)
    assert capture(directory / "keyboard-full.png").tobytes() == saved.tobytes()
    move_key("f7", "STARTED")
    move_key("right", "STEP")
    move_key("up", "STEP")
    move_key("f7", "CONFIRMED")
    assert capture(directory / "keyboard-return.png").tobytes() == before.tobytes()
    print("Door keyboard move: F7, arrows, commit, rollback, retained input and pixel equivalence verified in QEMU.")

    title = tx+180, ty+24
    dx, dy = -72, 57
    mouse2 = title[0]+dx, title[1]+dy
    drag_at(channel, mouse, title, mouse2)
    await_serial(serial, transcript, moved, 5)
    after = capture(out / "door-terminal-moved.png")
    box = tx+12, ty+50, tx+596, ty+304
    dest = box[0]+dx, box[1]+dy, box[2]+dx, box[3]+dy
    assert after.getpixel((tx+dx+304, ty+dy)) == (0x4d, 0x86, 0xff)
    assert before.crop(box).tobytes() == after.crop(dest).tobytes()
    shadow_x, shadow_top = tx+dx+304, ty+dy+316
    for offset in (0, 5, 12, 16):
        point = shadow_x, shadow_top+offset
        base = background.getpixel(point)
        ramp = (16-offset)*256//16
        alpha = ((ramp*ramp >> 8)*144) >> 8
        expected = tuple((a*(256-alpha)+b*alpha+128)>>8
                         for a,b in zip(base, (0x03, 0x06, 0x16)))
        assert after.getpixel(point) == expected, (point, after.getpixel(point), expected)
    exposed = tx+100, ty, tx+400, ty+dy
    assert after.crop(exposed).tobytes() == background.crop(exposed).tobytes()
    # Force the normal full-scene path and compare every pixel at the same cursor position.
    send_key(channel, "f5")
    await_serial(serial, transcript, b"DOOR_WORKSPACE_REVEALED\r\n", 5)
    send_key(channel, "f5")
    await_serial(serial, transcript, b"DOOR_WORKSPACE_RESTORED\r\n", 5)
    full = capture(directory / "full-repaint.png")
    assert after.tobytes() == full.tobytes(), "partial drag repaint differs from full repaint"
    print("Door soft window shadow: falloff and pixel-exact dirty redraw verified in QEMU.")
    for key in "nfo":
        send_key(channel, key)
        await_serial(serial, transcript, key.encode(), 5)
    send_key(channel, "ret")
    assert b"kernel proprio" in await_serial(serial, transcript, b"door> ", 5)

    drag_at(channel, mouse2, mouse2, (0, 0))
    await_serial(serial, transcript, moved, 5)
    clamped = capture(directory / "clamped.png")
    assert clamped.getpixel((8+304, 8)) == (0x4d, 0x86, 0xff)
    mouse = 8+580, 8+24
    click_at(channel, (0, 0), mouse)
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n", 5)

    send_key(channel, "c")
    await_serial(serial, transcript, display+b"0\r\n", 5)
    send_key(channel, "7")
    await_serial(serial, transcript, display+b"7\r\n", 5)
    plus = cx+16+307, cy+128+3*58+24
    click_at(channel, mouse, plus)
    await_serial(serial, transcript, display+b"7\r\n", 5)
    title = cx+150, cy+24
    dx, dy = 64, 55
    mouse = title[0]+dx, title[1]+dy
    drag_at(channel, plus, title, mouse)
    await_serial(serial, transcript, moved, 5)
    five = cx+dx+16+89+40, cy+dy+128+58+24
    click_at(channel, mouse, five)
    await_serial(serial, transcript, display+b"5\r\n", 5)
    send_key(channel, "ret")
    await_serial(serial, transcript, display+b"12\r\n", 5)
    calc = capture(out / "door-calculator-moved.png")
    assert calc.getpixel((cx+dx+190, cy+dy)) == (0x4d, 0x86, 0xff)
    click_at(channel, five, (cx+dx+350, cy+dy+24))
    await_serial(serial, transcript, b"DOOR_CALC_CLOSED\r\n", 5)
    print("Door draggable windows: placement, screen bounds, retained terminal input and calculator state verified in QEMU.")
    return cx+dx+350, cy+dy+24


def check_start(channel, serial, transcript, out, mouse, w, h):
    x, y = (w-768)//2, (h-472)//2
    top = x+32, y+28
    click_at(channel, mouse, top)
    await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
    send_key(channel, "tab")
    await_serial(serial, transcript, b"DOOR_START_FOCUS\r\n", 5)
    path = out / "door-start-menu.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as capture:
        frame = capture.convert("RGB")
        assert frame.getpixel((x+200, y+61+41+40+12)) == (0x24, 0x48, 0x78)
    send_key(channel, "ret")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL\r\n", 5)
    send_key(channel, "i")
    await_serial(serial, transcript, b"i", 5)
    send_key(channel, "meta_l")
    await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
    for key, row in (("up", 3), ("down", 0), ("down", 1)):
        send_key(channel, key)
        await_serial(serial, transcript, b"DOOR_START_FOCUS\r\n", 5)
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as capture:
            assert capture.getpixel((x+200, y+61+41+40*row+12))[:3] == (0x24, 0x48, 0x78)
    send_key(channel, "up")
    await_serial(serial, transcript, b"DOOR_START_FOCUS\r\n", 5)
    send_key(channel, "up")
    await_serial(serial, transcript, b"DOOR_START_FOCUS\r\n", 5)
    send_key(channel, "ret")
    await_serial(serial, transcript, b"DOOR_FILES_ROOT\r\n", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_FILES_CLOSED\r\n", 5)
    send_key(channel, "f1")
    await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
    send_key(channel, "f1")
    await_serial(serial, transcript, b"DOOR_START_CLOSED\r\n", 5)
    for key in "nfo":
        send_key(channel, key)
        await_serial(serial, transcript, key.encode(), 5)
    send_key(channel, "ret")
    assert b"kernel proprio" in await_serial(serial, transcript, b"door> ", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n", 5)

    send_key(channel, "m")
    await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
    calc = x+60, y+61+41+80+15
    move_at(channel, top, calc)
    await_serial(serial, transcript, b"DOOR_START_FOCUS\r\n", 5)
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as capture:
        assert capture.getpixel((x+200, y+61+41+80+12))[:3] == (0x24, 0x48, 0x78)
    left_button(channel, True)
    left_button(channel, False)
    await_serial(serial, transcript, b"DOOR_CALC_DISPLAY 0\r\n", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_CALC_CLOSED\r\n", 5)
    click_at(channel, calc, top)
    await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
    files = x+60, y+61+41+120+15
    move_at(channel, top, files)
    await_serial(serial, transcript, b"DOOR_START_FOCUS\r\n", 5)
    path = out / "door-start-files.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as capture:
        assert capture.getpixel((x+200, y+61+41+120+12))[:3] == (0x24, 0x48, 0x78)
    left_button(channel, True)
    left_button(channel, False)
    await_serial(serial, transcript, b"DOOR_FILES_ROOT\r\n", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_FILES_CLOSED\r\n", 5)
    print("Door Start menu: Files opens by keyboard and mouse; terminal input survives.")
    return files


def check_two_windows(channel, serial, transcript, directory, out, mouse, w, h):
    def capture(path):
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as f:
            return f.convert("RGB")

    def calc(value):
        await_serial(serial, transcript, b"DOOR_CALC_DISPLAY " + value + b"\r\n", 5)

    tx, ty = (w-608)//2, (h-316)//2
    cx, cy = (w-380)//2, (h-368)//2
    terminal_pixel, calc_pixel = (tx+64, ty), (cx+190, cy)
    foreground, back = (0x4d,0x86,0xff), (0x31,0x40,0x64)
    send_key(channel, "f2")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL\r\n", 5)
    send_key(channel, "i")
    await_serial(serial, transcript, b"i", 5)
    send_key(channel, "f3")
    calc(b"0")
    send_key(channel, "7")
    calc(b"7")
    first = capture(directory / "before-background-output.png")
    assert first.getpixel(terminal_pixel) == back
    assert first.getpixel(calc_pixel) == foreground
    # The serial channel still updates the terminal behind the calculator.
    serial.sendall(b"nfo\r")
    assert b"kernel proprio" in await_serial(serial, transcript, b"door> ", 5)
    both = capture(out / "door-two-windows.png")
    region = cx+16, cy+46, cx+364, cy+352
    assert first.crop(region).tobytes() == both.crop(region).tobytes()

    send_key(channel, "f6")
    await_serial(serial, transcript, b"DOOR_APP_FOCUS_TERMINAL\r\n", 5)
    raised = capture(directory / "terminal-raised.png")
    assert raised.getpixel(terminal_pixel) == foreground
    assert raised.getpixel(calc_pixel) == back
    # A click on the exposed title raises the other app without resetting it.
    click_at(channel, mouse, (cx+150,cy+21))
    await_serial(serial, transcript, b"DOOR_APP_FOCUS_CALC\r\n", 5)
    send_key(channel, "5")
    calc(b"75")
    send_key(channel, "f6")
    await_serial(serial, transcript, b"DOOR_APP_FOCUS_TERMINAL\r\n", 5)
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n", 5)
    send_key(channel, "1")
    calc(b"751")
    send_key(channel, "esc")
    await_serial(serial, transcript, b"DOOR_CALC_CLOSED\r\n", 5)
    print("Door multiple windows: stacking, F6, mouse focus, background output, and state verified in QEMU.")
    return cx+150,cy+21


def check_minimize(channel, serial, transcript, out, mouse, w, h):
    def wait(mark):
        return await_serial(serial, transcript, mark, 5)

    def display(value):
        wait(b"DOOR_CALC_DISPLAY " + value + b"\r\n")

    tx, ty = (w-608)//2, (h-316)//2
    cx, cy = (w-380)//2, (h-368)//2
    x, y = (w-768)//2, (h-472)//2
    send_key(channel, "f2")
    wait(b"DOOR_DESKTOP_TERMINAL\r\n")
    send_key(channel, "i")
    wait(b"i")
    send_key(channel, "f4")
    wait(b"DOOR_APP_MINIMIZED_TERMINAL\r\n")
    serial.sendall(b"nfo\r")
    assert b"kernel proprio" in wait(b"door> ")
    path = out / "door-minimized.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as picture:
        frame = picture.convert("RGB")
        assert frame.getpixel((x+486,y+463)) == (0x8b,0x9e,0xbd)
        assert frame.getpixel((tx+304,ty)) != (0x4d,0x86,0xff)
    dock = x+452,y+448
    click_at(channel, mouse, dock)
    wait(b"DOOR_APP_FOCUS_TERMINAL\r\n")
    # The status from the formerly hidden command is now visible in the terminal.
    path = out / "door-restored-terminal.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as picture:
        frame = picture.convert("RGB")
        assert frame.getpixel((x+486,y+463)) == (0x00,0xc8,0xff)
        assert frame.getpixel((tx+304,ty)) == (0x4d,0x86,0xff)
        assert frame.getpixel((tx+20+5*12+2,ty+58+2*16+4)) == (0xe7,0xf6,0xff)

    send_key(channel, "f3")
    display(b"0")
    send_key(channel, "8")
    display(b"8")
    click = cx+16+3*89+40,cy+128+3*58+24
    click_at(channel, dock, click)
    display(b"8")
    click_at(channel, click, (cx+380-68,cy+24))
    wait(b"DOOR_APP_MINIMIZED_CALC\r\n")
    send_key(channel, "f3")
    wait(b"DOOR_APP_FOCUS_CALC\r\n")
    send_key(channel, "2")
    display(b"2")
    send_key(channel, "ret")
    display(b"10")
    print("Door minimize: mouse/F4, dock/F3 restore, task indicators and preserved app state passed in QEMU.")
    return cx+380-68,cy+24


def check_reveal(channel, serial, transcript, out, mouse, w, h):
    def wait(marker):
        await_serial(serial, transcript, marker, 5)

    x,y=(w-768)//2,(h-472)//2
    calc=(w//2,(h-368)//2)
    terminal=((w-608)//2+64,(h-316)//2)
    blue=(0x4d,0x86,0xff)
    send_key(channel,"f5")
    wait(b"DOOR_WORKSPACE_REVEALED\r\n")
    path=out/"door-show-desktop.png"
    execute(channel,"screendump",{"filename":str(path),"format":"png"})
    with Image.open(path) as frame:
        assert frame.getpixel((x+486,y+463))[:3]==(0x8b,0x9e,0xbd)
        assert frame.getpixel((x+673,y+463))[:3]==(0x8b,0x9e,0xbd)
        assert frame.getpixel(calc)[:3]!=blue and frame.getpixel(terminal)[:3]!=blue
    button=(x+731,y+449)
    click_at(channel,mouse,button)
    wait(b"DOOR_WORKSPACE_RESTORED\r\n")
    # '+' on the calculator keypad, avoiding host keyboard layout assumptions.
    plus=((w-380)//2+16+3*89+40,(h-368)//2+128+3*58+24)
    click_at(channel,button,plus)
    wait(b"DOOR_CALC_DISPLAY 10\r\n")
    send_key(channel,"6")
    wait(b"DOOR_CALC_DISPLAY 6\r\n")
    send_key(channel,"ret")
    wait(b"DOOR_CALC_DISPLAY 16\r\n")
    calc_task=(x+615,y+448)
    click_at(channel,plus,calc_task)
    wait(b"DOOR_APP_MINIMIZED_CALC\r\n")
    send_key(channel,"f5")
    wait(b"DOOR_WORKSPACE_REVEALED\r\n")
    click_at(channel,calc_task,button)
    wait(b"DOOR_WORKSPACE_RESTORED\r\n")
    execute(channel,"screendump",{"filename":str(out/"door-workspace-restored.png"),"format":"png"})
    with Image.open(out/"door-workspace-restored.png") as frame:
        assert frame.getpixel(terminal)[:3]==blue
        assert frame.getpixel((x+673,y+463))[:3]==(0x8b,0x9e,0xbd)
    print("Door Show Desktop: keyboard hide, pointer restore, preserved focus and previously minimized apps verified in QEMU.")
    return button


def check_arrange(channel, serial, transcript, out, mouse, w, h):
    def wait(text):
        return await_serial(serial, transcript, text, 5)

    arranged = b"DOOR_WINDOWS_ARRANGED\r\n"
    send_key(channel, "f8")  # Calculator remains minimized after checking Show Desktop.
    wait(b"DOOR_WINDOWS_ARRANGE_UNAVAILABLE\r\n")
    send_key(channel, "f3")
    wait(b"DOOR_APP_FOCUS_CALC\r\n")
    send_key(channel, "f2")
    wait(b"DOOR_APP_FOCUS_TERMINAL\r\n")
    send_key(channel, "i")
    wait(b"i")
    send_key(channel, "f8")
    wait(arranged)
    tx, top = (w-608-24-380)//2, (h-368)//2
    cx = tx+608+24
    dock_x, dock_y = (w-768)//2, (h-472)//2
    button = dock_x+707, dock_y+449
    path = out/"door-windows-arranged.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as image:
        frame = image.convert("RGB")
        assert frame.getpixel((tx+304, top)) == (0x4d, 0x86, 0xff)
        assert frame.getpixel((cx+190, top)) == (0x31, 0x40, 0x64)
        assert frame.getpixel((tx+608+12, top)) not in ((0x4d, 0x86, 0xff), (0x31, 0x40, 0x64))
        assert frame.getpixel((dock_x+699, dock_y+444)) == (0x79, 0xdc, 0xff)
    for key in "nfo":
        send_key(channel, key)
        wait(key.encode())
    send_key(channel, "ret")
    assert b"kernel proprio" in wait(b"door> ")

    send_key(channel, "f6")
    wait(b"DOOR_APP_FOCUS_CALC\r\n")
    plus = cx+16+3*89+40, top+128+3*58+24
    click_at(channel, mouse, plus)
    wait(b"DOOR_CALC_DISPLAY 16\r\n")
    send_key(channel, "2")
    wait(b"DOOR_CALC_DISPLAY 2\r\n")
    send_key(channel, "ret")
    wait(b"DOOR_CALC_DISPLAY 18\r\n")

    # Center from an aligned, non-centered position; Escape restores exactly
    # the previous rectangle. Enter instead accepts that intermediate move.
    centered_x, centered_y = (w-380)//2, (h-368)//2
    centered_before = out/"door-window-centering-before.png"
    execute(channel, "screendump", {"filename": str(centered_before), "format": "png"})
    for end_key, marker in (("esc", b"DOOR_KEY_MOVE_CANCELLED"), ("ret", b"DOOR_KEY_MOVE_CONFIRMED")):
        send_key(channel, "f7")
        wait(b"DOOR_KEY_MOVE_STARTED\r\n")
        send_key(channel, "home")
        wait(b"DOOR_KEY_MOVE_CENTERED\r\n")
        center_path = out/"door-window-centered-keyboard.png"
        execute(channel, "screendump", {"filename": str(center_path), "format": "png"})
        with Image.open(center_path) as image:
            frame = image.convert("RGB")
            assert frame.getpixel((centered_x+190, centered_y)) == (0x00, 0xc8, 0xff)
            assert frame.getpixel((centered_x+380-204+94, centered_y+20)) == (0x19, 0x44, 0x66)
        send_key(channel, end_key)
        wait(marker+b"\r\n")
        result_path = out/("door-window-centered-"+end_key+".png")
        execute(channel, "screendump", {"filename": str(result_path), "format": "png"})
        with Image.open(result_path) as image:
            x = cx if end_key == "esc" else centered_x
            frame = image.convert("RGB")
            assert frame.getpixel((x+190, centered_y)) == (0x4d, 0x86, 0xff)
            if end_key == "esc":
                with Image.open(centered_before) as before:
                    assert frame.tobytes() == before.convert("RGB").tobytes()
    # Page keys preserve x while snapping the full window inside the frame.
    # Cancel after both jumps; prior geometry, active border and pixels return.
    send_key(channel, "f7")
    wait(b"DOOR_KEY_MOVE_STARTED\r\n")
    for key, marker, snapped_y in (("pgup", b"DOOR_KEY_MOVE_TOP", 8),
                                    ("pgdn", b"DOOR_KEY_MOVE_BOTTOM", h-368-16)):
        send_key(channel, key)
        wait(marker+b"\r\n")
        snap_path = out/("door-window-edge-"+key+".png")
        execute(channel, "screendump", {"filename": str(snap_path), "format": "png"})
        with Image.open(snap_path) as image:
            frame = image.convert("RGB")
            assert frame.getpixel((centered_x+190, snapped_y)) == (0x00, 0xc8, 0xff)
            assert frame.getpixel((centered_x+190, snapped_y+367)) == (0x4d, 0x86, 0xff)
    send_key(channel, "esc")
    wait(b"DOOR_KEY_MOVE_CANCELLED\r\n")
    snap_restored = out/"door-window-edge-restored.png"
    execute(channel, "screendump", {"filename": str(snap_restored), "format": "png"})
    with Image.open(snap_restored) as actual, Image.open(out/"door-window-centered-ret.png") as previous:
        assert actual.convert("RGB").tobytes() == previous.convert("RGB").tobytes()
    # Displace the calculator and exercise the actual dock button to restore alignment.
    send_key(channel, "f7")
    wait(b"DOOR_KEY_MOVE_STARTED\r\n")
    send_key(channel, "right")
    wait(b"DOOR_KEY_MOVE_STEP\r\n")
    send_key(channel, "ret")
    wait(b"DOOR_KEY_MOVE_CONFIRMED\r\n")
    click_at(channel, plus, button)
    wait(arranged)
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as image:
        frame = image.convert("RGB")
        assert frame.getpixel((tx+304, top)) == (0x31, 0x40, 0x64)
        assert frame.getpixel((cx+190, top)) == (0x4d, 0x86, 0xff)
    print("Door window arrangement: shortcut and dock, focus, hidden windows and preserved app state verified.")
    return button


def check_dock_hints(channel, serial, transcript, out, mouse, w, h):
    x, dock = (w-768)//2, expected_dock_top(h)
    neutral, arrange, reveal = (x+689, dock-14), (x+707, dock+23), (x+731, dock+23)
    crop = (x+350, dock+53, x+768, dock+81)

    def capture(name):
        path = out/name
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as frame:
            return frame.convert("RGB").crop(crop).tobytes()

    move_at(channel, mouse, neutral)
    plain = capture("door-dock-no-hint.png")
    move_at(channel, neutral, arrange)
    paired = capture("door-dock-arrange-hint.png")
    assert plain != paired
    assert b"\x36\x51\x7a" in paired
    send_key(channel, "f1")
    await_serial(serial, transcript, b"DOOR_START_OPEN\r\n", 5)
    assert capture("door-dock-modal-no-hint.png") == plain
    send_key(channel, "f1")
    await_serial(serial, transcript, b"DOOR_START_CLOSED\r\n", 5)
    assert capture("door-dock-repainted-hint.png") == paired
    move_at(channel, arrange, reveal)
    showing = capture("door-dock-show-hint.png")
    assert showing != plain and showing != paired
    send_key(channel, "f5")
    await_serial(serial, transcript, b"DOOR_WORKSPACE_REVEALED\r\n", 5)
    restoring = capture("door-dock-restore-hint.png")
    assert restoring != plain and restoring != showing
    send_key(channel, "f5")
    await_serial(serial, transcript, b"DOOR_WORKSPACE_RESTORED\r\n", 5)
    move_at(channel, reveal, neutral)
    assert capture("door-dock-hint-cleared.png") == plain
    print("Door dock hints: hover, current action, menu suppression and pixel-exact removal verified in QEMU.")
    return neutral



def check_history(channel, serial, transcript, out, w, h):
    def wait(marker):
        return await_serial(serial, transcript, marker, 5)

    def type_word(word):
        for key in word:
            send_key(channel, key)
            wait(key.encode())

    def submit(marker):
        send_key(channel, "ret")
        assert marker in wait(b"door> ")

    def recall(key, erased, word):
        send_key(channel, key)
        assert wait(b"\b \b"*erased+word).endswith(word)

    send_key(channel, "f2")
    wait(b"DOOR_APP_FOCUS_TERMINAL\r\n")
    type_word("mem")
    submit(b"Paginas no alocador de RAM: ")
    type_word("info")
    submit(b"kernel proprio")
    type_word("me")
    recall("up", 2, b"info")
    recall("up", 4, b"mem")
    recall("down", 3, b"info")
    recall("down", 4, b"me")
    type_word("m")
    submit(b"Paginas no alocador de RAM: ")

    recall("up", 0, b"mem")
    type_word("x")
    send_key(channel, "esc")
    wait(b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n")
    send_key(channel, "f2")
    wait(b"DOOR_DESKTOP_TERMINAL\r\n")
    recall("up", 0, b"mem")
    path = out/"door-terminal-history.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as frame:
        x, y = (w-608)//2+20+6*12, (h-316)//2+58+16
        assert frame.getpixel((x, y))[:3] == (0xe7, 0xf6, 0xff)
    submit(b"Paginas no alocador de RAM: ")
    print("Door Terminal history: Up/Down, draft restoration and guest-session recall verified in QEMU.")

    # Change an existing command in-place, including a history round trip with
    # the cursor in the middle of the draft rather than at its end.
    type_word("mxm")
    send_key(channel, "home")
    assert wait(b"\b\b\b").endswith(b"\b\b\b")
    send_key(channel, "right")
    wait(b"m")
    path = out/"door-terminal-caret.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as frame:
        # Only the active caret should use the exact Nexus ciano inside
        # the terminal content, and it should start one column after "door> ".
        x = (w-608)//2+20+7*12
        tx, ty = (w-608)//2+20, (h-316)//2+58
        points = [(cx, cy) for cy in range(ty, ty+240)
                  for cx in range(tx, tx+560)
                  if frame.getpixel((cx, cy))[:3] == (0, 200, 255)]
        assert points and min(cx for cx, _ in points) == x and len(points) == 20, points[:24]
    send_key(channel, "delete")
    wait(b"m \b\b")
    send_key(channel, "e")
    wait(b"em\b")
    send_key(channel, "end")
    wait(b"m")
    send_key(channel, "backspace")
    wait(b"\b \b")
    type_word("m")
    submit(b"Paginas no alocador de RAM: ")
    type_word("ifno")
    send_key(channel, "home")
    wait(b"\b\b\b\b")
    send_key(channel, "right")
    wait(b"i")
    send_key(channel, "up")
    wait(b"\b \b"*4+b"mem")
    send_key(channel, "down")
    wait(b"\b \b"*3+b"ifno\b\b\b")
    send_key(channel, "delete")
    wait(b"no \b\b\b")
    send_key(channel, "n")
    wait(b"nno\b\b")
    send_key(channel, "delete")
    wait(b"o \b\b")
    send_key(channel, "f")
    wait(b"fo\b")
    submit(b"kernel proprio")
    print("Door Terminal editing: insertion, deletion, Home/End, visible caret and draft position verified in QEMU.")


def check_window_shortcuts(channel, serial, transcript, out, w, h):
    def wait(marker):
        return await_serial(serial, transcript, marker, 5)

    def alt(key, repeat=False):
        events = [("alt", True), (key, True)]
        if repeat:
            events.append((key, True))
        events += [(key, False), ("alt", False)]
        execute(channel, "input-send-event", {"events": [
            {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}
            for name, down in events
        ]})

    for key in "inf":
        send_key(channel, key)
        wait(key.encode())
    alt("tab")
    wait(b"DOOR_APP_FOCUS_CALC\r\n")
    send_key(channel, "c")
    wait(b"DOOR_CALC_DISPLAY 0\r\n")
    send_key(channel, "9")
    wait(b"DOOR_CALC_DISPLAY 9\r\n")
    alt("tab")
    wait(b"DOOR_APP_FOCUS_TERMINAL\r\n")
    send_key(channel, "o")
    wait(b"o")
    send_key(channel, "ret")
    assert b"kernel proprio" in wait(b"door> ")

    alt("f4", repeat=True)
    wait(b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n")
    send_key(channel, "f4")
    wait(b"DOOR_APP_MINIMIZED_CALC\r\n")
    alt("tab")
    wait(b"DOOR_APP_FOCUS_CALC\r\n")
    path = out/"door-alt-tab-restored.png"
    execute(channel, "screendump", {"filename": str(path), "format": "png"})
    with Image.open(path) as frame:
        tx, cx, top = (w-608-24-380)//2, (w-608-24-380)//2+608+24, (h-368)//2
        assert frame.getpixel((cx+190, top))[:3] == (0x4d, 0x86, 0xff)
        assert frame.getpixel((tx+304, top))[:3] not in ((0x4d, 0x86, 0xff), (0x31, 0x40, 0x64))
    send_key(channel, "ret")
    wait(b"DOOR_CALC_DISPLAY 9\r\n")
    alt("f4")
    wait(b"DOOR_CALC_CLOSED\r\n")
    send_key(channel, "f3")
    wait(b"DOOR_CALC_DISPLAY 0\r\n")
    print("Door window shortcuts: Alt+Tab preserves app state and restores minimized windows; Alt+F4 closes only the focused app.")


def check_terminal_scrollback(channel, serial, transcript, out, w, h):
    def wait(marker):
        return await_serial(serial, transcript, marker, 5)

    def shift(key):
        execute(channel, "input-send-event", {"events": [
            {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}
            for name, down in (("shift", True), (key, True), (key, False), ("shift", False))
        ]})

    def capture(path):
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as image:
            return image.convert("RGB")

    send_key(channel, "f2")
    wait(b"DOOR_DESKTOP_TERMINAL\r\n")
    for i in range(42):
        command = b"mem" if i < 38 else b"info"
        serial.sendall(command+b"\r")
        assert (b"64\r\n" if command == b"mem" else b"kernel proprio") in wait(b"door> ")
    for key in "inf":
        send_key(channel, key)
        wait(key.encode())
    live = capture(out/"door-terminal-live.png")
    for _ in range(5):
        shift("pgup")
        wait(b"DOOR_TERMINAL_SCROLL_UP\r\n")
    old = capture(out/"door-terminal-scrollback.png")
    tx, ty = (w-608)//2+20, (h-316)//2+58
    content = tx, ty, tx+550, ty+240
    assert old.getpixel((tx-6, ty)) == (0x79, 0xdc, 0xff)
    assert old.crop(content).tobytes() != live.crop(content).tobytes()
    assert (0, 200, 255) not in set(old.crop(content).getdata()), "live caret shown in history"
    for _ in range(5):
        shift("pgdn")
        wait(b"DOOR_TERMINAL_SCROLL_DOWN\r\n")
    assert live.tobytes() == capture(out/"door-terminal-live.png").tobytes()
    shift("home")
    wait(b"DOOR_TERMINAL_SCROLL_FIRST\r\n")
    assert old.tobytes() == capture(out/"door-terminal-oldest.png").tobytes()
    shift("end")
    wait(b"DOOR_TERMINAL_SCROLL_LIVE\r\n")
    assert live.tobytes() == capture(out/"door-terminal-live.png").tobytes()
    shift("home")
    wait(b"DOOR_TERMINAL_SCROLL_FIRST\r\n")
    send_key(channel, "o")
    wait(b"o")
    resumed = capture(out/"door-terminal-live.png")
    assert resumed.getpixel((tx-6, ty)) == (0x10, 0x1b, 0x2d)
    send_key(channel, "ret")
    assert b"kernel proprio" in wait(b"door> ")
    print("Door Terminal scrollback: bounded ring, exact live redraw, indicator and preserved input passed in QEMU.")


def check_shortcuts(channel, serial, transcript, out, cursor, w, h):
    def wait(marker):
        return await_serial(serial, transcript, marker+b"\r\n", 5)

    def capture(name):
        path = out / (name + ".png")
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as image:
            return image.convert("RGB")

    # Terminal was left open by the prior test. Keep an unfinished command.
    for key in "in":
        send_key(channel, key)
        await_serial(serial, transcript, key.encode(), 5)
    original = capture("door-shortcuts-before")
    send_key(channel, "f11")
    wait(b"DOOR_SHORTCUTS_OPEN")
    overlay = capture("door-shortcuts")
    left, top = (w-548)//2, (h-322)//2
    assert overlay.getpixel((left+250, top)) == (0x4d, 0x86, 0xff)
    assert overlay.getpixel((left+400, top+65)) == (0x11, 0x1e, 0x37)
    # Verify the plus in ALT+TAB is not the unknown-character glyph.
    plus = (left+20+8+3*6, top+86+4*31+10)
    assert [overlay.getpixel((plus[0]+i, plus[1]+3)) for i in range(5)] == [(0x79, 0xdc, 0xff)]*5
    assert (0x79, 0xdc, 0xff) in set(overlay.crop((left+20,top+86,left+268,top+272)).getdata())
    assert (0xf3, 0xef, 0xff) in set(overlay.crop((left+20,top+22,left+266,top+50)).getdata())
    send_key(channel, "x")   # Must not reach the Terminal behind the guide.
    send_key(channel, "esc")
    wait(b"DOOR_SHORTCUTS_CLOSED")
    assert original.tobytes() == capture("door-shortcuts-after").tobytes()
    for key in "fo":
        send_key(channel, key)
        await_serial(serial, transcript, key.encode(), 5)
    send_key(channel, "ret")
    assert b"kernel proprio" in await_serial(serial, transcript, b"door> ", 5)

    button = ((w-768)//2+510, (h-472)//2+27)
    close = (left+490, top+36)
    click_at(channel, cursor, button)
    wait(b"DOOR_SHORTCUTS_OPEN")
    click_at(channel, button, close)
    wait(b"DOOR_SHORTCUTS_CLOSED")
    move_at(channel, close, cursor)
    send_key(channel, "f5")
    wait(b"DOOR_WORKSPACE_REVEALED")
    # A previous action may have focused any desktop tile.
    focused = False
    for _ in range(6):
        send_key(channel, "tab")
        await_serial(serial, transcript, b"DOOR_DESKTOP_FOCUS_", 5)
        # The marker prefix is consumed; verify the focus ring using the actual screen.
        frame = capture("door-shortcuts-key-focus")
        x, y = (w-768)//2+470, (h-472)//2+10
        if frame.getpixel((x,y)) == (0x00,0xc8,0xff):
            focused = True
            break
    assert focused, "Atalhos must be reachable in the desktop Tab cycle"
    send_key(channel, "ret")
    wait(b"DOOR_SHORTCUTS_OPEN")
    send_key(channel, "esc")
    wait(b"DOOR_SHORTCUTS_CLOSED")
    assert frame.tobytes() == capture("door-shortcuts-focus-restored").tobytes()
    send_key(channel, "f5")
    wait(b"DOOR_WORKSPACE_RESTORED")
    print("Door shortcut guide: keyboard and pointer, modal input, exact restore and unfinished command verified.")


def check_terminal_pixels(path, desktop=False):
    with Image.open(path) as capture:
        assert capture.format == "PNG"
        image = capture.convert("RGB")
        scale = 2 if image.width >= 640 else 1
        foreground = (0xe7, 0xf6, 0xff)
        background = (0x10, 0x1b, 0x2d)
        # In INFO the edited final O must be visible, not the discarded X.
        checks = [
            (0, 0, 0, 0, foreground),  # D of DOOR CONSOLE
            (1, 9, 0, 0, background),
            (1, 9, 1, 0, foreground),  # O of INFO
            (2, 5, 1, 2, foreground),  # X of X86-64 in the response
            (5, 0, 0, 0, foreground),  # P of the serial MEM response
        ]
        left, top = 8, 8
        if desktop:
            x, y = (image.width - 608)//2, (image.height - 316)//2
            left, top = x + 20, y + 58
            assert image.getpixel((x + 304, y)) == (0x4d, 0x86, 0xff)
            assert image.getpixel((x + 574, y + 12)) == (0x23, 0x48, 0x79)
            # System sidebar remains visible behind the terminal.
            sx, sy = (image.width - 768)//2, (image.height - 472)//2
            assert image.getpixel((sx + 17, sy + 183)) == (0x24, 0x48, 0x78)
            checks = checks[:4]
        for row, col, gx, gy, color in checks:
            point = left + (6*col + gx)*scale, top + (8*row + gy)*scale
            actual = image.getpixel(point)
            assert actual == color, (point, actual, color)
        print("Door console screenshot validated: corrected command and visible responses.")


def move_at(channel, start, target):
    dx, dy = target[0] - start[0], target[1] - start[1]
    while dx or dy:
        x, y = max(-100, min(100, dx)), max(-100, min(100, dy))
        execute(channel, "input-send-event", {"events": [
            {"type": "rel", "data": {"axis": axis, "value": value}}
            for axis, value in (("x", x), ("y", y)) if value
        ]})
        time.sleep(0.06)
        dx, dy = dx - x, dy - y
def left_button(channel, down):
    execute(channel, "input-send-event", {"events": [
        {"type": "btn", "data": {"down": down, "button": "left"}}
    ]})


def click_at(channel, start, target):
    move_at(channel, start, target)
    left_button(channel, True)
    left_button(channel, False)


def drag_at(channel, start, title, release):
    move_at(channel, start, title)
    left_button(channel, True)
    time.sleep(0.06)
    move_at(channel, title, release)
    left_button(channel, False)


def click_system_with_mouse(channel, serial, transcript, overview, capture):
    with Image.open(overview) as frame:
        w, h = frame.size
    target = ((w - 768)//2 + 55, (h - 472)//2 + 178)
    click_at(channel, (w//2, h//2), target)
    await_serial(serial, transcript, b"DOOR_DESKTOP_SYSTEM\r\n", 5)
    execute(channel, "screendump", {"filename": str(capture), "format": "png"})
    with Image.open(capture) as frame:
        image = frame.convert("RGB")
        assert image.getpixel((target[0] + 1, target[1] + 4)) == (255, 255, 255), target
    print("Door desktop: real PS/2 pointer movement and click validated in QEMU.")
    return target, (w, h)


def expected_dock_top(height):
    return height - 100 if height >= 900 else (height - 472)//2 + 426


def check_desktop_wallpaper(frame, top, bottom, dock):
    source = ROOT / "assets" / "branding" / "wallpapers" / "nexus-flow-fhd.jpg"
    w, h = frame.size
    sw = max(w, (h * 16 + 8) // 9)
    sh = max(h, (w * 9 + 15) // 16)
    dx, dy = (sw - w) // 2, (sh - h) // 2
    with Image.open(source) as picture:
        expected = picture.convert("RGB")
    rows = (*range(4, top - 2, 7), *range(bottom + 3, h - 3, 7))
    colors = set()
    for y in rows:
        if dock <= y < dock + 46:
            continue
        for x in range(4, w - 3, 13):
            ref = sample_rgb(expected, x + dx, y + dy, sw, sh)
            got = frame.getpixel((x, y))
            assert got == ref, ((x, y), got, ref)
            colors.add(got)
    assert len(colors) > 224, len(colors)  # The old indexed renderer was limited to 224.
    print(f"Door desktop wallpaper: full-HD source and 24-bit crop verified ({len(colors)} sampled colors).")


def check_session_numbers(frame, x, y, pages, pool, paging, recent=1,
                          source="boot", outcome="verified", status=None, history_id=None, launch_pages=6):
    header = (ROOT / "src" / "desktop_labels.h").read_text(encoding="ascii")
    background, foreground = (0x20, 0x36, 0x5a), (0xf3, 0xef, 0xff)

    def label(key, left, top, ink, cell=0, paper=background):
        dimensions = re.search(r"label_" + key + r" = \{(\d+), (\d+),", header)
        encoded = re.search(r"mask_" + key + r"\[\] = \{([^}]*)\}", header)
        assert dimensions and encoded, key
        w, h = (int(n) for n in dimensions.groups())
        alpha = []
        for byte in re.findall(r"0x([0-9a-f]{2})", encoded[1]):
            run = int(byte, 16)
            alpha.extend([run & 15] * ((run >> 4) + 1))
        assert len(alpha) == w * h
        if cell:
            left += (cell - w) // 2
        expected = [tuple((b * (15 - a) + fg * a + 7) // 15
                          for b, fg in zip(paper, ink)) for a in alpha]
        assert list(frame.crop((left, top, left + w, top + h)).getdata()) == expected, key

    def number(value, left, top, cell=18, paper=background):
        for digit in str(value):
            label("calc_" + digit, left, top, foreground, cell=cell, paper=paper)
            left += cell
        return left

    muted = (0xa9, 0xba, 0xdb)
    surface = (0x17, 0x28, 0x4a)
    if history_id is not None:
        label("task_history_title", x + 213, y + 151, (0x79, 0xdc, 0xff), paper=surface)
        label("task_history_id", x + 229, y + 195, muted)
        number(history_id, x + 389, y + 189, cell=16)
        label("task_" + source, x + 389, y + 233, foreground)
        label("task_" + outcome, x + 389, y + 271, foreground)
        if status is not None:
            number(status, x + 443, y + 267)
        else:
            assert set(frame.crop((x+490,y+267,x+528,y+292)).getdata()) == {background}
        if source != "boot":
            label("task_history_confirmed", x + 389, y + 309, foreground)
            label("task_launch_pages", x + 229, y + 331, muted)
            number(launch_pages, x + 389, y + 328, cell=16)
        else:
            assert set(frame.crop((x+389,y+309,x+500,y+350)).getdata()) == {background}
        label("task_history_keys", x + 213, y + 376, muted, paper=surface)
        return
    label("task_latest", x + 365, y + 117, muted, paper=surface)
    label("task_" + source, x + 365, y + 137, foreground, paper=surface)
    label("task_" + outcome, x + 475, y + 137, foreground, paper=surface)
    if status is not None:
        number(status, x + 527, y + 132, paper=surface)
    else:
        # Terminal result codes must not linger in a non-exit result.
        if outcome in ("fault", "timeout"):
            assert set(frame.crop((x+560, y+132, x+610, y+156)).getdata()) == {surface}
    mib = pages // 256
    large = mib >= 10**9
    ram = mib // 1024 if large else mib
    cyan = (0x79, 0xdc, 0xff)
    label("memory_boot", x + 229, y + 190, cyan)
    label("display_size", x + 529, y + 190, cyan)
    unit = number(ram, x + 229, y + 216, cell=16 if ram >= 10**12 else 18)
    label("unit_gib" if large else "unit_mib", unit + 5, y + 223, muted)
    sign = number(frame.width, x + 529, y + 216)
    label("calc_12", sign + 5, y + 220, muted)
    number(frame.height, sign + 24, y + 216)

    paper = (0x1b, 0x2f, 0x51)
    label("task_recent", x + 607, y + 376, muted, paper=paper)
    number(recent, x + 706, y + 372, paper=paper)
    label("pool_capacity", x + 229, y + 292, muted, paper=paper)
    label("paging_frames", x + 529, y + 292, muted, paper=paper)
    for value, left in ((pool, x + 229), (paging, x + 529)):
        end = number(value, left, y + 316, cell=16, paper=paper)
        label("unit_kib_pages", end + 5, y + 323, muted, paper=paper)
    label("boot_diagnostic", x + 229, y + 376, muted, paper=paper)
    label("boot_probe_verified", x + 409, y + 376, (0x92, 0xe4, 0xc2), paper=paper)
    # Confirm that the four cards are separate and not clipped or joined.
    assert frame.getpixel((x + 504, y + 225)) == (0x17, 0x28, 0x4a)
    assert frame.getpixel((x + 650, y + 273)) == (0x17, 0x28, 0x4a)
    print(f"Door desktop system: boot map {mib} MiB and {frame.width}x{frame.height} framebuffer verified.")


def check_desktop_pixels(home, system, restored, pages, pool, paging):
    with Image.open(home) as overview, Image.open(system) as details, Image.open(restored) as back:
        assert overview.size == details.size == back.size
        a, b, c = (im.convert("RGB") for im in (overview, details, back))
        assert a.tobytes() == c.tobytes()
        x, y = (a.width - 768) // 2, (a.height - 472) // 2
        dock = expected_dock_top(a.height)
        check_desktop_wallpaper(a, y, y + 472, dock)
        assert a.getpixel((x+340, dock+12)) == (0x11, 0x1e, 0x37)
        if a.height >= 900:
            assert a.getpixel((x+340, y+438)) != (0x11, 0x1e, 0x37)
            assert dock == a.height - 100
        # Sample the same fractional coverage in the four mirrored header corners.
        # 10 of 16 subpixels inside the radius become 9 out of 15 alpha levels.
        ink = (0x11, 0x1e, 0x37)
        width, height = a.size
        cover_w = max(width, (height * 16 + 8) // 9)
        cover_h = max(height, (width * 9 + 15) // 16)
        dx, dy = (cover_w-width)//2, (cover_h-height)//2
        with Image.open(ROOT/"assets/branding/wallpapers/nexus-flow-fhd.jpg") as picture:
            wallpaper = picture.convert("RGB")
        for px in (x+7, x+768-1-7):
            for py in (y+3, y+56-1-3):
                bg = sample_rgb(wallpaper, px+dx, py+dy, cover_w, cover_h)
                expected = tuple((b*6+c*9+7)//15 for b,c in zip(bg, ink))
                got = a.getpixel((px, py))
                assert got == expected and got not in (bg, ink), ((px, py), got, expected)
        print("Door rounded surfaces: subpixel coverage verified at all four corners.")
        assert a.getpixel((x+610, y+28)) == (0x92, 0xe4, 0xc2)
        assert a.getpixel((x+17, y+140)) == (0x24, 0x48, 0x78)
        assert b.getpixel((x+17, y+140)) == (0x11, 0x1e, 0x37)
        assert b.getpixel((x+17, y+183)) == (0x24, 0x48, 0x78)
        mark_image = a.crop((x+548, y+156, x+700, y+307))
        source = ROOT / "assets/branding/logos/nexus-flow-gradient.png"
        with Image.open(source) as image:
            logo = image.convert("RGBA")
            logo.thumbnail(mark_image.size, Image.Resampling.LANCZOS)
        layer = Image.new("RGBA", mark_image.size)
        layer.paste(logo, ((layer.width-logo.width)//2, (layer.height-logo.height)//2))
        background = Image.new("RGBA", mark_image.size, (0x15, 0x24, 0x48, 255))
        composite = Image.alpha_composite(background, layer).convert("RGB")
        assert all(abs(p-q) <= 1 for p, q in zip(mark_image.tobytes(), composite.tobytes()))
        mark = set(mark_image.getdata())
        assert any(g > 160 and bl > 200 and r < 65 for r, g, bl in mark)
        assert any(r > 120 and g < 80 and bl > 180 for r, g, bl in mark)
        assert a.getpixel((x+624, y+229)) == (0x15, 0x24, 0x48)
        assert b.getpixel((x+700, y+217)) == (0x20, 0x36, 0x5a)
        check_session_numbers(b, x, y, pages, pool, paging)
        check_input_status(b, (0x92, 0xe4, 0xc2))
        # Edge coverage is blended, not limited to solid/blank glyph blocks.
        title = set(a.crop((x+209, y+164, x+345, y+208)).getdata())
        assert (0xf3, 0xef, 0xff) in title and (0x17, 0x28, 0x4a) in title
        assert len(title) >= 12, title
        print("Door desktop: antialiased typography, overview, system, return, and terminal validated in QEMU.")


def check_fhd_drag(channel, serial, transcript, directory, out, mouse, w, h):
    def capture(path):
        execute(channel, "screendump", {"filename": str(path), "format": "png"})
        with Image.open(path) as image:
            assert image.size == (1920, 1080)
            return image.convert("RGB")

    tx, ty = (w-608)//2, (h-316)//2
    box = tx+12, ty+50, tx+596, ty+304
    before = capture(directory/"fhd-before-drag.png")
    title = tx+180, ty+24
    dx, dy = 74, 56
    drag_at(channel, mouse, title, (title[0]+dx, title[1]+dy))
    await_serial(serial, transcript, b"DOOR_WINDOW_MOVED\r\n", 5)
    moved = capture(out/"door-fhd-terminal-moved.png")
    assert moved.getpixel((tx+304+dx, ty+dy)) == (0x4d, 0x86, 0xff)
    dest = box[0]+dx, box[1]+dy, box[2]+dx, box[3]+dy
    assert before.crop(box).tobytes() == moved.crop(dest).tobytes()
    for marker in (b"REVEALED", b"RESTORED"):
        send_key(channel, "f5")
        await_serial(serial, transcript, b"DOOR_WORKSPACE_"+marker+b"\r\n", 5)
    full = capture(directory/"fhd-full-repaint.png")
    assert moved.tobytes() == full.tobytes(), "Full HD dirty paint differs from full paint"
    print("Door Full HD direct copy: window drag and whole-frame repaint are pixel-identical in QEMU.")
    dock = expected_dock_top(h)
    launch = (w-768)//2 + 452, dock + 22
    end = title[0]+dx, title[1]+dy
    dark, active = (0x8b, 0x9e, 0xbd), (0x00, 0xc8, 0xff)
    indicator = (w-768)//2 + 486, dock + 37
    click_at(channel, end, launch)
    await_serial(serial, transcript, b"DOOR_APP_MINIMIZED_TERMINAL\r\n", 5)
    assert capture(out/"door-fhd-dock-minimized.png").getpixel(indicator) == dark
    click_at(channel, launch, launch)
    await_serial(serial, transcript, b"DOOR_APP_FOCUS_TERMINAL\r\n", 5)
    assert capture(out/"door-fhd-dock-restored.png").getpixel(indicator) == active
    check_dock_hints(channel, serial, transcript, out, launch, w, h)
    print("Door Full HD dock: relocated pointer targets, indicators and hint erasure verified in QEMU.")


def check_input_status(frame, indicator):
    x, y = (frame.width-768)//2, (frame.height-472)//2
    for row in range(2):
        top = y+242+26*row
        assert frame.getpixel((x+22, top+11))[:3] == indicator
        colors = set(frame.crop((x+30, top+3, x+151, top+19)).convert("RGB").getdata())
        assert (0xf3, 0xef, 0xff) in colors and len(colors) > 5


def main():
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--keyboard", action="store_true")
    group.add_argument("--desktop", action="store_true")
    group.add_argument("--desktop-fhd", action="store_true")
    group.add_argument("--desktop-lab", action="store_true")
    group.add_argument("--desktop-no-ps2", action="store_true")
    parser.add_argument("--volume-probe", choices=("none", "invalid", "io", "retry", "root-io", "empty", "subdir"))
    opts = parser.parse_args()
    if opts.volume_probe and not opts.desktop:
        parser.error("--volume-probe requires --desktop")
    opts.desktop = opts.desktop or opts.desktop_fhd or opts.desktop_no_ps2 or opts.desktop_lab
    keyboard = opts.keyboard or opts.desktop
    profile = ("vm_desktop_lab" if opts.desktop_lab else "vm_desktop_fhd" if opts.desktop_fhd else "vm_desktop" if opts.desktop
               else "vm_keyboard" if keyboard else "")
    out = ROOT / "out" / profile
    if opts.desktop_no_ps2:
        images = out / "no-ps2"
        images.mkdir(exist_ok=True)
    elif opts.volume_probe:
        images = out / ("volume-" + opts.volume_probe)
        images.mkdir(exist_ok=True)
    else:
        images = out
    capture = images / ("door-desktop.png" if opts.desktop else "door-first-frame.png")
    system = images / "door-system.png"
    restored = images / "door-restored.png"
    pointer = images / "door-pointer.png"
    pointer.unlink(missing_ok=True)
    system.unlink(missing_ok=True)
    restored.unlink(missing_ok=True)
    capture.unlink(missing_ok=True)
    terminal = images / "door-console.png"
    terminal.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="door-gfx-") as tmp, \
         (images / "graphics-serial.log").open("wb") as transcript, \
         (images / "graphics-qemu.log").open("wb") as errors:
        directory = Path(tmp)
        vars_file = directory / "vars.fd"
        shutil.copyfile(OVMF_VARS, vars_file)
        qmp_path, serial_path = directory / "qmp", directory / "serial"
        machine = "q35,accel=tcg" + (",i8042=off" if opts.desktop_no_ps2 else "")
        args = [
            "qemu-system-x86_64", "-machine", machine, "-m", "256M",
            "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
            "-drive", f"if=pflash,format=raw,file={vars_file}",
            "-cdrom", str(out / "door.iso"), "-boot", "order=d",
            "-display", "none", "-vga", "std", "-monitor", "none",
            "-nic", "none", "-no-reboot",
            "-serial", f"unix:{serial_path},server=on,wait=on",
            "-qmp", f"unix:{qmp_path},server=on,wait=off",
        ]
        files_disk = None
        if opts.volume_probe and opts.volume_probe != "none":
            files_disk = directory / "volume-probe.img"
            backend = str(files_disk)
            if opts.volume_probe in ("retry", "root-io", "empty", "subdir"):
                with files_disk.open("wb") as image:
                    image.truncate(16 * 1024 * 1024)
                subprocess.run(["mkfs.vfat", "-F", "16", "-s", "1", str(files_disk)],
                               check=True, stdout=subprocess.DEVNULL)
                if opts.volume_probe != "empty":
                    sample = directory / "retry.txt"
                    sample.write_bytes(b"Door volume probe\n")
                    dst = "::RETRY.TXT"
                    if opts.volume_probe == "subdir":
                        subprocess.run(["mmd", "-i", str(files_disk), "::PASTA"], check=True)
                        dst = "::PASTA/RETRY.TXT"
                    subprocess.run(["mcopy", "-i", str(files_disk), str(sample), dst], check=True)
                with files_disk.open("r+b") as image:
                    bpb = image.read(512)
                    sectors = (int.from_bytes(bpb[19:21], "little") or
                               int.from_bytes(bpb[32:36], "little"))
                    assert 0 < sectors <= 16 * 1024 * 1024 // 512
                    # Move the device end away from the mount's capacity probe.
                    # A firmware read of the last device sector cannot consume EIO.
                    image.truncate(17 * 1024 * 1024)
                if opts.volume_probe == "retry":
                    backend = f"blkdebug:{eio_rule(directory, sectors - 1)}:{files_disk}"
                elif opts.volume_probe == "root-io":
                    root_sector = int.from_bytes(bpb[14:16], "little") + bpb[16] * int.from_bytes(bpb[22:24], "little")
                    assert 0 < root_sector < sectors - 1
                    with files_disk.open("rb") as image:
                        image.seek(root_sector * 512)
                        assert b"RETRY   TXT" in image.read(512)
                    backend = f"blkdebug:{eio_rule(directory, root_sector, once=False)}:{files_disk}"
                elif opts.volume_probe == "subdir":
                    fixture = files_disk.read_bytes()
                    # The short entry occurs only in the data sector of PASTA.
                    sector, = (i // 512 for i in range(0, len(fixture), 512)
                               if b"RETRY   TXT" in fixture[i:i+512])
                    data_start = (int.from_bytes(bpb[14:16], "little") +
                                  bpb[16] * int.from_bytes(bpb[22:24], "little") +
                                  int.from_bytes(bpb[17:19], "little") // 16)
                    assert data_start <= sector < sectors - 1
                    backend = f"blkdebug:{eio_rule(directory, sector)}:{files_disk}"
            else:
                files_disk.write_bytes(bytes(16 * 512))
                if opts.volume_probe == "io":
                    backend = f"blkdebug:{eio_rule(directory, 0, once=False)}:{files_disk}"
            files_digest = hashlib.sha256(files_disk.read_bytes()).hexdigest()
            args += ["-drive", f"if=none,id=doordisk,file={backend},format=raw,readonly=on,rerror=report",
                     "-device", "virtio-blk-pci,drive=doordisk,disable-modern=on,disable-legacy=off"]
        elif opts.desktop and not (opts.desktop_fhd or opts.desktop_no_ps2 or opts.volume_probe):
            files_disk = directory / "files.img"
            with files_disk.open("wb") as image:
                image.truncate(16 * 1024 * 1024)
            subprocess.run(["mkfs.vfat", "-F", "16", "-s", "1", str(files_disk)],
                           check=True, stdout=subprocess.DEVNULL)
            sample = directory / "sample.txt"
            sample.write_text("Door Files test\n", encoding="ascii")
            subprocess.run(["mmd", "-i", str(files_disk), "::PROJETOS"], check=True)
            os.utime(sample, (1709208000, 1709208000))  # 2024-02-29 12:00 UTC
            subprocess.run(["mcopy", "-m", "-i", str(files_disk), str(sample), "::LEIA.TXT"],
                           check=True, env={**os.environ, "TZ": "UTC"})
            notes = directory / "notes.txt"
            notes.write_bytes(b"Door,[a=log]\r\nBounded scroll\ttext\n" +
                              b"Context\n"*9 + b"Zoom to the last screen\r\n" + b"More context\n"*10)
            os.utime(notes, (1709208000, 1709208000))  # 2024-02-29 12:00 UTC
            subprocess.run(["mcopy", "-m", "-i", str(files_disk), str(notes), "::PROJETOS/NOTAS.LOG"],
                           check=True, env={**os.environ, "TZ": "UTC"})
            binary = directory / "binary.dat"
            binary.write_bytes(b"Not plain text\x00!")
            os.utime(binary, (1709294400, 1709294400))
            subprocess.run(["mcopy", "-m", "-i", str(files_disk), str(binary), "::PROJETOS/BAD.CSV"],
                           check=True, env={**os.environ, "TZ": "UTC"})
            accents = directory / "accents.txt"
            accents.write_bytes("\ufeffAÇÃO ação\r\n".encode("utf-8"))
            os.utime(accents, (1709380800, 1709380800))
            subprocess.run(["mcopy", "-m", "-i", str(files_disk), str(accents), "::PROJETOS/UTF8.MD"],
                           check=True, env={**os.environ, "TZ": "UTC"})
            for index in range(9):
                subprocess.run(["mcopy", "-i", str(files_disk), str(sample), f"::EX{index:02}.TXT"],
                               check=True)
            subprocess.run(["mmd", "-i", str(files_disk), "::ARQUIVO"], check=True)
            old_note = directory / "old-note.txt"
            old_note.write_bytes(b"Old file probe!\n")
            subprocess.run(["mcopy", "-i", str(files_disk), str(old_note), "::ARQUIVO/ANTIGO.TXT"], check=True)
            subprocess.run(["mmd", "-i", str(files_disk), "::ARQUIVO/SUBPASTA"], check=True)
            subprocess.run(["mmd", "-i", str(files_disk), "::ARQUIVO/SUBPASTA/FINAL"], check=True)
            if opts.desktop_lab:
                subprocess.run(["mmd", "-i", str(files_disk), "::APPS"], check=True)
                for name in ("OK.APP", "FAULT.APP", "SPIN.APP", "DATA.APP"):
                    source = ROOT / "out" / "vm_user_file" / "apps" / name
                    subprocess.run(["mcopy", "-i", str(files_disk), str(source), f"::APPS/{name}"],
                                   check=True)
            fixture = files_disk.read_bytes()
            files_digest = hashlib.sha256(fixture).hexdigest()
            backend = str(files_disk)
            if not opts.desktop_lab:
                # Match only known fixture payload, not disk metadata.
                def data_sector(path):
                    payload = path.read_bytes()
                    assert 0 < len(payload) < 512
                    offset, = (i for i in range(512, len(fixture), 512)
                               if fixture.startswith(payload, i))
                    return offset // 512

                rules = eio_rule(directory, data_sector(notes), persistent_sector=data_sector(old_note))
                backend = f"blkdebug:{rules}:{files_disk}"
            args += ["-drive", f"if=none,id=doordisk,file={backend},format=raw,readonly=on,rerror=report",
                     "-device", "virtio-blk-pci,drive=doordisk,disable-modern=on,disable-legacy=off"]
        with subprocess.Popen(args, stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL, stderr=errors) as qemu:
            try:
                with connect(str(serial_path), qemu) as serial:
                    if keyboard:
                        boot = await_serial(serial, transcript, b"door> ", 45)
                        assert b"DOOR_GFX_READY kernel framebuffer\r\n" in boot
                        if opts.desktop_no_ps2:
                            assert b"DOOR_KBD_SKIPPED PS/2" in boot and b"DOOR_POINTER_SKIPPED PS/2" in boot
                        else:
                            assert b"DOOR_KBD_READY translated PS/2\r\n" in boot, boot[-512:]
                        if opts.desktop:
                            assert b"DOOR_DESKTOP_READY\r\n" in boot, boot[-512:]
                            if not opts.desktop_no_ps2:
                                assert b"DOOR_POINTER_READY translated PS/2\r\n" in boot, boot[-512:]
                            memory = re.search(rb"DOOR_MEMMAP_OK conventional_pages=([0-9a-f]{16})", boot)
                            assert memory, boot[:512]
                            pages = int(memory[1], 16)
                            assert pages > 0
                            assert b"DOOR_USER_OK ring3 returned through TSS stack\r\n" in boot, boot
                            pool_match = re.search(rb"DOOR_CONVENTIONAL_POOL_OK ([0-9]+)x4KiB", boot)
                            paging_match = re.search(rb"DOOR_PAGING_OWNED frames=([0-9a-f]{16})", boot)
                            assert pool_match and paging_match, boot[:2048]
                            pool, paging = int(pool_match[1]), int(paging_match[1], 16)
                            assert 0 < pool <= pages and paging > 0
                    else:
                        await_serial(serial, transcript, b"DOOR_GFX_READY kernel framebuffer\r\n", 45)
                    with connect(str(qmp_path), qemu) as qmp:
                        qmp.settimeout(5)
                        with qmp.makefile("rwb", buffering=0) as channel:
                            assert "QMP" in json.loads(channel.readline())
                            execute(channel, "qmp_capabilities")
                            execute(channel, "screendump", {
                                "filename": str(capture), "format": "png",
                            })
                            if opts.volume_probe == "subdir":
                                def action(key, marker):
                                    send_key(channel, key)
                                    await_serial(serial, transcript, b"DOOR_FILES_" + marker + b"\r\n", 5)

                                before = images / "door-files-volume-selection.png"
                                failure = images / "door-files-volume-error.png"
                                after = images / "door-files-volume-recovered.png"
                                action("f9", b"ROOT")
                                execute(channel, "screendump", {"filename": str(before), "format": "png"})
                                action("ret", b"DIRECTORY_READ_ERROR")
                                execute(channel, "screendump", {"filename": str(failure), "format": "png"})
                                with Image.open(failure) as frame:
                                    rgb = frame.convert("RGB")
                                    x, y = (rgb.width-696)//2, (rgb.height-376)//2
                                    for row, bits in enumerate((17,25,21,19,17,17,17)):  # N of the read error
                                        for px in range(5):
                                            wanted = (0xf3,0xef,0xff) if bits & (16 >> px) else (0x14,0x25,0x45)
                                            assert rgb.getpixel((x+39+px*2,y+155+row*2)) == wanted
                                action("left", b"PARENT")
                                execute(channel, "screendump", {"filename": str(after), "format": "png"})
                                with Image.open(before) as old, Image.open(after) as new:
                                    assert old.convert("RGB").tobytes() == new.convert("RGB").tobytes()
                                action("ret", b"DIRECTORY")
                                action("ret", b"PREVIEW_TEXT")
                                action("esc", b"PREVIEW_CLOSED")
                                action("esc", b"CLOSED")
                                assert hashlib.sha256(files_disk.read_bytes()).hexdigest() == files_digest
                                print("Door Files: subdirectory read error, identical parent selection, and explicit retry verified.")
                                return
                            if opts.volume_probe:
                                marker, glyph = {
                                    "none": (b"NO_VOLUME", (15,16,16,14,1,1,30)),
                                    "invalid": (b"VOLUME_INVALID", (17,17,17,17,17,10,4)),
                                    "io": (b"VOLUME_IO", (31,16,16,30,16,16,16)),
                                    "retry": (b"VOLUME_IO", (31,16,16,30,16,16,16)),
                                    "root-io": (b"ROOT_READ_ERROR", (17,25,21,19,17,17,17)),
                                    "empty": (b"ROOT", (30,17,17,30,16,16,16)),
                                }[opts.volume_probe]
                                send_key(channel, "f9")
                                await_serial(serial, transcript, b"DOOR_FILES_" + marker + b"\r\n", 5)
                                shot = images / "door-files-volume.png"
                                execute(channel, "screendump", {"filename": str(shot), "format": "png"})
                                with Image.open(shot) as frame:
                                    rgb = frame.convert("RGB")
                                    x, y = (frame.width - 696) // 2, (frame.height - 376) // 2
                                    path_colors = set(rgb.crop((x+37,y+71,x+55,y+78)).getdata())
                                    if opts.volume_probe in ("root-io", "empty"):
                                        assert (0x79,0xdc,0xff) in path_colors
                                        assert rgb.getpixel((x+28,y+130)) == (0x14,0x25,0x45)
                                    else:
                                        assert path_colors == {(0x20,0x36,0x5a)}
                                    for row, bits in enumerate(glyph):
                                        for px in range(5):
                                            wanted = (0xf3,0xef,0xff) if bits & (16 >> px) else (0x14,0x25,0x45)
                                            assert rgb.getpixel((x+39+px*2,y+155+row*2)) == wanted
                                send_key(channel, "esc")
                                await_serial(serial, transcript, b"DOOR_FILES_CLOSED\r\n", 5)
                                if opts.volume_probe == "retry":
                                    # Explicitly reopen rather than silently retrying.
                                    send_key(channel, "f9")
                                    await_serial(serial, transcript, b"DOOR_FILES_ROOT\r\n", 5)
                                    recovered = images / "door-files-volume-recovered.png"
                                    execute(channel, "screendump", {"filename": str(recovered), "format": "png"})
                                    with Image.open(recovered) as frame:
                                        rgb = frame.convert("RGB")
                                        assert (0x79,0xdc,0xff) in set(rgb.crop((x+37,y+71,x+55,y+78)).getdata())
                                        assert rgb.getpixel((x+28,y+130)) == (0,0xc8,0xff)
                                    send_key(channel, "ret")
                                    await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_TEXT\r\n", 5)
                                    send_key(channel, "esc")
                                    await_serial(serial, transcript, b"DOOR_FILES_PREVIEW_CLOSED\r\n", 5)
                                    send_key(channel, "esc")
                                    await_serial(serial, transcript, b"DOOR_FILES_CLOSED\r\n", 5)
                                send_key(channel, "s")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_SYSTEM\r\n", 5)
                                if files_disk:
                                    assert hashlib.sha256(files_disk.read_bytes()).hexdigest() == files_digest
                                print(f"Door Files mount diagnostic and desktop recovery: {opts.volume_probe}.")
                                return
                            if opts.desktop_no_ps2:
                                with Image.open(capture) as frame:
                                    check_input_status(frame, (0xff, 0xbf, 0x79))
                                print("Door input diagnostics: both PS/2 failures visible without using input in QEMU.")
                                return
                            if opts.desktop_lab:
                                # Keep the software cursor out of exact text-mask crops.
                                with Image.open(capture) as overview_frame:
                                    w, h = overview_frame.size
                                move_at(channel, (w // 2, h // 2), (32, 32))
                                def frame_of_system(path, recent, *task):
                                    send_key(channel, "s")
                                    await_serial(serial, transcript, b"DOOR_DESKTOP_SYSTEM\r\n", 5)
                                    execute(channel, "screendump", {"filename": str(path), "format": "png"})
                                    with Image.open(path) as frame:
                                        x, y = (frame.width-768)//2, (frame.height-472)//2
                                        check_session_numbers(frame.convert("RGB"), x, y, pages, pool, paging, recent, *task)
                                    send_key(channel, "i")
                                    await_serial(serial, transcript, b"DOOR_DESKTOP_OVERVIEW\r\n", 5)

                                frame_of_system(system, 1)
                                for count, (name, marker, outcome, status) in enumerate((
                                        ("OK", b"DOOR_APP_EXIT", "exit", 0),
                                        ("FAULT", b"DOOR_APP_FAULT", "fault", None),
                                        ("SPIN", b"DOOR_APP_TIMEOUT", "timeout", None)), 2):
                                    serial.sendall(f"run APPS/{name}.APP\r".encode("ascii"))
                                    assert marker in await_serial(serial, transcript, b"door> ", 5), name
                                    frame_of_system(out / f"door-system-after-{name.lower()}.png",
                                                    count, "native", outcome, status)
                                send_key(channel, "s")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_SYSTEM\r\n", 5)
                                def history_frame(number, source, outcome, status=None, recent=4, launch_pages=6):
                                    capture_path = images / f"door-task-history-{number}.png"
                                    execute(channel, "screendump", {"filename": str(capture_path), "format": "png"})
                                    with Image.open(capture_path) as frame:
                                        x, y = (frame.width-768)//2, (frame.height-472)//2
                                        check_session_numbers(frame.convert("RGB"), x, y, pages, pool, paging,
                                                              recent, source, outcome, status, number, launch_pages)

                                send_key(channel, "h")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_OPEN\r\n", 5)
                                history_frame(4, "native", "timeout")
                                for number, source, outcome, status in (
                                        (3, "native", "fault", None),
                                        (2, "native", "exit", 0),
                                        (1, "boot", "verified", None),
                                        (1, "boot", "verified", None)):
                                    send_key(channel, "up")
                                    await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                    history_frame(number, source, outcome, status)
                                send_key(channel, "down")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                history_frame(2, "native", "exit", 0)
                                send_key(channel, "esc")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_CLOSED\r\n", 5)
                                restored_system = images / "door-system-after-history.png"
                                execute(channel, "screendump", {"filename": str(restored_system), "format": "png"})
                                with Image.open(restored_system) as frame, Image.open(out / "door-system-after-spin.png") as before:
                                    assert frame.convert("RGB").tobytes() == before.convert("RGB").tobytes()
                                serial.sendall(b"tasks\r")
                                events = await_serial(serial, transcript, b"door> ", 5)
                                assert b"2 Door saida=" in events, events
                                assert b"3 Door falha | paginas verificadas\r\n4 Door tempo limite | paginas verificadas\r\n" in events, events
                                # Rotate the real eight-record ring, then inspect the
                                # newest, oldest and adjacent records using visible IDs.
                                for _ in range(6):
                                    serial.sendall(b"run APPS/OK.APP\r")
                                    assert b"DOOR_APP_EXIT" in await_serial(serial, transcript, b"door> ", 5)
                                serial.sendall(b"tasks\r")
                                rotated = await_serial(serial, transcript, b"door> ", 5)
                                ids = re.findall(rb"^([0-9]+) Door ", rotated, re.MULTILINE)
                                assert [int(value) for value in ids] == list(range(3, 11)), rotated
                                assert b"Diagnostico do boot: teste ring3 verificado." in rotated, rotated
                                assert b"1 Boot teste ring3 verificado" not in rotated, rotated
                                send_key(channel, "i")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_OVERVIEW\r\n", 5)
                                frame_of_system(out / "door-system-after-rotation.png", 8, "native", "exit", 0)
                                send_key(channel, "s")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_SYSTEM\r\n", 5)
                                send_key(channel, "h")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_OPEN\r\n", 5)
                                history_frame(10, "native", "exit", 0, recent=8)
                                for _ in range(8):
                                    send_key(channel, "up")
                                    await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                history_frame(3, "native", "fault", recent=8)
                                send_key(channel, "down")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                history_frame(4, "native", "timeout", recent=8)
                                # While the view is open, add a benign execution.
                                # Next after selected ID 4 is still ID 5, not ID 6.
                                serial.sendall(b"run APPS/OK.APP\r")
                                assert b"DOOR_APP_EXIT" in await_serial(serial, transcript, b"door> ", 5)
                                send_key(channel, "down")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                history_frame(5, "native", "exit", 0, recent=8)
                                for _ in range(2):
                                    serial.sendall(b"run APPS/OK.APP\r")
                                    assert b"DOOR_APP_EXIT" in await_serial(serial, transcript, b"door> ", 5)
                                send_key(channel, "up")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                history_frame(6, "native", "exit", 0, recent=8)
                                for key, number in (("end", 13), ("home", 6), ("up", 6),
                                                    ("end", 13), ("down", 13), ("up", 12)):
                                    send_key(channel, key)
                                    await_serial(serial, transcript, b"DOOR_TASK_VIEW_NAVIGATED\r\n", 5)
                                    history_frame(number, "native", "exit", 0, recent=8)
                                send_key(channel, "esc")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_CLOSED\r\n", 5)
                                serial.sendall(b"run APPS/DATA.APP\r")
                                assert b"DOOR_APP_EXIT" in await_serial(serial, transcript, b"door> ", 5)
                                send_key(channel, "h")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_OPEN\r\n", 5)
                                history_frame(14, "native", "exit", 0, recent=8, launch_pages=7)
                                serial.sendall(b"tasks pages\r")
                                details = await_serial(serial, transcript, b"door> ", 5)
                                assert b"14 Door saida=0 | paginas verificadas | ao iniciar=7\r\n" in details, details
                                serial.sendall(b"tasks export\r")
                                exported = await_serial(serial, transcript, b"door> ", 5)
                                assert b"DOOR_TASKS_V1\r\nboot=verified id=1\r\n" in exported, exported
                                assert b"task id=14 scope=native exit status=0 launch-pages=7 cleanup=verified\r\n" in exported, exported
                                exported_ids = re.findall(rb"^task id=(\d+) ", exported, re.MULTILINE)
                                assert [int(value) for value in exported_ids] == list(range(7, 15)), exported
                                exported_view = images / "door-task-history-after-export.png"
                                execute(channel, "screendump", {"filename": str(exported_view), "format": "png"})
                                with Image.open(exported_view) as frame, Image.open(images / "door-task-history-14.png") as before:
                                    assert frame.convert("RGB").tobytes() == before.convert("RGB").tobytes()
                                send_key(channel, "esc")
                                await_serial(serial, transcript, b"DOOR_TASK_VIEW_CLOSED\r\n", 5)
                                print("Door task history: stable IDs and observed startup pages; boot diagnostic stays separate.")

                            elif opts.desktop:
                                for key, marker, path in (
                                        ("s", b"DOOR_DESKTOP_SYSTEM\r\n", system),
                                        ("i", b"DOOR_DESKTOP_OVERVIEW\r\n", restored)):
                                    send_key(channel, key)
                                    await_serial(serial, transcript, marker, 5)
                                    execute(channel, "screendump", {"filename": str(path), "format": "png"})
                                mouse, (w, h) = click_system_with_mouse(
                                    channel, serial, transcript, capture, pointer)
                                if opts.desktop_fhd:
                                    assert (w, h) == (1920, 1080), (w, h)
                                    print("Door optional Full HD mode: 1920x1080 framebuffer verified in QEMU.")
                                    check_files(channel, serial, transcript, out, w, h, False)
                                send_key(channel, "t")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL\r\n", 5)
                            if keyboard and not opts.desktop_lab:
                                check_keyboard(channel, serial, transcript)
                                execute(channel, "screendump", {
                                    "filename": str(terminal), "format": "png",
                                })
                            if opts.desktop_fhd:
                                check_fhd_drag(channel, serial, transcript, directory, out, mouse, w, h)
                            if opts.desktop and not (opts.desktop_fhd or opts.desktop_lab):
                                send_key(channel, "x")
                                await_serial(serial, transcript, b"x", 5)
                                send_key(channel, "esc")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n", 5)
                                after_close = directory / "after-close.png"
                                execute(channel, "screendump", {"filename": str(after_close), "format": "png"})
                                with Image.open(pointer) as before, Image.open(after_close) as after:
                                    assert before.convert("RGB").tobytes() == after.convert("RGB").tobytes()
                                send_key(channel, "t")
                                await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL\r\n", 5)
                                check_keyboard(channel, serial, transcript)
                                close = ((w-608)//2 + 580, (h-316)//2 + 24)
                                click_at(channel, mouse, close)
                                await_serial(serial, transcript, b"DOOR_DESKTOP_TERMINAL_CLOSED\r\n", 5)
                                print("Door terminal window: Esc restores desktop; mouse closes; command input resets.")
                                check_focus(channel, serial, transcript, out / "door-focus.png")
                                check_calc(channel, serial, transcript, out / "door-calculator.png", close, w, h)
                                cursor = check_window_drag(channel, serial, transcript, directory, out, w, h)
                                cursor = check_start(channel, serial, transcript, out, cursor, w, h)
                                cursor = check_two_windows(channel, serial, transcript, directory, out, cursor, w, h)
                                cursor = check_minimize(channel, serial, transcript, out, cursor, w, h)
                                cursor = check_reveal(channel, serial, transcript, out, cursor, w, h)
                                cursor = check_arrange(channel, serial, transcript, out, cursor, w, h)
                                cursor = check_dock_hints(channel, serial, transcript, out, cursor, w, h)
                                check_history(channel, serial, transcript, out, w, h)
                                check_window_shortcuts(channel, serial, transcript, out, w, h)
                                check_terminal_scrollback(channel, serial, transcript, out, w, h)
                                check_shortcuts(channel, serial, transcript, out, cursor, w, h)
                                check_files(channel, serial, transcript, out, w, h, True, cursor)
                if opts.desktop_lab:
                    print("System count changed from 1 to 4 after three observed lab outcomes.")
                elif opts.desktop:
                    check_desktop_pixels(capture, system, restored, pages, pool, paging)
                else:
                    check_pixels(capture)
                if keyboard and not opts.desktop_lab:
                    check_terminal_pixels(terminal, opts.desktop)
            finally:
                qemu.terminate()
                try:
                    qemu.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    qemu.kill()
                    qemu.wait()
        if files_disk:
            assert hashlib.sha256(files_disk.read_bytes()).hexdigest() == files_digest
            print("Door Files: FAT16 image remained byte-for-byte unchanged.")


if __name__ == "__main__":
    main()
