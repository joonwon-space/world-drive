"""테스트 트랙의 텍스처·머티리얼 에셋(/Game/Track)을 재현 가능하게 만든다 (WD-033).

실행: Scripts/mac-create-track-assets.sh
  1) Scripts/Art/gen_track_textures.py 가 Art/Generated/Track/*.png 를 만든다 (실행 스크립트가 먼저 돌린다)
  2) 이 스크립트가 PNG 를 /Game/Track/Textures 로 임포트하고 /Game/Track/Materials 의 머티리얼을 만든다
이 스크립트가 원본이다. 에디터에서 머티리얼을 손으로 고치지 않는다 — 다시 실행하면 그래프를 비우고 새로 짠다.

머티리얼
  M_WD_Track   노면. 월드 좌표로 트랙(직선 + 반원)을 직접 그린다: 아스팔트·실선·점선·연석·자갈·잔디·출발선.
               파라미터(코드가 BeginPlay 에서 넘긴다. 기본값은 ATestTrackActor 의 기본 치수와 같다):
                 TrackOrigin(벡터)  트랙 액터 위치          TrackAxisX(벡터)  트랙 액터의 +X 방향
                 TrackDims(벡터)    R=직선 반길이 G=곡선 반경 B=폭 (cm)
                 TrackOpt(벡터)     R=젖은 정도 G=모드(0 트랙, 1 전부 아스팔트 — 경사로) B=출발 위치 X
                 TrackApron(벡터)   경사로 주변 아스팔트 에이프런: RG=중심 BA=반크기 (트랙 로컬 cm)
  M_WD_Barrier 방호벽 겉모습(프로시저 메시, UV = 길이·단면). 버텍스 색 = 칠 색, 알파 = 칠의 매끈함.
  M_WD_Prop    소품 공용: Color·Metallic·Roughness·Emissive 파라미터 × 버텍스 색.
  M_WD_Terrain 트랙 밖 잔디 지형(월드 정렬) × 버텍스 색.
  M_WD_Ridge   먼 산·절벽 실루엣: 버텍스 색 그대로.
  M_WD_Sea     바다 면.
  M_WD_Sign    출발선 문형 구조물의 간판 (WD-036): 양 끝 체커, 위아래 흰 줄, 가운데 출발 신호등 다섯 개(자체 발광).
               파라미터: Color(바탕색), Aspect(간판의 가로/세로 비), Glow(신호등 밝기). UV 는 간판 한 면이 0~1.
  M_WD_ContactShadow  차 밑 접지 그림자 데칼 (WD-036): 가장자리가 부드러운 둥근 사각형으로 바닥 색을 어둡게 한다.
               파라미터: Strength(가장 어두운 곳의 불투명도).
"""
import os
import unreal

TEX_DIR = "/Game/Track/Textures"
MAT_DIR = "/Game/Track/Materials"
SRC_DIR = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Art", "Generated", "Track")

MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()

# (이름, 종류) — 종류: "mask" 선형 마스크, "normal" 노멀맵
TEXTURES = [
    ("T_WD_Asphalt_D", "mask"), ("T_WD_Asphalt_N", "normal"),
    ("T_WD_Grass_D", "mask"), ("T_WD_Grass_N", "normal"),
    ("T_WD_Gravel_D", "mask"), ("T_WD_Gravel_N", "normal"),
    ("T_WD_Concrete_D", "mask"), ("T_WD_Concrete_N", "normal"),
    ("T_WD_Macro", "mask"), ("T_WD_Water_N", "normal"),
]
TEX = {}


def import_textures():
    for name, kind in TEXTURES:
        src = os.path.join(SRC_DIR, name + ".png")
        if not os.path.isfile(src):
            raise RuntimeError("원본 PNG 가 없습니다 (먼저 gen_track_textures.py): " + src)
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", src)
        task.set_editor_property("destination_path", TEX_DIR)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", False)
        TOOLS.import_asset_tasks([task])
        tex = EAL.load_asset(TEX_DIR + "/" + name)
        if not tex:
            raise RuntimeError("텍스처 임포트 실패: " + name)
        tex.set_editor_property("srgb", False)
        if kind == "normal":
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        else:
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
        if not EAL.save_loaded_asset(tex, False):
            raise RuntimeError("텍스처 저장 실패: " + name)
        TEX[name] = tex


# ---------------------------------------------------------------- 그래프 도우미

class Graph:
    def __init__(self, name, instanced=False):
        path = MAT_DIR + "/" + name
        if EAL.does_asset_exist(path):
            self.mat = EAL.load_asset(path)
            MEL.delete_all_material_expressions(self.mat)
        else:
            self.mat = TOOLS.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
        if not self.mat:
            raise RuntimeError("머티리얼 생성 실패: " + name)
        self.path = path
        self.row = 0
        # 쿠킹된 게임에서는 용도 표시를 자동으로 켤 수 없다 — 인스턴스 메시에 쓰는 것은 여기서 켠다.
        self.mat.set_editor_property("used_with_instanced_static_meshes", instanced)
        # 물리 재질은 지정하지 않는다 (엔진 기본값이 쓰인다 = 예전 그리드 머티리얼과 같다). 기존 에셋을 다시 쓸 때
        # 남아 있을 수 있는 값도 명시적으로 비운다 — 겉모습 에셋이 마찰을 바꾸면 안 된다 (WD033-R2).
        self.mat.set_editor_property("phys_material", None)

    def node(self, cls, **props):
        self.row += 1
        n = MEL.create_material_expression(self.mat, cls, -1600 + (self.row % 6) * 220, (self.row // 6) * 180)
        for k, v in props.items():
            n.set_editor_property(k, v)
        return n

    def link(self, src, dst, dst_pin, src_pin=""):
        if not MEL.connect_material_expressions(src, src_pin, dst, dst_pin):
            raise RuntimeError("%s: 연결 실패 → %s.%s" % (self.path, dst.get_name(), dst_pin))

    def out(self, src, prop, src_pin=""):
        if not MEL.connect_material_property(src, src_pin, prop):
            raise RuntimeError("%s: 출력 연결 실패 %s" % (self.path, prop))

    def scalar(self, name, value):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)

    def vector(self, name, r, g, b, a=0.0):
        return self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name,
                         default_value=unreal.LinearColor(r, g, b, a))

    def const(self, value):
        return self.node(unreal.MaterialExpressionConstant, r=value)

    def const3(self, r, g, b):
        return self.node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(r, g, b, 1.0))

    def binary(self, cls, a, b):
        n = self.node(cls)
        self.link(a, n, "A")
        self.link(b, n, "B")
        return n

    def mul(self, a, b):
        return self.binary(unreal.MaterialExpressionMultiply, a, b)

    def add(self, a, b):
        return self.binary(unreal.MaterialExpressionAdd, a, b)

    def lerp(self, a, b, alpha, alpha_pin=""):
        n = self.node(unreal.MaterialExpressionLinearInterpolate)
        self.link(a, n, "A")
        self.link(b, n, "B")
        self.link(alpha, n, "Alpha", alpha_pin)
        return n

    def mask(self, src, r=False, g=False, b=False, a=False, src_pin=""):
        n = self.node(unreal.MaterialExpressionComponentMask, r=r, g=g, b=b, a=a)
        self.link(src, n, "", src_pin)
        return n

    def world_uv(self, tile_cm):
        """월드 XY 를 tile_cm 마다 한 번 반복하는 UV."""
        wp = self.node(unreal.MaterialExpressionWorldPosition)
        xy = self.mask(wp, r=True, g=True)
        n = self.node(unreal.MaterialExpressionDivide, const_b=float(tile_cm))
        self.link(xy, n, "A")
        return n

    def sample(self, tex_name, uv=None):
        kind = dict(TEXTURES)[tex_name]
        n = self.node(unreal.MaterialExpressionTextureSample, texture=TEX[tex_name],
                      sampler_type=(unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL if kind == "normal"
                                    else unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))
        if uv:
            self.link(uv, n, "UVs")
        return n

    def custom(self, description, code, output_type, inputs, extra_outputs=()):
        n = self.node(unreal.MaterialExpressionCustom)
        n.set_editor_property("description", description)
        n.set_editor_property("output_type", output_type)
        ins = []
        for name in inputs:
            ci = unreal.CustomInput()
            ci.set_editor_property("input_name", name)
            ins.append(ci)
        n.set_editor_property("inputs", ins)
        outs = []
        for name, typ in extra_outputs:
            co = unreal.CustomOutput()
            co.set_editor_property("output_name", name)
            co.set_editor_property("output_type", typ)
            outs.append(co)
        n.set_editor_property("additional_outputs", outs)
        n.set_editor_property("code", code)
        return n

    def finish(self):
        MEL.layout_material_expressions(self.mat)
        MEL.recompile_material(self.mat)
        if not EAL.save_loaded_asset(self.mat, False):
            raise RuntimeError("머티리얼 저장 실패: " + self.path)
        unreal.log("WORLDDRIVE_TRACK_ASSET " + self.path)


F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3
F4 = unreal.CustomMaterialOutputType.CMOT_FLOAT4
MP = unreal.MaterialProperty

# ---------------------------------------------------------------- M_WD_Track

# 트랙 로컬 좌표 P, 중심선을 따라 잰 길이 u, 중심선에서의 부호 있는 거리 s(바깥 +, 안쪽 -).
# 형상은 ATestTrackActor::AddBarrierRing 과 같은 "직선 둘 + 반원 둘" 이다.
TRACK_COORD = r"""
float2 ax = AxisX.xy;
ax = ax / max(length(ax), 1e-4);
float2 P = float2(dot(Rel.xy, ax), dot(Rel.xy, float2(-ax.y, ax.x)));
float L = Dims.x;
float R = Dims.y;
float2 q = float2(max(abs(P.x) - L, 0.0), P.y);
float s = length(q) - R;
float u;
if (abs(P.x) <= L)
{
	u = (P.y < 0.0) ? (P.x + L) : (2.0 * L + 3.14159265 * R + (L - P.x));
}
else if (P.x > 0.0)
{
	u = 2.0 * L + R * atan2(P.x - L, -P.y);
}
else
{
	u = 4.0 * L + 3.14159265 * R + R * atan2(-(P.x + L), P.y);
}
return float4(P.x, P.y, u, s);
"""

# 층을 나눠 색·거칠기를 정한다. 선은 화소가 덮는 폭(fwidth)으로 상자 필터링한다:
# 멀리서 선이 화소보다 가늘어지면 깜빡이지 않고 평균 밝기로 옅어진다.
TRACK_SURFACE = r"""
#define WDBAND(a, b, x, w) saturate((min((b), (x) + 0.5 * (w)) - max((a), (x) - 0.5 * (w))) / (w))
#define WDSTEP(e, x, w) saturate(((x) - (e)) / (w) + 0.5)
float L = Dims.x;
float R = Dims.y;
float HW = Dims.z * 0.5;
float2 P = C.xy;
float u = C.z;
float s = C.w;
float d = abs(s);
float fs = max(fwidth(s), 0.01);
float fu = max(fwidth(u), 0.01);
float fx = max(fwidth(P.x), 0.01);
float wet = Opt.x;
float allAsphalt = step(0.5, Opt.y);

// 화소가 덮는 노면 크기(cm). 멀어질수록(낮은 각도로 볼수록) 잔 무늬를 평균값으로 옅게 한다 —
// 낮은 해 아래에서 잔 무늬가 자글자글한 노이즈(사포)로 보였다 (WD-036).
float foot = length(fwidth(P));
float nearK = 1.0 - saturate((foot - 2.0) / 14.0);

// 재질별 바탕
// 아스팔트: 2 m 타일과 7.3 m 타일을 섞어 같은 무늬가 같은 크기로 이어지는 것을 깬다. 큰 얼룩은 43 m·177 m 두 겹.
float asMix = lerp(AsD.r, AsD2.r, 0.5);
float macro = lerp(0.74, 1.24, Mac.r) * lerp(0.86, 1.14, Mac2.g);
float3 asphalt = float3(0.050, 0.049, 0.048) * lerp(1.0, 0.78 + 0.44 * asMix, nearK) * macro;
// 보수한 자리처럼 보이는 넓고 어두운 판 (177 m 얼룩의 높은 곳)
float repair = smoothstep(0.60, 0.66, Mac2.r) * (1.0 - smoothstep(0.80, 0.86, Mac2.r));
asphalt *= lerp(1.0, 0.80, repair);
float asphaltRough = saturate(lerp(AsD.g, AsD2.g, 0.5) - 0.04 + (Mac.g - 0.5) * 0.22 + (Mac2.g - 0.5) * 0.10 + 0.05 * repair);
float3 gravel = float3(0.285, 0.245, 0.185) * lerp(1.0, 0.5 + 1.0 * GvD.r, 0.4 + 0.6 * nearK) * lerp(0.80, 1.18, Mac.g);
// 잔디: 넓은 색 변화 세 겹 — 짙은 풀 ↔ 밝은 풀(177 m), 마른 풀 얼룩(43 m × 177 m), 흙이 드러난 자리(드물게).
float3 grass = lerp(float3(0.034, 0.070, 0.016), float3(0.105, 0.118, 0.036), saturate(Mac2.r * 1.1 + GrD.b * 0.30 - 0.25));
float dry = saturate((Mac.r * 0.55 + Mac2.g * 0.75 - 0.62) * 3.0);
grass = lerp(grass, float3(0.190, 0.150, 0.058), dry * 0.75);
float bare = saturate((Mac.g * Mac2.b - 0.40) * 6.0);
grass = lerp(grass, float3(0.125, 0.092, 0.060), bare * 0.7);
grass *= lerp(0.80, 1.16, Mac.b);
grass *= lerp(1.0, 0.45 + 1.1 * GrD.r, 0.35 + 0.65 * nearK);
// 잔디깎기 줄무늬 (15 m 마다 번갈아)
float mt = frac(P.x / 3000.0);
float mw = max(fx / 3000.0, 1e-4);
float mow = WDBAND(0.0, 0.5, mt, mw) + WDBAND(1.0, 1.5, mt, mw);
mow = lerp(mow, 0.5, saturate(mw * 2.0 - 0.5));
grass *= lerp(0.93, 1.07, mow);

float3 col = grass;
float rough = saturate(GrD.g);

// 자갈 런오프: 바깥 8 m, 안쪽 4 m. 잔디와의 경계는 얼룩으로 조금 흔든다.
float sg = s + (Mac.g - 0.5) * 90.0;
float gv = saturate(WDBAND(HW + 40.0, HW + 800.0, sg, fs) + WDBAND(-(HW + 400.0), -(HW + 40.0), sg, fs));
col = lerp(col, gravel, gv);
rough = lerp(rough, saturate(GvD.g), gv);

// 방호벽 밑 콘크리트 띠
float cs = WDBAND(HW - 20.0, HW + 40.0, d, fs);
col = lerp(col, float3(0.27, 0.26, 0.245) * (0.7 + 0.6 * AsD.r), cs);
rough = lerp(rough, 0.86, cs);

// 아스팔트: 방호벽 안쪽 면까지, 그리고 경사로 주변 에이프런(모서리가 둥근 사각형)
float2 aq = abs(P - Apron.xy) - Apron.zw + 600.0;
float ad = length(max(aq, 0.0)) + min(max(aq.x, aq.y), 0.0) - 600.0;
float fa = max(fwidth(ad), 0.01);
float apron = 1.0 - WDSTEP(0.0, ad, fa);
float onTrack = 1.0 - WDSTEP(HW - 20.0, d, fs);
float as = max(max(onTrack, apron), allAsphalt);

// 주행선: 타이어가 닦아 더 어둡고 매끈한 띠 + 길게 늘어난 자국
float groove = exp(-(s * s) / (230.0 * 230.0)) * onTrack * (1.0 - allAsphalt);
float marks = saturate((Streak - 0.52) * 3.0) * groove;
// 진행 방향으로 길게 늘어난 옅은 줄 (노면 전체): 포장 이음·물때처럼 보이는 저주파 변화
float3 asp = asphalt * lerp(0.90, 1.07, Streak) * (1.0 - 0.20 * groove) * (1.0 - 0.35 * marks);
float aRough = asphaltRough - 0.13 * groove - 0.06 * marks;
asp *= (1.0 - 0.25 * wet);
aRough *= (1.0 - 0.35 * wet);
col = lerp(col, asp, as);
rough = lerp(rough, aRough, as);

// 칠: 벗겨진 정도를 골재 틈과 얼룩으로 준다
float paintOn = (1.0 - allAsphalt);
float wear = saturate(0.86 + 0.5 * (AsD.b - 0.7) - 0.45 * saturate((Mac.r - 0.62) * 3.0));
float3 white = float3(0.64, 0.64, 0.61) * (0.8 + 0.4 * AsD.r);

float edge = WDBAND(HW - 115.0, HW - 100.0, d, fs);
float total = 4.0 * L + 6.2831853 * R;
float per = total / max(round(total / 900.0), 1.0);
float t = frac(u / per);
float tw = max(fu / per, 1e-4);
float dash = WDBAND(0.0, 0.3333, t, tw) + WDBAND(1.0, 1.3333, t, tw);
dash = lerp(dash, 0.3333, saturate(tw * 2.0 - 0.5));
float center = WDBAND(-7.5, 7.5, s, fs) * dash;

// 출발선(아래 직선): 체커 띠와 그리드 박스
float sx = Opt.z;
float bottom = step(P.y, 0.0) * step(abs(P.x), L);
float lx = P.x - (sx + 600.0);
float chkBand = WDBAND(0.0, 100.0, lx, fx) * WDBAND(-(HW - 115.0), HW - 115.0, s, fs) * bottom;
float2 cc = floor(float2(lx, s + 5000.0) / 50.0);
float chk = fmod(cc.x + cc.y, 2.0);
chk = lerp(chk, 0.5, saturate(max(fx, fs) / 25.0 - 0.5));
float gx = P.x - sx;
float grid = (WDBAND(270.0, 285.0, gx, fx) * WDBAND(-150.0, 150.0, s, fs)
	+ WDBAND(120.0, 285.0, gx, fx) * (WDBAND(-150.0, -138.0, s, fs) + WDBAND(138.0, 150.0, s, fs))) * bottom;

float apronLine = WDBAND(-55.0, -40.0, ad, fa) * (1.0 - onTrack);
float wm = saturate((edge + center + grid) * onTrack + apronLine) * wear * paintOn;
col = lerp(col, white, wm);
rough = lerp(rough, 0.55, wm);

// 연석(곡선과 그 앞뒤 12 m): 2 m 마다 적·백
float curve = WDSTEP(L - 1200.0, abs(P.x), fx);
float ct = frac(u / 400.0);
float cw = max(fu / 400.0, 1e-4);
float red = WDBAND(0.0, 0.5, ct, cw) + WDBAND(1.0, 1.5, ct, cw);
red = lerp(red, 0.5, saturate(cw * 2.0 - 0.5));
float cm = WDBAND(HW - 100.0, HW - 20.0, d, fs) * curve * paintOn * (0.75 + 0.25 * wear);
col = lerp(col, lerp(white, float3(0.46, 0.030, 0.026) * (0.8 + 0.4 * AsD.r), red), cm);
rough = lerp(rough, 0.48, cm);

float km = chkBand * paintOn;
col = lerp(col, lerp(float3(0.025, 0.025, 0.025), white, chk), km);
rough = lerp(rough, 0.5, km);

Rough = saturate(rough);
// 노멀 섞기용: 아스팔트, 자갈, 평평하게(칠·콘크리트 + 노멀 세기 줄이기).
// 아스팔트의 노멀은 가까이서도 32% 만 쓰고, 어떤 표면이든 멀어지면 25% 까지 줄인다 (WD-036: 사포 같은 노이즈 완화).
float keep = lerp(1.0, 0.32, as) * lerp(0.25, 1.0, nearK);
Wts = float3(as, gv * (1.0 - as) * (1.0 - cs), 1.0 - (1.0 - saturate(wm + cm + km + cs * 0.6)) * keep);
#undef WDBAND
#undef WDSTEP
return col;
"""


def build_track():
    g = Graph("M_WD_Track", instanced=True)
    origin = g.vector("TrackOrigin", 0.0, 0.0, 0.0)
    axis = g.vector("TrackAxisX", 1.0, 0.0, 0.0)
    dims = g.vector("TrackDims", 15000.0, 6000.0, 1400.0)
    opt = g.vector("TrackOpt", 0.15, 0.0, -9000.0)
    apron = g.vector("TrackApron", 0.0, -15000.0, 6500.0, 2200.0)

    wp = g.node(unreal.MaterialExpressionWorldPosition)
    rel = g.binary(unreal.MaterialExpressionSubtract, wp, origin)
    coord = g.custom("TrackCoord", TRACK_COORD, F4, ["Rel", "AxisX", "Dims"])
    g.link(rel, coord, "Rel")
    g.link(axis, coord, "AxisX")
    g.link(dims, coord, "Dims")

    # 벡터 파라미터의 4성분(RGBA) 출력은 다섯 번째 핀이다. 알파까지 쓰는 것은 RGB 에 A 를 붙인다.
    def rgba(param):
        n = g.node(unreal.MaterialExpressionAppendVector)
        g.link(param, n, "A")
        g.link(param, n, "B", "A")
        return n

    as_d = g.sample("T_WD_Asphalt_D", g.world_uv(200))
    as_d2 = g.sample("T_WD_Asphalt_D", g.world_uv(730))
    as_n = g.sample("T_WD_Asphalt_N", g.world_uv(200))
    gr_d = g.sample("T_WD_Grass_D", g.world_uv(320))
    gr_n = g.sample("T_WD_Grass_N", g.world_uv(320))
    gv_d = g.sample("T_WD_Gravel_D", g.world_uv(220))
    gv_n = g.sample("T_WD_Gravel_N", g.world_uv(220))
    mac = g.sample("T_WD_Macro", g.world_uv(4300))
    mac2 = g.sample("T_WD_Macro", g.world_uv(17700))
    # 타이어 자국: (u, s) 공간에서 길게 늘여 읽는다
    us = g.mask(coord, b=True, a=True)
    us_uv = g.mul(us, g.node(unreal.MaterialExpressionConstant2Vector, r=1.0 / 9000.0, g=1.0 / 420.0))
    streak = g.sample("T_WD_Macro", us_uv)

    surf = g.custom("TrackSurface", TRACK_SURFACE, F3,
                    ["C", "Dims", "AsD", "AsD2", "GrD", "GvD", "Mac", "Mac2", "Streak", "Opt", "Apron"],
                    [("Rough", F1), ("Wts", F3)])
    g.link(coord, surf, "C")
    g.link(dims, surf, "Dims")
    g.link(as_d, surf, "AsD", "RGB")
    g.link(as_d2, surf, "AsD2", "RGB")
    g.link(gr_d, surf, "GrD", "RGB")
    g.link(gv_d, surf, "GvD", "RGB")
    g.link(mac, surf, "Mac", "RGB")
    g.link(mac2, surf, "Mac2", "RGB")
    g.link(streak, surf, "Streak", "B")
    g.link(opt, surf, "Opt")
    g.link(rgba(apron), surf, "Apron")

    w_asphalt = g.mask(surf, r=True, src_pin="Wts")
    w_gravel = g.mask(surf, g=True, src_pin="Wts")
    w_flat = g.mask(surf, b=True, src_pin="Wts")
    n = g.lerp(gr_n, gv_n, w_gravel)
    g.link(gr_n, n, "A", "RGB")
    g.link(gv_n, n, "B", "RGB")
    n2 = g.lerp(n, as_n, w_asphalt)
    g.link(as_n, n2, "B", "RGB")
    n3 = g.lerp(n2, g.const3(0.0, 0.0, 1.0), w_flat)

    g.out(surf, MP.MP_BASE_COLOR)
    g.out(surf, MP.MP_ROUGHNESS, "Rough")
    g.out(n3, MP.MP_NORMAL)
    g.finish()


# ---------------------------------------------------------------- 나머지

def build_barrier():
    g = Graph("M_WD_Barrier")
    uv = g.node(unreal.MaterialExpressionTextureCoordinate)
    d = g.sample("T_WD_Concrete_D", uv)
    nrm = g.sample("T_WD_Concrete_N", uv)
    vc = g.node(unreal.MaterialExpressionVertexColor)
    lum = g.node(unreal.MaterialExpressionAdd, const_b=0.55)
    g.link(d, lum, "A", "R")
    col = g.node(unreal.MaterialExpressionMultiply)
    g.link(vc, col, "A")
    g.link(lum, col, "B")
    rough = g.node(unreal.MaterialExpressionLinearInterpolate, const_b=0.42)
    g.link(d, rough, "A", "G")
    g.link(vc, rough, "Alpha", "A")
    g.out(col, MP.MP_BASE_COLOR)
    g.out(rough, MP.MP_ROUGHNESS)
    g.out(nrm, MP.MP_NORMAL, "RGB")
    g.finish()


def build_prop():
    g = Graph("M_WD_Prop", instanced=True)
    color = g.vector("Color", 0.5, 0.5, 0.5, 1.0)
    vc = g.node(unreal.MaterialExpressionVertexColor)
    col = g.node(unreal.MaterialExpressionMultiply)
    g.link(color, col, "A")
    g.link(vc, col, "B")
    emissive = g.mul(col, g.scalar("Emissive", 0.0))
    g.out(col, MP.MP_BASE_COLOR)
    g.out(g.scalar("Metallic", 0.0), MP.MP_METALLIC)
    g.out(g.scalar("Roughness", 0.5), MP.MP_ROUGHNESS)
    g.out(emissive, MP.MP_EMISSIVE_COLOR)
    g.finish()


def build_terrain():
    g = Graph("M_WD_Terrain")
    d = g.sample("T_WD_Grass_D", g.world_uv(320))
    nrm = g.sample("T_WD_Grass_N", g.world_uv(320))
    mac = g.sample("T_WD_Macro", g.world_uv(17700))
    mac_near = g.sample("T_WD_Macro", g.world_uv(4300))
    base = g.lerp(g.const3(0.034, 0.070, 0.016), g.const3(0.105, 0.118, 0.036), mac, "R")
    # 마른 풀 얼룩 (WD-036): 43 m 얼룩과 177 m 얼룩이 함께 높은 곳 — 평평한 단색 초원을 깬다
    dry = g.custom("DryGrass", "return saturate((Near.r * 0.55 + Far.g * 0.75 - 0.62) * 3.0) * 0.75;", F1, ["Near", "Far"])
    g.link(mac_near, dry, "Near", "RGB")
    g.link(mac, dry, "Far", "RGB")
    base = g.lerp(base, g.const3(0.190, 0.150, 0.058), dry)
    lum = g.node(unreal.MaterialExpressionAdd, const_b=0.45)
    g.link(d, lum, "A", "R")
    shade = g.node(unreal.MaterialExpressionAdd, const_b=0.6)
    g.link(mac_near, shade, "A", "G")
    col = g.mul(g.mul(base, lum), shade)
    vc = g.node(unreal.MaterialExpressionVertexColor)
    tinted = g.node(unreal.MaterialExpressionMultiply)
    g.link(col, tinted, "A")
    g.link(vc, tinted, "B")
    g.out(tinted, MP.MP_BASE_COLOR)
    g.out(d, MP.MP_ROUGHNESS, "G")
    g.out(nrm, MP.MP_NORMAL, "RGB")
    g.finish()


def build_ridge():
    g = Graph("M_WD_Ridge")
    vc = g.node(unreal.MaterialExpressionVertexColor)
    g.out(vc, MP.MP_BASE_COLOR)
    g.out(g.const(1.0), MP.MP_ROUGHNESS)
    g.out(g.const(0.1), MP.MP_SPECULAR)
    g.finish()


def build_sea():
    g = Graph("M_WD_Sea")

    def waves(tile_cm, speed_x, speed_y):
        pan = g.node(unreal.MaterialExpressionPanner, speed_x=speed_x, speed_y=speed_y)
        g.link(g.world_uv(tile_cm), pan, "Coordinate")
        return g.sample("T_WD_Water_N", pan)
    a = waves(2600, 0.010, 0.004)
    b = waves(900, -0.013, 0.009)
    n = g.node(unreal.MaterialExpressionAdd)
    g.link(a, n, "A", "RGB")
    g.link(b, n, "B", "RGB")
    # 두 노멀의 합을 평평한 쪽으로 눌러 잔물결만 남긴다
    flat = g.mul(n, g.const3(0.35, 0.35, 0.5))
    g.out(g.vector("Color", 0.006, 0.030, 0.040), MP.MP_BASE_COLOR)
    g.out(g.scalar("Roughness", 0.14), MP.MP_ROUGHNESS)
    g.out(flat, MP.MP_NORMAL)
    g.finish()


SIGN_CODE = r"""
float2 uv = UV;
float3 white = float3(0.72, 0.72, 0.69);
float ends = saturate(step(uv.x, 0.11) + step(0.89, uv.x));
float2 cell = floor(float2(uv.x * Aspect * 4.0, uv.y * 4.0));
float chk = fmod(cell.x + cell.y, 2.0);
float3 col = lerp(Color, lerp(float3(0.02, 0.02, 0.022), white, chk), ends);
float edge = saturate(step(uv.y, 0.08) + step(0.92, uv.y)) * (1.0 - ends);
col = lerp(col, white, edge);
// 가운데 신호등: 간판 높이를 1 로 본 좌표
float2 p = float2((uv.x - 0.5) * Aspect, uv.y - 0.5);
float housing = step(abs(p.x), 2.45) * step(abs(p.y), 0.36);
float lights = 0.0;
for (int i = -2; i <= 2; ++i)
{
	lights = max(lights, 1.0 - smoothstep(0.20, 0.25, length(p - float2(i * 0.92, 0.0))));
}
col = lerp(col, float3(0.012, 0.012, 0.014), housing);
col = lerp(col, float3(0.30, 0.006, 0.004), lights);
Emis = float3(1.0, 0.018, 0.008) * lights * Glow;
Rough = lerp(0.42, 0.25, housing);
return col;
"""


def build_sign():
    g = Graph("M_WD_Sign")
    uv = g.node(unreal.MaterialExpressionTextureCoordinate)
    color = g.vector("Color", 0.012, 0.085, 0.105, 1.0)
    n = g.custom("Sign", SIGN_CODE, F3, ["UV", "Color", "Aspect", "Glow"], [("Emis", F3), ("Rough", F1)])
    g.link(uv, n, "UV")
    g.link(color, n, "Color")
    g.link(g.scalar("Aspect", 9.0), n, "Aspect")
    g.link(g.scalar("Glow", 3.0), n, "Glow")
    g.out(n, MP.MP_BASE_COLOR)
    g.out(n, MP.MP_EMISSIVE_COLOR, "Emis")
    g.out(n, MP.MP_ROUGHNESS, "Rough")
    g.finish()


def build_contact_shadow():
    g = Graph("M_WD_ContactShadow")
    g.mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    g.mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    uv = g.node(unreal.MaterialExpressionTextureCoordinate)
    # 데칼 UV(0~1)의 가운데가 차 중심. 둥근 사각형(4제곱 놈)으로 가장자리 35% 를 부드럽게 푼다.
    n = g.custom("ContactShadow", r"""
float2 p = abs(UV * 2.0 - 1.0);
float d = pow(pow(p.x, 4.0) + pow(p.y, 4.0), 0.25);
float a = 1.0 - smoothstep(0.55, 1.0, d);
return a * a * Strength;
""", F1, ["UV", "Strength"])
    g.link(uv, n, "UV")
    g.link(g.scalar("Strength", 0.75), n, "Strength")
    g.out(g.const3(0.0, 0.0, 0.0), MP.MP_BASE_COLOR)
    g.out(n, MP.MP_OPACITY)
    g.finish()


def main():
    # 게임 코드가 이 에셋들을 붙든 채로 그래프를 비우면 에디터가 단언(!IsRooted)으로 죽고 멈춘 채 남는다.
    # 실행 스크립트가 주는 인자가 없으면 아무것도 건드리지 않고 끝낸다.
    if "-wdrebuildtrackassets" not in unreal.SystemLibrary.get_command_line().lower():
        raise RuntimeError("-WDRebuildTrackAssets 인자가 없습니다. Scripts/mac-create-track-assets.sh 로 실행하세요.")
    import_textures()
    build_track()
    build_barrier()
    build_prop()
    build_terrain()
    build_ridge()
    build_sea()
    build_sign()
    build_contact_shadow()
    unreal.log_warning("WORLDDRIVE_TRACK_ASSETS_CREATED " + MAT_DIR)


try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_TRACK_ASSETS_FAILED " + repr(e))
    raise
