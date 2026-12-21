"""테스트 트랙 맵(/Game/Maps/TestTrack)을 재현 가능하게 생성한다.

실행: Scripts/mac-create-map.sh  (또는 Windows: Scripts\\win-create-map.bat)
기존 맵 파일은 실행 스크립트가 먼저 지운다. 맵 내용은 이 스크립트가 원본이다.
"""
import unreal

MAP_PATH = "/Game/Maps/TestTrack"

LEVELS = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
ACTORS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

def spawn(cls, location=(0, 0, 0), rotation=(0, 0, 0), label=None):
    actor = ACTORS.spawn_actor_from_class(
        cls, unreal.Vector(*location), unreal.Rotator(*rotation))
    if label:
        actor.set_actor_label(label)
    return actor

def main():
    if not LEVELS.new_level(MAP_PATH):
        raise RuntimeError("맵 생성 실패: " + MAP_PATH)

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

    if not LEVELS.save_current_level():
        raise RuntimeError("맵 저장 실패")
    unreal.log_warning("WORLDDRIVE_MAP_CREATED " + MAP_PATH)

try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_MAP_FAILED " + repr(e))
    raise
