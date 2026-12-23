"""테스트 트랙 맵(/Game/Maps/TestTrack)을 재현 가능하게 생성한다.

실행: Scripts/mac-create-map.sh  (또는 Windows: Scripts\\win-create-map.bat)
맵 내용은 이 스크립트가 원본이다.
기존 맵 파일을 먼저 지우지 않는다 (WD-002, CR-01): 이름 없는 새 맵을 메모리에 만들고,
모든 액터를 놓은 뒤 마지막 저장에서만 기존 파일을 바꾼다. 중간에 실패하면 기존 파일은 그대로다.
(실행 스크립트는 그와 별개로 실행 전 사본을 Saved/Backup/Maps 에 남기고 실패 시 되돌린다.)

조명·하늘·후처리 (WD-032, 설계 Saved/Evidence/PRODUCT-002/art-direction.md 2.1·2.4·2.5):
"해 질 녘, 태평양 절벽 위의 주행 시험장" — 태양 고도 13° 의 3/4 역광, 층진 구름, 해안 헤이즈, 주황 대 청록 색 보정.
이 액터들은 실제 지도(Google 3D Tiles) 모드도 그대로 쓴다 (같은 맵 위에 타일셋을 스폰한다).
노출 값은 EV100 단위다 — Config/DefaultEngine.ini 의 r.DefaultFeature.AutoExposure.ExtendDefaultLuminanceRange=True 와 짝이다.
품질 단계가 끄고 켜는 것(구름 그림자, 볼류메트릭 안개, 그레인, 거리장 그림자)은 여기서 켜 두고
Config/DefaultGame.ini [WorldDrive.Graphics.*] 의 콘솔 변수가 단계별로 끈다.

톤 재조정 (WD-036, 근거 Saved/Evidence/WD-033/screen-review.md): 그늘 채움(스카이라이트 2.2·아래 반구 0.17·로컬 노출 그늘 0.6),
하이라이트 억제(라이트 샤프트 블룸 끔·미 산란 0.0045·안개 태양 쪽 휘도 절반·블룸 0.25·로컬 노출 하이라이트 0.72),
노출 범위 0.0~2.6 EV100, 렌즈 플레어 끔, 모션 블러 0.15.
"""
import unreal

MAP_PATH = "/Game/Maps/TestTrack"

ACTORS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

# 태양: 고도 13°, 빛이 향하는 방위 150° — 출발 직선(+X 진행)에서 보면 왼쪽 앞에서 들어오는 역광.
# 실제 지도에서도 같은 값이다. 실제 지도용 프리셋(고도 22~28°, 실제 서남서 방위)은 설계 2.11, 미착수.
SUN_PITCH_DEG = -13.0
SUN_YAW_DEG = 150.0
SUN_INTENSITY_LUX = 8.0

# 노출 범위 (EV100). 완전 고정이 아니라 좁은 범위: 장면이 바뀌어도 출렁이지 않고, 실제 지도의 밝은 건물에서도 버틴다.
# 값은 mac-capture.sh 스크린샷을 보며 맞췄다 (WD-032, WD-036).
# WD-036: 범위를 위아래로 조금 넓혔다 — 해를 등진 장면(곡선·근접)은 더 밝게, 해를 마주 본 장면은 더 어둡게 잡힌다.
#   (0.5~2.0 에서는 해를 등진 장면의 그늘이 검은 덩어리였고 해 주변은 하얗게 날아갔다 — Saved/Evidence/WD-033/screen-review.md)
EXPOSURE_MIN_EV100 = 0.0
EXPOSURE_MAX_EV100 = 2.6
EXPOSURE_BIAS = 0.2

def spawn(cls, location=(0, 0, 0), rotation=(0, 0, 0), label=None):
    actor = ACTORS.spawn_actor_from_class(
        cls, unreal.Vector(*location), unreal.Rotator(*rotation))
    if not actor:
        raise RuntimeError("액터 스폰 실패: " + str(cls))
    if label:
        actor.set_actor_label(label)
    return actor

def setp(obj, **props):
    """프로퍼티를 넣고 다시 읽어 확인한다. 이름이 틀리면 예외 → 맵을 저장하지 않는다(기존 맵 유지)."""
    for name, value in props.items():
        obj.set_editor_property(name, value)
        obj.get_editor_property(name)

def component(actor, cls):
    comp = actor.get_component_by_class(cls)
    if not comp:
        raise RuntimeError("컴포넌트 없음: " + str(cls))
    return comp

def spawn_sun():
    # Rotator(roll, pitch, yaw)
    sun = spawn(unreal.DirectionalLight, (0, 0, 1000), (0, SUN_PITCH_DEG, SUN_YAW_DEG), "Sun")
    sun.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    comp = component(sun, unreal.DirectionalLightComponent)
    setp(comp,
         atmosphere_sun_light=True,          # 색은 SkyAtmosphere 가 고도에 맞춰 호박색으로 만든다 (light_color 는 흰색 그대로)
         intensity=SUN_INTENSITY_LUX,
         # 그림자: 캐스케이드 200 m (품질 단계의 r.Shadow.DistanceScale 이 120~250 m 로 조절), 그 밖은 거리장 그림자 1.5 km
         dynamic_shadow_distance_movable_light=20000.0,
         dynamic_shadow_cascades=4,
         cascade_distribution_exponent=2.5,
         use_ray_traced_distance_field_shadows=True,
         distance_field_shadow_distance=150000.0,
         contact_shadow_length=0.03,         # 바퀴 접지감 (화면 공간)
         light_source_angle=1.2,             # 긴 그림자의 가장자리를 조금 부드럽게
         # 구름이 땅과 대기에 그림자를 드리운다 (낮음 단계는 r.VolumetricCloud.ShadowMap=0 으로 끈다)
         cast_cloud_shadows=True,
         cloud_shadow_strength=0.6,
         # 낮은 태양의 빛 번짐(라이트 샤프트 블룸)은 끈다 (WD-036): 해 주변이 넓게 하얗게 날아가는 원인 중 하나였다.
         enable_light_shaft_bloom=False)
    return sun

def spawn_sky():
    atmosphere = spawn(unreal.SkyAtmosphere, label="SkyAtmosphere")
    setp(component(atmosphere, unreal.SkyAtmosphereComponent),
         mie_scattering_scale=0.0045,                   # 해안 헤이즈 (엔진 기본 0.003996). 0.006 은 해 주변 하늘이 넓게 하얗게 날아갔다 (WD-036)
         aerial_pespective_view_distance_scale=1.5,     # 1 km 안쪽에서도 대기 원근이 보이게 (엔진 프로퍼티 이름의 오타 그대로)
         multi_scattering_factor=1.0)

    # 볼류메트릭 구름: 머티리얼은 엔진 기본(m_SimpleVolumetricCloud_Inst)을 그대로 쓴다. 높고 얇은 층 — 낮은 태양에 밑면이 물든다.
    cloud = spawn(unreal.VolumetricCloud, label="VolumetricCloud")
    setp(component(cloud, unreal.VolumetricCloudComponent),
         layer_bottom_altitude=4.0,   # km
         layer_height=6.0,            # km
         tracing_max_distance=30.0,   # km
         view_sample_count_scale=1.0,   # 단계별 상한은 r.VolumetricCloud.ViewRaySampleMaxCount (DefaultGame.ini) 가 준다
         shadow_view_sample_count_scale=0.5)

    sky = spawn(unreal.SkyLight, (0, 0, 500), label="SkyLight")
    sky.root_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    setp(component(sky, unreal.SkyLightComponent),
         real_time_capture=True,      # 구름·대기가 주변광과 반사에 들어간다
         intensity=2.2,               # 1.0 은 그늘이 검게 죽었고 1.8 도 근접·곡선 장면의 그늘이 덩어리였다 (WD-036)
         # 아래 반구: 검정 대신 어두운 따뜻한 회색 — 땅에서 올라오는 빛 (벽의 그늘 면이 새까맣지 않게)
         lower_hemisphere_is_black=False,
         lower_hemisphere_color=unreal.LinearColor(0.17, 0.15, 0.13, 1.0),   # 0.08 → 0.17: 차체 아랫면·그늘 면을 채운다 (WD-036)
         cloud_ambient_occlusion=False,
         # 거리장 AO (r.DistanceFieldAO, 중간 단계 이상)
         occlusion_max_distance=800.0,
         min_occlusion=0.45)          # 거리장 AO 가 가장 어두워도 하늘빛의 45% 는 남긴다 (0.3 은 벽 밑이 검었다)

def spawn_fog():
    fog = spawn(unreal.ExponentialHeightFog, label="HeightFog")
    setp(component(fog, unreal.ExponentialHeightFogComponent),
         fog_density=0.006,
         fog_height_falloff=0.08,
         start_distance=5000.0,                              # 50 m 안은 맑게
         fog_inscattering_luminance=unreal.LinearColor(0.0, 0.0, 0.0, 1.0),  # 색은 SkyAtmosphere 가 준다
         directional_inscattering_exponent=16.0,             # 태양 쪽 안개가 빛난다 (좁게 — 8 은 화면 절반이 하얗게 떴다)
         directional_inscattering_start_distance=15000.0,
         directional_inscattering_luminance=unreal.LinearColor(0.12, 0.11, 0.07, 1.0),  # 엔진 기본 (0.25,0.25,0.125) 의 절반 — 해 쪽 과노출 억제 (WD-036)
         fog_max_opacity=0.85,
         # 볼류메트릭 안개는 켜 두고 r.VolumetricFog 로 단계가 고른다 (높음만 1, 기본 0 — DefaultEngine.ini [SystemSettings])
         enable_volumetric_fog=True)

def color4(r, g, b, a=1.0):
    return unreal.Vector4(r, g, b, a)

def spawn_post_process():
    volume = spawn(unreal.PostProcessVolume, label="PostProcess")
    setp(volume, unbound=True, priority=0.0)
    s = volume.get_editor_property("settings")
    values = dict(
        # 노출: 좁은 범위의 자동 노출 (EV100)
        auto_exposure_method=unreal.AutoExposureMethod.AEM_HISTOGRAM,
        auto_exposure_min_brightness=EXPOSURE_MIN_EV100,
        auto_exposure_max_brightness=EXPOSURE_MAX_EV100,
        auto_exposure_bias=EXPOSURE_BIAS,
        auto_exposure_speed_up=2.0,
        auto_exposure_speed_down=1.0,
        # 로컬 노출: 역광에서 차의 그늘 면이 죽지 않게 (엔진 차량 템플릿과 같은 값)
        # WD-036: 0.8/0.8 → 0.72/0.6. 낮을수록 밝은 곳은 눌리고 그늘은 들린다 (한 화면 안의 밝기 차를 줄인다).
        local_exposure_highlight_contrast_scale=0.72,
        local_exposure_shadow_contrast_scale=0.6,
        # 블룸: 표준 방식 (컨볼루션은 비싸다)
        bloom_method=unreal.BloomMethod.BM_SOG,
        bloom_intensity=0.25,
        bloom_threshold=-1.0,
        # 렌즈 플레어는 끈다 (WD-036): 엔진의 화면 공간 플레어는 해 위치와 무관해 보이는 원형 고스트를 차 뒤에 박아 놓았다.
        # 그레인: 낮음 단계는 r.FilmGrain=0 으로 끈다
        lens_flare_intensity=0.0,
        film_grain_intensity=0.08,
        # 색 보정: 주황(빛) 대 청록(그림자)
        white_temp=6200.0,
        color_saturation=color4(1.10, 1.10, 1.10),      # 그늘을 들면서 빠진 색을 조금 돌려준다 (WD-036)
        color_contrast=color4(1.05, 1.05, 1.05),   # 1.08 은 그늘을 더 눌렀다 (WD-036)
        color_gain_shadows=color4(0.95, 1.0, 1.05),
        color_gain_highlights=color4(1.05, 1.0, 0.94),
        film_toe=0.5,                   # 0.6 → 0.5: 어두운 쪽 톤 커브를 풀어 그늘의 계조를 살린다 (WD-036)
        film_slope=0.9,
        vignette_intensity=0.3,
        scene_fringe_intensity=0.0,     # 색수차 없음
        # 모션 블러: 끄지 않고 약하게 (엔진 기본 0.5 / 5%). 취향 항목 — 사람이 본 뒤 조정
        # WD-036: 0.3 / 2.5% → 0.15 / 1.5%. 60 km/h 에서 노면이 가로로 지저분하게 번졌다.
        motion_blur_amount=0.15,
        motion_blur_max=1.5,
        motion_blur_target_fps=60,
        # 화면 공간 AO: 거리장 AO 가 못 잡는 작은 틈
        ambient_occlusion_intensity=0.6,
        ambient_occlusion_radius=80.0,
    )
    for name, value in values.items():
        s.set_editor_property("override_" + name, True)
        s.set_editor_property(name, value)
    # 전역 조명·반사 방식은 여기서 정하지 않는다 — 품질 단계(콘솔 변수)가 정한다.
    volume.set_editor_property("settings", s)
    check = volume.get_editor_property("settings")
    if abs(check.get_editor_property("vignette_intensity") - 0.3) > 1e-4 or not check.get_editor_property("override_vignette_intensity"):
        raise RuntimeError("PostProcessVolume 설정이 들어가지 않았습니다")

def main():
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not world:
        raise RuntimeError("새 맵 생성 실패")

    spawn(unreal.TestTrackActor, label="TestTrack")

    # 조명: 태양 + 대기 + 구름 + 하늘빛 + 안개 + 후처리 (모두 엔진 기본 액터)
    spawn_sun()
    spawn_sky()
    spawn_fog()
    spawn_post_process()

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, MAP_PATH):
        raise RuntimeError("맵 저장 실패: " + MAP_PATH)
    unreal.log_warning("WORLDDRIVE_MAP_CREATED " + MAP_PATH)

try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_MAP_FAILED " + repr(e))
    raise
