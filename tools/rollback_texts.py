#!/usr/bin/env python3
"""Checks the texts of the promotion rollback (translator/src/rollback.cpp) against the game's own fonts.

  rollback_texts.py check ASSETS    every character of every rollback text has a glyph in its font

ASSETS is the decoded APK's assets folder. Each text in rollback.cpp is a `Text` with a font type
(DHBMFontType) and a string per language, in the order en, zh, ru, sk, de. The font file for a type and
language is the game's own choice, from the table ResourceManager::getFontFullPath reads.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refusal_window as rw  # noqa: E402  (font loading)

SOURCE = os.path.join(rw.ROOT, 'translator', 'src', 'rollback.cpp')

# ResourceManager::getFontFullPath: names[language * 6 + type]; types 0 cartoonist_45 (titles),
# 1 cartoonist_28 (buttons), 2 angrybirds_26, 3 angrybirds_30 (popup text), 4 story, 5 new. Language 1 (cn_)
# has no font files in the APK, so Chinese is checked with language 5 (zh_). German has its own cartoonist
# only.
FONTS = {
    'en': ['cartoonist_45', 'cartoonist_28', 'angrybirds_26', 'angrybirds_30', 'angrybirds_30', 'angrybirds_30'],
    'zh': ['zh_cartoonist_45', 'zh_cartoonist_28', 'zh_angrybirds_26', 'zh_angrybirds_30',
           'zh_angrybirds_30_story', 'zh_angrybirds_30_new'],
    'ru': ['ru_cartoonist_45', 'ru_cartoonist_28', 'ru_angrybirds_26', 'ru_angrybirds_30', 'ru_angrybirds_30',
           'ru_angrybirds_30'],
    'sk': ['sk_cartoonist_45', 'sk_cartoonist_28', 'sk_angrybirds_26', 'sk_angrybirds_30', 'sk_angrybirds_30',
           'sk_angrybirds_30'],
    'de': ['de_cartoonist_45', 'de_cartoonist_28', 'angrybirds_26', 'angrybirds_30', 'angrybirds_30',
           'angrybirds_30'],
}


def load_texts():
    src = open(SOURCE, encoding='utf-8').read()
    texts = {}
    for name, fonts, strings in re.findall(r'const Text (\w+)\s*=\s*\{\s*\{([^{}]*)\},\s*\{(.*?)\}\s*\};', src, re.S):
        types = [int(x) for x in fonts.split(',')]
        values = rw.literals(strings)
        if len(types) != len(rw.LANGS) or len(values) != len(rw.LANGS):
            sys.exit(f'{name}: expected {len(rw.LANGS)} fonts and texts, found {types} and {values}')
        texts[name] = list(zip(types, values))
    if not texts:
        sys.exit(f'no texts found in {SOURCE}')
    return texts


def check(assets):
    bad = []
    texts = load_texts()
    for name, per_lang in texts.items():
        for lang, (font_type, s) in zip(rw.LANGS, per_lang):
            font = FONTS[lang][font_type]
            missing = rw.Text(assets, [font]).missing(s)
            if missing:
                bad.append(f'{name} {lang}: no glyph for {"".join(missing)} in {font}')
    if bad:
        sys.exit('rollback texts the game fonts cannot draw:\n  ' + '\n  '.join(bad))
    print(f'rollback texts: all {len(texts)} have their glyphs')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'check':
        check(sys.argv[2])
    else:
        sys.exit(__doc__)
