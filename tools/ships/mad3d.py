"""Write Mad3D_SW 2.05 meshes for Legacy from a player's local GLB files."""
import re
from io import BytesIO
from struct import pack
import numpy as np
from PIL import Image, ImageDraw, ImageFilter


def string(value):
    raw = value.encode('ascii')
    return pack('<H', len(raw)) + raw


def node(name, index, parent, kind=0):
    return string(name) + pack('<IHI12f', index, kind, parent, 1,0,0, 0,1,0, 0,0,1, 0,0,0)


def floats(x):
    return np.asarray(x, dtype='<f4').tobytes()


def shorts(x):
    return np.asarray(x, dtype='<u2').tobytes()


def mesh(name, pos, normal, uv, faces, maps):
    glow, alpha = maps
    # One group per mesh. The collision tree has one leaf (10-bit count).
    count = len(faces)
    assert 0 < count < 1024
    vertices, remap = np.unique(faces.ravel(), return_inverse=True)
    v = pos[vertices]
    n = len(v)
    out = pack('<I5H', 16, 0, n, n, n, 1)
    out += floats(v) + floats(normal[vertices]) + floats(uv[vertices])
    out += pack('<H', count) + string(name)
    for tex in (name, '', '', '', name+'_glow' if glow else ''):
        out += string(tex) + bytes(4)
    out += string('alpha' if alpha else 'default') + bytes(2) + shorts(remap)
    out += pack('<HH', n, 0) + shorts(np.repeat(np.arange(n), 3))
    out += floats(v.min(axis=0)) + floats(v.max(axis=0))
    out += pack('<IIII', 1, 0, count, count) + shorts(np.arange(count))
    return out + b'\x01\x00\x01'


def material_tag(level, luminous, two_sided):
    """Use only the unused alpha endpoint of constant BC3 blocks."""
    if not (luminous or two_sided) or len(level) < 64:
        return
    flag = b'B' if luminous and two_sided else b'G' if luminous else b'D'
    for i in range(0, 64, 16):
        a = level[i:i+8]
        if a[0] != a[1] or a[2:] not in (bytes(6), b'\xff'*6, bytes.fromhex('b66ddbb66ddb'), bytes.fromhex('922449922449')):
            return
        if a[2:] == b'\xff'*6 and a[0] != 255:
            return
        if a[2:] == bytes.fromhex('b66ddbb66ddb') and a[0] != 0:
            return
    for i, tag in enumerate(b'STL'+flag):
        level[i*16+1:i*16+8] = bytes([tag])+bytes(6)


def save_dds(image, path, luminous=False, two_sided=False):
    # Include the smaller levels required when the hull is viewed at a distance.
    levels = []
    while True:
        stream = BytesIO()
        image.save(stream, format='DDS', pixel_format='DXT5')
        level = bytearray(stream.getvalue())
        material_tag(memoryview(level)[128:], luminous, two_sided)
        levels.append(level)
        w, h = image.size
        if min(w, h) <= 4:
            break
        image = image.resize((w // 2, h // 2), Image.Resampling.BOX)
    data = bytearray(levels[0])
    data[8:12] = pack('<I', int.from_bytes(data[8:12], 'little') | 0x20000)
    data[28:32] = pack('<I', len(levels))
    data[108:112] = pack('<I', 0x401008)
    for level in levels[1:]:
        data.extend(level[128:])
    path.write_bytes(data)


def emission_map(glow, mat, size, alpha):
    """Fit linear glTF emission into Legacy's 8-bit glow pass without clipping hues."""
    light = np.asarray(glow.convert('RGB').resize(size), dtype=np.float32) / 255
    ext = mat.get('extensions', {}).get('KHR_materials_emissive_strength', {})
    # Factors and intensity are linear. Work in approximate display space,
    # compressing all three channels by the same amount at the shoulder.
    factors = np.asarray(mat.get('emissiveFactor', [1, 1, 1]), dtype=np.float32)
    light *= (np.maximum(factors, 0) * max(0, ext.get('emissiveStrength', 1))) ** (1 / 2.2)
    peak = light.max(axis=2, keepdims=True)
    over = np.maximum(peak - .7, 0)
    light *= (np.minimum(peak, .7) + .3 * over / (.3 + over)) / np.maximum(peak, 1e-6)
    if alpha is not None:
        light *= alpha
    return light


def light_spill(light):
    """Small surface halo around bright strips. Bake once, without an extra draw."""
    bright = light * np.clip((light.max(2, keepdims=True) - .38) / .42, 0, 1)
    image = Image.fromarray((bright * 255).astype('uint8'))
    radius = max(1, min(image.size) / 512)
    halo = image.filter(ImageFilter.GaussianBlur(radius))
    return np.asarray(halo, dtype=np.float32) / 255


def highlights(model, mat, transparent):
    """Mad3D has one Blinn exponent per material. Roughness is the green channel."""
    if transparent:
        return 0., 10.
    pbr = mat.get('pbrMetallicRoughness', {})
    roughness = pbr.get('roughnessFactor', .55)
    if 'metallicRoughnessTexture' in pbr:
        image = model.image(pbr['metallicRoughnessTexture'])
        roughness *= np.asarray(image.getchannel('G').resize((64, 64))).mean() / 255
    roughness = min(1., max(.2, roughness))
    power = min(48., max(4., 2 / roughness**2 - 2))
    # Limit the white reflection on self-lit panels and translucent markings.
    spec = .16 + .38 * (1 - roughness)
    if 'emissiveTexture' in mat and 'baseColorTexture' not in pbr:
        spec *= .2
    return spec, power


def texture(model, mat, name, folder):
    pbr = mat.get('pbrMetallicRoughness', {})
    base = model.image(pbr['baseColorTexture']) if 'baseColorTexture' in pbr else Image.new('RGBA', (32,32), 'white')
    alpha = mat.get('alphaMode', 'OPAQUE') != 'OPAQUE'
    glow = model.image(mat['emissiveTexture']) if 'emissiveTexture' in mat else None
    if glow and 'baseColorTexture' not in pbr:
        base = Image.new('RGBA', glow.size, 'black')
    if glow is None and any(mat.get('emissiveFactor', ())):
        glow = Image.new('RGBA', base.size, 'white')
    # The selector loads all five large Inquiry maps at once.
    limit = 2048 if name.startswith(('f_pzh_', 'f_pcer_', 'f_pvoy_')) else 4096
    base.thumbnail((limit, limit), Image.Resampling.LANCZOS)
    rgba = np.asarray(base, dtype=np.float32) / 255
    rgba *= pbr.get('baseColorFactor', [1]*4)
    if not alpha:
        rgba[:,:,3] = 1
    elif mat.get('alphaMode') == 'MASK':
        rgba[:,:,3] = rgba[:,:,3] >= mat.get('alphaCutoff', .5)
    diffuse = rgba[:,:,:3]
    diffuse **= .72
    two_sided = mat.get('doubleSided', False)
    if glow:
        # Legacy separates bloom from the diffuse pass. Include emission in
        # both so the warp strips, collectors and windows survive without bloom.
        light = emission_map(glow, mat, base.size, rgba[:,:,3:4] if alpha else None)
        if not alpha:
            # Leave decals and glass alone. Preserve the core hue and spread
            # light onto the adjacent hull, fading toward the source peak.
            spill = light_spill(light)
            light += .26 * np.maximum(spill - light, 0)
        diffuse[:] = diffuse * (1 - light.max(2, keepdims=True)) + light
        emission = Image.fromarray((light*255).astype('uint8')).convert('RGBA')
        emission.thumbnail((2048,2048), Image.Resampling.LANCZOS)
        save_dds(emission, folder/(name+'_glow.dds'), luminous=True, two_sided=two_sided)
    save_dds(Image.fromarray((rgba*255).astype('uint8')), folder/(name+'.dds'), luminous=bool(glow) and not alpha, two_sided=two_sided)
    # Legacy resolves *_glow by name. An explicit fifth map on an alpha
    # surface makes it take the opaque material path in some passes.
    return glow is not None and not alpha, alpha


def simplify_panel(pos, normals, uv, faces, level=0, locked=None):
    # Keep small fittings intact and include shading and UVs in the error metric.
    if len(faces) < (1500, 100, 40)[level]:
        return faces
    import meshoptimizer
    from ctypes import c_float
    indices = np.ascontiguousarray(faces.reshape(-1), dtype=np.uint32)
    result = np.empty_like(indices)
    attributes = np.ascontiguousarray(np.column_stack((normals, uv)), dtype=np.float32)
    count = meshoptimizer.simplify_with_attributes(
        result, indices, np.ascontiguousarray(pos, dtype=np.float32), attributes,
        np.array([.05, .05, .05, .2, .2], dtype=np.float32), attribute_count=5,
        # Adjacent materials are simplified separately. Moving an open
        # edge on just one panel tears seams along the hull and nacelles.
        vertex_lock=locked,
        target_index_count=3*max((500, 35, 10)[level], int(len(faces)*(.18, .52, .18)[level])),
        target_error=c_float((.01, .025, .08)[level]))
    return result[:count].reshape(-1, 3) if count else faces


def convert(game, model, key, length):
    donor = (game/'M3D/F_Excelsior.M3D').read_bytes()
    materials = model.doc['materials']
    vertices = np.vstack([p[1] for p in model.parts])
    center = (vertices.min(0) + vertices.max(0)) / 2
    scale = length / np.ptp(vertices, 0)[2]
    orient = np.array([-1, 1, 1])
    points = (vertices - center) * scale * orient
    # Rasterize a top-down silhouette from the actual mesh for the HUD.
    icon = Image.new('RGBA', (256, 256))
    draw = ImageDraw.Draw(icon)
    for _, pos, _, _, faces in model.parts:
        xy = ((pos-center)[:, [0,2]] * (-224*scale/length) + 128).astype(int)
        for tri in xy[faces].reshape(-1, 6).tolist():
            draw.polygon(tri, fill=(202,231,251,255))
    save_dds(icon, game/'Textures/DDS'/('HI_'+key+'.dds'))
    # Infer the exterior from the largest connected material. Three of the
    # supplied models export both normals and triangles pointing inward.
    _, v, nrm, _, tri = max(model.parts, key=lambda p: len(p[4]))
    a, b, c = v[tri].transpose(1, 0, 2)
    area = np.linalg.norm(np.cross(b-a, c-a), axis=1)
    outward = ((a-center)*nrm[tri[:, 0]]*area[:, None]).sum() >= 0
    names = [f'{key.lower()}_{i}' for i in range(len(materials))]
    header = donor[:14] + pack('<H', len(names))
    glows = []
    for name, mat in zip(names, materials):
        glows.append(texture(model, mat, name, game/'Textures/DDS'))
        spec, power = highlights(model, mat, glows[-1][1])
        header += string(name) + pack('<10fII', 0,0,0, 1,1,1, spec,spec,spec, power, 1 if glows[-1][1] else 2, 0 if glows[-1][1] else 32)
    nodes = []
    panels = []
    # Nodes are serialized in reverse. Draw opaque hulls before the glass
    # and markings so transparent pixels do not occlude the hull behind.
    parts = sorted(model.parts, key=lambda p: not glows[p[0]][1])
    # Match shared positions across parts, ignoring UV splits inside a part.
    # Preserve these joints when simplifying independent material groups.
    xyz = np.vstack([part[1] for part in parts])
    _, groups = np.unique(np.round((xyz-center)*scale, 5), axis=0, return_inverse=True)
    groups = groups.reshape(-1)
    sizes = [len(part[1]) for part in parts]
    owners = np.repeat(np.arange(len(parts)), sizes)
    first = np.full(len(xyz), len(parts))
    last = np.full(len(xyz), -1)
    np.minimum.at(first, groups, owners)
    np.maximum.at(last, groups, owners)
    locks = np.split((first[groups] != last[groups]).astype(np.uint8), np.cumsum(sizes)[:-1])
    for (mi, pos, normals, uv, faces), locked in zip(parts, locks):
        if key == 'F_PCer':
            faces = simplify_panel(pos, normals, uv, faces, locked=locked)
        pos = (pos-center)*scale*orient
        normals = normals*orient*(1 if outward else -1)
        # Some double-sided exports contain a reflected root transform.
        a, b, c = pos[faces].transpose(1, 0, 2)
        winding = (np.cross(b-a, c-a) * normals[faces[:, 0]]).sum(1)
        if (winding > 0).sum() > (winding < 0).sum():
            faces = faces[:, [0, 2, 1]]
        panels.append((mi, pos, normals, uv, faces, locked))
    for level in range(3):
        parent = len(nodes)+4
        nodes.append(node(f'lod{level}', parent, 3))
        nodes.append(node(f'hull_{level}', parent+1, parent))
        triangles = 0
        for mi, pos, normals, uv, faces, locked in panels:
            if level:
                faces = simplify_panel(pos, normals, uv, faces, level, locked)
            triangles += len(faces)
            faces = faces[np.argsort(pos[faces, 2].mean(1))]
            for j in range(0, len(faces), 960):
                i = len(nodes)+4
                nodes.append(node(f'hull{i}', i, parent+1, 1)
                             + mesh(names[mi], pos, normals, uv, faces[j:j+960], glows[mi]))
        print(key, 'LOD', level, triangles, 'triangles')
    # Preserve the weapon orientations for the Excelsior loadout. Move each
    # attachment to the closest surface on the new hull.
    hp = len(nodes)+4
    nodes.append(node('hardpoints', hp, 2))
    for m in re.finditer(rb'\x04\x00hp(\d\d)', donor):
        start = m.start()
        old = np.frombuffer(donor, '<f4', 3, start+52)
        target = (old - [0,.5,-2.5]) * np.ptp(points,axis=0) / [20,8,52]
        point = points[np.argmin(np.sum((points-target)**2, axis=1))]
        nodes.append(string('hp'+m[1].decode()) + pack('<IHI', len(nodes)+4, 0, hp)
                     + donor[start+16:start+52] + floats(point))
    for i, name in enumerate(('scene root','root','geometry'), 1):
        nodes.insert(i-1, node(name, i, i-1))
    out = header + pack('<H',len(nodes)) + b''.join(reversed(nodes)) + pack('<HIH', 0, len(nodes)+1, 0)
    (game/'M3D'/(key+'.M3D')).write_bytes(out)
    print(key, len(nodes), 'nodes,', len(out), 'bytes', flush=True)
