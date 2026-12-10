"""Cuts named frames out of the game's TexturePacker (format 2) sheets, decrypting the sheet picture.

  frames.py OUTDIR SHEET.plist[:name,name] ...    (no names: every frame)
"""
import plistlib, re, sys, os
from PIL import Image
import io
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from decrypt import decrypt  # noqa: E402
def rect(s):
    n = list(map(int, re.findall(r'-?\d+', s))); return n
out = sys.argv[1]
for arg in sys.argv[2:]:
    path, _, want = arg.partition(':')
    p = plistlib.load(open(path, 'rb'))
    sheet = Image.open(io.BytesIO(decrypt(open(os.path.join(os.path.dirname(path), p['metadata']['textureFileName']),'rb').read()))).convert('RGBA')
    for name, f in p['frames'].items():
        short = name.split('/')[-1]
        if want and short not in want.split(','): continue
        x, y, w, h = rect(f['frame'])
        if f['rotated']:
            img = sheet.crop((x, y, x + h, y + w)).rotate(90, expand=True)
        else:
            img = sheet.crop((x, y, x + w, y + h))
        img.save(os.path.join(out, short))
        print(short, img.size, 'src', f['sourceSize'])
