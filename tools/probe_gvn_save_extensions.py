"""Exercise Save As on PNG and SVG inputs in a normal Windows GVN process with its own desktop and profile."""
import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import tempfile

from PIL import Image
import benchmark_navigation as native
from probe_gvn_performance import station


def name_control(dialog):
    edit = native.U.GetDlgItem(dialog, 0x480)  # edt1
    if edit:
        return edit
    found = []

    @native.Callback
    def find_edit(hwnd, _):
        if native.window_text(hwnd, True) == 'Edit':
            found.append(hwnd)
        return True

    native.U.EnumChildWindows(native.U.GetDlgItem(dialog, 0x47c), find_edit, 0)  # cmb13
    assert len(found) == 1, found
    return found[0]


def run(executable, folder, extension):
    targets = [('PNG', '.png'), ('JPEG', '.jpg'), ('BMP', '.bmp'), ('GIF', '.gif'), ('WEBP', '.webp'), ('AVIF', '.avif')]
    source = folder / ('sample' + extension)
    if extension == '.svg':
        source.write_text('<svg xmlns="http://www.w3.org/2000/svg" width="32" height="20"><rect width="32" height="20" fill="red"/></svg>', encoding='utf-8')
    else:
        Image.new("RGB", (32, 20), "red").save(source)
    source_hash = native.sha(source)
    native.api(native.U, 'GetDlgCtrlID', c.c_int, [native.P])
    child = native.Child(executable, ['--settings', folder / 'gvn.ini', source], station())

    def read(edit):
        value = c.create_unicode_buffer(1024)
        child.send(edit, 0x0d, len(value), c.addressof(value))
        return value.value

    def write(edit, name):
        value = c.create_unicode_buffer(name)
        child.send(edit, 0x0c, 0, c.addressof(value))

    def choose(combo, index):
        child.send(combo, 0x14f, 1)  # CB_SHOWDROPDOWN
        child.send(combo, 0x100, 0x24)  # Home
        for _ in range(index):
            child.send(combo, 0x100, 0x28)  # Down
        child.send(combo, 0x100, 0x0d)  # Enter
        assert child.send(combo, 0x147) == index  # CB_GETCURSEL

    try:
        app = child.wait(lambda: next((h for h in child.windows() if native.window_text(h, True) == 'GVN.ImageViewer'), None))
        child.wait(lambda: source.name in native.window_text(app))

        def wait_published(path):
            # Explorer can create and remove a zero-byte probe before GVN publishes the encoded image.
            def nonempty():
                try:
                    return path.stat().st_size > 0
                except FileNotFoundError:
                    return False
            child.wait(nonempty)

        def open_dialog():
            child.post(app, 0x111, 129)  # gvn::SaveAs
            dialog = child.wait(lambda: next((h for h in child.windows() if native.window_text(h) == '画像を保存'), None))
            combo = child.wait(lambda: native.U.GetDlgItem(dialog, 0x470))  # cmb1
            child.ping(dialog)
            edit = name_control(dialog)
            child.wait(lambda: read(edit))
            return dialog, combo, edit

        dialog, combo, edit = open_dialog()
        assert read(edit) == 'sample.png' and child.send(combo, 0x147) == 0
        names = []
        for index in [1, 0, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0]:
            choose(combo, index)
            name = read(edit)
            names.append((index, name))
            print(targets[index][0], name, flush=True)
        for index, name in names:
            assert name == source.stem + targets[index][1], (targets[index][0], name)
        choose(combo, 3)
        child.post(native.U.GetDlgItem(dialog, 2), 0xf5)  # Cancel
        child.wait(lambda: dialog not in child.windows())
        assert not (folder / 'sample.gif').exists()

        for index, (kind, suffix) in enumerate(targets):
            dialog, combo, edit = open_dialog()
            previous = max(0, index - 1)
            assert child.send(combo, 0x147) == previous and read(edit) == source.stem + targets[previous][1]
            write(edit, str(folder / '出力.v2.png'))
            choose(combo, index)
            expected = folder / ('出力.v2' + suffix)
            assert Path(read(edit)) == expected, (kind, read(edit))
            child.post(native.U.GetDlgItem(dialog, 1), 0xf5)  # Save
            child.wait(lambda: dialog not in child.windows())

            wait_published(expected)
            with Image.open(expected) as result:
                result.load()
                assert (result.format, result.size) == (kind, (32, 20))
            print('saved', expected.name, kind, flush=True)

        dialog, combo, edit = open_dialog()
        choose(combo, 0)
        write(edit, str(folder / '手入力.JpEg'))
        child.post(native.U.GetDlgItem(dialog, 1), 0xf5)
        child.wait(lambda: child.send(combo, 0x147) == 1)
        child.wait(lambda: Path(read(edit)).name == '手入力.JpEg')
        child.post(native.U.GetDlgItem(dialog, 1), 0xf5)
        typed = folder / '手入力.JpEg'
        wait_published(typed)
        with Image.open(typed) as result:
            assert result.format == 'JPEG'
        print('typed extension retained', typed.name, flush=True)

        dialog, combo, edit = open_dialog()
        assert child.send(combo, 0x147) == 1 and read(edit) == 'sample.jpg'
        uppercase = []

        @native.Callback
        def find_uppercase(hwnd, _):
            if native.U.GetDlgCtrlID(hwnd) == 30002:  # gvn::save_control::Uppercase
                uppercase.append(hwnd)
            return True

        native.U.EnumChildWindows(dialog, find_uppercase, 0)
        assert len(uppercase) == 1
        child.send(uppercase[0], 0xf5)
        choose(combo, 4)
        assert read(edit) == 'sample.WEBP'
        write(edit, str(folder / '拡張子なし'))
        child.post(native.U.GetDlgItem(dialog, 1), 0xf5)
        child.wait(lambda: dialog not in child.windows())
        wait_published(folder / '拡張子なし.WEBP')
        assert '拡張子なし.WEBP' in [p.name for p in folder.iterdir()]
        with Image.open(folder / '拡張子なし.WEBP') as result:
            result.load()
            assert result.format == 'WEBP'
        dialog, combo, edit = open_dialog()
        assert child.send(combo, 0x147) == 4 and read(edit) == 'sample.WEBP'
        child.post(native.U.GetDlgItem(dialog, 2), 0xf5)
        child.wait(lambda: dialog not in child.windows())
        assert native.sha(source) == source_hash
        child.post(app, 0x10)  # WM_CLOSE
        assert native.K.WaitForSingleObject(child.info.process, 10000) == 0
        exit_code = w.DWORD()
        native.api(native.K, 'GetExitCodeProcess', w.BOOL, [native.P, c.POINTER(w.DWORD)])
        native.check(native.K.GetExitCodeProcess(child.info.process, c.byref(exit_code)))
        assert exit_code.value == 0
        print(f'extensionless, uppercase, reopen, cancel and {extension} source verified', flush=True)
    except Exception:
        print('files:', [entry.name for entry in folder.iterdir()], flush=True)
        raise
    finally:
        child.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable', type=Path)
    args = parser.parse_args()
    for extension in ('.png', '.svg'):
        with tempfile.TemporaryDirectory(prefix='gvn-save-as-') as work:
            run(args.executable.resolve(), Path(work), extension)
