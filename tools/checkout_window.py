#!/usr/bin/env python3
"""Checks and previews the checkout window of test builds against the game's own fonts, sprites and data.

  checkout_window.py check   ASSETS                      the title and button texts have glyphs in every language
  checkout_window.py preview ASSETS LIBGAME OUT.png [LANG]
                                                         draws the window for every item the engine sells

ASSETS is the decoded APK's assets folder, LIBGAME the game engine (libgame.so). What each item shows comes
from the real Checkout.describe, run on this machine's JVM; the layout numbers are read from
CheckoutWindow.java. The preview needs Pillow, javac and the Android jar that tools/build.sh downloads.
"""
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refusal_window as rw  # noqa: E402  (fonts, sprites, Java table parsing)

ROOT = rw.ROOT
JAVA = rw.JAVA
LANGS = rw.LANGS
KEY = rw.KEY


def load_spec():
    checkout = open(os.path.join(JAVA, 'Checkout.java'), encoding='utf-8').read()
    window = open(os.path.join(JAVA, 'CheckoutWindow.java'), encoding='utf-8').read()
    refusal = open(os.path.join(JAVA, 'RefusalWindow.java'), encoding='utf-8').read()
    title = rw.literals(rw.java_strings(checkout, 'TITLE_TEXT'))
    get = rw.literals(rw.java_strings(checkout, 'GET_TEXT'))
    label = rw.literals(rw.java_strings(refusal, 'LABEL'))
    num = {k: int(v, 16) & 0xFFFFFFFF if v.startswith('0x') else float(v)
           for k, v in re.findall(r'\b([A-Z_]+)\s*=\s*(0x[0-9A-Fa-f]+|\d+(?:\.\d+)?)f?\b', window)}
    for table in (title, get, label):
        if len(table) != len(LANGS):
            sys.exit(f'expected {len(LANGS)} languages, found {len(table)}: {table}')
    return title, get, label, num


def check(assets):
    title, get, label, _ = load_spec()
    bad = []
    for i, lang in enumerate(LANGS):
        t = rw.Text(assets, [label[i]])
        for name, text in (('title', title[i]), ('button', get[i])):
            if t.missing(text):
                bad.append(f'{lang} {name}: no glyph for {"".join(t.missing(text))} in {label[i]}')
    if bad:
        sys.exit('checkout window texts the game fonts cannot draw:\n  ' + '\n  '.join(bad))
    print('checkout window: every text has its glyphs')


def config(assets, path):
    d = bytearray(open(os.path.join(assets, 'public', 'config', path), 'rb').read())
    for i in range(8, len(d)):
        d[i] ^= KEY[i % 11]
    d[:8] = b'<?xml ve'
    return bytes(d)


def describe(assets, libgame):
    """Runs Checkout.describe on the JVM for every item id in the engine: {(sku, lang): (price, entries)}."""
    skus = sorted(set(re.findall(rb'com\.droidhang\.ph\.[a-z0-9]+(?=\x00)', open(libgame, 'rb').read())))
    skus = [s.decode() for s in skus]
    android = os.path.join(ROOT, '.cache', 'tools', 'android-4.1.1.4.jar')
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, 'strings'))
        open(os.path.join(tmp, 'price.xml'), 'wb').write(config(assets, 'price.xml'))
        for lang in ('us', 'zh', 'ru', 'sk', 'de'):
            open(os.path.join(tmp, 'strings', lang + '.xml'), 'wb').write(config(assets, f'string/{lang}.xml'))
        flags = os.path.join(tmp, 'gen', 'next', 'pocketheroes', 'Flags.java')
        os.makedirs(os.path.dirname(flags))
        open(flags, 'w').write('package next.pocketheroes;\nfinal class Flags {\n'
                               '    static final boolean TEST_BUILD = true;\n'
                               '    static final String BUILD_ID = "preview";\n}\n')

        def sources(*dirs):
            return [os.path.join(r, f) for d in dirs for r, _, fs in os.walk(d) for f in fs if f.endswith('.java')]

        javac = ['javac', '-nowarn', '-Xlint:-options', '--release', '8', '-encoding', 'UTF-8']
        subprocess.run(javac + ['-cp', android, '-d', os.path.join(tmp, 'stubs')]
                       + sources(os.path.join(ROOT, 'patch', 'stubs')), check=True)
        cp = os.pathsep.join([android, os.path.join(tmp, 'stubs')])
        subprocess.run(javac + ['-cp', cp, '-d', os.path.join(tmp, 'classes')]
                       + sources(os.path.join(ROOT, 'patch', 'java'), os.path.join(tmp, 'gen'),
                                 os.path.join(ROOT, 'tools', 'checkout')), check=True)
        out = subprocess.run(['java', '-cp', os.pathsep.join([os.path.join(tmp, 'classes'), cp]),
                              'next.pocketheroes.CheckoutDump', os.path.join(tmp, 'price.xml'),
                              os.path.join(tmp, 'strings')] + skus,
                             check=True, capture_output=True, text=True, encoding='utf-8').stdout
    items = {}
    for line in out.splitlines():
        sku, lang, price, *entries = line.split('\t')
        items[(sku, int(lang))] = (price or None, [tuple(e.split('|')) for e in entries])
    return skus, items


def sans(size, bold=False):
    from PIL import ImageFont
    name = 'DejaVuSans-Bold.ttf' if bold else 'DejaVuSans.ttf'
    for d in ('/usr/share/fonts/truetype/dejavu', '/usr/share/fonts/dejavu'):
        if os.path.exists(os.path.join(d, name)):
            return ImageFont.truetype(os.path.join(d, name), round(size))
    return ImageFont.load_default()


def nine(img, b, inset, box, s):
    """GameAssets.nine: corners of `inset` source pixels drawn at scale s, the rest stretched."""
    from PIL import Image
    w, h = b.size
    sx, sy = [0, inset, w - inset, w], [0, inset, h - inset, h]
    l, t, r, btm = box
    d = inset * s
    dx, dy = [l, l + d, r - d, r], [t, t + d, btm - d, btm]
    for i in range(3):
        for j in range(3):
            piece = b.crop((sx[j], sy[i], sx[j + 1], sy[i + 1]))
            size = (max(1, round(dx[j + 1] - dx[j])), max(1, round(dy[i + 1] - dy[i])))
            img.alpha_composite(piece.resize(size, Image.LANCZOS), (round(dx[j]), round(dy[i])))


def paste(img, b, box):
    from PIL import Image
    l, t, r, btm = box
    img.alpha_composite(b.resize((max(1, round(r - l)), max(1, round(btm - t))), Image.LANCZOS), (round(l), round(t)))


def draw_window(assets, lang, price, entries, spec, sprites, label_font):
    """CheckoutWindow.drawPopup on a 960x640 design screen."""
    from PIL import Image, ImageDraw
    title, get, _, n = spec
    W, H, s = 960, 640, 1.0
    img = sprites['backdrop'].resize((W, H)).convert('RGBA')
    img.alpha_composite(Image.new('RGBA', (W, H), (0, 0, 0, 150)))
    cx, cy = W / 2, H / 2
    o = (cx - n['OUTER_W'] / 2, cy - n['OUTER_H'] / 2, cx + n['OUTER_W'] / 2, cy + n['OUTER_H'] / 2)
    nine(img, sprites['outer'], int(n['OUTER_INSET']), o, s)
    body = (o[0] + n['PANEL_LEFT'], o[1] + n['BODY_TOP'], o[2] - n['PANEL_RIGHT'], o[3] - n['PANEL_BOTTOM'])
    nine(img, sprites['panel'], int(n['PANEL_INSET']), body, s)
    cream = (0xF6, 0xED, 0xC9, 255)
    edge = (0x3A, 0x24, 0x14, 255)
    d = ImageDraw.Draw(img)
    if price:
        t = (body[0], o[1] + n['TAB_TOP'], body[0] + n['TAB_W'], o[1] + n['TAB_TOP'] + n['TAB_H'])
        paste(img, sprites['tab'], t)
        d = ImageDraw.Draw(img)
        mid = t[1] + (n['BODY_TOP'] - n['TAB_TOP']) / 2
        d.text(((t[0] + t[2]) / 2, mid), price, font=sans(n['PRICE_SIZE']), fill=cream, anchor='mm')

    # items: each takes the width of its picture or caption; a row wider than the panel shrinks as a whole
    pics = [rw.frame(assets, plist, frame) for plist, frame, _ in entries]
    caps = [cap or None for _, _, cap in entries]
    y = body[1] + (body[3] - body[1]) * n['ITEMS_Y']
    if pics:
        measure = sans(n['CAPTION_SIZE'], bold=True)
        k = [min(n['ITEM_SCALE'], n['ITEM_BOX'] / max(p.size)) for p in pics]
        room = [max(p.width * k[i], measure.getlength(caps[i]) if caps[i] else 0) for i, p in enumerate(pics)]
        total = sum(room) + (len(pics) - 1) * n['PLUS_ROOM']
        f = min(1.0, ((body[2] - body[0]) - 2 * n['ROW_MARGIN']) / total)
        font = sans(n['CAPTION_SIZE'] * f, bold=True)
        x = cx - total * f / 2
        for i, p in enumerate(pics):
            mid, z = x + room[i] * f / 2, k[i] * f
            g = sprites['glow']
            gw, gh = g.width * n['GLOW_SCALE'] * z, g.height * n['GLOW_SCALE'] * z
            paste(img, g, (mid - gw / 2, y - gh / 2, mid + gw / 2, y + gh / 2))
            pw, ph = p.width * z, p.height * z
            paste(img, p, (mid - pw / 2, y - ph / 2, mid + pw / 2, y + ph / 2))
            if caps[i]:
                top = y + max(ph / 2, n['CAPTION_MIN_DROP'] * f) + n['CAPTION_GAP'] * f
                d = ImageDraw.Draw(img)
                d.text((mid, top), caps[i], font=font, fill=cream, anchor='ma', stroke_width=max(1, round(2 * f)),
                       stroke_fill=edge)
            x += room[i] * f
            if i + 1 < len(pics):
                px, pz = x + n['PLUS_ROOM'] * f / 2, sprites['plus'].width * n['ITEM_SCALE'] * f / 2
                paste(img, sprites['plus'], (px - pz, y - pz, px + pz, y + pz))
                x += n['PLUS_ROOM'] * f

    # title ribbon
    rib = sprites['ribbon']
    rw_ = max(rib.width, label_font.width(title[lang]) + 2 * n['RIBBON_PAD'])
    r = (cx - rw_ / 2, o[1] - n['RIBBON_RISE'], cx + rw_ / 2, o[1] - n['RIBBON_RISE'] + rib.height)
    paste(img, rib, r)
    top_ink, bottom_ink = label_font.ink(title[lang])
    label_font.draw(img, title[lang], cx - label_font.width(title[lang]) / 2,
                    r[1] + n['TITLE_Y'] - (top_ink + bottom_ink) / 2, s)

    # close cross
    c = sprites['close']
    ccx, ccy = o[2] - n['CLOSE_IN_X'], o[1] + n['CLOSE_IN_Y']
    paste(img, c, (ccx - c.width / 2, ccy - c.height / 2, ccx + c.width / 2, ccy + c.height / 2))

    # button
    b = sprites['button']
    bw, bh = b.width * n['BUTTON_SCALE'], b.height * n['BUTTON_SCALE']
    bcy = body[3] + n['BUTTON_DROP']
    paste(img, b, (cx - bw / 2, bcy - bh / 2, cx + bw / 2, bcy + bh / 2))
    ls = n['BUTTON_SCALE']
    top_ink, bottom_ink = label_font.ink(get[lang])
    label_font.draw(img, get[lang], cx - label_font.width(get[lang]) * ls / 2,
                    bcy - (top_ink + bottom_ink) * ls / 2, ls)
    m = 40
    return img.crop((round(o[0]) - m, round(o[1]) - m, round(o[2]) + m, round(o[3]) + m))


def preview(assets, libgame, out, only_lang=None):
    from PIL import Image
    spec = load_spec()
    skus, items = describe(assets, libgame)
    sprites = {
        'outer': rw.frame(assets, 'release/plist/popupBase.plist', 'UI/popup_bg.png'),
        'ribbon': rw.frame(assets, 'release/plist/popupBase.plist', 'UI/popup_bg_title.png'),
        'plus': rw.frame(assets, 'release/plist/popupBase.plist', 'UI/popup_UltraPack_add.png'),
        'close': rw.frame(assets, 'release/plist/public0.plist', 'UI/popup_bt_close.png'),
        'button': rw.frame(assets, 'release/plist/public0.plist', 'UI/ui_button_blue.png'),
        'glow': rw.frame(assets, 'release/plist/public0.plist', 'UI/ui_fx_shining.png'),
        'panel': rw.frame(assets, 'release/plist/popupRookie.plist', 'UI/popup_bg_rookie.png'),
        'tab': rw.frame(assets, 'release/plist/popupRookie.plist', 'UI/map_rookie_deals_tab_1.png'),
        'backdrop': rw.image(os.path.join(assets, 'release/map/homepage.png')),
    }
    langs = [LANGS.index(only_lang)] if only_lang else range(len(LANGS))
    tiles = []
    for lang in langs:
        label_font = rw.Text(assets, [spec[2][lang]])
        for sku in skus:
            price, entries = items[(sku, lang)]
            tiles.append(draw_window(assets, lang, price, entries, spec, sprites, label_font))
    cols = 6
    tw, th = tiles[0].size
    sheet = Image.new('RGBA', (tw * cols, th * ((len(tiles) + cols - 1) // cols)), (30, 30, 30, 255))
    for i, t in enumerate(tiles):
        sheet.alpha_composite(t, ((i % cols) * tw, (i // cols) * th))
    sheet.save(out)
    print(f'preview: {out} ({len(tiles)} windows)')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'check':
        check(sys.argv[2])
    elif len(sys.argv) in (5, 6) and sys.argv[1] == 'preview':
        preview(*sys.argv[2:])
    else:
        sys.exit(__doc__)
