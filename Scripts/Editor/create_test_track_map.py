"""테스트 트랙 맵(/Game/Maps/TestTrack)을 재현 가능하게 생성한다.

실행: Scripts/mac-create-map.sh  (또는 Windows: Scripts\\win-create-map.bat)
맵 내용은 이 스크립트가 원본이다.
기존 맵 파일을 먼저 지우지 않는다 (WD-002, CR-01): 이름 없는 새 맵을 메모리에 만들고,
모든 액터를 놓은 뒤 마지막 저장에서만 기존 파일을 바꾼다. 중간에 실패하면 기존 파일은 그대로다.
(실행 스크립트는 그와 별개로 실행 전 사본을 Saved/Backup/Maps 에 남기고 실패 시 되돌린다.)
"""
import unreal

MAP_PATH = "/Game/Maps/TestTrack"

ACTORS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

def spawn(cls, location=(0, 0, 0), rotation=(0, 0, 0), label=None):
    actor = ACTORS.spawn_actor_from_class(
        cls, unreal.Vector(*location), unreal.Rotator(*rotation))
    if label:
        actor.set_actor_label(label)
    return actor

def main():
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not world:
        raise RuntimeError("새 맵 생성 실패")

    spawn(unreal.TestTrackActor, label="TestTrack")

    # 조명: 대기 + 태양 + 하늘빛 + 안개 (모두 엔진 기본 액터)
    sun = spawn(unreal.DirectionalLight, (0, 0, 1000), (0, -40, -60), "Sun")
    sun_comp = sun.get_component_by_class(unreal.DirectionalLightComponent)
    sun_comp.set_editor_property("atmosphere_sun_light", True)
    sun_comp.set_editor_property("intensity", 10.0)
    sun.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)

    spawn(unreal.SkyAtmosphere, label="SkyAtmosphere")

    sky = spawn(unreal.SkyLight, (0, 0, 500), label="SkyLight")
    sky.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky_comp = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_comp.set_editor_property("real_time_capture", True)

    spawn(unreal.ExponentialHeightFog, label="HeightFog")

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, MAP_PATH):
        raise RuntimeError("맵 저장 실패: " + MAP_PATH)
    unreal.log_warning("WORLDDRIVE_MAP_CREATED " + MAP_PATH)

try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_MAP_FAILED " + repr(e))
    raise
