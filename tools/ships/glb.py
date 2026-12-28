"""Read the static, embedded glTF 2.0 models used for local skirmishes."""
import io
import json
import struct
import numpy as np
from PIL import Image


def transform(node):
    if 'matrix' in node:
        return np.array(node['matrix']).reshape(4, 4).T
    x, y, z, w = node.get('rotation', [0, 0, 0, 1])
    rot = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    mat = np.eye(4)
    mat[:3, :3] = (np.eye(3) + 2 * (w * rot + rot @ rot)) * node.get('scale', [1, 1, 1])
    mat[:3, 3] = node.get('translation', [0, 0, 0])
    return mat


class Model:
    def __init__(self, path):
        data = path.read_bytes()
        magic, version, size, n, kind = struct.unpack_from('<4sIII4s', data)
        if (magic, version, size, kind) != (b'glTF', 2, len(data), b'JSON') or data[24+n:28+n] != b'BIN\0':
            raise ValueError(f'Expected an embedded GLB 2.0 model: {path}')
        self.doc = json.loads(data[20:20+n])
        self.data = memoryview(data)[28+n:]
        self.parts = []
        scene = self.doc['scenes'][self.doc.get('scene', 0)]
        for node in scene['nodes']:
            self.visit(node, np.eye(4))

    def view(self, i):
        v = self.doc['bufferViews'][i]
        start = v.get('byteOffset', 0)
        return self.data[start:start+v['byteLength']]

    def array(self, i):
        a = self.doc['accessors'][i]
        v = self.doc['bufferViews'][a['bufferView']]
        cols = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[a['type']]
        dtype = np.dtype({5126: '<f4', 5125: '<u4', 5123: '<u2'}[a['componentType']])
        return np.ndarray((a['count'], cols), dtype, self.view(a['bufferView']), a.get('byteOffset', 0),
                          strides=(v.get('byteStride', cols*dtype.itemsize), dtype.itemsize))

    def image(self, texture):
        src = self.doc['textures'][texture['index']]['source']
        return Image.open(io.BytesIO(self.view(self.doc['images'][src]['bufferView']))).convert('RGBA')

    def visit(self, i, parent):
        node = self.doc['nodes'][i]
        mat = parent @ transform(node)
        for child in node.get('children', []):
            self.visit(child, mat)
        if 'mesh' not in node:
            return
        for p in self.doc['meshes'][node['mesh']]['primitives']:
            if p.get('mode', 4) != 4:
                continue
            a = p['attributes']
            pos = self.array(a['POSITION']) @ mat[:3, :3].T + mat[:3, 3]
            normal = self.array(a['NORMAL']) @ np.linalg.inv(mat[:3, :3])
            normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-12)
            uv = self.array(a['TEXCOORD_0'])
            faces = self.array(p['indices']).reshape(-1, 3)
            self.parts.append((p['material'], pos, normal, uv, faces))
