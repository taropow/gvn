"""Exercise the native HWND/Direct2D path without changing the user's clipboard/settings."""
import json, subprocess, sys, tempfile
from pathlib import Path
exe=Path(sys.argv[1]);fixtures=Path(__file__).resolve().parents[1]/'tests'/'fixtures'
cases={'display-alpha.png':(512,384,1),'psd-16-3.psd':(3,2,1),'disposal.gif':(6,4,4),'blend.apng':(6,4,4),'excluded.png':(6,4,4),'images.zip':(3,2,1),'webp/alpha.webp':(3,2,1),'webp/animation.webp':(4,4,3),'webp/exif-6.webp':(3,2,1)}
with tempfile.TemporaryDirectory(prefix='GVN-gui-test-') as temporary:
    for name,expected in cases.items():
        report=Path(temporary)/(name+'.json')
        report.parent.mkdir(parents=True,exist_ok=True)
        result=subprocess.run([str(exe),'--smoke',str(fixtures/name),str(report)],timeout=25)
        assert result.returncode==0,(name,result.returncode)
        data=json.loads(report.read_text())
        assert not data['error'],(name,data)
        assert data['rendered'],(name,data)
        assert (data['width'],data['height'],data['frames'])==expected,(name,data)
        assert data['toolbar_buttons']==29,(name,data)
        print('PASS native window/render',name)
    # Windows counts logical file reads even if the entire archive is in the OS cache.
    import ctypes
    import zipfile
    album = Path(temporary) / '写真.zip'
    with zipfile.ZipFile(album, 'w', compression=zipfile.ZIP_STORED) as archive:
        archive.writestr('padding.dat', bytes(32 * 1024 * 1024))
        archive.write(fixtures / 'display-alpha.png', '写真.png')
    report = Path(temporary) / 'archive-reads.json'
    with subprocess.Popen([str(exe), '--smoke', str(album), str(report)]) as viewer:
        try:
            assert viewer.wait(timeout=25) == 0
            counters = (ctypes.c_uint64 * 6)()
            assert ctypes.windll.kernel32.GetProcessIoCounters(ctypes.c_void_p(int(viewer._handle)),
                                                              ctypes.byref(counters))
        finally:
            if viewer.poll() is None:
                viewer.kill()
    data = json.loads(report.read_text())
    assert data['rendered'] and not data['error'] and (data['width'], data['height']) == (512, 384)
    assert counters[3] < album.stat().st_size // 2, counters[3]
    print('PASS ZIP directory and member reads skip unrelated files')
    svg=Path(temporary)/'関連付け対象.svg'
    svg.write_text('<svg xmlns="http://www.w3.org/2000/svg" width="31" height="19"><circle cx="10" cy="10" r="8"/></svg>',encoding='utf-8')
    report=Path(temporary)/'opened-svg.json'
    result=subprocess.run([str(exe),'--smoke',str(svg),str(report)],timeout=25)
    assert result.returncode==0
    data=json.loads(report.read_text())
    assert data['rendered'] and not data['error'] and (data['width'],data['height'],data['frames'])==(31,19,1),data
    print('PASS native SVG open and render')
    report=Path(temporary)/'invalid.json'
    result=subprocess.run([str(exe),'--smoke',str(fixtures/'missing.png'),str(report)],timeout=25)
    assert result.returncode!=0 and json.loads(report.read_text())['error']
    print('PASS missing image error')
    import shutil
    folder=Path(temporary)/'日本語 画像';folder.mkdir()
    path=folder/'透明 画像.png';shutil.copyfile(fixtures/'display-alpha.png',path)
    report=Path(temporary)/'unicode.json'
    result=subprocess.run([str(exe),'--smoke',str(path),str(report)],timeout=25)
    data=json.loads(report.read_text())
    assert result.returncode==0 and data['width']==512 and data['rendered'] and not data['error']
    print('PASS Unicode path with spaces')
    report=Path(temporary)/'profile.json'
    result=subprocess.run([str(exe),'--profile',str(fixtures/'display-alpha.png'),str(report)],timeout=30)
    data=json.loads(report.read_text())
    assert result.returncode==0 and data['rendered'] and not data['error']
    assert data['first_draw_succeeded'] and data['display_ready_ms']>=data['ready_ms']
    assert data['first_draw_ms']>0
    assert data['display_ready_ms']-data['ready_ms']+1>=data['first_draw_ms']
    assert data['conversion_cache_bytes']==0 and data['display_tile_bytes']>0
    assert data['software_target'] and data['draw_phases_ms']['target']>0
    assert sum(data['draw_phases_ms'].values())<=data['first_draw_ms']+0.1
    assert data['cache_idle'] and data['cache_bytes']<=data['cache_limit']==64*1024*1024
    print('PASS separate load-adoption and initial Direct2D draw timing')
    report=Path(temporary)/'empty-profile.json'
    result=subprocess.run([str(exe),'--profile-empty',str(report)],timeout=30)
    data=json.loads(report.read_text())
    assert result.returncode==0 and data['rendered'] and not data['error']
    assert data['width']==data['height']==data['frames']==0
    assert data['first_draw_succeeded'] and data['display_ready_ms']>=data['ready_ms']
    assert data['software_target'] and data['draw_phases_ms']['target']>0
    assert data['conversion_cache_bytes']==data['display_tile_bytes']==0
    assert data['cache_idle'] and data['cache_bytes']==0
    print('PASS empty initial checker rendering and phase timing')
    # Camera-sized JPEGs exercise the worker's cancellable strip reads during EXIF rotation.
    from PIL import Image
    portrait = Path(temporary) / 'portrait.jpg'
    with Image.effect_noise((5472, 3648), 32) as photo:
        exif = Image.Exif()
        exif[274] = 8
        photo.save(portrait, exif=exif)
    report = Path(temporary) / 'portrait.json'
    subprocess.run([str(exe), '--smoke', str(portrait), str(report)], check=True, timeout=15)
    data = json.loads(report.read_text())
    assert data['rendered'] and not data['error'] and (data['width'], data['height']) == (3648, 5472), data
    print('PASS camera-sized JPEG with EXIF rotation')
