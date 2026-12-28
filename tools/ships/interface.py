"""Generate a GPU-only detail level for Legacy's bitmap interface."""
import argparse
from pathlib import Path
import re
import struct
from collections import Counter
from io import BytesIO

import numpy as np
from PIL import Image, ImageFilter

MAGIC = b'STLUI01\n'
HUD = {'command_panel_buttons', 'crosshairaccessory', 'enemytargetreticle',
       'energy_circle', 'mainreticle', 'stratcross', 'strategicviewselectionreticle'}


def category(name):
    name = name.lower()
    if name.startswith('font'):
        return 1
    if name.startswith(('hi_', 'icon_')):
        return 2
    if name.startswith(('hud', 'radar', 'reticle')) or name in HUD:
        return 3
    if name.startswith('ui_') and not re.search(r'door|_back$|mainback|mainmenu|particles|_bg$|missionbg', name):
        return 4


def upscale(image, kind):
    size = tuple(i*2 for i in image.size)
    # Keep glyph colour separate from coverage. Resampling premultiplied
    # white glyphs otherwise creates dark borders on the additive passes.
    rgb = image.convert('RGB').resize(size, Image.Resampling.LANCZOS)
    alpha = image.getchannel('A').resize(size, Image.Resampling.BICUBIC)
    if kind in (1, 2):
        # Steepen the coverage ramp around each contour without expanding
        # the glyph rectangle or changing the baseline and advance metrics.
        x = np.arange(256)/255
        # A soft prefilter joins stair steps before restoring edge contrast.
        # Keep low coverage accents in the smallest bitmap fonts.
        if kind == 1:
            alpha = alpha.filter(ImageFilter.GaussianBlur(radius=.52))
            t = np.clip((x-.12)/.72, 0, 1)
            ramp = .12*x + .88*t*t*(3-2*t)
        else:
            ramp = x + .85*x*(1-x)*(2*x-1)
        alpha = alpha.point(np.rint(255*ramp).astype(int).tolist())
    else:
        alpha = alpha.filter(ImageFilter.UnsharpMask(radius=1.3, percent=38, threshold=4))
    if kind != 1:
        rgb = rgb.filter(ImageFilter.UnsharpMask(radius=1.5, percent=45, threshold=4))
    rgb.putalpha(alpha)
    return rgb


def generate(game):
    counts = Counter()
    target = game/'ui/stl_hd.bin'
    staged = target.with_suffix('.bin.new')
    with staged.open('wb') as out:
        out.write(MAGIC)
        for path in sorted((game/'Textures/DDS').glob('*.dds')):
            kind = category(path.stem)
            if not kind:
                continue
            data = path.read_bytes()
            codec = data[84:88]
            if codec not in (b'DXT1', b'DXT3', b'DXT5'):
                continue
            with Image.open(BytesIO(data)) as image:
                w, h = image.size
                if max(w, h) > 1024 or w % 4 or h % 4:
                    continue
                count = w*h//(2 if codec == b'DXT1' else 1)
                high = upscale(image.convert('RGBA'), kind)
                dds = BytesIO()
                high.save(dds, format='DDS', pixel_format=codec.decode('ascii'))
                pixels = dds.getvalue()[128:]
                if len(pixels) != count*4 or len(data) < 128+count:
                    raise ValueError(f'Bad interface texture length: {path.name}')
                # Match the original base level byte for byte. Filenames are
                # no longer available when the game hands a texture to D3D.
                out.write(struct.pack('<II4sI', w, h, codec, kind))
                out.write(data[128:128+count])
                out.write(pixels)
                counts[kind] += 1
    if len(counts) != 4 or sum(counts.values()) > 512 or staged.stat().st_size > 160*1024**2:
        raise ValueError('Incomplete or oversized HD interface pack')
    staged.replace(target)
    print('HD interface:', dict(counts), flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path)
    generate(parser.parse_args().game)
