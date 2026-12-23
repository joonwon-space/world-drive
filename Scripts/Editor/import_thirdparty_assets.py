"""CC0 공개 에셋(Art/ThirdParty)을 /Game/ThirdParty 로 임포트한다 (WD-040, 그래픽 개편 4차).

실행: Scripts/mac-import-thirdparty-assets.sh   (인자 없이 에디터에서 직접 돌리면 거부한다)
원본: Art/ThirdParty/<출처>/<에셋>/ — 목록과 라이선스는 Art/ThirdParty/MANIFEST.md
결과: /Game/ThirdParty/<출처>/<에셋>/  텍스처 T_*, 메시 SM_*, 머티리얼 인스턴스 MI_*
      /Game/ThirdParty/Materials/       공용 머티리얼 M_WD_TP_Surface(불투명), M_WD_TP_Foliage(잎: 마스크·양면)
이 스크립트가 원본이다. 다시 실행하면 같은 이름으로 다시 만든다 — 에디터에서 손으로 고치지 않는다.

메시
  - glTF 를 Interchange 로 임포트한다. 머티리얼·텍스처는 임포트하지 않고(아래에서 직접 만든다) 메시만 받는다.
  - 원본 삼각형 수가 커서 LOD0 부터 줄인다(표의 비율). LOD 는 넷(덤불은 다섯), 화면 크기로 바꾼다. 충돌은 만들지 않는다(전부 장식).
  - Nanite 는 켜지 않는다 (프로젝트가 Nanite 메시를 쓰지 않는다).
"""
import json
import os
import re
import unreal

ROOT = "/Game/ThirdParty"
MAT_DIR = ROOT + "/Materials"
SRC_ROOT = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Art", "ThirdParty")

MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty

# (출처, 에셋, {종류: 파일}) — 종류: D 알베도(sRGB), N 노멀(DirectX), ARM AO·거칠기·금속, R 거칠기, AO, A 불투명도
TEXTURE_SETS = [
    ("PolyHaven", "asphalt_track", {"D": "asphalt_track_diff_2k.jpg", "N": "asphalt_track_nor_dx_2k.jpg", "ARM": "asphalt_track_arm_2k.jpg"}),
    ("PolyHaven", "gravel_floor_02", {"D": "gravel_floor_02_diff_2k.jpg", "N": "gravel_floor_02_nor_dx_2k.jpg", "ARM": "gravel_floor_02_arm_2k.jpg"}),
    ("PolyHaven", "concrete_wall_007", {"D": "concrete_wall_007_diff_2k.jpg", "N": "concrete_wall_007_nor_dx_2k.jpg", "ARM": "concrete_wall_007_arm_2k.jpg"}),
    ("PolyHaven", "painted_metal_shutter", {"D": "painted_metal_shutter_diff_1k.jpg", "N": "painted_metal_shutter_nor_dx_1k.jpg", "ARM": "painted_metal_shutter_arm_1k.jpg"}),
    ("PolyHaven", "corrugated_iron_03", {"D": "corrugated_iron_03_diff_1k.jpg", "N": "corrugated_iron_03_nor_dx_1k.jpg", "ARM": "corrugated_iron_03_arm_1k.jpg"}),
    ("ambientCG", "Grass005", {"D": "Grass005_2K-JPG_Color.jpg", "N": "Grass005_2K-JPG_NormalDX.jpg", "R": "Grass005_2K-JPG_Roughness.jpg", "AO": "Grass005_2K-JPG_AmbientOcclusion.jpg"}),
    ("PolyHaven", "searsia_lucida", {"D": "searsia_lucida_diff_2k.jpg", "N": "searsia_lucida_nor_dx_2k.jpg", "ARM": "searsia_lucida_arm_2k.jpg", "A": "searsia_lucida_alpha_2k.png"}),
    ("PolyHaven", "boulder_01", {"D": "boulder_01_diff_1k.jpg", "N": "boulder_01_nor_dx_1k.jpg", "ARM": "boulder_01_arm_1k.jpg"}),
    ("PolyHaven", "old_tyre", {"D": "old_tyre_diff_1k.jpg", "N": "old_tyre_nor_dx_1k.jpg", "ARM": "old_tyre_arm_1k.jpg"}),
]

# (출처, 에셋, glTF 파일, 잎 재질 슬롯 이름에 들어가는 낱말(없으면 전부 불투명), [LOD 별 (삼각형 비율, 화면 크기)],
#  받을 메시 이름(전부 나와야 성공이다 — 일부만 임포트되고 통과하지 않게), {메시 이름: LOD0 목표 삼각형 수} — 표의 LOD0 값 대신 쓴다)
# 삼각형 비율: LOD0 은 원본에 대한 비율, LOD1 부터는 줄인 LOD0 에 대한 비율이다 (실행 로그의 삼각형 수로 확인).
# LOD0 의 값이 1 보다 크면 비율이 아니라 목표 삼각형 수다 (변형마다 원본 크기가 달라서: 그보다 작은 메시는 줄이지 않는다).
# 화면 크기는 화면 높이에 대한 경계 구의 지름 비율이다. 마지막 LOD 아래로는 그리지 않게 하지 않는다(거리 컬링은 코드가 정한다).
MESH_SETS = [
    # 덤불 일곱 변형: a~d 는 키 2 m 안팎(3 배쯤 키워 작은 나무로), e~g 는 1 m 이하(낮은 관목으로). 잎이 낱낱의 면이라
    # 많이 줄이면 앙상해진다 — LOD 를 천천히 줄이고 늦게 바꾼다 (화면으로 확인: 멀리서 가지만 남던 것).
    ("PolyHaven", "searsia_lucida", "searsia_lucida_1k.gltf", ("leaves", "twigs"),
     [(36000, 1.0), (0.60, 0.22), (0.36, 0.09), (0.20, 0.035), (0.08, 0.012)],
     ("searsia_lucida_a", "searsia_lucida_b", "searsia_lucida_c", "searsia_lucida_d", "searsia_lucida_e", "searsia_lucida_f",
      "searsia_lucida_g"), {"searsia_lucida_e": 12000}),
    ("PolyHaven", "boulder_01", "boulder_01_1k.gltf", (),
     [(0.10, 1.0), (0.35, 0.30), (0.12, 0.10), (0.04, 0.03)], ("boulder_01",), {}),
    ("PolyHaven", "old_tyre", "old_tyre_1k.gltf", (),
     [(1.0, 1.0), (0.45, 0.20), (0.20, 0.07), (0.08, 0.025)], ("old_tyre",), {}),
]

TEX = {}


def asset_dir(source, asset):
    return "%s/%s/%s" % (ROOT, source, asset)


def import_texture(source, asset, kind, filename):
    src = os.path.join(SRC_ROOT, source, asset, filename)
    if not os.path.isfile(src):
        raise RuntimeError("원본 파일이 없습니다: " + src)
    name = "T_%s_%s" % (asset, kind)
    dest = asset_dir(source, asset)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    TOOLS.import_asset_tasks([task])
    tex = EAL.load_asset(dest + "/" + name)
    if not tex:
        raise RuntimeError("텍스처 임포트 실패: " + src)
    if kind == "D":
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    elif kind == "N":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
    elif kind == "ARM":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    else:  # R, AO, A: 한 채널
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    if not EAL.save_loaded_asset(tex, False):
        raise RuntimeError("텍스처 저장 실패: " + name)
    TEX[(asset, kind)] = tex
    unreal.log("WORLDDRIVE_THIRDPARTY_ASSET %s/%s (%dx%d)" % (dest, name, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))


# ---------------------------------------------------------------- 머티리얼

def new_material(name):
    path = MAT_DIR + "/" + name
    if EAL.does_asset_exist(path):
        mat = EAL.load_asset(path)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = TOOLS.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        raise RuntimeError("머티리얼 생성 실패: " + name)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("phys_material", None)
    return mat


def node(mat, cls, x, y, **props):
    n = MEL.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def link(a, a_pin, b, b_pin):
    if not MEL.connect_material_expressions(a, a_pin, b, b_pin):
        raise RuntimeError("연결 실패: %s.%s → %s.%s" % (a.get_name(), a_pin, b.get_name(), b_pin))


def out(a, a_pin, prop):
    if not MEL.connect_material_property(a, a_pin, prop):
        raise RuntimeError("출력 연결 실패: %s" % prop)


def tex_param(mat, name, default, sampler, y):
    return node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, y, parameter_name=name, texture=default,
                sampler_type=sampler)


def finish(mat):
    MEL.layout_material_expressions(mat)
    MEL.recompile_material(mat)
    if not EAL.save_loaded_asset(mat, False):
        raise RuntimeError("머티리얼 저장 실패: " + mat.get_path_name())
    unreal.log("WORLDDRIVE_THIRDPARTY_ASSET " + mat.get_path_name())


def build_surface_master():
    """불투명 PBR: BaseColor × Tint, Normal, ARM(R=AO, G=거칠기, B=금속)."""
    mat = new_material("M_WD_TP_Surface")
    d = tex_param(mat, "BaseColor", TEX[("boulder_01", "D")], unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 0)
    n = tex_param(mat, "Normal", TEX[("boulder_01", "N")], unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 260)
    arm = tex_param(mat, "ARM", TEX[("boulder_01", "ARM")], unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, 520)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -900, -220, parameter_name="Tint",
                default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    col = node(mat, unreal.MaterialExpressionMultiply, -500, 0)
    link(d, "RGB", col, "A")
    link(tint, "", col, "B")
    out(col, "", MP.MP_BASE_COLOR)
    out(n, "RGB", MP.MP_NORMAL)
    out(arm, "R", MP.MP_AMBIENT_OCCLUSION)
    out(arm, "G", MP.MP_ROUGHNESS)
    out(arm, "B", MP.MP_METALLIC)
    finish(mat)
    return mat


def build_foliage_master():
    """잎: 마스크, 양면, 양면 잎 셰이딩(뒤에서 비치는 빛). 불투명도는 별도 텍스처의 R."""
    mat = new_material("M_WD_TP_Foliage")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    mat.set_editor_property("opacity_mask_clip_value", 0.25)
    d = tex_param(mat, "BaseColor", TEX[("searsia_lucida", "D")], unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 0)
    n = tex_param(mat, "Normal", TEX[("searsia_lucida", "N")], unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 260)
    arm = tex_param(mat, "ARM", TEX[("searsia_lucida", "ARM")], unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, 520)
    a = tex_param(mat, "Alpha", TEX[("searsia_lucida", "A")], unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE, 780)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -900, -220, parameter_name="Tint",
                default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    col = node(mat, unreal.MaterialExpressionMultiply, -500, 0)
    link(d, "RGB", col, "A")
    link(tint, "", col, "B")
    # 뒤에서 비치는 빛: 잎 색의 일부 (노란 초록 쪽으로)
    back = node(mat, unreal.MaterialExpressionMultiply, -300, 160)
    link(col, "", back, "A")
    link(node(mat, unreal.MaterialExpressionVectorParameter, -500, 260, parameter_name="Backlight",
              default_value=unreal.LinearColor(0.55, 0.60, 0.25, 1.0)), "", back, "B")
    # 멀리서 잎이 사라지지 않게 불투명도를 조금 키운다 (밉이 낮아지면 마스크 평균이 내려간다)
    op = node(mat, unreal.MaterialExpressionMultiply, -500, 780, const_b=1.6)
    link(a, "R", op, "A")
    out(col, "", MP.MP_BASE_COLOR)
    out(back, "", MP.MP_SUBSURFACE_COLOR)
    out(n, "RGB", MP.MP_NORMAL)
    out(arm, "G", MP.MP_ROUGHNESS)
    out(arm, "R", MP.MP_AMBIENT_OCCLUSION)
    out(op, "", MP.MP_OPACITY_MASK)
    finish(mat)
    return mat


def make_instance(source, asset, suffix, parent, with_alpha):
    name = "MI_%s%s" % (asset, suffix)
    dest = asset_dir(source, asset)
    path = dest + "/" + name
    mi = EAL.load_asset(path) if EAL.does_asset_exist(path) else TOOLS.create_asset(
        name, dest, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if not mi:
        raise RuntimeError("머티리얼 인스턴스 생성 실패: " + path)
    MEL.set_material_instance_parent(mi, parent)
    MEL.set_material_instance_texture_parameter_value(mi, "BaseColor", TEX[(asset, "D")])
    MEL.set_material_instance_texture_parameter_value(mi, "Normal", TEX[(asset, "N")])
    MEL.set_material_instance_texture_parameter_value(mi, "ARM", TEX[(asset, "ARM")])
    if with_alpha:
        MEL.set_material_instance_texture_parameter_value(mi, "Alpha", TEX[(asset, "A")])
    MEL.update_material_instance(mi)
    if not EAL.save_loaded_asset(mi, False):
        raise RuntimeError("머티리얼 인스턴스 저장 실패: " + path)
    unreal.log("WORLDDRIVE_THIRDPARTY_ASSET " + path)
    return mi


# ---------------------------------------------------------------- 메시

def import_gltf(source, asset, filename):
    """glTF 의 메시만 임시 폴더로 임포트하고 만들어진 스태틱 메시들을 돌려준다."""
    src = os.path.join(SRC_ROOT, source, asset, filename)
    if not os.path.isfile(src):
        raise RuntimeError("원본 파일이 없습니다: " + src)
    staging = "%s/_Import_%s" % (ROOT, asset)
    if EAL.does_directory_exist(staging):
        EAL.delete_directory(staging)
    eas = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    pipeline_dir = "/Game/ThirdParty/_Pipeline"
    if EAL.does_directory_exist(pipeline_dir):
        EAL.delete_directory(pipeline_dir)
    pipeline_path = pipeline_dir + "/WDMeshOnly"
    pipeline = eas.duplicate_asset("/Interchange/Pipelines/DefaultAssetsPipeline", pipeline_path)
    if not pipeline:
        raise RuntimeError("Interchange 기본 파이프라인을 복제하지 못했습니다.")
    pipeline.material_pipeline.set_editor_property("import_materials", False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property("import_textures", False)
    pipeline.mesh_pipeline.set_editor_property("import_static_meshes", True)
    pipeline.mesh_pipeline.set_editor_property("import_skeletal_meshes", False)
    pipeline.mesh_pipeline.set_editor_property("combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.DO_NOT_COMBINE)
    pipeline.mesh_pipeline.set_editor_property("collision", False)
    pipeline.mesh_pipeline.set_editor_property("build_nanite", False)
    pipeline.animation_pipeline.set_editor_property("import_animations", False)
    # 노드의 배치 이동(여러 변형을 나란히 늘어놓은 것)을 메시에 굽지 않는다 — 메시마다 원점이 밑동이다.
    pipeline.common_meshes_properties.set_editor_property("bake_meshes", False)
    params = unreal.ImportAssetParameters()
    params.set_editor_property("is_automated", True)
    params.set_editor_property("replace_existing", True)
    params.set_editor_property("override_pipelines", [unreal.SoftObjectPath(pipeline_path + ".WDMeshOnly")])
    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    source_data = unreal.InterchangeManager.create_source_data(src)
    if not manager.import_asset(staging, source_data, params):
        raise RuntimeError("glTF 임포트 실패: " + src)
    meshes = []
    for path in EAL.list_assets(staging, recursive=True, include_folder=False):
        obj = EAL.load_asset(path)
        if isinstance(obj, unreal.StaticMesh):
            meshes.append(obj)
    EAL.delete_directory(pipeline_dir)
    if not meshes:
        raise RuntimeError("glTF 에서 스태틱 메시가 나오지 않았습니다: " + src)
    return staging, meshes


def process_mesh_set(source, asset, filename, foliage_words, lods, wanted, lod0_targets, surface_master, foliage_master):
    dest = asset_dir(source, asset)
    surface = make_instance(source, asset, "", surface_master, False)
    foliage = make_instance(source, asset, "_Foliage", foliage_master, True) if foliage_words else None
    staging, meshes = import_gltf(source, asset, filename)
    # 임포트된 에셋 이름은 glTF 의 메시 이름("Cube.071" 등)이다. 뜻이 있는 것은 노드 이름이므로 그것으로 바꾼다.
    with open(os.path.join(SRC_ROOT, source, asset, filename), "r", encoding="utf-8") as handle:
        gltf = json.load(handle)
    node_of_mesh = {}
    for gltf_node in gltf.get("nodes", []):
        if "mesh" in gltf_node:
            mesh_name = re.sub(r"[^A-Za-z0-9_]", "_", gltf["meshes"][gltf_node["mesh"]].get("name", ""))
            node_of_mesh[mesh_name] = gltf_node.get("name", mesh_name)
    sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    done = 0
    for mesh in sorted(meshes, key=lambda m: m.get_name()):
        # 메시가 하나뿐인 파일은 에셋 이름이 파일 이름으로 나온다 — 에셋 이름을 쓴다.
        base = asset if len(meshes) == 1 else node_of_mesh.get(mesh.get_name(), mesh.get_name())
        for tail in ("_LOD0",):
            if base.endswith(tail):
                base = base[:-len(tail)]
        if wanted and base not in wanted:
            continue
        name = "SM_" + base
        target = dest + "/" + name
        if EAL.does_asset_exist(target):
            EAL.delete_asset(target)
        if not EAL.rename_asset(mesh.get_path_name(), target):
            raise RuntimeError("메시 이동 실패: " + target)
        mesh = EAL.load_asset(target)
        source_tris = mesh.get_num_triangles(0)
        # 재질 슬롯: 이름에 잎 낱말이 있으면 잎 재질, 아니면 불투명
        slots = mesh.get_editor_property("static_materials")
        for index, slot in enumerate(slots):
            slot_name = str(slot.get_editor_property("material_slot_name")).lower()
            is_foliage = foliage is not None and any(word in slot_name for word in foliage_words)
            mesh.set_material(index, foliage if is_foliage else surface)
        sms.remove_collisions_with_notification(mesh, False)
        options = unreal.StaticMeshReductionOptions()
        options.set_editor_property("auto_compute_lod_screen_size", False)
        settings = []
        for lod_index, (percent, screen) in enumerate(lods):
            if lod_index == 0 and base in lod0_targets:
                percent = lod0_targets[base]
            if percent > 1.0:
                percent = min(1.0, float(percent) / max(source_tris, 1))
            entry = unreal.StaticMeshReductionSettings()
            entry.set_editor_property("percent_triangles", percent)
            entry.set_editor_property("screen_size", screen)
            settings.append(entry)
        options.set_editor_property("reduction_settings", settings)
        sms.set_lods_with_notification(mesh, options, True)
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.set_editor_property("enabled", False)
        mesh.set_editor_property("nanite_settings", nanite)
        if not EAL.save_loaded_asset(mesh, False):
            raise RuntimeError("메시 저장 실패: " + target)
        box = mesh.get_bounding_box()
        tris = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
        unreal.log_warning("WORLDDRIVE_THIRDPARTY_ASSET %s 원본 삼각형 %d → LOD %s, 크기 cm (%.0f..%.0f, %.0f..%.0f, %.0f..%.0f), 슬롯 %s" % (
            target, source_tris, tris, box.min.x, box.max.x, box.min.y, box.max.y, box.min.z, box.max.z,
            [str(s.get_editor_property("material_slot_name")) for s in slots]))
        done += 1
    if EAL.does_directory_exist(staging):
        EAL.delete_directory(staging)
    if wanted and done != len(wanted):
        raise RuntimeError("%s: 메시 %d개를 기대했는데 %d개만 나왔습니다." % (asset, len(wanted), done))
    if done == 0:
        raise RuntimeError("%s: 메시가 없습니다." % asset)


def main():
    # 게임 코드가 이 에셋들을 붙든 채로 다시 만들면 에디터가 단언으로 죽는다. 실행 스크립트가 주는 인자가 없으면 거부한다.
    # 낱말 단위로 본다 (C++ 의 FParse::Param 과 같게): 비슷한 이름의 다른 인자가 이 확인만 통과하면 안 된다.
    if "-wdrebuildtrackassets" not in unreal.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError("-WDRebuildTrackAssets 인자가 없습니다. Scripts/mac-import-thirdparty-assets.sh 로 실행하세요.")
    for source, asset, files in TEXTURE_SETS:
        for kind in sorted(files):
            import_texture(source, asset, kind, files[kind])
    surface_master = build_surface_master()
    foliage_master = build_foliage_master()
    for source, asset, filename, foliage_words, lods, wanted, lod0_targets in MESH_SETS:
        process_mesh_set(source, asset, filename, foliage_words, lods, wanted, lod0_targets, surface_master, foliage_master)
    unreal.log_warning("WORLDDRIVE_THIRDPARTY_ASSETS_CREATED " + ROOT)


try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_THIRDPARTY_ASSETS_FAILED " + repr(e))
    raise
