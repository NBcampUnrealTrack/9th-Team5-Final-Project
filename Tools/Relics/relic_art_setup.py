# -*- coding: utf-8 -*-
"""
유물 아트 설정 스크립트 (Unreal Editor Python, 빌드 불필요)

하는 일
  원본(다운로드) 폴더 /Game/Resources/Items/Relic 은 git 에서 빠지므로 건드리지 않고,
  실제로 쓰는 것만 git 에 올라가는 /Game/ApocalypseSurvival/Items/Relics/Art/<RelicId>/ 에 완성본으로 만든다.
  1. 쓰는 텍스처만 복사(T_Relic_<Id>_<역할>) + 머티리얼 인스턴스(MI_Relic_<Id>) 생성.
  2. 메시를 크기(반지름 12cm)·중심을 맞춰 SM_Relic_<Id> 로 만든다(여러 조각인 반지·인장·단검은 합친다).
  3. 메시를 투명 배경, 같은 각도/크기로 촬영해 아이콘 T_RelicIcon_<Id> 를 만든다.
  4. DA_Item_Relic_* 의 World Mesh / Icon, DA_Relic_* 의 Icon 을 연결한다.
  5. 완성본이 원본 폴더를 참조하지 않는지 검사한다 (참조하면 팀원 PC 에서 깨짐).

실행 방법
  1. File > New Level > Empty Level 로 빈 레벨을 연다 (저장할 필요 없음, 촬영용).
  2. 출력 로그 아래 입력창 왼쪽의 "Cmd" 를 눌러 그대로 두고 아래를 입력:
       py "D:/study/9th-Team5-Final-Project/Tools/Relics/relic_art_setup.py"
  3. 끝나면 출력 로그의 [RelicArt] 요약을 확인. 빈 레벨은 저장하지 말고 닫는다.

아이콘만 다시 찍고 싶으면 아래 RUN_* 값을 바꿔서 다시 실행하면 된다(RUN_MATERIALS=False 면 기존 완성본 메시를 쓴다).
커밋할 것: Content/ApocalypseSurvival/Items/Relics/Art/ 폴더와 DA_Item_Relic_*, DA_Relic_* (원본 폴더는 커밋하지 않음).
"""

import math
import os
import struct
import zlib

import unreal

# ───────────────────────── 설정 ─────────────────────────
RUN_MATERIALS = True   # 1. 텍스처/머티리얼
RUN_MERGE = True       # 2. 조각 합치기
RUN_ICONS = True       # 3. 아이콘 촬영
RUN_LINK = True        # 4. DA 연결
OVERWRITE_LINKS = True  # DA 에 이미 값이 있어도 덮어쓰기
if os.environ.get("RELIC_ART_ICONS_ONLY") == "1":  # 아이콘만 다시 찍기
    RUN_MATERIALS = RUN_MERGE = False
ICON_METALLIC_SCALE = 0.35  # 촬영 때만 금속감을 낮춘다(빈 레벨엔 반사할 환경이 없어 금속이 검게 나옴). 에셋은 안 바뀜

RELIC_ROOT = "/Game/Resources/Items/Relic"                       # 원본 (git 제외, 읽기만 함)
ART_ROOT = "/Game/ApocalypseSurvival/Items/Relics/Art"             # 완성본 (git 에 올라감)
MATERIAL_FOLDER = ART_ROOT + "/_Shared"                            # 공용 마스터 머티리얼
ITEM_SEARCH_ROOT = "/Game/ApocalypseSurvival/Items/Relics"


def art_folder(rid):
    return "{}/{}".format(ART_ROOT, rid)

ICON_SIZE = 256          # 최종 아이콘 해상도
CAPTURE_SCALE = 2        # 2배로 찍고 줄여서 계단 현상 제거
CAMERA_FOV = 25.0
CAMERA_PITCH = -25.0
CAMERA_YAW = 35.0
FRAME_PADDING = 1.08     # 클수록 아이콘 안에서 물체가 작아짐
TARGET_RADIUS = 12.0     # 완성본 메시 크기(바운드 반지름, cm). 다른 소지품 아이템(10~15cm)과 맞춤
SKY_CUBEMAP = "/Engine/MapTemplates/Sky/DaylightAmbientCubemap"  # 아이콘 촬영용 환경광(금속 반사)

# 유물별 설정
#   mesh: 사용할 메시 이름 ("" 이면 메시가 하나뿐일 때 그것, 여러 개면 정점이 가장 많은 것)
#   merge: True 면 폴더의 메시를 전부 합친다
#   tex: 메시가 하나인 유물에서 쓸 텍스처 이름 (BaseColor, Normal, Roughness, Metallic). 합치는 유물은 원본 머티리얼 이름으로 찾는다.
#   tex_path: 텍스처 경로에 이 문자열이 있는 것만 사용
#   icon_rot: 아이콘 촬영 때 물체 회전 (pitch, yaw, roll). 각도가 마음에 안 들면 여기만 고치고 아이콘만 다시 찍으면 된다.
RELICS = [
    dict(id="DodgeRestoreMana", folder="Amulet_of_the_Gale", mesh="base",
         tex=("texture_diffuse", "texture_normal", "texture_roughness", "texture_metallic")),
    dict(id="ThirdHitBonus", folder="Leather_Gloves_of_Triple_Strikes", mesh="Medieval_gloves",
         tex=("Medieval_gloves_bcolor", "Medieval_gloves_norm", "Medieval_gloves_rough", "Medieval_gloves_matal"),
         icon_light=8.0, icon_rot=(90.0, 0.0, 0.0)),  # 검은 가죽이라 촬영 때만 조명을 세게, 손등이 보이게 세움
    dict(id="RandomStatOnKill", folder="The_Dice_of_Fate", mesh="dice",
         tex=("dice_basecolor", "dice_normal", "dice_roughness", "dice_metallic")),
    dict(id="ContinuousMoveDamage", folder="Wanderer_s_Straw_Sandals",
         mesh="Historic_Japanese_Village_Sandal_Straw_Old_01_ybtded0_Low",
         tex=("Historic_Japanese_Village_Sanda__Old_01_ybtded0_Low_1K_BaseColor",
              "Historic_Japanese_Village_Sanda_raw_Old_01_ybtded0_Low_1K_Normal",
              "Historic_Japanese_Village_Sanda__Old_01_ybtded0_Low_1K_Roughness", "")),
    dict(id="NoKillBonusDamage", folder="The_Recluse_s_Stone", mesh="FreeStone_Sphere",
         tex=("Stone_BaseColor", "Stone_normal", "Stone_Roughness", "Stone_Metallic")),
    dict(id="TakeDamageAoE", folder="Thorn_Armor_Shard", mesh="thickthorn01",
         tex=("THICKTHORN03_BaseColor", "THICKTHORN03_Normal", "THICKTHORN03_Roughness", "")),
    dict(id="FarDistanceDamage", folder="Sniper_s_Telescope", mesh="",
         tex=("lowpoly10xscope_BaseColor", "lowpoly10xscope_Normal", "lowpoly10xscope_Roughness", "lowpoly10xscope_Metallic"),
         tex_path="/Textures/PBR"),
    dict(id="LowManaSkillDamage", folder="Ring_of_the_Mana_Addict", merge=True),
    dict(id="MultiKillBuff", folder="Seal_of_the_Slaughterer", merge=True, exclude=("Object_10",)),  # Object_10 = 98m 바닥판
    dict(id="CloseDistanceDamage", folder="Shock_Trooper_s_Dagger", merge=True, icon_light=2.5),
]

# 특정 유물만 처리: 환경변수 RELIC_ART_ONLY="ThirdHitBonus,DodgeRestoreMana"
if os.environ.get("RELIC_ART_ONLY"):
    _only = set(os.environ["RELIC_ART_ONLY"].split(","))
    RELICS = [r for r in RELICS if r["id"] in _only]
# 아이콘 각도 시험용: 환경변수 RELIC_ART_ROT="pitch,yaw,roll" (RELIC_ART_ONLY 와 함께 사용)
if os.environ.get("RELIC_ART_ROT"):
    _rot = tuple(float(v) for v in os.environ["RELIC_ART_ROT"].split(","))
    for r in RELICS:
        r["icon_rot"] = _rot

# 합치는 유물에서 "원본머티리얼이름_접미사" 로 텍스처를 찾을 때 쓰는 접미사
SUFFIXES = {
    "BaseColor": ("BaseColor", "albedo", "diffuse", "bcolor"),
    "Normal": ("Normal", "norm"),
    "Roughness": ("Roughness", "rough"),
    "Metallic": ("Metallic", "metal"),
    "Emissive": ("emissive",),
}

# ───────────────────────── 공용 ─────────────────────────
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
SUMMARY = []


def log(msg):
    unreal.log("[RelicArt] " + msg)


def warn(msg):
    unreal.log_warning("[RelicArt] " + msg)
    SUMMARY.append("주의: " + msg)


def class_name(asset_data):
    return str(asset_data.asset_class_path.asset_name)


def list_asset_data(folder):
    result = []
    for path in EAL.list_assets(folder, recursive=True, include_folder=False):
        data = EAL.find_asset_data(path)
        if data and data.is_valid():
            result.append(data)
    return result


def object_path(data):
    return "{}.{}".format(data.package_name, data.asset_name)


def load(data):
    return EAL.load_asset(object_path(data))


def save(asset):
    if asset:
        EAL.save_loaded_asset(asset, only_if_is_dirty=False)


def load_or_create(folder, name, asset_class, factory):
    path = "{}/{}".format(folder, name)
    if EAL.does_asset_exist(path):
        return EAL.load_asset(path), False
    return ASSET_TOOLS.create_asset(name, folder, asset_class, factory), True


def copy_asset(source_data, folder, name):
    """원본 에셋을 완성본 폴더로 복사한다. 이미 있으면 그대로 쓴다."""
    dest = "{}/{}".format(folder, name)
    if EAL.does_asset_exist(dest):
        return EAL.load_asset(dest)
    copied = EAL.duplicate_asset(str(source_data.package_name), dest)
    if not copied:
        warn("복사 실패: {} -> {}".format(source_data.package_name, dest))
    else:
        save(copied)
    return copied


# ───────────────────────── PNG 저장 / 텍스처 임포트 ─────────────────────────
def write_png(path, width, height, rgba_bytes):
    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    stride = width * 4
    raw = b"".join(b"\x00" + rgba_bytes[y * stride:(y + 1) * stride] for y in range(height))
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)


def import_texture(png_path, folder, name):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", png_path)
    task.set_editor_property("destination_path", folder)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    ASSET_TOOLS.import_asset_tasks([task])
    return EAL.load_asset("{}/{}".format(folder, name))


def scratch_dir():
    return os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "RelicArt")


# ───────────────────────── 1. 머티리얼 ─────────────────────────
def get_default_textures():
    white_srgb_path = "{}/T_RelicItem_White".format(MATERIAL_FOLDER)
    white_linear_path = "{}/T_RelicItem_WhiteLinear".format(MATERIAL_FOLDER)
    if not EAL.does_asset_exist(white_srgb_path) or not EAL.does_asset_exist(white_linear_path):
        png = os.path.join(scratch_dir(), "white4x4.png")
        write_png(png, 4, 4, b"\xff" * 64)
        for name, srgb in (("T_RelicItem_White", True), ("T_RelicItem_WhiteLinear", False)):
            tex = import_texture(png, MATERIAL_FOLDER, name)
            tex.set_editor_property("srgb", srgb)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
            save(tex)
    return EAL.load_asset(white_srgb_path), EAL.load_asset(white_linear_path)


def add_texture_param(material, name, texture, sampler, x, y):
    expr = MEL.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    expr.set_editor_property("parameter_name", name)
    expr.set_editor_property("texture", texture)
    expr.set_editor_property("sampler_type", sampler)
    return expr


def add_scalar_param(material, name, value, x, y):
    expr = MEL.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    expr.set_editor_property("parameter_name", name)
    expr.set_editor_property("default_value", value)
    return expr


def add_multiply(material, a, a_output, b, x, y):
    expr = MEL.create_material_expression(material, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, a_output, expr, "A")
    MEL.connect_material_expressions(b, "", expr, "B")
    return expr


def get_master_material(name, emissive, white_srgb, white_linear):
    material, created = load_or_create(MATERIAL_FOLDER, name, unreal.Material, unreal.MaterialFactoryNew())
    if not created:
        return material
    flat_normal = unreal.load_asset("/Engine/EngineMaterials/FlatNormal")
    S = unreal.MaterialSamplerType
    P = unreal.MaterialProperty

    base = add_texture_param(material, "BaseColor", white_srgb, S.SAMPLERTYPE_COLOR, -800, -300)
    normal = add_texture_param(material, "Normal", flat_normal, S.SAMPLERTYPE_NORMAL, -800, 0)
    rough = add_texture_param(material, "Roughness", white_linear, S.SAMPLERTYPE_LINEAR_COLOR, -800, 300)
    rough_scale = add_scalar_param(material, "RoughnessScale", 1.0, -550, 450)
    metal = add_texture_param(material, "Metallic", white_linear, S.SAMPLERTYPE_LINEAR_COLOR, -800, 600)
    metal_scale = add_scalar_param(material, "MetallicScale", 0.0, -550, 750)

    MEL.connect_material_property(base, "RGB", P.MP_BASE_COLOR)
    MEL.connect_material_property(normal, "RGB", P.MP_NORMAL)
    MEL.connect_material_property(add_multiply(material, rough, "R", rough_scale, -300, 350), "", P.MP_ROUGHNESS)
    MEL.connect_material_property(add_multiply(material, metal, "R", metal_scale, -300, 650), "", P.MP_METALLIC)
    if emissive:
        emis = add_texture_param(material, "Emissive", white_srgb, S.SAMPLERTYPE_COLOR, -800, 900)
        emis_scale = add_scalar_param(material, "EmissiveScale", 0.0, -550, 1050)
        MEL.connect_material_property(add_multiply(material, emis, "RGB", emis_scale, -300, 950), "", P.MP_EMISSIVE_COLOR)

    MEL.recompile_material(material)
    save(material)
    log("마스터 머티리얼 생성: " + name)
    return material


def configure_texture(texture, role):
    C = unreal.TextureCompressionSettings
    if role == "Normal":
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", C.TC_NORMALMAP)
    elif role in ("Roughness", "Metallic"):
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", C.TC_DEFAULT)
    else:
        texture.set_editor_property("srgb", True)
        texture.set_editor_property("compression_settings", C.TC_DEFAULT)
    texture.set_editor_property("max_texture_size", 1024)
    save(texture)


def find_texture_by_name(assets, name, path_filter=""):
    if not name:
        return None
    for data in assets:
        if class_name(data) != "Texture2D" or str(data.asset_name).lower() != name.lower():
            continue
        if path_filter and path_filter not in str(data.package_path):
            continue
        return data
    return None


def find_texture_for_material(assets, material_name, role):
    for suffix in SUFFIXES[role]:
        exact = "{}_{}".format(material_name, suffix).lower()
        tail = "_" + exact
        for data in assets:
            if class_name(data) != "Texture2D":
                continue
            name = str(data.asset_name).lower()
            if name == exact or name.endswith(tail):
                return data
    return None


def make_instance(folder, name, tex_prefix, textures, masters):
    """textures: dict role -> 원본 AssetData. 텍스처는 완성본 폴더로 복사해서 쓴다."""
    master = masters["emissive"] if textures.get("Emissive") else masters["default"]
    instance, _ = load_or_create(folder, name, unreal.MaterialInstanceConstant,
                                 unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(instance, master)
    for role, data in textures.items():
        if not data:
            continue
        texture = copy_asset(data, folder, "{}_{}".format(tex_prefix, role))
        if not texture:
            continue
        configure_texture(texture, role)
        MEL.set_material_instance_texture_parameter_value(instance, role, texture)
    MEL.set_material_instance_scalar_parameter_value(instance, "RoughnessScale", 1.0 if textures.get("Roughness") else 0.4)
    MEL.set_material_instance_scalar_parameter_value(instance, "MetallicScale", 1.0 if textures.get("Metallic") else 0.0)
    if textures.get("Emissive"):
        MEL.set_material_instance_scalar_parameter_value(instance, "EmissiveScale", 1.0)
    MEL.update_material_instance(instance)
    save(instance)
    return instance


def describe(textures):
    return ", ".join("{}={}".format(k, v.asset_name if v else "-") for k, v in textures.items())


def static_meshes(assets):
    return [d for d in assets if class_name(d) == "StaticMesh"]


def pick_single_mesh(relic, assets):
    meshes = [d for d in static_meshes(assets) if not str(d.asset_name).startswith("SM_Relic_")]
    for d in meshes:
        if relic.get("mesh") and str(d.asset_name).lower() == relic["mesh"].lower():
            return load(d)
    loaded = [load(d) for d in meshes]
    loaded = [m for m in loaded if m]
    if not loaded:
        return None
    return max(loaded, key=lambda m: m.get_num_vertices(0))


def apply_materials(relic, assets, masters):
    """메시에 MI 를 입히고, 결과 메시(또는 합칠 조각 목록)를 돌려준다."""
    rid = relic["id"]
    if not relic.get("merge"):
        mesh = pick_single_mesh(relic, assets)
        if not mesh:
            warn("{}: 메시를 찾지 못했습니다.".format(rid))
            return None
        roles = ("BaseColor", "Normal", "Roughness", "Metallic")
        textures = {role: find_texture_by_name(assets, name, relic.get("tex_path", ""))
                    for role, name in zip(roles, relic["tex"])}
        log("{}: 메시 {} / {}".format(rid, mesh.get_name(), describe(textures)))
        folder = art_folder(rid)
        made = {}
        instance = make_instance(folder, "MI_Relic_" + rid, "T_Relic_" + rid, textures, masters) if textures["BaseColor"] else None
        for slot in mesh.get_editor_property("static_materials"):
            source = slot.get_editor_property("material_interface")
            if not source:
                continue
            made[source.get_path_name()] = instance or copy_asset(
                EAL.find_asset_data(source.get_path_name()), folder, "MI_Relic_{}_{}".format(rid, source.get_name()))
        if not instance:
            warn("{}: BaseColor 텍스처가 없어 원본 머티리얼을 복사해서 씁니다.".format(rid))
        return [mesh], made

    excluded = set(relic.get("exclude", ()))
    parts = [load(d) for d in static_meshes(assets) if str(d.asset_name) not in excluded]
    parts = [p for p in parts if p]
    log("{}: 조각 {}개 ({})".format(rid, len(parts), ", ".join(p.get_name() for p in parts)))
    folder = art_folder(rid)
    made = {}  # 원본 머티리얼 경로 -> 완성본 머티리얼
    for part in parts:
        for slot in part.get_editor_property("static_materials"):
            source = slot.get_editor_property("material_interface")
            if not source or source.get_path_name() in made:
                continue
            source_name = source.get_name()
            textures = {role: find_texture_for_material(assets, source_name, role) for role in SUFFIXES}
            if textures["BaseColor"]:
                made[source.get_path_name()] = make_instance(folder, "MI_Relic_{}_{}".format(rid, source_name),
                                                             "T_Relic_{}_{}".format(rid, source_name), textures, masters)
                log("  머티리얼 {} -> {}".format(source_name, describe(textures)))
            else:
                # 텍스처가 없는 색상 머티리얼은 그대로 복사해서 쓴다 (원본 폴더 참조를 끊기 위해)
                made[source.get_path_name()] = copy_asset(EAL.find_asset_data(source.get_path_name()), folder,
                                                          "MI_Relic_{}_{}".format(rid, source_name))
                log("  머티리얼 {} -> 텍스처 없음, 색상 머티리얼 복사".format(source_name))
    return parts, made


# ───────────────────────── 2. 합치기 ─────────────────────────
def merge_parts(relic, parts, materials):
    """materials: 원본 머티리얼 경로 -> 완성본 머티리얼. 원본 메시는 바꾸지 않고, 배치한 액터에만 덮어써서 합친다."""
    rid = relic["id"]
    folder = art_folder(rid)
    for old in ("SM_Relic_" + rid, "Relic_" + rid, "SM_SM_Relic_" + rid):
        old_path = "{}/{}".format(folder, old)
        if EAL.does_asset_exist(old_path):
            EAL.delete_asset(old_path)

    actors_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = [actors_sub.spawn_actor_from_object(p, unreal.Vector(0, 0, 0)) for p in parts]
    actors = [a for a in actors if a]
    # 크기(반지름 TARGET_RADIUS)와 중심(원점)을 맞춘다. 조각들은 원점 기준으로 이미 맞물려 있으므로 같은 배율·이동을 준다.
    lo = hi = None
    for actor in actors:
        center, extent = actor.get_actor_bounds(False)
        a, b = center - extent, center + extent
        lo = a if lo is None else unreal.Vector(min(lo.x, a.x), min(lo.y, a.y), min(lo.z, a.z))
        hi = b if hi is None else unreal.Vector(max(hi.x, b.x), max(hi.y, b.y), max(hi.z, b.z))
    if lo is not None:
        center = (lo + hi) * 0.5
        radius = max((hi - lo).length() * 0.5, 0.001)
        factor = TARGET_RADIUS / radius
        for actor in actors:
            actor.set_actor_scale3d(unreal.Vector(factor, factor, factor))
            actor.set_actor_location(center * -factor, False, False)
        log("{}: 크기 {:.1f}cm -> {:.1f}cm".format(rid, radius, TARGET_RADIUS))
    for actor in actors:
        component = actor.static_mesh_component
        for index, slot in enumerate(component.static_mesh.get_editor_property("static_materials")):
            source = slot.get_editor_property("material_interface")
            replacement = materials.get(source.get_path_name()) if source else None
            if replacement:
                component.set_material(index, replacement)

    options = unreal.MergeStaticMeshActorsOptions()
    options.set_editor_property("base_package_name", "{}/Relic_{}".format(folder, rid))  # 엔진이 SM_ 접두사를 붙인다
    options.set_editor_property("destroy_source_actors", True)
    options.set_editor_property("spawn_merged_actor", False)
    settings = options.get_editor_property("mesh_merging_settings")
    settings.set_editor_property("merge_materials", False)
    settings.set_editor_property("pivot_type", unreal.MeshMergePivotType.WORLD_ORIGIN)
    options.set_editor_property("mesh_merging_settings", settings)

    mesh_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    mesh_sub.merge_static_mesh_actors(actors, options)
    for actor in actors:  # destroy_source_actors 가 안 먹었을 때를 대비한 정리
        try:
            if unreal.SystemLibrary.is_valid(actor):
                actors_sub.destroy_actor(actor)
        except Exception:
            pass

    for data in static_meshes(list_asset_data(folder)):
        name = str(data.asset_name)
        if name.endswith("Relic_" + rid):
            mesh = load(data)
            save(mesh)
            log("{}: 합친 메시 {}".format(rid, name))
            return mesh
    warn("{}: 합치기에 실패했습니다. 조각을 직접 Merge Actors 해야 합니다.".format(rid))
    return None


# ───────────────────────── 3. 아이콘 ─────────────────────────
class IconStudio:
    def __init__(self):
        self.world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        self.actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        self.spawned = []
        self.lights = []
        size = ICON_SIZE * CAPTURE_SCALE
        R = unreal.RenderingLibrary
        F = unreal.TextureRenderTargetFormat
        clear = unreal.LinearColor(0, 0, 0, 0)
        self.rt_color = R.create_render_target2d(self.world, size, size, F.RTF_RGBA8, clear, False)
        self.rt_alpha = R.create_render_target2d(self.world, size, size, F.RTF_RGBA16F, clear, False)

        origin = unreal.Vector(0, 0, 100000)  # 레벨의 다른 물체와 멀리 떨어진 곳
        self.origin = origin
        for pitch, yaw, intensity in ((-45.0, 20.0, 4.0), (-15.0, 160.0, 1.5), (-5.0, -120.0, 2.0)):
            light = self.actors.spawn_actor_from_class(unreal.DirectionalLight, origin,
                                                       unreal.Rotator(roll=0.0, pitch=pitch, yaw=yaw))
            comp = light.get_component_by_class(unreal.DirectionalLightComponent)
            comp.set_mobility(unreal.ComponentMobility.MOVABLE)
            comp.set_intensity(intensity)
            comp.set_editor_property("cast_shadows", False)
            self.lights.append((comp, intensity))
            self.spawned.append(light)

        # 금속은 반사할 환경이 있어야 보인다: 고정 큐브맵 스카이라이트
        sky = self.actors.spawn_actor_from_class(unreal.SkyLight, origin, unreal.Rotator())
        sky_comp = sky.get_component_by_class(unreal.SkyLightComponent)
        sky_comp.set_mobility(unreal.ComponentMobility.MOVABLE)
        sky_comp.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
        sky_comp.set_cubemap(unreal.load_asset(SKY_CUBEMAP))
        sky_comp.set_intensity(1.5)
        sky_comp.recapture_sky()
        self.spawned.append(sky)

    def cleanup(self):
        for actor in self.spawned:
            try:
                self.actors.destroy_actor(actor)
            except Exception:
                pass
        self.spawned = []

    def _capture(self, capture_comp, source, target):
        capture_comp.set_editor_property("capture_source", source)
        capture_comp.set_editor_property("texture_target", target)
        capture_comp.capture_scene()

    def shoot(self, mesh, rid, rotation, light_scale=1.0):
        for comp, intensity in self.lights:
            comp.set_intensity(intensity * light_scale)
        mesh_actor = self.actors.spawn_actor_from_object(mesh, self.origin)
        mesh_component = mesh_actor.static_mesh_component
        mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        for index in range(mesh_component.get_num_materials()):
            try:
                mid = mesh_component.create_dynamic_material_instance(index, mesh_component.get_material(index))
                if mid:
                    metal = mid.get_scalar_parameter_value("MetallicScale")
                    mid.set_scalar_parameter_value("MetallicScale", metal * ICON_METALLIC_SCALE)
            except Exception as e:
                warn("{}: 촬영용 금속감 조정 실패 ({})".format(rid, e))
        mesh_actor.set_actor_rotation(unreal.Rotator(roll=rotation[2], pitch=rotation[0], yaw=rotation[1]), False)
        center, extent = mesh_actor.get_actor_bounds(False)
        radius = max(extent.length(), 1.0)

        cam_rot = unreal.Rotator(roll=0.0, pitch=CAMERA_PITCH, yaw=CAMERA_YAW)
        distance = radius * FRAME_PADDING / math.sin(math.radians(CAMERA_FOV * 0.5))
        cam_loc = center - cam_rot.get_forward_vector() * distance
        capture = self.actors.spawn_actor_from_class(unreal.SceneCapture2D, cam_loc, cam_rot)
        comp = capture.capture_component2d
        comp.set_editor_property("fov_angle", CAMERA_FOV)
        comp.set_editor_property("capture_every_frame", False)
        comp.set_editor_property("capture_on_movement", False)
        comp.set_editor_property("primitive_render_mode", unreal.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST)
        comp.show_only_actor_components(mesh_actor)
        pps = comp.get_editor_property("post_process_settings")
        pps.set_editor_property("override_auto_exposure_method", True)
        pps.set_editor_property("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL)
        pps.set_editor_property("override_auto_exposure_apply_physical_camera_exposure", True)
        pps.set_editor_property("auto_exposure_apply_physical_camera_exposure", False)
        pps.set_editor_property("override_auto_exposure_bias", True)
        pps.set_editor_property("auto_exposure_bias", 0.0)
        comp.set_editor_property("post_process_settings", pps)
        comp.set_editor_property("post_process_blend_weight", 1.0)

        try:
            self._capture(comp, unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR, self.rt_color)
            self._capture(comp, unreal.SceneCaptureSource.SCS_SCENE_COLOR_HDR, self.rt_alpha)
            colors = unreal.RenderingLibrary.read_render_target(self.world, self.rt_color, True)
            hdr = unreal.RenderingLibrary.read_render_target_raw(self.world, self.rt_alpha, True)
        finally:
            self.actors.destroy_actor(capture)
            self.actors.destroy_actor(mesh_actor)

        size = ICON_SIZE * CAPTURE_SCALE
        # SceneColorHDR 의 알파는 "1 - 불투명도". 값이 전부 같으면(지원 안 됨) 밝기로 배경을 판별한다.
        alphas = [1.0 - min(max(c.a, 0.0), 1.0) for c in hdr]
        if max(alphas) - min(alphas) < 0.01:
            warn("{}: 알파 캡처가 안 돼서 밝기로 배경을 뺐습니다.".format(rid))
            alphas = [1.0 if max(c.r, c.g, c.b) > 3 else 0.0 for c in colors]

        out = bytearray(ICON_SIZE * ICON_SIZE * 4)
        s = CAPTURE_SCALE
        for y in range(ICON_SIZE):
            for x in range(ICON_SIZE):
                r = g = b = a = 0.0
                for dy in range(s):
                    row = (y * s + dy) * size
                    for dx in range(s):
                        i = row + x * s + dx
                        c = colors[i]
                        w = alphas[i]
                        r += c.r * w
                        g += c.g * w
                        b += c.b * w
                        a += w
                o = (y * ICON_SIZE + x) * 4
                if a > 0.0:
                    out[o] = min(255, int(r / a + 0.5))
                    out[o + 1] = min(255, int(g / a + 0.5))
                    out[o + 2] = min(255, int(b / a + 0.5))
                out[o + 3] = min(255, int(a / (s * s) * 255 + 0.5))

        name = "T_RelicIcon_" + rid
        png = os.path.join(scratch_dir(), name + ".png")
        write_png(png, ICON_SIZE, ICON_SIZE, bytes(out))
        texture = import_texture(png, art_folder(rid), name)
        if texture:
            texture.set_editor_property("srgb", True)
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
            texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
            texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            save(texture)
            log("{}: 아이콘 {} (PNG: {})".format(rid, name, png))
        else:
            warn("{}: 아이콘 임포트 실패. PNG 는 {} 에 있습니다.".format(rid, png))
        return texture


# ───────────────────────── 4. DA 연결 ─────────────────────────
def find_relic_items():
    items = {}
    for data in list_asset_data(ITEM_SEARCH_ROOT):
        asset = load(data)
        if not isinstance(asset, unreal.ASItemDefinition):
            continue
        relic_def = asset.get_editor_property("relic_definition")
        if relic_def:
            items[str(relic_def.get_editor_property("relic_id"))] = (asset, relic_def)
    return items


def set_soft(asset, prop, value):
    if not value:
        return False
    current = asset.get_editor_property(prop)
    if current and not OVERWRITE_LINKS:
        return False
    try:
        asset.set_editor_property(prop, value)
        save(asset)
        return True
    except Exception as e:
        warn("{}.{} 설정 실패 ({}). 에디터에서 직접 넣어 주세요.".format(asset.get_name(), prop, e))
        return False


# ───────────────────────── 실행 ─────────────────────────
def main():
    log("시작")
    actor_count = len(unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors())
    if (RUN_MERGE or RUN_ICONS) and actor_count > 20:
        unreal.log_error("[RelicArt] 지금 레벨에 액터가 {}개 있습니다. File > New Level > Empty Level 로 빈 레벨을 연 뒤 다시 실행하세요.".format(actor_count))
        return

    masters = None
    if RUN_MATERIALS:
        white_srgb, white_linear = get_default_textures()
        masters = {
            "default": get_master_material("M_RelicItem", False, white_srgb, white_linear),
            "emissive": get_master_material("M_RelicItem_Emissive", True, white_srgb, white_linear),
        }

    meshes = {}
    for relic in RELICS:
        rid = relic["id"]
        try:
            assets = list_asset_data("{}/{}".format(RELIC_ROOT, relic["folder"]))
            final_path = "{}/SM_Relic_{}".format(art_folder(rid), rid)
            if RUN_MATERIALS:
                result = apply_materials(relic, assets, masters)
                if RUN_MERGE and result and result[0]:
                    meshes[rid] = merge_parts(relic, result[0], result[1])
            if not meshes.get(rid) and EAL.does_asset_exist(final_path):
                meshes[rid] = EAL.load_asset(final_path)

        except Exception as e:
            warn("{}: 처리 중 오류 - {}".format(rid, e))

    icons = {}
    if RUN_ICONS:
        studio = IconStudio()
        try:
            for relic in RELICS:
                rid = relic["id"]
                if not meshes.get(rid):
                    continue
                try:
                    icons[rid] = studio.shoot(meshes[rid], rid, relic.get("icon_rot", (0.0, 0.0, 0.0)),
                                              relic.get("icon_light", 1.0))
                except Exception as e:
                    warn("{}: 아이콘 촬영 오류 - {}".format(rid, e))
        finally:
            studio.cleanup()

    if RUN_LINK:
        items = find_relic_items()
        log("유물 아이템 DA {}개 발견".format(len(items)))
        for relic in RELICS:
            rid = relic["id"]
            if rid not in items:
                warn("{}: DA_Item_Relic 을 찾지 못했습니다.".format(rid))
                continue
            item, relic_def = items[rid]
            linked = []
            if set_soft(item, "world_mesh", meshes.get(rid)):
                linked.append("World Mesh")
            if set_soft(item, "icon", icons.get(rid)):
                linked.append("아이템 Icon")
            if set_soft(relic_def, "icon", icons.get(rid)):
                linked.append("유물 Icon")
            log("{}: 연결 - {}".format(rid, ", ".join(linked) if linked else "없음"))

    # 5. 완성본이 원본(git 제외) 폴더를 참조하는지 검사
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    dep_options = unreal.AssetRegistryDependencyOptions()
    bad = 0
    for path in EAL.list_assets(ART_ROOT, recursive=True, include_folder=False):
        package = path.split(".")[0]
        for dep in registry.get_dependencies(package, dep_options) or []:
            if str(dep).startswith(RELIC_ROOT):
                bad += 1
                warn("{} 가 원본 폴더의 {} 를 참조합니다 (팀원 PC 에서 깨짐).".format(package, dep))
    if bad == 0:
        log("검사 통과: 완성본 폴더가 원본 폴더를 참조하지 않습니다. {} 폴더만 커밋하면 됩니다.".format(ART_ROOT))

    log("──── 요약 ────")
    for rid in [r["id"] for r in RELICS]:
        log("{:<22} 메시={}  아이콘={}".format(rid, meshes[rid].get_name() if meshes.get(rid) else "없음",
                                              icons[rid].get_name() if icons.get(rid) else "없음"))
    for line in SUMMARY:
        unreal.log_warning("[RelicArt] " + line)
    log("완료. 촬영용 빈 레벨은 저장하지 말고 닫으세요.")


main()
