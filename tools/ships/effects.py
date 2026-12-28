"""Private skirmish effects built from the installed particle templates."""
import re

# Reuse native sprite sheets and particle controllers. Keep continuous
# beam emitters separate from the finite bursts used by torpedoes.
SYSTEMS = {
    'stlarc': ('pssparks_loop', dict(
        maxParticles=12, burstAmount=3, launchPeriod=.055, particleLifetime=.32,
        particleStartSize=.1, particleSize=.22, particleVelocity=.28,
        particleColor0='.48 .82 1', particleColor1='.01 .04 .13')),
    'stlember': ('pssparks_loop2', dict(
        maxParticles=16, burstAmount=3, launchPeriod=.06, particleLifetime=.46,
        particleVelocity=.56, particleSize=.25, particleColor0='1 .76 .35',
        particleColor1='.18 .035 0')),
    'stlbeamshield': ('psphaser_hit2', dict(
        launchDelay=0, launchRadius=.08, launchPeriod=.16, particleLifetime=.42,
        particleSize=.29, particleStartSize=.045, particleGrowthRate=.84,
        spriteList='"shieldimpact"', particleColor0='.38 .72 1',
        particleColor1='.01 .05 .16', dependentParticleSystems='"stlarc"')),
    'stlbeamhull': ('psphaser_hit1', dict(
        maxParticles=5, particleLifetime=.34, particleGrowthRate=.48,
        particleSize=.16, particleSizeVariance=.08, launchPeriod=.12,
        particleColor0='1 .84 .53', particleColor1='.22 .04 .005',
        dependentParticleSystems='"stlember"')),
    'stlburst': ('pssparks', dict(
        maxParticles=12, burstAmount=12, particleLifetime=.5, particleVelocity=.74,
        particleColor0='1 .82 .45', particleColor1='.15 .025 0')),
    'stlripple': ('psshockwave', dict(
        particleLifetime=.62, particleGrowthRate=1.5, particleSize=.8,
        particleColor0='.4 .77 1', particleColor1='.03 .12 .25')),
    'stltorpshield': ('psimpact_torp_shield', dict(
        particleLifetime=.85, lifetime=.9, particleSize=.86, maxParticles=3,
        timetofadein=.04, timetofadeout=.55, opacity=.82,
        particleColor0='.6 .88 1', particleColor1='.06 .22 .5',
        dependentParticleSystems='"stlripple" "pssparks_shield"')),
    'stltorphull': ('psimpact_torp_hull', dict(
        particleLifetime=1.15, lifetime=1.25, particleSize=.62, maxParticles=4,
        timetofadein=.04, timetofadeout=.68, particleColor0='1 .83 .58',
        particleColor1='.46 .085 .01',
        dependentParticleSystems='"stlburst" "psexplosion_blast_flare5" "pshull_chunks_sm"')),
    'stlcollapse': ('psexplosion_shields', dict(
        maxParticles=6, particleLifetime=.86, particleGrowthRate=.95,
        particleColor0='.46 .78 1', particleColor1='.04 .14 .35',
        dependentParticleSystems='"stlripple" "pssparks_shield"')),
    'stlwave': ('psshockwave2', dict(
        launchDelay=.28, lifetime=.58, particleLifetime=2.1, particleGrowthRate=1.55,
        particleColor0='1 .77 .49', particleColor1='.28 .07 .01')),
    'stlcore': ('psexplosion_major2', dict(
        launchDelay=.08, lifetime=1.85, particleLifetime=1.22, launchPeriod=.24,
        maxParticles=8, particleStartSize=.09, particleSize=.52,
        particleColor0='1 .91 .73', particleColor1='.58 .14 .015',
        dependentParticleSystems='"psexplosion_blast_flare3" "stlwave" "stlburst" "psexplosion_blast_smoke"')),
    'stlafter': ('psexplosion_minor2', dict(
        launchDelay=.34, lifetime=1.18, particleLifetime=1.25, launchPeriod=.19,
        maxParticles=6, particleStartSize=.1, particleSize=.65,
        particleColor0='1 .56 .17', particleColor1='.24 .035 .006',
        dependentParticleSystems='"psexplosion_spark3" "psexplosion_blast_smoke2"')),
}

IMPACTS = {
    'Phasers': {'effectOnHitHull': 'stlbeamhull', 'effectOnHitShields': 'stlbeamshield'},
    'Photons': {'effectOnHitHull': 'stltorphull', 'effectOnHitShields': 'stltorpshield'},
    'Pulse': {'specialEffectOnHit': 'stlburst'},
}
SHIP_EFFECTS = {'ShieldDestructionEffect': 'stlcollapse',
                'explosionParticleSystemsMajor': 'stlcore',
                'explosionParticleSystemsSecondary': 'stlafter'}


def references(mapping):
    return ''.join(f'\n{key} = "{value}"\n' for key, value in mapping.items())


def generate(game):
    folder = game/'odf/Explosions'
    for name, (template, changes) in SYSTEMS.items():
        text = (folder/(template+'.odf')).read_text(encoding='latin1')
        for field, value in changes.items():
            text, count = re.subn(rf'(?im)^[ \t]*{field}[ \t]*=.*$', f'{field} = {value}', text)
            if count != 1:
                raise ValueError(f'Unexpected field {field} in {template}')
        (folder/(name+'.odf')).write_bytes(text.replace('\n', '\r\n').encode('latin1'))
