"""Generate private language resources from the installed English DVD files."""
from copy import deepcopy
import json
import re
import xml.etree.ElementTree as ET
from pathlib import Path

CATALOG = Path(__file__).with_name('fr.json')
TABLES = ('Dynamic_Localized_Strings', 'Objectives_Localized_Strings', 'LabelMap')
MENUS = {(active, selected): f'ui/options_{active}{selected}.xml'
         for active in ('en', 'fr') for selected in ('en', 'fr')}
GRAPHICS = ("ui/graphics_en.xml", "ui/graphics_fr.xml")
OUTPUTS = GRAPHICS + tuple(f'{name}_FR.xml' for name in TABLES) + tuple(MENUS.values())
FORMAT = re.compile(r'%(?:%|[.0-9]*[A-Za-z])')


def options_panel(root, opening, screen, panel_name, prefix, first, opener, commands):
    """Reuse the options screen's background, templates and directional focus."""
    def show(event, target, visible):
        send = ET.SubElement(event, 'UI_SEND', name=target)
        ET.SubElement(send, 'UI_SET_VISIBLE').text = 'true' if visible else 'false'

    def switch(event, entering):
        show(event, screen, not entering)
        show(event, panel_name, entering)
        send = ET.SubElement(event, 'UI_SEND', name=prefix + first if entering else opener)
        ET.SubElement(send, 'UI_SET_HIGHLIGHT')

    def region(props, x, y, w, h):
        ET.SubElement(props, 'Region', x=str(x), y=str(y), u=str(w), v=str(h),
                      xDef='min', yDef='min', uDef='len', vDef='len')

    def label(name, text, x, y, align='center', font='default'):
        node = ET.SubElement(children, 'StandardPureText', name=name)
        props = ET.SubElement(node, 'Properties', font=font, align=align, label=text)
        region(props, x, y, 0, 20)
        ET.SubElement(props, 'Color', r='200' if align == 'center' else '0',
                      g='230' if align == 'center' else '170', b='255', a='255')

    def button(name, text, x, y, w, command, up, down, left, right, template='MenuButtonMed'):
        node = ET.SubElement(children, 'StandardButton', name=name, template=template)
        props = ET.SubElement(node, 'Properties', label=text)
        region(props, x, y, w, 68 if command.startswith("ROW") else 80)
        nav = ET.SubElement(props, 'Navigation', auto='false')
        for direction, target in zip(('up', 'down', 'left', 'right'), (up, down, left, right)):
            ET.SubElement(nav, direction).text = prefix + target
        event = ET.SubElement(ET.SubElement(node, 'Events'), 'Click')
        if command:
            ET.SubElement(event, commands + command)
        return event

    panel = ET.SubElement(root.find('Children'), 'StandardContainer', name=panel_name)
    props = ET.SubElement(panel, 'Properties', visible='false')
    ET.SubElement(props, 'Region', x='-800', y='-600', u='1600', v='1200',
                  xDef='center', yDef='center', uDef='len', vDef='len')
    children = ET.SubElement(panel, 'Children')
    switch(opening, True)
    return label, button, switch


def graphics_menu(source, fr):
    root = ET.parse(source)
    previous = root.find(".//StandardButton[@name='Previous']")
    previous.find('Properties/Region').attrib.update(x='65', u='410')
    nav = previous.find('Properties/Navigation')
    ET.SubElement(nav, 'left').text = 'GfxOpen'
    entry = deepcopy(previous)
    entry.set('name', 'GfxOpen')
    entry.find('Properties').set('label', 'Graphismes' if fr else 'Graphics')
    entry.find('Properties/Region').attrib.update(x='-545', u='575')
    nav = entry.find('Properties/Navigation')
    nav.find('left').text = 'Previous'
    ET.SubElement(nav, 'right').text = 'Previous'
    opening = entry.find('Events/Click')
    opening.clear()
    ET.SubElement(opening, 'STL_GFX_OPEN')
    root.find(".//StandardButton[@name='Previous']/..").append(entry)
    label, button, switch = options_panel(root, opening, 'GraphicSettingsScreen',
                                         'GraphicsPanel', 'Gfx', 'FULL', 'GfxOpen', 'STL_GFX_')
    lang = 'F' if fr else 'E'
    label('GfxTitle', 'GRAPHISMES' if fr else 'GRAPHICS', 800, 108, font='big')
    rows = [('FULL', 'Affichage' if fr else 'Display mode'),
            ('PROFILE', 'Préréglage' if fr else 'Preset'),
            ('RATE', 'Images par seconde' if fr else 'Frame rate'),
            ('AA', 'Anticrénelage' if fr else 'Anti-aliasing'),
            ('PRELOAD', 'Préchargement' if fr else 'Fleet preload'),
            ('LOD', 'Distance de détail' if fr else 'LOD distance')]
    for i, (key, caption) in enumerate(rows):
        y = 185 + 92 * i
        up = rows[i-1][0] if i else 'Apply'
        down = rows[i+1][0] if i+1 < len(rows) else 'Apply'
        label('GfxCaption' + key, caption, 655, y + 32, 'Center_right')
        button('Gfx' + key, 'STLVALG' + str((0, 1, 2, 5, 6, 7)[i]) + lang, 755, y, 465,
               key if i not in (1, 2) else key + '_R', up, down, key+'L', key+'R')
        for side, x, template in [('L', 670, 'LSliderButton'), ('R', 1225, 'RSliderButton')]:
            button('Gfx' + key + side, '', x, y, 80, key if i not in (1, 2) else key + '_' + side,
                   up, down, key if side == 'R' else key+'R', key if side == 'L' else key+'L', template)
    label('GfxDetail', 'STLVALG4' + lang, 800, 755)
    label('GfxStatus', 'STLVALG3' + lang, 800, 845)
    back = button('GfxBack', 'Retour' if fr else 'Back', 315, 965, 465,
                  '', 'LOD', 'FULL', 'Apply', 'Apply')
    switch(back, False)
    button('GfxApply', 'Appliquer' if fr else 'Apply', 820, 965, 465,
           'APPLY', 'LOD', 'FULL', 'Back', 'Back')
    return ET.tostring(root.getroot(), encoding='windows-1252', xml_declaration=True)


def bindings_panel(root, opening, fr):
    label, button, switch = options_panel(root, opening, 'GameSettingsScreen',
                                         'BindingsPanel', 'Bind', 'Keys', 'Bindings', 'STL_BIND_')
    label('BindTitle', 'COMMANDES' if fr else 'CONTROLS', 800, 156, font='big')
    button('BindKeys', 'Clavier / Souris' if fr else 'Keyboard / Mouse', 325, 203, 465,
           'KEYS', 'Exit', 'Prev', 'Pad', 'Pad')
    button('BindPad', 'Manette' if fr else 'Controller', 810, 203, 465,
           'PAD', 'Save', 'Next', 'Keys', 'Keys')
    label('BindPage', 'STLVALP0', 800, 307)
    button('BindPrev', '', 405, 272, 80, 'PREV', 'Keys', '0', 'Next', 'Next', 'LSliderButton')
    button('BindNext', '', 1115, 272, 80, 'NEXT', 'Pad', '0', 'Prev', 'Prev', 'RSliderButton')
    for i in range(8):
        y = 350 + 70 * i
        label('BindAction' + str(i), 'STLVALA' + str(i), 780, y + 27, 'Center_right')
        button('Bind' + str(i), 'STLVALK' + str(i), 830, y, 415, 'ROW' + str(i),
               str(i-1) if i else 'Next', str(i+1) if i < 7 else 'Save', 'Prev', 'Next')
    label('BindStatus', 'STLVALS0', 800, 931)
    back = button('BindExit', 'Retour' if fr else 'Back', 210, 970, 365,
                  'EXIT', '7', 'Keys', 'Save', 'Reset')
    switch(back, False)
    button('BindReset', 'Par défaut' if fr else 'Defaults', 595, 970, 410,
           'RESET', '7', 'Keys', 'Exit', 'Save')
    button('BindSave', 'Enregistrer' if fr else 'Save', 1025, 970, 365,
           'SAVE', '7', 'Pad', 'Reset', 'Exit')


def menu(source, active, selected):
    fr = active == 'fr'
    root = ET.parse(source)
    rows = root.find(".//StandardContainer[@name='TutorialSelectionCont']/..")
    row = deepcopy(rows.find("StandardContainer[@name='TutorialSelectionCont']"))
    row.set('name', 'LanguageSelectionCont')
    row.find('Properties/Region').set('y', '550')
    rows.append(row)
    title = row.find('Children/StandardPureText')
    title.set('name', 'LanguageTitle')
    title.find('Properties').set('label', 'Langue' if fr else 'Language')
    selector = row.find('Children/StandardScrollList')
    selector.set('name', 'LanguageSelection')
    selector.find('Properties').set('wrap', 'false')
    nav = selector.find('Properties/Navigation')
    nav.find('up').text = 'YAxisInversionSetting'
    nav.find('down').text = 'Bindings'
    rows.find(".//StandardScrollList[@name='YAxisInversionSetting']/Properties/Navigation/down").text = 'LanguageSelection'
    previous = root.find(".//StandardButton[@name='Previous']")
    previous.find('Properties/Navigation/up').text = 'Bindings'
    previous.find('Properties/Region').attrib.update(x='65', u='410')
    button = ET.Element('StandardButton', name='Bindings', template='MenuButtonMed')
    props = ET.SubElement(button, 'Properties', label='Configurer les touches' if fr else 'Customize controls')
    ET.SubElement(props, 'Region', x='-545', y='0', u='575', v='80',
                  xDef='center', yDef='min', uDef='len', vDef='len')
    nav = ET.SubElement(props, 'Navigation', auto='false')
    for direction, target in [('up','LanguageSelection'), ('down','Previous'), ('right','Previous')]:
        ET.SubElement(nav, direction).text = target
    ET.SubElement(previous.find('Properties/Navigation'), 'left').text = 'Bindings'
    ET.SubElement(ET.SubElement(ET.SubElement(button, 'Events'), 'Click'), 'STL_BINDINGS')
    root.find(".//StandardButton[@name='Previous']/..").append(button)

    if root.find("Children") is not None:
        bindings_panel(root, button.find("Events/Click"), fr)

    # The native scroll list starts on its first item.
    choices = [('EN', 'English'), ('FR', 'Français')]
    if selected == 'fr':
        choices.reverse()
    items = selector.find('Children')
    items.clear()
    for code, label in choices:
        item = ET.SubElement(items, 'StandardPureText', name='Language'+code, template='ListItem')
        ET.SubElement(item, 'Properties', label=label)
        action = ET.SubElement(ET.SubElement(item, 'Events'), 'DoAction')
        ET.SubElement(action, 'STL_LANGUAGE_'+code)
        status = ET.SubElement(action, 'UI_SEND', name='LanguageStatus')
        message = 'Au prochain démarrage' if fr else 'On next launch'
        ET.SubElement(status, 'UI_SET_TEXT', val=message if code.lower() != active else '')
    status = ET.SubElement(row.find('Children'), 'StandardPureText', name='LanguageStatus')
    props = ET.SubElement(status, 'Properties', font='default', align='CENTER', label='')
    ET.SubElement(props, 'Region', x='0', y='100', u='0', v='0', xDef='center', yDef='min', uDef='len', vDef='len')
    ET.SubElement(props, 'Color', r='180', g='220', b='255', a='255')
    return ET.tostring(root.getroot(), encoding='windows-1252', xml_declaration=True)


def generate(folder):
    folder = Path(folder)
    translations = json.loads(CATALOG.read_text(encoding='utf8'))
    outputs = {}
    for table in TABLES:
        root = ET.parse(folder / (table+'_EN.xml'))
        for e in root.findall('Entry'):
            key = e.attrib['id']
            old = e.text or ''
            # French puts the possessive before the player name. One of
            # these two fields is deliberately empty in each language.
            if key in ('MP_DEFAULT_GAME_NAME_LEFT', 'MP_DEFAULT_GAME_NAME_RIGHT'):
                e.text = translations[key]
                continue
            if not old.strip() or key not in translations:
                continue
            new = translations[key]
            if not new or FORMAT.findall(old) != FORMAT.findall(new):
                raise ValueError(f'Check translation of {key}')
            e.text = old[:len(old)-len(old.lstrip())] + new + old[len(old.rstrip()):]
        outputs[table+'_FR.xml'] = ET.tostring(root.getroot(), encoding='windows-1252', xml_declaration=True)
    for (active, selected), name in MENUS.items():
        outputs[name] = menu(folder / 'ui/gameSettings.xml', active, selected)
    for name in GRAPHICS:
        outputs[name] = graphics_menu(folder / 'ui/graphicsSettings.xml', name.endswith('_fr.xml'))
    for name, data in outputs.items():
        path = folder / name
        if not path.exists() or path.read_bytes() != data:
            tmp = path.with_suffix('.xml.new')
            tmp.write_bytes(data)
            tmp.replace(path)


if __name__ == '__main__':
    import sys
    generate(sys.argv[1])
