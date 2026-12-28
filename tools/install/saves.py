"""Expose Legacy 1.2's own mission saves without enabling other developer UI."""
from pathlib import Path
import re
import xml.etree.ElementTree as ET

OUTPUTS = ('stlsav.cfg', 'ui/stl_menu.xml', 'ui/stl_ctrl.xml', 'ui/stl_pause.xml', 'ui/hud/stl_hud.xml',
           'ui/stl_mp.xml', 'ui/stl_fleet.xml', 'stllod.h', 'stlart.h')


def fleet_menu(ui):
    fleet = ET.parse(ui / 'fleetconstruction.xml')
    fleet.find('Events/Initialize').insert(0, ET.Element('STL_FLEET_CURSOR_ON'))
    fleet.find('Events/Activate').insert(0, ET.Element('STL_FLEET_CURSOR_ON'))
    fleet.find('Events/Deactivate').insert(0, ET.Element('STL_FLEET_CURSOR_OFF'))
    fleet.find('.//ScrollListTemplate/StandardScrollList/Properties').set('repeatTime', '0.16')
    fleet.find(".//PurchaseShipThumbNail//UIAnimation[@name='FadeIn']/EndFrame").set('time', '0.12')
    return fleet


def generate(folder):
    folder = Path(folder)
    ui = folder / 'ui'
    menu = ET.parse(ui / 'mainmenu.xml')
    multiplayer = ET.parse(ui / 'multiplayer.xml')
    fleet = fleet_menu(ui)
    for parent in (menu, multiplayer):
        parent.find(".//FleetConstructionMode[@name='FleetConstruction']").set('file', 'stl_fleet.xml')
    controls = ET.parse(ui / 'controls.xml')
    pause = ET.parse(ui / 'ingameoptions.xml')
    # Keep the original HUD available. The outer console overscan margin
    # applies to the whole combat overlay, including radar and fleet panels.
    hud = ET.parse(ui / 'hud/hud.xml')
    region = hud.find(".//StandardContainer[@name='HudOverlay']/Properties/Region")
    region.attrib.update(x='2', y='2', u='2', v='2')
    controls.find(".//GamePlayMode[@name='GameMode']/Properties/Layouts/Hud").text = 'stl_hud.xml'
    controls.find(".//OptionsMode[@name='InGameOptionsMenu']").set('file', 'stl_pause.xml')

    # Context changes gate the host bindings. Menu navigation stays native.
    events = controls.find(".//GamePlayMode[@name='GameMode']/Events")
    events.find('Activate').insert(0, ET.Element('STL_FLIGHT_ON'))
    events.find('Deactivate').insert(0, ET.Element('STL_FLIGHT_OFF'))
    for mode in ('PauseMode', 'ObjectivesMode', 'TutorialPauseMode'):
        active = controls.find(f".//*[@name='{mode}']/Events/Activate")
        if active is not None:
            active.insert(0, ET.Element('STL_FLIGHT_OFF'))

    # FullSave sends both events. Keep the native load/save handlers and
    # their availability checks, without the mission picker or free camera.
    for tree, event, extra in ((menu, 'ShowDevSaveLoad', 'AllMissionsButton'),
                               (pause, 'DeveloperSaveLoad', 'FreeCam')):
        actions = tree.find('.//' + event)
        actions.remove(actions.find(f"UI_SEND[@name='{extra}']"))

    campaigns = menu.find(".//StandardContainer[@name='AvailableCampaigns']/Children")
    campaigns.find("StandardButton[@name='Previous']/Properties/Region").set('y', '240')
    screen = menu.find(".//StandardContainer[@name='CampaignScreen']")
    screen.find(".//StandardContainer[@name='MissionListContainer']/Properties/Region").set('x', '-800')
    details = screen.find(".//StandardContainer[@name='MissionDetails']")
    details.find('Properties/Region').attrib.update(yDef='min', y='590')
    # The retail game fills this field with a literal "[Mission Time]".
    details.find(".//StandardPureText[@name='MissionTime']/Properties").set('visible', 'false')

    window = pause.find(".//StandardContainer[@name='OptionsWindow']/Children")
    window.find("StandardSprite[@name='Back']/Properties/Region").set('v', '580')
    for name, y in (('SaveGame', 200), ('Abort', 300), ('Exit', 400)):
        window.find(f"StandardButton[@name='{name}']/Properties/Region").set('y', str(y))

    config = (folder / 'config.cfg').read_bytes() + b'\r\ncfg_FullSave = 1\r\n'
    files = [config] + [ET.tostring(t.getroot(), encoding='windows-1252', xml_declaration=True)
                        for t in (menu, controls, pause, hud, multiplayer, fleet)]
    # Preserve the stock config and all non-LOD fields for the extended preset.
    rts = (folder / 'RTS_CFG.h').read_bytes()
    art = (folder / 'ART_CFG.h').read_bytes()
    files.append(re.sub(rb'(?i)"ART_CFG[.]h"', b'"stlart.h"', rts))
    files.append(re.sub(rb'(DETAIL_\d+_LOD_\d+_DISTANCE\s*=\s*)([0-9.]+)',
                        lambda m: m[1] + str(float(m[2])*1.5).encode('ascii'), art))
    for name, data in zip(OUTPUTS, files):
        path = folder / name
        if not path.exists() or path.read_bytes() != data:
            tmp = path.with_suffix(path.suffix + '.new')
            tmp.write_bytes(data)
            tmp.replace(path)
