#!/usr/bin/env python3
"""Checks and previews the refusal window against the game's own fonts and sprites.

  refusal_window.py check   ASSETS            every character of every refusal text has a glyph
  refusal_window.py preview ASSETS OUT.png    draws the window in all languages, as RefusalWindow.java does

ASSETS is the decoded APK's assets folder. Texts, fonts and layout numbers are read from the Java sources,
so the preview follows them; it needs Pillow, the check does not.
"""
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(ROOT, 'patch', 'java', 'next', 'pocketheroes')
LANGS = ['en', 'zh', 'ru', 'sk', 'de']

MAGIC = bytes.fromhex('95f305557a8eb031')
PNG = bytes.fromhex('89504e470d0a1a0a')
KEY = bytes.fromhex('7ceeeff2a03b2bcc2bb223')


def java_strings(src, name):
    block = re.search(name + r'\s*=\s*\{(.*?)\};', src, re.S)
    if not block:
        sys.exit(f'{name} not found in the Java sources')
    return block.group(1)


def literals(text):
    return re.findall(r'"((?:[^"\\]|\\.)*)"', text)


def load_spec():
    refusal = open(os.path.join(JAVA, 'Refusal.java'), encoding='utf-8').read()
    window = open(os.path.join(JAVA, 'RefusalWindow.java'), encoding='utf-8').read()
    window += open(os.path.join(JAVA, 'GameLayer.java'), encoding='utf-8').read()  # DIM, DESIGN_W/H
    texts = {'purchase': literals(java_strings(refusal, 'PURCHASE_TEXT')),
             'offers': literals(java_strings(refusal, 'OFFERS_TEXT'))}
    ok = literals(java_strings(refusal, 'OK_TEXT'))
    body = [literals(row) for row in re.findall(r'\{([^{}]*)\}', java_strings(window, 'BODY'))]
    label = literals(java_strings(window, 'LABEL'))
    num = {k: int(v, 16) if v.startswith('0x') else float(v) if '.' in v else int(v)
           for k, v in re.findall(r'\b([A-Z_]+)\s*=\s*(0x[0-9A-Fa-f]+|\d+(?:\.\d+)?)f?\b', window)}
    for table in (texts['purchase'], texts['offers'], ok, body, label):
        if len(table) != len(LANGS):
            sys.exit(f'expected {len(LANGS)} languages, found {len(table)}: {table}')
    return texts, ok, body, label, num


class Font:
    def __init__(self, assets, name):
        path = os.path.join(assets, 'public', 'font', name + '.fnt')
        s = open(path, encoding='utf-8').read()
        self.assets = assets
        self.line = int(re.search(r'lineHeight=(\d+)', s).group(1))
        self.file = re.search(r'page id=0 file="([^"]+)"', s).group(1)
        self.g, self.k, self._page = {}, {}, None
        for m in re.finditer(r'char id=(\d+)\s+x=(-?\d+)\s+y=(-?\d+)\s+width=(\d+)\s+height=(\d+)'
                             r'\s+xoffset=(-?\d+)\s+yoffset=(-?\d+)\s+xadvance=(-?\d+)', s):
            v = list(map(int, m.groups()))
            self.g[v[0]] = v[1:]
        for m in re.finditer(r'kerning first=(\d+)\s+second=(\d+)\s+amount=(-?\d+)', s):
            a, b, n = map(int, m.groups())
            self.k[(a, b)] = n

    def page(self):
        if self._page is None:
            self._page = image(os.path.join(self.assets, 'public', 'font', self.file))
        return self._page


class Text:
    NO_LINE_START = '，。、！？：；）」』'

    def __init__(self, assets, names):
        self.fonts = [Font(assets, n) for n in names]
        self.line = self.fonts[0].line

    def missing(self, s):
        return sorted({c for c in s if not any(ord(c) in f.g for f in self.fonts)})

    def glyph(self, c):
        for f in self.fonts:
            if ord(c) in f.g:
                return f, f.g[ord(c)]
        raise KeyError(c)

    def width(self, s):
        w, prev = 0, None
        for c in s:
            f, g = self.glyph(c)
            w += g[6] + (f.k.get((prev, ord(c)), 0) if prev is not None else 0)
            prev = ord(c)
        return w

    def ink(self, s):
        boxes = [(g[5], g[5] + g[3]) for f, g in map(self.glyph, s) if g[3]]
        return (min(b[0] for b in boxes), max(b[1] for b in boxes)) if boxes else (0, self.line)

    def wrap(self, s, maxw):
        cjk = any(ord(c) >= 0x2E80 for c in s)
        if cjk:
            punct = re.escape(self.NO_LINE_START)
            tokens = []
            for phrase in re.findall(f'[^{punct}]+[{punct}]*', s):
                tokens += [phrase] if self.width(phrase) <= maxw else list(phrase)
        else:
            tokens = re.findall(r'\S+\s*', s)
        lines, cur = [], ''
        for tok in tokens:
            glued = cjk and tok[0] in self.NO_LINE_START
            if cur and not glued and self.width((cur + tok).strip()) > maxw:
                lines.append(cur.strip())
                cur = tok
            else:
                cur += tok
        if cur.strip():
            lines.append(cur.strip())
        return lines

    def draw(self, img, s, x, y, s_, tint=None):
        from PIL import Image
        prev = None
        for c in s:
            f, (gx, gy, gw, gh, xo, yo, adv) = self.glyph(c)
            if prev is not None:
                x += f.k.get((prev, ord(c)), 0) * s_
            if gw and gh:
                gl = f.page().crop((gx, gy, gx + gw, gy + gh))
                if tint is not None:
                    r, g, b, a = gl.split()
                    gl = Image.merge('RGBA', [ch.point(lambda p, v=v: p * v // 255)
                                              for ch, v in zip((r, g, b), tint)] + [a])
                gl = gl.resize((max(1, round(gw * s_)), max(1, round(gh * s_))), Image.LANCZOS)
                img.alpha_composite(gl, (round(x + xo * s_), round(y + yo * s_)))
            x += adv * s_
            prev = ord(c)


def image(path):
    from PIL import Image
    d = bytearray(open(path, 'rb').read())
    if d[:8] == MAGIC:
        d[:8] = PNG
        for i in range(8, len(d)):
            d[i] ^= KEY[i % 11]
    return Image.open(io.BytesIO(bytes(d))).convert('RGBA')


def frame(assets, plist, name):
    import plistlib
    p = plistlib.load(open(os.path.join(assets, plist), 'rb'))
    f = p['frames'][name]
    x, y, w, h = map(int, re.findall(r'-?\d+', f['frame']))
    sheet = image(os.path.join(assets, os.path.dirname(plist), p['metadata']['textureFileName']))
    if f['rotated']:
        return sheet.crop((x, y, x + h, y + w)).rotate(90, expand=True)
    return sheet.crop((x, y, x + w, y + h))


def check(assets):
    texts, ok, body, label, _ = load_spec()
    bad = []
    for i, lang in enumerate(LANGS):
        b, l = Text(assets, body[i]), Text(assets, [label[i]])
        for kind in texts:
            if b.missing(texts[kind][i]):
                bad.append(f'{lang} {kind}: no glyph for {"".join(b.missing(texts[kind][i]))} in {body[i]}')
        if l.missing(ok[i]):
            bad.append(f'{lang} OK: no glyph for {"".join(l.missing(ok[i]))} in {label[i]}')
    if bad:
        sys.exit('refusal window texts the game fonts cannot draw:\n  ' + '\n  '.join(bad))
    print('refusal window: every text has its glyphs')


def preview(assets, out):
    from PIL import Image
    texts, ok, body, label, n = load_spec()
    popup = frame(assets, 'release/plist/popupBase.plist', 'UI/popup_bg.png')
    button = frame(assets, 'release/plist/public0.plist', 'UI/ui_button_blue.png')
    backdrop = image(os.path.join(assets, 'release/map/homepage.png'))
    W, H, s = 960, 640, 1.0
    ink = ((n['INK'] >> 16) & 255, (n['INK'] >> 8) & 255, n['INK'] & 255)
    tiles = []
    for kind in texts:
        for i, lang in enumerate(LANGS):
            b, l = Text(assets, body[i]), Text(assets, [label[i]])
            img = backdrop.resize((W, H)).convert('RGBA')
            img.alpha_composite(Image.new('RGBA', (W, H), (0, 0, 0, n['DIM'])))
            pw, ph = popup.width * s, popup.height * s
            px, py = (W - pw) / 2, (H - ph) / 2
            bw, bh = button.width * s, button.height * s
            bx, by = px + (pw - bw) / 2, py + ph - bh - n['BUTTON_BOTTOM'] * s
            img.alpha_composite(popup, (round(px), round(py)))
            lines = b.wrap(texts[kind][i], popup.width - 2 * n['MARGIN_X'])
            top, bottom = py + n['TEXT_TOP'] * s, by - n['TEXT_GAP'] * s
            y = top + (bottom - top - len(lines) * b.line * s) / 2
            for line in lines:
                b.draw(img, line, px + (pw - b.width(line) * s) / 2, y, s, ink)
                y += b.line * s
            img.alpha_composite(button, (round(bx), round(by)))
            t, btm = l.ink(ok[i])
            l.draw(img, ok[i], bx + (bw - l.width(ok[i]) * s) / 2, by + (bh - (btm - t) * s) / 2 - t * s, s)
            m = 30
            tiles.append(img.crop((round(px) - m, round(py) - m, round(px + pw) + m, round(py + ph) + m)))
    tw, th = tiles[0].size
    sheet = Image.new('RGBA', (tw * len(LANGS), th * len(texts)), (30, 30, 30, 255))
    for k, t in enumerate(tiles):
        sheet.alpha_composite(t, ((k % len(LANGS)) * tw, (k // len(LANGS)) * th))
    sheet.save(out)
    print('preview:', out)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'check':
        check(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'preview':
        preview(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
