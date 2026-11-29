"""Verify precision-crop controls and the actual saved pixels in the Windows executable."""
import argparse
import ctypes as c
from pathlib import Path
from io import BytesIO
import tempfile

from PIL import Image

import benchmark_navigation as native
from probe_gvn_performance import station
from probe_gvn_save_extensions import name_control


def run(executable, folder):
    source = folder / "source.png"
    output = folder / "result.png"
    original = Image.new("RGB", (96, 64))
    original.putdata([(x * 2, y * 3, (x + y) % 255) for y in range(64) for x in range(96)])
    original.save(source)
    original_hash = native.sha(source)
    child = native.Child(executable, ["--settings", folder / "viewer.ini", source], station())
    native.api(native.U, "GetDlgCtrlID", c.c_int, [native.P])

    def controls(window):
        found = {}

        @native.Callback
        def collect(hwnd, _):
            key = native.U.GetDlgCtrlID(hwnd)
            if key >= 7000:
                found[key] = hwnd
            return True

        native.U.EnumChildWindows(window, collect, 0)
        return found

    def read_text(control):
        value = c.create_unicode_buffer(1024)
        child.send(control, 0x0d, len(value), c.addressof(value))
        return value.value

    def numeric(control):
        return float(read_text(control))

    try:
        app = child.wait(lambda: next((h for h in child.windows()
                                      if native.window_text(h, True) == "GVN.ImageViewer"), None))
        child.wait(lambda: source.name in native.window_text(app))
        native.check(native.U.SetWindowPos(app, None, 0, 0, 1400, 950, 0x14))
        child.ping(app)
        native.api(native.U, "IsWindowVisible", c.c_int, [native.P])

        def start_crop():
            child.send(app, 0x111, 336)  # ToolCrop is enabled after the decoder finishes.
            items = controls(app)
            return items if items.get(7054) and numeric(items[7008]) == original.width else None

        fields = child.wait(start_crop)
        apply, decimal = fields[7013], fields[7054]
        left, minus, plus = fields[7043], fields[7048], fields[7049]
        assert child.send(decimal, 0xf0) == 0 and numeric(left) == 0
        child.send(fields[7033], 0xf5)  # Zoom to top left.
        child.send(fields[7037], 0xf5)  # Fit the whole selection.
        child.send(plus, 0xf5)
        assert numeric(left) == 1
        child.send(decimal, 0xf5)
        child.send(plus, 0xf5)
        assert abs(numeric(left) - 1.1) < 1e-6
        child.send(minus, 0xf5)
        assert numeric(left) == 1 and numeric(fields[7008]) == 95
        child.send(apply, 0xf5)
        child.wait(lambda: not native.U.IsWindowVisible(decimal))
        child.post(app, 0x111, 129)  # SaveAs
        dialog = child.wait(lambda: next((h for h in child.windows()
                                         if native.window_text(h) == "画像を保存"), None))
        combo = child.wait(lambda: native.U.GetDlgItem(dialog, 0x470))
        child.ping(dialog)
        edit = name_control(dialog)
        child.wait(lambda: read_text(edit))
        child.send(combo, 0x14f, 1)  # CB_SHOWDROPDOWN
        child.send(combo, 0x100, 0x24)  # Home: PNG
        child.send(combo, 0x100, 0x0d)  # Enter
        assert child.send(combo, 0x147) == 0
        text = c.create_unicode_buffer(str(output))
        child.send(edit, 0x0c, 0, c.addressof(text))
        child.wait(lambda: read_text(edit) == str(output))
        child.post(native.U.GetDlgItem(dialog, 1), 0xf5)

        def complete_png():
            try:
                data = output.read_bytes()
            except OSError:
                return None
            return data if data.endswith(b"IEND\xaeB`\x82") else None

        data = child.wait(complete_png)
        with Image.open(BytesIO(data)) as saved:
            assert saved.size == (95, 64)
            assert saved.convert("RGB").tobytes() == original.crop((1, 0, 96, 64)).tobytes()
        assert native.sha(source) == original_hash
        print("PASS 96x64 -> 95x64; integer and decimal increments, saved pixels and original SHA-256")
    finally:
        child.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="gvn-precision-crop-") as folder:
        run(args.executable.resolve(), Path(folder))
