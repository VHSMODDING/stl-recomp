"""Generate one extra level of environment detail for the private game pack."""
from concurrent.futures import ThreadPoolExecutor
from io import BytesIO
from pathlib import Path
import re
import struct
import zlib

import numpy as np
from PIL import Image, ImageFilter

# Only colour and cloud layers. In particular F_Nebula is a starship.
PLANETS = re.compile(r'(?:class[d-hj-m]b?(?:_[a-z]+)*|classj[cd]|earth(?:_ice|_a)?|'
                     r'moon(?:_green|_a)?|mercury|neptune|pluto|uranus|venus_clouds|saturn|jupiter)[0-5]')
SPRITES = {'stars', 'mstars', 'starcluster', 'blobby'}
NEBULAE = {'orion_nebula', 'nebula_density', *(f'mnebula{i}' for i in range(1, 6))}


def category(stem):
    name = stem.lower()
    if name in SPRITES:
        return 'stars'
    if name in NEBULAE:
        return 'nebula'
    if re.fullmatch(r'mbg_\w+[0-5]', name) and name[:-1] not in ('mbg_black', 'mbg_box', 'mbg_grey'):
        return 'sky'
    if PLANETS.fullmatch(name) and not name[:-1].endswith(('_spec', '_bump')):
        return 'cloud' if name[:-1].endswith(('_a', '_clouds')) else 'planet'


def detail_field(n, rng, sky):
    # Multi-scale variation fades to zero at face edges, independent of
    # cube face orientation. Subtract the broadest octave for rocky relief.
    field = np.zeros((n, n), dtype=np.float32)
    for step, gain in (((32, .44), (12, .33), (5, .23)) if sky else
                       ((9, -.24), (4, .45), (2, .31))):
        samples = rng.standard_normal((n//step, n//step), dtype=np.float32)
        field += gain * np.asarray(Image.fromarray(samples).resize((n, n), Image.Resampling.BICUBIC))
    edge = np.arange(n, dtype=np.float32)
    edge = np.minimum(1, np.minimum(edge, edge[::-1]) / 24)
    return field * edge[:, None] * edge[None, :]


def starfield(rgb, rng):
    # Add faint distant suns with a narrow core and low-energy halo.
    # Reject more samples towards cube corners to account for solid angle.
    n = rgb.shape[0]
    y, x = np.mgrid[-4:5, -4:5]
    distance = x*x + y*y
    profile = np.exp(-distance/1.35) + .08*np.exp(-distance/7)
    for _ in range(n*n//2800):
        i, j = rng.integers(6, n-6, 2)
        weight = (1 + (2*i/n-1)**2 + (2*j/n-1)**2)**-1.5
        if rng.random() > weight or rgb[i, j].max() > 112:
            continue
        colour = (1, .87, .72) if rng.random() < .28 else (.76, .87, 1)
        power = (25 + 130*rng.random()**4) * (1 - rgb[i, j].max()/150)
        rgb[i-4:i+5, j-4:j+5] += (profile*power)[:, :, None] * colour


def enhance(image, kind, seed):
    n = image.width*2
    # DDS alpha often stores an independent mask. Premultiplied resizing
    # would erase the RGB terrain of planets with zero alpha.
    colour = image.convert('RGB').resize((n, n), Image.Resampling.LANCZOS)
    alpha = image.getchannel('A').resize((n, n), Image.Resampling.BILINEAR)
    colour = colour.filter(ImageFilter.UnsharpMask(radius=1.6, percent=60 if kind == 'stars' else 36, threshold=3))
    if kind != 'stars':
        rng = np.random.default_rng(seed)
        rgb = np.array(colour, dtype=np.float32)
        field = detail_field(n, rng, kind != 'planet')
        strength = {'planet': .115, 'cloud': .10, 'sky': .18, 'nebula': .15}[kind]
        rgb *= (1 + strength*field)[:, :, None]
        if kind == 'sky':
            starfield(rgb, rng)
        colour = Image.fromarray(np.clip(rgb+.5, 0, 255).astype('uint8'))
    colour.putalpha(alpha)
    return colour


def blocks(image, codec):
    stream = BytesIO()
    image.save(stream, format='DDS', pixel_format=codec)
    return stream.getvalue()[128:]


def convert(path, kind):
    data = path.read_bytes()
    codec = data[84:88].decode('ascii')
    with Image.open(BytesIO(data)) as original:
        n = original.width
        if codec not in ('DXT1', 'DXT3', 'DXT5') or n != original.height or not 64 <= n <= 1024:
            raise ValueError(f'Unsupported environment texture: {path.name}')
        upgraded = enhance(original.convert('RGBA'), kind, zlib.crc32(path.name.lower().encode()))
    top = blocks(upgraded, codec)
    # Insert above the original compressed mip chain without recompressing
    # any original level. Some skyboxes shipped with only a base level.
    header = bytearray(data[:128])
    levels = struct.unpack_from('<I', header, 28)[0]
    tail = bytearray(data[128:])
    if levels <= 1:
        levels = 1
        with Image.open(BytesIO(data)) as original:
            prior = original.convert('RGBA')
        while prior.width > 1:
            side = prior.width//2
            prior = Image.merge('RGBA', [band.resize((side, side), Image.Resampling.BOX)
                                        for band in prior.split()])
            tail.extend(blocks(prior, codec))
            levels += 1
    struct.pack_into('<III', header, 12, 2*n, 2*n, len(top))
    struct.pack_into('<I', header, 28, levels+1)
    struct.pack_into('<I', header, 8, (struct.unpack_from('<I', header, 8)[0] & ~8) | 0xa0000)
    struct.pack_into('<I', header, 108, 0x401008)
    path.write_bytes(header + top + tail)
    return path.name


def generate(game):
    # Called only in the unpublished staging copy, always from stock DDS.
    folder = Path(game)/'Textures/DDS'
    jobs = [(p, kind) for p in sorted(folder.glob('*.dds')) if (kind := category(p.stem))]
    if not jobs:
        raise ValueError(f'No environment textures in {folder}')
    with ThreadPoolExecutor(max_workers=3) as pool:
        for i, name in enumerate(pool.map(convert, *zip(*jobs)), 1):
            if i % 30 == 0:
                print(f'Environment {i}/{len(jobs)}', flush=True)
    print(f'Environment complete: {len(jobs)} textures', flush=True)
