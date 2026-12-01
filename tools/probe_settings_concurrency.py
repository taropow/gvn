"""Verify settings merging through owned real viewer processes and private INI files."""
from pathlib import Path
from ctypes import wintypes as w
import argparse
import configparser
import ctypes as c
import json
import os
import sys
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import benchmark_navigation as native
U, K = native.U, native.K
native.api(U, 'GetDlgCtrlID', c.c_int, [native.P])
native.api(U, 'IsWindow', w.BOOL, [native.P])
native.api(K, 'GetExitCodeProcess', w.BOOL, [native.P, c.POINTER(w.DWORD)])
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('executable', type=Path)
parser.add_argument('--output', type=Path, default=ROOT / '.cache/settings-concurrency')
args = parser.parse_args()
exe = args.executable.resolve()
output = args.output.resolve() / ('run-' + uuid.uuid4().hex)
output.mkdir(parents=True)
protected = Path(os.environ['LOCALAPPDATA']) / 'GVN/settings.ini'
def protected_hash():
    return native.sha(protected) if protected.exists() else None
report = dict(executable=str(exe), executable_sha256=native.sha(exe),
              tool_sha256=native.sha(__file__), private_station=True,
              protected_settings_before=protected_hash(), cases=[], completed=False)
children = []

def main_window(child):
    return next((h for h in child.windows()
                 if native.window_text(h, True) == 'GVN.ImageViewer'), None)
def launch(profile):
    assert profile.resolve().is_relative_to(output.resolve())
    child = native.Child(exe, ['--settings', profile], desktop_name)
    children.append(child)
    window = child.wait(lambda: main_window(child))
    child.ping(window)
    return child, window

def control(child, dialog, identifier):
    found = []
    @native.Callback
    def visit(hwnd, _):
        if U.GetDlgCtrlID(hwnd) == identifier:
            found.append(child.own(hwnd))
        return True
    U.EnumChildWindows(child.own(dialog), visit, 0)
    return found[0] if found else None

def preferences(child, window):
    child.post(window, 0x111, 188)
    dialog = child.wait(lambda: next((h for h in child.windows()
                        if native.window_text(h).startswith('GVN の設定')), None))
    child.wait(lambda: control(child, dialog, 656))
    return dialog

def text(child, hwnd):
    buffer = c.create_unicode_buffer(256)
    child.send(hwnd, 0xD, len(buffer), c.addressof(buffer))
    return buffer.value

def set_duration(child, dialog, duration):
    edit = control(child, dialog, 656)
    value = c.create_unicode_buffer(str(duration))
    child.send(edit, 0xC, 0, c.addressof(value))
    assert text(child, edit) == str(duration)
    child.send(dialog, 0x111, 656 | (0x300 << 16), edit)

def set_density(child, dialog, density):
    combo = control(child, dialog, 651)
    child.send(combo, 0x14E, density)
    child.send(dialog, 0x111, 651 | (1 << 16), combo)
    assert child.send(combo, 0x147) == density

def finish_preferences(child, dialog):
    child.post(dialog, 0x111, 1)
    child.wait(lambda: not U.IsWindow(dialog))

def close(child, window):
    child.post(window, 0x10)
    assert K.WaitForSingleObject(child.info.process, 10000) == 0
    code = w.DWORD()
    native.check(K.GetExitCodeProcess(child.info.process, c.byref(code)))
    assert code.value == 0, code.value

def snapshot(case, phase, profile):
    parser = configparser.ConfigParser(interpolation=None)
    parser.read_string(profile.read_text(encoding='utf-16'))
    result = dict(toast_duration=parser.getint('Feedback', 'toast_duration'),
                  ui_density=parser.getint('Interface', 'ui_density'))
    case['events'].append(dict(phase=phase, saved=result, sha256=native.sha(profile)))
    (profile.parent / (phase + '.ini')).write_bytes(profile.read_bytes())
    return result

def pair(name):
    folder = output / name
    folder.mkdir()
    profile = folder / 'settings.ini'
    profile.write_text('[Viewer]\nallow_multiple=1\nreopen_last=0\n'
                       'confirm_unsaved=0\nprefetch_enabled=0\n'
                       '[Feedback]\ntoast_duration=2000\ncommand_sound=0\n'
                       '[Interface]\nui_density=0\n', encoding='utf-16')
    a, aw = launch(profile)
    b, bw = launch(profile)
    assert a.info.pid != b.info.pid
    case = dict(name=name, initial_toast_duration=2000, a_pid=a.info.pid,
                b_pid=b.info.pid, events=[], passed=False)
    report['cases'].append(case)
    return case, profile, a, aw, b, bw

try:
    station = U.CreateWindowStationW(None, 0, 0x37F, None)
    native.check(station)
    flags = (w.DWORD * 3)()
    needed = w.DWORD()
    native.check(U.GetUserObjectInformationW(station, 1, flags, c.sizeof(flags), c.byref(needed)))
    assert not flags[2] & 1
    name = c.create_unicode_buffer(512)
    native.check(U.GetUserObjectInformationW(station, 2, name, c.sizeof(name), c.byref(needed)))
    native.check(U.SetProcessWindowStation(station))
    short_name = 'GVN-Settings-Investigation-' + uuid.uuid4().hex
    native.desktop = U.CreateDesktopW(short_name, None, None, 0, 0x10000000, None)
    native.check(native.desktop)
    native.check(U.SetThreadDesktop(native.desktop))
    desktop_name = name.value + '\\' + short_name

    for mode in ('unchanged_instance_closed_last', 'unrelated_preference_apply', 'changed_instance_closed_last'):
        case, profile, a, aw, b, bw = pair(mode)
        dialog = preferences(a, aw)
        assert text(a, control(a, dialog, 656)) == '2000'
        set_duration(a, dialog, 500)
        finish_preferences(a, dialog)
        assert snapshot(case, 'a_applied', profile)['toast_duration'] == 500
        if mode == 'unchanged_instance_closed_last':
            close(a, aw)
            assert snapshot(case, 'a_closed', profile)['toast_duration'] == 500
            close(b, bw)
            assert snapshot(case, 'unchanged_b_closed', profile)['toast_duration'] == 500
        elif mode == 'unrelated_preference_apply':
            dialog = preferences(b, bw)
            case['b_dialog_duration_after_a_saved'] = text(b, control(b, dialog, 656))
            assert case['b_dialog_duration_after_a_saved'] == '2000'
            set_density(b, dialog, 1)
            finish_preferences(b, dialog)
            assert snapshot(case, 'b_changed_density_only', profile) == dict(toast_duration=500, ui_density=1)
            close(a, aw)
            assert snapshot(case, 'a_closed', profile) == dict(toast_duration=500, ui_density=1)
            close(b, bw)
            assert snapshot(case, 'b_closed', profile) == dict(toast_duration=500, ui_density=1)
        else:
            close(b, bw)
            assert snapshot(case, 'unchanged_b_closed', profile)['toast_duration'] == 500
            close(a, aw)
            assert snapshot(case, 'changed_a_closed_last', profile)['toast_duration'] == 500
        case['passed'] = True
        print('PASS', mode, flush=True)
    report['completed'] = True
except BaseException as error:
    report['error'] = repr(error)
    raise
finally:
    for child in reversed(children):
        child.close()
    report['protected_settings_after'] = protected_hash()
    report['protected_settings_unchanged'] = (
        report['protected_settings_before'] == report['protected_settings_after'])
    (output / 'result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(output, flush=True)
    assert report['protected_settings_unchanged'], 'User settings changed during the probe'
