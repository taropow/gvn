"""Check AVIF Save As on a private Windows desktop with a temporary INI and RGBA image."""
import argparse
import ctypes as c
from pathlib import Path
import tempfile

from PIL import Image, PngImagePlugin
import benchmark_navigation as native
from probe_gvn_performance import station
from probe_gvn_save_extensions import name_control


def run(executable, folder):
    source = folder / "source.png"
    pixels = Image.new("RGBA", (137, 67))
    pixels.putdata([((i * 3) % 256, (i // 4) % 256, (i // 5) % 256, i % 256)
                    for i in range(pixels.width * pixels.height)])
    metadata = PngImagePlugin.PngInfo()
    metadata.add_text("parameters", "clear sky, clouds")
    pixels.save(source, pnginfo=metadata)
    config = folder / "viewer.ini"
    # Give Explorer a known starting folder even when the user's last folder is elsewhere.
    initial_folder = folder / "initial"
    initial_folder.mkdir()
    config.write_text(f"[Viewer]\nremember_save_folder=1\nlast_save_folder={initial_folder}\n"
                      "[Saving]\navif_quality=73\n", encoding="utf-16")
    child = native.Child(executable, ["--settings", config, source], station())
    native.api(native.U, "GetDlgCtrlID", c.c_int, [native.P])
    get = native.U.GetDlgItem
    try:
        app = child.wait(lambda: next((h for h in child.windows()
                                      if native.window_text(h, True) == "GVN.ImageViewer"), None))
        child.wait(lambda: source.name in native.window_text(app))

        def read(control):
            value = c.create_unicode_buffer(512)
            child.send(control, 0x0d, len(value), c.addressof(value))
            return value.value

        def enter(control, value):
            buf = c.create_unicode_buffer(value)
            child.send(control, 0x0c, 0, c.addressof(buf))

        def open_dialog():
            child.post(app, 0x111, 129)
            dlg = child.wait(lambda: next((h for h in child.windows()
                                           if native.window_text(h) == "画像を保存"), None))
            combo = child.wait(lambda: get(dlg, 0x470))
            child.ping(dlg)
            if child.send(combo, 0x147) != 5:
                child.send(combo, 0x14f, 1)
                child.send(combo, 0x100, 0x23)  # End, AVIF is the last format
                child.send(combo, 0x100, 0x0d)
            assert child.send(combo, 0x147) == 5
            panels = []

            @native.Callback
            def locate(hwnd, _):
                if native.U.GetDlgCtrlID(hwnd) == 30700:
                    panels.append(hwnd)
                return True

            native.U.EnumChildWindows(dlg, locate, 0)
            assert len(panels) == 1
            return dlg, panels[0]

        def calculated(label):
            return child.wait(lambda: (text if "→" in (text := read(label)) else None))

        def save(dlg, dest, confirm=False):
            enter(name_control(dlg), str(dest))
            child.wait(lambda: read(name_control(dlg)) == str(dest))
            child.post(get(dlg, 1), 0xf5)
            if confirm:
                msg = child.wait(lambda: next((h for h in child.windows()
                                               if native.window_text(h) == "保存形式"), None))
                ok = child.wait(lambda: get(msg, 1))
                child.ping(msg)
                child.send(msg, 0x111, 1, ok)
            child.wait(lambda: dest.is_file() and dlg not in child.windows())

        dlg, panel = open_dialog()
        quality, lossless, level, cpu, auto, skip, alpha, label = [
            get(panel, i) for i in (30701,30703,30706,30708,30710,30711,30712,30713)]
        bounds = (c.c_long * 4)()
        native.check(native.U.GetWindowRect(panel, bounds))
        for control_id in range(30701, 30714):
            control = child.own(get(panel, control_id))
            rect = (c.c_long * 4)()
            native.check(native.U.GetWindowRect(control, rect))
            assert bounds[0] <= rect[0] < rect[2] <= bounds[2] and bounds[1] <= rect[1] < rect[3] <= bounds[3]
        assert read(quality) == "73" and read(level) == "3"
        assert child.send(alpha, 0xf0) == 1 and child.send(auto, 0xf0) == 1
        assert child.send(skip, 0xf0) == 0
        initial = calculated(label)
        enter(quality, "45")
        low_quality = calculated(label)
        assert low_quality != initial
        child.send(skip, 0xf5)
        calculated(label)
        enter(level, "0")
        child.send(cpu, 0x405, 1, 1)  # TBM_SETPOS
        child.send(panel, 0x114, 8, cpu)  # TB_ENDTRACK
        assert child.send(auto, 0xf0) == 0 and child.send(cpu, 0x400) == 1
        child.send(lossless, 0xf5)
        assert child.send(lossless, 0xf0) == 1
        measured = calculated(label)
        assert not (native.U.GetWindowLongW(quality, -16) & 0x10000000)
        assert not (native.U.GetWindowLongW(skip, -16) & 0x10000000)
        out = folder / "exact.avif"
        save(dlg, out)
        with Image.open(out) as actual:
            assert actual.convert("RGBA").tobytes() == pixels.tobytes()
            assert b"clear sky, clouds" in actual.info["xmp"]
        shown = f"{out.stat().st_size / 1024:.2f} KiB" if out.stat().st_size >= 1024 else f"{out.stat().st_size} B"
        assert "→ " + shown in measured, (measured, shown)

        dlg, panel = open_dialog()
        assert child.send(get(panel,30703),0xf0) == 1 and child.send(get(panel,30710),0xf0) == 0
        child.send(get(panel,30712),0xf5)
        child.post(get(dlg,2),0xf5)
        child.wait(lambda: dlg not in child.windows())
        dlg, panel = open_dialog()
        assert child.send(get(panel,30712),0xf0) == 1
        child.send(get(panel,30712),0xf5)
        white = folder / "white.avif"
        save(dlg, white, confirm=True)  # Save before the debounced measurement finishes.
        expected = Image.alpha_composite(Image.new("RGBA", pixels.size, "white"), pixels)
        with Image.open(white) as actual:
            assert actual.convert("RGBA").tobytes() == expected.tobytes()
            assert b"clear sky, clouds" in actual.info["xmp"]
        print("Legacy quality, CPU, cancel, prompt-bearing RGBA, lossless alpha and white matte passed.")
        print("Preview:", initial, "=>", measured, "saved bytes:", out.stat().st_size)
    finally:
        child.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="gvn-avif-settings-") as tmp:
        run(args.executable.resolve(), Path(tmp))
