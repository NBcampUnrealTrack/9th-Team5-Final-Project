"""Lengthen the landing -> sword draw blend.

The retargeted clips do not connect: the end of the landing clip equals the idle pose, but the first frame of
1H-B_Equip_02 sits 10-22 cm (mannequin scale) away from it, so a short blend reads as a pop on the giant.
The encounter overlaps the two montages by max(landing BlendOut, equip BlendIn), so both are set here.
"""
import unreal

D = '/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Animations/'
BLEND = 0.6
for name, prop in (('MT_AM_GiantIntro_Attack', 'blend_in'), ('MT_AM_GiantIntro_Attack', 'blend_out')):
    montage = unreal.load_asset(D + name)
    blend = montage.get_editor_property(prop)
    blend.set_editor_property('blend_time', 0.1 if prop == 'blend_in' else BLEND)
    try:
        blend.set_editor_property('blend_option', unreal.AlphaBlendOption.HERMITE_CUBIC)
    except Exception as error:
        unreal.log_warning('blend option not set: %s' % error)
    montage.set_editor_property(prop, blend)
    if not unreal.EditorAssetLibrary.save_loaded_asset(montage, False):
        raise RuntimeError('Cannot save ' + name)
    unreal.log('BLEND_TUNED %s %s=%.2f' % (name, prop, montage.get_editor_property(prop).get_editor_property('blend_time')))
