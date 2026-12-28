"""Integration checks for a locally generated Picard installation."""
from pathlib import Path
import re
import struct
import tempfile
import unittest
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image
import effects
import interface
import space
from picard import FLEET, REGISTRIES, LIGHTS
from mad3d import emission_map, highlights, light_spill, save_dds

WORK = Path(__file__).resolve().parents[2] / 'work'
GAME = WORK / 'picard/game'


class Interface(unittest.TestCase):
    def test_scope_and_coverage(self):
        for name in ('F_Nebula_A', 'UI_mainmenu', 'UI_door_top', 'f_pzh_7_glow', 'MBG_Orion0'):
            self.assertIsNone(interface.category(name))
        for index, name in enumerate(('FontFinal4_12a', 'HI_F_PZh', 'radar', 'UI_slider'), 1):
            self.assertEqual(interface.category(name), index)
            original = Image.new('RGBA', (32, 16), (255, 255, 255, 0))
            original.paste((255, 255, 255, 255), (8, 4, 24, 12))
            hd = interface.upscale(original, index)
            self.assertEqual(hd.size, (64, 32))
            self.assertEqual(hd.getpixel((0, 0))[3], 0)
            self.assertEqual(hd.getpixel((32, 16)), (255, 255, 255, 255))


class Environments(unittest.TestCase):
    def test_texture_selection(self):
        for name in ('F_Nebula_A', 'classh_desert_bump0', 'classm_earth_spec0',
                     'MBG_black0', 'MBG_Box0', 'nebula_lightning', 'HI_F_PZh'):
            self.assertIsNone(space.category(name), name)
        for name in ('classh_desert_brown0', 'earth0', 'MBG_Orion0', 'Mstars', 'nebula_density'):
            self.assertIsNotNone(space.category(name), name)

    def test_sky_seeds_and_cube_edges(self):
        image = Image.new('RGBA', (128, 128), (38, 22, 12, 255))
        a = np.asarray(space.enhance(image, 'sky', 17))
        b = np.asarray(space.enhance(image, 'sky', 18))
        self.assertFalse(np.array_equal(a, b))
        np.testing.assert_array_equal(a, np.asarray(space.enhance(image, 'sky', 17)))
        np.testing.assert_array_equal(a[[0, -1]], b[[0, -1]])
        np.testing.assert_array_equal(a[:, [0, -1]], b[:, [0, -1]])
        np.testing.assert_array_equal(a[:, :, 3], 255)

    def test_zero_alpha_keeps_colour(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'classj0.dds'
            Image.new('RGBA', (64, 64), (155, 94, 40, 0)).save(path, pixel_format='DXT5')
            original = path.read_bytes()[128:]
            space.convert(path, 'planet')
            with Image.open(path) as hd:
                self.assertEqual(hd.size, (128, 128))
                self.assertEqual(hd.getextrema()[3], (0, 0))
                self.assertGreater(hd.getextrema()[0][0], 80)
            self.assertEqual(path.read_bytes()[128+128**2:][:len(original)], original)


class Lighting(unittest.TestCase):
    def test_double_sided_flags_preserve_pixels(self):
        with tempfile.TemporaryDirectory() as tmp:
            a, b = Path(tmp)/'a.dds', Path(tmp)/'b.dds'
            for alpha in (0, 63, 201, 255):
                image = Image.new('RGBA', (32, 32), (140, 180, 215, alpha))
                save_dds(image, a)
                for glow, tag in ((False, b'STLD'), (True, b'STLB')):
                    save_dds(image, b, glow, True)
                    self.assertEqual(b.read_bytes()[129:192:16], tag)
                    with Image.open(a) as old, Image.open(b) as new:
                        self.assertEqual(old.tobytes(), new.tobytes())


    def test_hot_emission_retains_colour_and_alpha(self):
        image = Image.new('RGB', (2, 1), (64, 128, 255))
        mat = {'extensions': {'KHR_materials_emissive_strength': {'emissiveStrength': 10}}}
        light = emission_map(image, mat, image.size, np.array([[[1], [0]]]))
        self.assertGreater(light[0, 0, 2], .9)
        self.assertLessEqual(light.max(), 1)
        np.testing.assert_allclose(light[0, 0] / light[0, 0, 2], [64/255, 128/255, 1], rtol=1e-5)
        np.testing.assert_array_equal(light[0, 1], [0, 0, 0])

    def test_spill_is_local_and_preserves_dark_surfaces(self):
        light = np.zeros((32, 32, 3), dtype=np.float32)
        light[:, 16, 2] = 1
        halo = light_spill(light)
        self.assertGreater(halo[10, 15, 2], 0)
        self.assertEqual(halo[10, 0, 2], 0)
        self.assertEqual(halo[:, :, :2].max(), 0)
        self.assertEqual(light_spill(light * .1).max(), 0)

    def test_material_roughness(self):
        class Model:
            def image(self, texture):
                return Image.new('RGBA', (4, 4), (255, 64, 255, 255))
        mat = {'pbrMetallicRoughness': {'roughnessFactor': 1}}
        matte = highlights(None, mat, False)
        mat['pbrMetallicRoughness']['metallicRoughnessTexture'] = {'index': 0}
        shiny = highlights(Model(), mat, False)
        self.assertGreater(shiny[0], matte[0])
        self.assertGreater(shiny[1], matte[1])
        self.assertEqual(highlights(None, mat, True)[0], 0)


@unittest.skipUnless(GAME.is_dir(), 'Generate the local Picard game first')
class Picard(unittest.TestCase):
    def test_eras(self):
        menu = ET.parse(GAME / 'ui/skirmishPicard1.xml')
        selector = menu.find(".//StandardScrollList[@name='EraSelection']/Children")
        self.assertEqual([x.get('name') for x in selector], ['ALL', 'ENT', 'TOS', 'TNG'])
        self.assertEqual(selector[-1].find('Properties').get('label'), 'Picard 2401')

    def test_skirmish_only(self):
        self.assertFalse((GAME / 'db.pak').exists())
        for file in ('stl_menu.xml', 'mainmenu.xml'):
            menu = ET.parse(GAME / 'ui' / file)
            buttons = menu.find(".//StandardContainer[@name='MainMenuOptions']/Children")
            for name in ('Campaign', 'MultiPlayer', 'Skirmish'):
                button = buttons.find(f"StandardButton[@name='{name}']")
                click = button.find('Events/Click')
                self.assertEqual(click[0].tag, 'STL_SKIRMISH_ON' if name == 'Skirmish' else 'STL_SKIRMISH_OFF')
                self.assertGreater(len(click), 1)

    def test_fleet_cursor(self):
        for game in (GAME, WORK / 'local/game'):
            for menu in ('stl_menu.xml', 'stl_mp.xml'):
                mode = ET.parse(game / 'ui' / menu).find(".//FleetConstructionMode[@name='FleetConstruction']")
                fleet = ET.parse(game / 'ui' / mode.get('file'))
                self.assertEqual(fleet.find('Events/Initialize')[0].tag, 'STL_FLEET_CURSOR_ON')
                props = fleet.find('.//ScrollListTemplate/StandardScrollList/Properties')
                self.assertEqual(props.get('repeatTime'), '0.16')
                self.assertEqual(fleet.find('Events/Activate')[0].tag, 'STL_FLEET_CURSOR_ON')
                self.assertEqual(fleet.find('Events/Deactivate')[0].tag, 'STL_FLEET_CURSOR_OFF')

    def test_specialist_cruisers(self):
        for key, registry in REGISTRIES.items():
            path = GAME / f'odf/ships/{key}.odf'
            if not path.exists():
                continue
            odf = path.read_text(encoding='latin1')
            self.assertIn(registry, odf)
            self.assertIn('F_tngclass_cruiser.odf', odf)
            if key == 'F_PCer':
                self.assertNotIn('stlpul', odf)
                self.assertIn('numberOfPhaserBeams = 1', odf)
                self.assertIn('weapon12 = "long_range_sensor"', odf)
            else:
                self.assertIn('sensorsLevel = 2150', odf)

    def test_hull_before_decals(self):
        for key in ('F_PDu', 'F_POdy', 'F_PEx2', 'F_PCon'):
            model = (GAME / f'M3D/{key}.M3D').read_bytes()
            # Nodes are serialized in reverse order within each distance tier.
            for level in (2, 1, 0):
                group, model = model.split(b'\x04\x00lod' + str(level).encode(), 1)
                hull = group.rfind(b'\x07\x00default\x00\x00')
                decals = group.find(b'\x05\x00alpha\x00\x00')
                self.assertGreaterEqual(hull, 0, key)
                self.assertGreater(decals, hull, key)

    def test_weapon_light_overrides(self):
        for source, (kind, key, colour, start, radius) in LIGHTS.items():
            folder = GAME / 'odf/weapons' / kind
            def load(name):
                return (folder / (name+'.odf')).read_text(encoding='latin1')
            base = load(source)
            target = re.search(r'(?im)^ordName[ \t]*=[ \t]*"([^"]+)"', base)[1]
            self.assertEqual(load(key), base.replace('"'+target+'"', '"'+key+'o"'))
            shot = load(key+'o')
            overrides = effects.references(effects.IMPACTS[kind])
            self.assertTrue(shot.endswith(overrides))
            shot = shot.removesuffix(overrides)
            def gameplay(text):
                return [line for line in text.splitlines() if line and not line.lower().startswith('light')]
            self.assertEqual(gameplay(shot), gameplay(load(target)))
            self.assertIn('lightColor = '+colour, shot)
            self.assertIn(f'lightFalloffStart = {start}.0', shot)
            self.assertIn(f'lightFalloffRange = {radius}.0', shot)

    def test_particle_systems(self):
        folder = GAME / 'odf/Explosions'
        dependencies = {}
        for name, (template, changes) in effects.SYSTEMS.items():
            text = (folder / (name+'.odf')).read_text(encoding='latin1')
            self.assertFalse((WORK/'local/game/odf/Explosions'/(name+'.odf')).exists())
            for field, value in changes.items():
                self.assertIn(f'{field} = {value}', text.splitlines())
            def limit(data):
                return int(re.search(r'(?im)^maxParticles\s*=\s*(\d+)', data)[1])
            base = (folder / (template+'.odf')).read_text(encoding='latin1')
            self.assertLessEqual(limit(text), limit(base))
            children = re.findall(r'(?im)^dependentParticleSystems\s*=([^\r\n]+)', text)
            dependencies[name] = re.findall(r'"([^"]+)"', ' '.join(children))
            for child in dependencies[name]:
                self.assertTrue((folder / (child+'.odf')).is_file(), child)

        def visit(name, path):
            self.assertNotIn(name, path)
            for child in dependencies.get(name, []):
                visit(child, path + [name])
        for mapping in (effects.SHIP_EFFECTS, *effects.IMPACTS.values()):
            for name in mapping.values():
                self.assertIn(name, dependencies)
                visit(name, [])

    def test_ui_pack(self):
        folder = GAME / 'Textures/DDS'
        expected = set()
        for path in folder.glob('*.dds'):
            kind = interface.category(path.stem)
            if not kind:
                continue
            data = path.read_bytes()
            width, height = struct.unpack_from('<II', data, 12)[::-1]
            codec = data[84:88]
            if max(width, height) <= 1024 and codec in (b'DXT1', b'DXT3', b'DXT5'):
                n = width*height//(2 if codec == b'DXT1' else 1)
                expected.add((width, height, codec, kind, data[128:128+n]))
        seen = set()
        with (GAME / 'ui/stl_hd.bin').open('rb') as pack:
            self.assertEqual(pack.read(8), interface.MAGIC)
            while header := pack.read(16):
                w, h, codec, kind = struct.unpack('<II4sI', header)
                n = w*h//(2 if codec == b'DXT1' else 1)
                seen.add((w, h, codec, kind, pack.read(n)))
                self.assertEqual(len(pack.read(n*4)), n*4)
        self.assertEqual(len(expected), len(seen))
        self.assertTrue(expected == seen, 'HD interface index and installed DDS differ')

    def test_space_mips(self):
        source = WORK / 'local/game/Textures/DDS'
        target = GAME / 'Textures/DDS'
        if (target/'Mstars.dds').stat().st_size == (source/'Mstars.dds').stat().st_size:
            self.skipTest('Pack built with original environment textures')
        counts = set()
        for path in source.glob('*.dds'):
            kind = space.category(path.stem)
            if not kind:
                continue
            counts.add(kind)
            old, hd = path.read_bytes(), (target/path.name).read_bytes()
            side = struct.unpack_from('<I', old, 16)[0]*2
            block = 8 if old[84:88] == b'DXT1' else 16
            size = (side//4)**2 * block
            self.assertEqual(hd[84:88], old[84:88], path.name)
            self.assertEqual(struct.unpack_from('<III', hd, 12), (side, side, size), path.name)
            self.assertEqual(hd[128+size:128+size+len(old)-128], old[128:], path.name)
            self.assertEqual(struct.unpack_from('<I', hd, 28)[0], side.bit_length(), path.name)
            expected = sum(max(1, (side >> i)//4)**2 * block for i in range(side.bit_length()))
            self.assertEqual(len(hd), 128+expected, path.name)
        self.assertEqual(counts, {'stars', 'sky', 'nebula', 'planet', 'cloud'})

    def test_avoidance_scales_with_length(self):
        previous = (4., 1., 1.1, 1.3)
        for spec in sorted(FLEET, key=lambda spec: spec[6]):
            key = spec[0]
            path = GAME / f'odf/ships/{key}.odf'
            if key in REGISTRIES and not path.exists():
                continue
            with self.subTest(ship=key):
                rows = re.findall(r'(?m)^avoidance(\w+)\s*=\s*([0-9.]+)', path.read_text('latin1'))
                values = {k: float(v) for k, v in rows}
                self.assertEqual(len(rows), 7)
                self.assertEqual(values['Use'], 1)
                self.assertGreater(values['TimeToInterpolateBackToDesiredChase'], .25)
                self.assertGreater(values['HysteresisScaleForAwareness'], 1.015)
                horizon = values['MaxLookaheadTime']
                urgency = values['MinTimeForMaxSteeringUrgency']
                craft = values['BoundingEllipsoidScaleForCraft']
                obstacle = values['BoundingEllipsoidScaleForNonCraft']
                self.assertTrue(1 < urgency < horizon < 6)
                self.assertTrue(1.1 < craft < obstacle)
                current = (horizon, urgency, craft, obstacle)
                for old, new in zip(previous, current):
                    self.assertGreaterEqual(new, old)
                previous = current
        self.assertGreater(previous[0], 4.)

    def test_distance_models(self):
        manifest = (GAME / 'fleet-files.txt').read_text().splitlines()
        for name in manifest:
            self.assertTrue((GAME / name).is_file())
            if not name.endswith('.M3D'):
                continue
            data = (GAME / name).read_bytes()
            for level in range(3):
                self.assertEqual(data.count(b'\x04\x00lod' + str(level).encode()), 1)
            self.assertEqual(data.count(b'\x0a\x00hardpoints'), 1)
        self.assertIn('M3D/F_PZh.M3D', manifest)
        self.assertIn('Textures/DDS/f_pzh_7.dds', manifest)

    def test_native_detail(self):
        for key, *_ in FLEET:
            if key in REGISTRIES and not (GAME / f'odf/ships/{key}.odf').exists():
                continue
            with Image.open(GAME / f'Textures/DDS/HI_{key}.dds') as icon:
                self.assertEqual(icon.size, (256, 256))
        for index in (3, 4, 7, 8, 10):
            with Image.open(GAME / f'Textures/DDS/f_pzh_{index}.dds') as image:
                self.assertEqual(image.size, (2048, 2048))

    def test_hud(self):
        for game in (GAME, WORK / 'local/game'):
            controls = ET.parse(game / 'ui/stl_ctrl.xml')
            hud = controls.find(".//GamePlayMode[@name='GameMode']/Properties/Layouts/Hud").text
            self.assertEqual(hud, 'stl_hud.xml')
            for name, margin in ((hud, '2'), ('hud.xml', '6')):
                region = ET.parse(game / 'ui/hud' / name).find(
                    ".//StandardContainer[@name='HudOverlay']/Properties/Region")
                self.assertEqual([region.get(k) for k in 'xyuv'], [margin]*4)

    def test_hull_textures(self):
        for key, index in [('f_pex2', 2), ('f_pcon', 2), ('f_pdu', 0), ('f_pody', 1), ('f_pzh', 7)]:
            path = GAME / f'Textures/DDS/{key}_{index}.dds'
            header = path.read_bytes()[:128]
            self.assertEqual(header[:4], b'DDS ')
            self.assertGreaterEqual(int.from_bytes(header[16:20], 'little'), 2048)
            self.assertGreater(int.from_bytes(header[28:32], 'little'), 1)

    def test_ships(self):
        fleet = (GAME / 'odf/default fleets/federation_fleet.odf').read_text(encoding='latin1')
        for key, *_ in FLEET:
            if key in REGISTRIES and not (GAME / f'odf/ships/{key}.odf').exists():
                continue
            with self.subTest(key=key):
                self.assertNotIn(key, fleet)
                odf = (GAME / f'odf/ships/{key}.odf').read_text(encoding='latin1')
                self.assertTrue(odf.endswith(effects.references(effects.SHIP_EFFECTS)))
                self.assertIn('startYear = 2401', odf)
                self.assertIn('endYear = 2420', odf)
                for file in (f'M3D/{key}.M3D', f'odf/ships/{key}.odf', f'Textures/DDS/HI_{key}.dds'):
                    self.assertTrue((GAME / file).is_file(), file)
                    self.assertFalse((WORK / 'local/game' / file).exists(), file)
                # Visible colour must survive even if the bloom pass is off.
                red = blue = False
                for path in (GAME / 'Textures/DDS').glob(key.lower() + '_*.dds'):
                    if path.stem.endswith('_glow'):
                        continue
                    with Image.open(path) as image:
                        pixels = np.array(image.convert('RGBA').resize((256, 256)), dtype=int)
                    r, _, b, a = pixels.transpose(2, 0, 1)
                    red |= ((r > b + 50) & (a > 100)).any()
                    blue |= ((b > r + 50) & (a > 100)).any()
                self.assertTrue(red and blue)


if __name__ == '__main__':
    unittest.main()
