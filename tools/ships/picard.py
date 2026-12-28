"""Install the local GLB models into a local copy of Legacy."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import effects
import interface
import space
from glb import Model
from mad3d import convert

# Gameplay tuning for the separate 2401 roster. Length is in game metres.
# key, file suffix, class, name, physics, role, length, CP, hull, weapons, sensors, engines, shields
# 2401 is the skirmish filter tag, not a commissioning year.
REGISTRIES = {'F_PVoy': 'NCC-74656-A', 'F_PCer': 'NCC-75567'}
FLEET = [
    ('F_PCer', 'uss_cerritos_-_season_2', 'California', 'USS Cerritos', 'miranda_refit', 'support', 535, 8500, 1300, 950, 1540, 980, 1250),
    ('F_PVoy', 'lamarr_class__voyager_a', 'Lamarr', 'USS Voyager-A', 'intrepid', 'science', 720, 15000, 1680, 1400, 2150, 1350, 1750),
    ('F_PEx2', 'excelsior_ii', 'Excelsior II', 'USS Excelsior', 'excelsior_refit', 'cruiser', 588, 10000, 1580, 1380, 1440, 930, 1570),
    ('F_PDu', 'duderstadt_class', 'Duderstadt', 'USS Intrepid', 'akira', 'cruiser', 578, 12500, 1670, 1540, 1820, 1160, 1620),
    ('F_PCon', 'constitution_class_iii', 'Constitution III', 'USS Titan-A', 'intrepid', 'cruiser', 560, 14500, 1710, 1650, 1750, 1250, 1780),
    ('F_PZh', 'uss_zheng_he', 'Inquiry', 'USS Zheng He', 'sovereign', 'battleship', 631, 17500, 1930, 1900, 1500, 1010, 1950),
    ('F_POdy', 'odessey_class__enterprise_f', 'Odyssey', 'USS Enterprise-F', 'galaxy', 'battleship', 1061, 22000, 2350, 2050, 1640, 820, 2250),
]


# Separate ordnance only for the local skirmish ships. The native renderer
# moves these point lights with the projectile and shades nearby surfaces.
LIGHTS = {
    'fed_tng_phaser_1beam': ('Phasers', 'stlph1', '0.85 0.41 0.11', 3, 32),
    'fed_tng_phaser_2beam': ('Phasers', 'stlph2', '0.93 0.46 0.12', 4, 38),
    'fed_tng_phaser_4beam': ('Phasers', 'stlph4', '1.00 0.50 0.14', 5, 44),
    'fed_tng_pulse': ('Pulse', 'stlpul', '1.00 0.55 0.17', 4, 34),
    'fed_tng_photon_cruiser': ('Photons', 'stlpho', '1.00 0.24 0.10', 6, 48),
    'fed_tng_photon_quantum': ('Photons', 'stlqua', '0.23 0.58 1.00', 7, 58),
}


def weapon_lights(game):
    for weapon, (kind, key, colour, start, radius) in LIGHTS.items():
        folder = game/'odf/weapons'/kind
        original = (folder/(weapon+'.odf')).read_text(encoding='latin1')
        match = re.search(r'(?im)^ordName[ \t]*=[ \t]*"([^"]+)"', original)
        if not match:
            raise ValueError(f'Missing ordnance for {weapon}')
        shot = (folder/(match[1]+'.odf')).read_text(encoding='latin1')
        shot = re.sub(r'(?im)^light(Color|FalloffStart|FalloffRange)[ \t]*=.*$', '', shot)
        shot += f'\nlightColor = {colour}\nlightFalloffStart = {start}.0\nlightFalloffRange = {radius}.0\n'
        shot += effects.references(effects.IMPACTS[kind])
        gun = original[:match.start(1)] + key+'o' + original[match.end(1):]
        for name, data in ((key, gun), (key+'o', shot)):
            (folder/(name+'.odf')).write_bytes(data.replace('\n','\r\n').encode('latin1'))


def ship(game, source, spec):
    key, suffix, _, _, _, _, length, *_ = spec
    path, = source.glob('*'+suffix+'.glb')
    model = Model(path)
    convert(game, model, key, length/10)
    ship_config(game, spec)


def avoidance(length):
    # Long hulls need more warning, especially while crossing an asteroid
    # field. Keep the engine's 2000-unit broad-phase search cap unchanged.
    size = min(1., max(0., (length-500)/560))
    return dict(avoidanceUse=1,
                avoidanceMaxLookaheadTime=round(4.5 + .9*size, 2),
                avoidanceMinTimeForMaxSteeringUrgency=round(1.15 + .35*size, 2),
                avoidanceTimeToInterpolateBackToDesiredChase=.42,
                avoidanceBoundingEllipsoidScaleForCraft=round(1.16 + .06*size, 2),
                avoidanceBoundingEllipsoidScaleForNonCraft=round(1.36 + .08*size, 2),
                avoidanceHysteresisScaleForAwareness=1.045)


def ship_config(game, spec):
    key, _, title, name, physics, role, length, cost, *levels = spec
    folder = game/'odf/ships'
    text = (folder/'F_Excelsior.odf').read_text(encoding='latin1')
    # Legacy's selector falls back to battleship for science and support.
    category = 'cruiser' if role in ('science', 'support') else role
    text = text.replace('F_class_battleship', 'F_tngclass_'+category).replace('Repair_toslate', 'Repair_tnglate')
    text = text.replace('fed_tos_phaser_3beam', 'fed_tng_phaser_'+{'battleship': '4', 'support': '1'}.get(role, '2')+'beam')
    text = text.replace('fed_tos_pulsephaser', 'fed_tng_pulse').replace('fed_tos_photon_battleship',
                        'fed_tng_photon_quantum' if role == 'battleship' else 'fed_tng_photon_cruiser')
    text = re.sub(r'(?im)^(logoFileNames|engineBreakNodes)\s*=.*', '', text)
    text = re.sub(r'(?im)^possibleCraftNames\s*=\s*[^\n]*', f'possibleCraftNames = "{name}"', text)
    if key == 'F_PCer':
        # Drop the donor's four pulse emitters and keep contiguous weapon slots.
        def slot(match):
            index = int(match[2])
            if 7 <= index <= 10:
                return ''
            return match[1] + str(index - 4 if index > 10 else index) + match[3]
        text = re.sub(r'(?im)^(weapon(?:Hardpoints)?)([0-9]+)([ \t]*=.*)', slot, text)
    for weapon, (_, local, *_) in LIGHTS.items():
        text = text.replace('"'+weapon+'"', '"'+local+'"')
    detail = f'{name} {REGISTRIES[key]}' if key in REGISTRIES else name
    params = dict(unitName=f'"{title}"', tooltip=f'"{title}"', verboseTooltip=f'"{detail}"',
                  commandPointCost=cost, startYear=2401, endYear=2420, realLength=length,
                  PhysicsFile=f'"f_{physics}_physics.odf"')
    if role == 'support':
        params.update(numberOfPhaserBeams=1, numberOfForePhotons=1, numberOfAftPhotons=1)
    elif role == 'science':
        params.update(numberOfForePhotons=2, numberOfAftPhotons=1)
    for stat, value in zip(('hull','weapons','sensors','engines','shields'), levels):
        params[stat+'Level'] = value
    for field, value in params.items():
        text, count = re.subn(rf'(?im)^{field}[ \t]*=.*', f'{field} = {value}', text)
        if count != 1:
            raise ValueError(f'Unexpected field {field} in local ODF')
    for field, value in avoidance(length).items():
        text += f'\n{field} = {value}'
    text += effects.references(effects.SHIP_EFFECTS)
    (folder/(key+'.odf')).write_bytes(text.replace('\n','\r\n').encode('latin1'))


def xml(path, edit):
    root = ET.parse(path)
    edit(root)
    root.write(path, encoding='windows-1252', xml_declaration=True)


def main_menu(root):
    buttons = root.find(".//StandardContainer[@name='MainMenuOptions']/Children")
    for name in ('Campaign', 'MultiPlayer', 'Skirmish'):
        click = buttons.find(f"StandardButton[@name='{name}']/Events/Click")
        click.insert(0, ET.Element('STL_SKIRMISH_ON' if name == 'Skirmish' else 'STL_SKIRMISH_OFF'))


def era(root):
    selector = root.find(".//StandardScrollList[@name='EraSelection']")
    selector.find('Properties').set('wrap', 'false')
    items = selector.find('Children')
    # The late-game slot includes the original TNG ships and 2401 additions.
    items.find("StandardPureText[@name='TNG']/Properties").set('label', 'Picard 2401')
    root.find(".//StandardScrollList[@name='RespawnSelection']/Children/StandardPureText[@name='None']/Properties").set('label', '0')


def setup(game, source):
    xml(game/'ui/stl_menu.xml', main_menu)
    xml(game/'ui/mainmenu.xml', main_menu)
    shutil.copyfile(game/'ui/xBoxMultiplayer.xml', game/'ui/skirmishPicard1.xml')
    xml(game/'ui/skirmishPicard1.xml', era)
    effects.generate(game)
    weapon_lights(game)
    for spec in FLEET:
        # The two additions are optional for existing five-ship installations.
        if spec[0] in REGISTRIES and not any(source.glob('*'+spec[1]+'.glb')):
            print(f'Skipping absent {spec[3]}')
            continue
        ship(game, source, spec)
    # List models first, then textures. Only files generated by this converter.
    assets = [game/'M3D'/(spec[0]+'.M3D') for spec in FLEET]
    for key, *_ in FLEET:
        assets.extend(sorted((game/'Textures/DDS').glob(key.lower()+'_*.dds')))
    (game/'fleet-files.txt').write_text(''.join(p.relative_to(game).as_posix()+'\n'
                                                for p in assets if p.is_file()), encoding='ascii')
    (game/'skirmish-pack.txt').write_text('2401\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--stock-space', action='store_true', help='Keep original environment textures')
    args = parser.parse_args()
    work = Path(__file__).resolve().parents[2]/'work'
    original = work/'local/game'
    target = work/'picard/game'
    if not (original/'ui/stl_menu.xml').exists():
        raise SystemExit('Install the local game first.')
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        stage = Path(tmp)/'game'
        if sys.platform == 'darwin':
            subprocess.run(['cp', '-cR', original, stage], check=True)
        else:
            shutil.copytree(original, stage)
        # Loose ODFs are read only when the installed cache is absent.
        (stage/'db.pak').unlink(missing_ok=True)
        if not args.stock_space:
            space.generate(stage)
        setup(stage, args.source)
        interface.generate(stage)
        if target.exists():
            if not (target/'M3D/F_POdy.M3D').is_file():
                raise SystemExit(f'Unrecognized game directory: {target}')
            # The game stores the admiral profile beside the executable.
            if (target/'Admiral.PRF').is_file():
                shutil.copy2(target/'Admiral.PRF', stage/'Admiral.PRF')
            backup = Path(tempfile.mkdtemp(prefix='previous-', dir=target.parent))/'game'
            target.rename(backup)
            try:
                stage.rename(target)
            except OSError:
                backup.rename(target)
                raise
            print(f'Previous build kept in {backup}')
        else:
            stage.rename(target)


if __name__ == '__main__':
    main()
