"""Measure idle CPU, UI response and settings-window resources on an owned desktop.

Uses synthetic input and private settings. These timings exclude DWM presentation
and physical input; they are not a measurement of monitor presentation latency.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
from pathlib import Path
import statistics
import time

import benchmark_navigation as native
import probe_gvn_performance as profile


native.api(native.K, 'GetProcessTimes', w.BOOL,
           [native.P, c.POINTER(w.FILETIME), c.POINTER(w.FILETIME),
            c.POINTER(w.FILETIME), c.POINTER(w.FILETIME)])
native.api(native.U, 'GetGuiResources', w.DWORD, [native.P, w.DWORD])
native.api(native.U, 'IsWindow', w.BOOL, [native.P])


def cpu_ms(child):
    times = [w.FILETIME() for _ in range(4)]
    native.check(native.K.GetProcessTimes(child.info.process, *map(c.byref, times)))
    return sum((t.dwHighDateTime << 32) | t.dwLowDateTime for t in times[2:]) / 10000


def resources(child):
    return dict(gdi=native.U.GetGuiResources(child.info.process, 0),
                user=native.U.GetGuiResources(child.info.process, 1),
                **profile.sample_memory(child))


def stats(values):
    ordered = sorted(values)
    return dict(samples=len(values), median_ms=statistics.median(values),
                p95_ms=ordered[max(0, (len(values) * 95 + 99) // 100 - 1)],
                max_ms=max(values))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable', type=Path)
    parser.add_argument('image', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    exe, image, output = args.executable.resolve(), args.image.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    config = output / 'settings.ini'
    config.write_text('[Viewer]\nallow_multiple=1\nreopen_last=0\n'
                      'confirm_unsaved=0\nprefetch_enabled=0\nautoplay=0\n'
                      '[Feedback]\ncommand_sound=0\n', encoding='utf-16')
    desktop = profile.station()
    child = native.Child(exe, ['--settings', config, image], desktop)
    report = dict(executable_sha256=native.sha(exe), image_sha256=native.sha(image),
                  tool_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  private_desktop=True, passed=False,
                  method='Owned process, synthetic still image, private settings and desktop; '
                         'startup ends at loaded-file title plus UI response. '
                         'WM_NULL ping timings exclude display presentation. '
                         'OS file caches are not cleared. CPU percent is relative to one logical core.')
    try:
        hwnd = child.wait(lambda: next((h for h in child.windows()
                                        if native.window_text(h, True) == 'GVN.ImageViewer'
                                        and image.name in native.window_text(h)), None), timeout=45)
        child.ping(hwnd)
        report['startup_loaded_ms'] = (time.perf_counter() - child.started) * 1000
        time.sleep(1)
        pings = []
        before = resources(child)
        start, cpu = time.perf_counter(), cpu_ms(child)
        for _ in range(100):
            at = time.perf_counter()
            child.ping(hwnd)
            pings.append((time.perf_counter() - at) * 1000)
            time.sleep(.05)
        elapsed = time.perf_counter() - start
        used = cpu_ms(child) - cpu
        report['idle'] = dict(seconds=elapsed, cpu_ms=used,
                              percent_one_core=used / (elapsed * 10),
                              before=before, after=resources(child))
        report['ui_ping'] = stats(pings)
        openings, samples = [], []
        for index in range(31):
            at = time.perf_counter()
            child.post(hwnd, 0x111, 188)  # Preferences
            dialog = child.wait(lambda: next((h for h in child.windows()
                                             if native.window_text(h).startswith('GVN の設定')), None))
            child.ping(dialog)
            openings.append((time.perf_counter() - at) * 1000)
            child.post(dialog, 0x111, 2)  # Cancel; never apply settings.
            child.wait(lambda: not native.U.IsWindow(dialog))
            child.ping(hwnd)
            samples.append(resources(child))
        report['preferences_open'] = stats(openings)
        report['resources_after_first_preferences'] = samples[0]
        report['resources_after_31_preferences'] = samples[-1]
        report['preferences_resource_samples'] = samples
        report['gdi_growth_after_warmup'] = samples[-1]['gdi'] - samples[0]['gdi']
        report['user_growth_after_warmup'] = samples[-1]['user'] - samples[0]['user']
        report['private_growth_after_warmup'] = samples[-1]['private'] - samples[0]['private']
        report['passed'] = (report['gdi_growth_after_warmup'] <= 2 and
                            report['user_growth_after_warmup'] <= 2 and
                            report['private_growth_after_warmup'] <= 32 * 1024 * 1024 and
                            report['idle']['percent_one_core'] < 5)
        child.post(hwnd, 0x10)
        native.check(native.K.WaitForSingleObject(child.info.process, 10000) == 0)
        assert native.sha(exe) == report['executable_sha256']
        print(json.dumps({key: report[key] for key in
                          ['passed', 'startup_loaded_ms', 'ui_ping', 'preferences_open',
                           'gdi_growth_after_warmup', 'user_growth_after_warmup']}, indent=2))
        assert report['passed'], 'Idle CPU or settings-window resource growth exceeds the audit bound'
    finally:
        child.close()
        (output / 'result.json').write_text(json.dumps(report, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
