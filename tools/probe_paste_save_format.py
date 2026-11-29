"""Exercise saved paste defaults across two GVN processes on a private Windows station."""
import argparse
import configparser
import ctypes as c
from pathlib import Path
import tempfile

from PIL import Image
import benchmark_navigation as native
from probe_gvn_performance import station
from probe_gvn_save_extensions import name_control


def run(executable, directory):
    desktop = station()
    profile = directory / "viewer.ini"
    profile.write_text("[Viewer]\nallow_multiple=1\nconfirm_unsaved=0\n", encoding="utf-16")
    source = directory / "original.png"
    Image.new("RGB", (30, 22), (130, 40, 90)).save(source)
    source_hash = native.sha(source)
    native.api(native.U, "GetDlgCtrlID", c.c_int, [native.P])

    def descendant(root, number):
        found = []
        @native.Callback
        def visit(window, _):
            if native.U.GetDlgCtrlID(window) == number:
                found.append(window)
                return False
            return True
        native.U.EnumChildWindows(root, visit, 0)
        return found[0] if found else None

    def enter(child, control, value):
        text = c.create_unicode_buffer(value)
        child.send(control, 0x0c, 0, c.addressof(text))

    def read(child, control):
        text = c.create_unicode_buffer(512)
        child.send(control, 0x0d, len(text), c.addressof(text))
        return text.value

    for phase in ("settings", "paste"):
        child = native.Child(executable, ["--settings", profile, source], desktop)
        try:
            app = child.wait(lambda: next((h for h in child.windows()
                                     if native.window_text(h, True) == "GVN.ImageViewer"), None))
            child.wait(lambda: source.name in native.window_text(app))
            if phase == "settings":
                child.post(app, 0x111, 188)
                dialog = child.wait(lambda: next((h for h in child.windows() if native.U.GetDlgItem(h,104)), None))
                enter(child, native.U.GetDlgItem(dialog,104), "貼り付け画像の保存形式")
                results = native.U.GetDlgItem(dialog,105)
                child.wait(lambda: child.send(results, 0x18b) > 0)
                child.send(results, 0x186, 0)
                child.send(dialog, 0x111, (2 << 16) | 105, results)
                combo = child.wait(lambda: descendant(dialog, 702))
                quality = descendant(dialog, 703)
                child.send(combo, 0x14e, 2)  # 継承、PNG、JPEG
                enter(child, quality, "42")
                child.post(dialog, 0x111, 1)
                child.wait(lambda: dialog not in child.windows())
            else:
                # Confirm GVN published this source to the private clipboard before pasting it.
                assert child.decoded_center(app, 125) == ((30, 22), (130, 40, 90))
                child.send(app, 0x111, 225)
                child.wait(lambda: "クリップボード画像" in native.window_text(app))
                assert child.send(descendant(app, 7016), 0x147) == 1
                child.post(app, 0x111, 129)  # Save As
                dialog = child.wait(lambda: next((h for h in child.windows() if native.window_text(h) == "画像を保存"), None))
                combo = child.wait(lambda: native.U.GetDlgItem(dialog, 0x470))
                child.ping(dialog)
                edit = name_control(dialog)
                assert child.send(combo, 0x147) == 1
                assert child.wait(lambda: read(child, edit)).lower().endswith(".jpg")
                output = directory / "clipboard.jpg"
                enter(child, edit, str(output))
                child.post(native.U.GetDlgItem(dialog,1), 0xf5)
                child.wait(lambda: dialog not in child.windows())
                def published():
                    try:
                        return output.stat().st_size > 0
                    except FileNotFoundError:
                        return False
                child.wait(published)
                with Image.open(output) as decoded:
                    decoded.load()
                    assert decoded.format == "JPEG" and decoded.size == (30,22)
                assert native.sha(source) == source_hash
            child.post(app, 0x10)
            assert native.K.WaitForSingleObject(child.info.process, 15000) == 0
        finally:
            child.close()
        config = configparser.ConfigParser(interpolation=None)
        config.read(profile, encoding="utf-16")
        assert config.getint("Viewer", "paste_save_format") == 2
        assert config.getint("Viewer", "paste_jpeg_quality") == 42
    print("PASS native settings, process restart, paste, bottom format, Save As and JPEG decode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    args = parser.parse_args()
    mutex = native.K.CreateMutexW(None, False, r"Local\GVN.NoninteractiveClipboard")
    native.check(mutex)
    try:
        assert native.K.WaitForSingleObject(mutex, 30000) in (0, 0x80)
        try:
            with tempfile.TemporaryDirectory(prefix="gvn-paste-format-") as tmp:
                run(args.executable.resolve(), Path(tmp))
        finally:
            native.K.ReleaseMutex(mutex)
    finally:
        native.K.CloseHandle(mutex)
