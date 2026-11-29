"""Open a still AVIF in the packaged GVN and save its displayed pixels as PNG."""
import argparse
import ctypes as c
from pathlib import Path
import tempfile
import shutil
from PIL import Image, ImageOps
import benchmark_navigation as native
from probe_gvn_performance import station
from probe_gvn_save_extensions import name_control

def run(exe, source, folder):
    local_source=folder/source.name
    shutil.copyfile(source,local_source)
    source=local_source
    child=native.Child(exe,['--settings',folder/'gvn.ini',source],station())
    output=folder/'roundtrip.png'
    try:
        app=child.wait(lambda: next((h for h in child.windows() if native.window_text(h,True)=='GVN.ImageViewer' and source.name in native.window_text(h)),None))
        child.post(app,0x111,129)
        dialog=child.wait(lambda: next((h for h in child.windows() if native.window_text(h)=='画像を保存'),None))
        combo=child.wait(lambda:native.U.GetDlgItem(dialog,0x470));child.ping(dialog)
        child.send(combo,0x14f,1);child.send(combo,0x100,0x24);child.send(combo,0x100,0x0d)
        assert child.send(combo,0x147)==0
        edit=name_control(dialog)
        name=c.create_unicode_buffer(str(output));child.send(edit,0x0c,0,c.addressof(name))
        def entered_path():
            text=c.create_unicode_buffer(1024)
            child.send(edit,0x0d,len(text),c.addressof(text))
            return Path(text.value)==output
        child.wait(entered_path)
        child.post(native.U.GetDlgItem(dialog,1),0xf5)
        child.wait(lambda:output.exists() and dialog not in child.windows())
        with Image.open(source) as input_image, Image.open(output) as png:
            ref=ImageOps.exif_transpose(input_image).convert('RGBA')
            actual=png.convert('RGBA')
            assert actual.size==ref.size and actual.getchannel('A').tobytes()==ref.getchannel('A').tobytes()
            # Independent AV1 readers may round converted RGB differently.
            assert max(abs(a-b) for a,b in zip(actual.tobytes(),ref.tobytes())) <= 4
        print('PASS native AVIF open, PNG Save As, dimensions, orientation, color and alpha',actual.size)
    except Exception:
        print('Test directory:', [p.name for p in folder.iterdir()])
        raise
    finally:
        child.close()
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable',type=Path);parser.add_argument('source',type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='gvn-avif-open-') as tmp:
        run(args.executable.resolve(),args.source.resolve(),Path(tmp))
