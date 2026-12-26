"""직접 만든 거리 견본(WD-076)의 머티리얼(/Game/Street/Materials)을 재현 가능하게 만든다.

실행: Scripts/mac-create-street-assets.sh  (에디터 Python 을 직접 돌리지 않는다 — 인자가 없으면 거부한다)
이 스크립트가 원본이다. 새로 내려받는 것은 없다: 텍스처는 저장소에 이미 있는 CC0 (Art/ThirdParty/MANIFEST.md)와
연습 코스용으로 직접 만든 T_WD_Macro 뿐이고, 나머지 무늬(벽돌·판석·줄눈·실내)는 셰이더가 계산한다.

벽·연석·보도는 UV 를 쓰지 않고 면의 접선(T·B)에 월드 좌표를 투영한다 — 모듈을 이어 붙여도 무늬가 끊기지 않고,
도로가 북서로 45도 기울어 있어도 늘어나지 않는다. 메시의 접선은 StreetSampleMeshes.cpp 가 넣는다.

인스턴스별 값(PerInstanceCustomData, 순서는 StreetSampleMeshes.h 의 EStreetCustomData 와 같다):
  0-2 벽 색   3 벽 종류(0 스터코 1 벽돌 2 판석 3 세로 판)   4 땅 높이(월드 cm)   5-7 테두리 색   8-10 창틀·금속 색   11 씨앗   12 실내(0 집·사무실, 1 가게)
"""
import unreal

MAT_DIR = "/Game/Street/Materials"
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3
ST = unreal.MaterialSamplerType

TEXTURES = {
    "As_D": ("/Game/ThirdParty/PolyHaven/asphalt_track/T_asphalt_track_D", ST.SAMPLERTYPE_COLOR),
    "As_N": ("/Game/ThirdParty/PolyHaven/asphalt_track/T_asphalt_track_N", ST.SAMPLERTYPE_NORMAL),
    "As_M": ("/Game/ThirdParty/PolyHaven/asphalt_track/T_asphalt_track_ARM", ST.SAMPLERTYPE_MASKS),
    "Co_D": ("/Game/ThirdParty/PolyHaven/concrete_wall_007/T_concrete_wall_007_D", ST.SAMPLERTYPE_COLOR),
    "Co_N": ("/Game/ThirdParty/PolyHaven/concrete_wall_007/T_concrete_wall_007_N", ST.SAMPLERTYPE_NORMAL),
    "Co_M": ("/Game/ThirdParty/PolyHaven/concrete_wall_007/T_concrete_wall_007_ARM", ST.SAMPLERTYPE_MASKS),
    "Ro_D": ("/Game/ThirdParty/PolyHaven/corrugated_iron_03/T_corrugated_iron_03_D", ST.SAMPLERTYPE_COLOR),
    "Ro_N": ("/Game/ThirdParty/PolyHaven/corrugated_iron_03/T_corrugated_iron_03_N", ST.SAMPLERTYPE_NORMAL),
    "Gr_D": ("/Game/ThirdParty/ambientCG/Grass005/T_Grass005_D", ST.SAMPLERTYPE_COLOR),
    "Gr_N": ("/Game/ThirdParty/ambientCG/Grass005/T_Grass005_N", ST.SAMPLERTYPE_NORMAL),
    "Macro": ("/Game/Track/Textures/T_WD_Macro", ST.SAMPLERTYPE_MASKS),
}
TEX = {}


class Graph:
    def __init__(self, name, instanced=True):
        self.path = MAT_DIR + "/" + name
        if EAL.does_asset_exist(self.path):
            self.mat = EAL.load_asset(self.path)
            MEL.delete_all_material_expressions(self.mat)
        else:
            self.mat = TOOLS.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
        if not self.mat:
            raise RuntimeError("머티리얼 생성 실패: " + name)
        self.mat.set_editor_property("used_with_instanced_static_meshes", instanced)
        self.mat.set_editor_property("phys_material", None)
        self.row = 0

    def node(self, cls, **props):
        self.row += 1
        n = MEL.create_material_expression(self.mat, cls, -1600 + (self.row % 6) * 220, (self.row // 6) * 180)
        for k, v in props.items():
            n.set_editor_property(k, v)
        return n

    def link(self, src, dst, pin, src_pin=""):
        if not MEL.connect_material_expressions(src, src_pin, dst, pin):
            raise RuntimeError("%s: 연결 실패 → %s" % (self.path, pin))

    def out(self, src, prop, src_pin=""):
        if not MEL.connect_material_property(src, src_pin, prop):
            raise RuntimeError("%s: 출력 연결 실패 %s" % (self.path, prop))

    def scalar(self, name, value):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)

    def const(self, value):
        return self.node(unreal.MaterialExpressionConstant, r=value)

    def tex(self, key):
        return self.node(unreal.MaterialExpressionTextureObject, texture=TEX[key], sampler_type=TEXTURES[key][1])

    def vs(self, src):
        """정점에서만 읽을 수 있는 값(인스턴스별 값)을 화소로 넘긴다."""
        n = self.node(unreal.MaterialExpressionVertexInterpolator)
        self.link(src, n, "")
        return n

    def data1(self, index, default):
        return self.vs(self.node(unreal.MaterialExpressionPerInstanceCustomData, data_index=index, const_default_value=default))

    def data3(self, index, default):
        return self.vs(self.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=index,
                                 const_default_value=unreal.LinearColor(default[0], default[1], default[2], 1.0)))

    def custom(self, code, inputs, outputs, typ=F3):
        """inputs: {이름: 노드 또는 (노드, 핀)}, outputs: [(이름, 종류)]"""
        n = self.node(unreal.MaterialExpressionCustom)
        n.set_editor_property("output_type", typ)
        ins = []
        for name in inputs:
            ci = unreal.CustomInput()
            ci.set_editor_property("input_name", name)
            ins.append(ci)
        n.set_editor_property("inputs", ins)
        outs = []
        for name, t in outputs:
            co = unreal.CustomOutput()
            co.set_editor_property("output_name", name)
            co.set_editor_property("output_type", t)
            outs.append(co)
        n.set_editor_property("additional_outputs", outs)
        n.set_editor_property("code", COMMON + code)
        for name, src in inputs.items():
            if isinstance(src, tuple):
                self.link(src[0], n, name, src[1])
            else:
                self.link(src, n, name)
        return n

    def wp(self):
        return self.node(unreal.MaterialExpressionWorldPosition)

    def vc(self):
        return self.node(unreal.MaterialExpressionVertexColor)

    def uv(self, index=0):
        return self.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=index)

    def finish(self):
        MEL.layout_material_expressions(self.mat)
        MEL.recompile_material(self.mat)
        if not EAL.save_loaded_asset(self.mat, False):
            raise RuntimeError("머티리얼 저장 실패: " + self.path)
        unreal.log("WORLDDRIVE_STREET_ASSET " + self.path)


# 커스텀 노드 안에서는 함수를 정의할 수 없다 — 구조체 안에 넣는다 (HLSL 의 지역 구조체).
COMMON = r"""
struct FH
{
	float H1(float2 p) { p = frac(p * float2(0.1031, 0.1030) + 0.137); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * (p.x + 0.731)); }
	float Noise(float2 p)
	{
		float2 i = floor(p); float2 f = p - i; f = f * f * (3.0 - 2.0 * f);
		return lerp(lerp(H1(i), H1(i + float2(1, 0)), f.x), lerp(H1(i + float2(0, 1)), H1(i + float2(1, 1)), f.x), f.y);
	}
	float Box(float x, float a, float b, float w) { return saturate((min(b, x + 0.5 * w) - max(a, x - 0.5 * w)) / w); }
};
FH H;
"""

# ---------------------------------------------------------------- 노면. UV0 = (진행거리 m, 도로 중심선에서의 거리 m), 버텍스 색 R = 차로 무늬를 쓸지, G = 차로 폭/10

ASPHALT = r"""
float2 st = UV;
float foot = length(fwidth(WP.xy));
float nearK = 1.0 - saturate((foot - 1.5) / 14.0);
float2 w = WP.xy;
float3 a = Texture2DSample(TA, TASampler, w / 210.0).rgb;
float3 b = Texture2DSample(TA, TASampler, float2(w.y, -w.x) / 730.0).rgb;
float3 m = Texture2DSample(TM, TMSampler, w / 210.0).rgb;
float3 mac = Texture2DSample(TG, TGSampler, w / 4300.0).rgb;
float3 mac2 = Texture2DSample(TG, TGSampler, w / 1100.0 + 0.37).rgb;
float lum = dot(lerp(a, b, 0.4), float3(0.333, 0.334, 0.333)) / 0.155;
lum = lerp(1.0, lum, 0.35 + 0.65 * nearK);
// 햇볕에 바랜 도시 아스팔트
float3 col = float3(0.118, 0.115, 0.110) * lum * lerp(0.84, 1.14, mac.r) * lerp(0.92, 1.08, mac2.g);
float rough = 0.84 + (m.g - 0.5) * 0.25;
// 바퀴가 지나는 자리(매끈하고 조금 밝다)와 차로 가운데의 기름 띠(어둡다)
float lane = VC.r;
float lw = max(VC.g * 10.0, 2.0);
float x = frac(abs(st.y) / lw) * lw - 0.5 * lw;
float wheel = exp(-pow((abs(x) - 0.80) / 0.32, 2.0)) * lane;
float oil = exp(-pow(x / 0.34, 2.0)) * lane * (0.35 + 0.65 * H.Noise(float2(st.x * 0.35, floor(abs(st.y) / lw) * 7.0 + (st.y > 0 ? 3.0 : 0.0))));
col *= 1.0 + 0.07 * wheel - 0.24 * oil;
rough -= 0.10 * wheel + 0.06 * oil;
// 굴착 뒤 메운 네모 자국: 칸마다 하나씩, 넷에 하나꼴
float2 cellSize = float2(17.0, lw);
float2 q = st + float2(0.0, 40.0 * lw);
float2 c = floor(q / cellSize);
float2 f = q - c * cellSize;
float r0 = H.H1(c); float r1 = H.H1(c + 17.0); float r2 = H.H1(c + 41.0); float r3 = H.H1(c + 73.0);
float2 lo = float2(1.0 + r1 * 8.0, 0.25 + r2 * 0.8);
float2 hi = lo + float2(1.6 + r3 * 5.5, 1.0 + r1 * 1.3);
float inside = step(0.72, r0) * lane * H.Box(f.x, lo.x, hi.x, 0.03) * H.Box(f.y, lo.y, hi.y, 0.03);
float2 e = min(abs(f - lo), abs(f - hi));
float seam = inside * (1.0 - smoothstep(0.02, 0.06, min(e.x, e.y)));
col = lerp(col, col * lerp(0.62, 0.80, r2), inside);
col = lerp(col, float3(0.022, 0.022, 0.023), seam * 0.85);
// 균열: 도로를 가로지르는 것과 차로 가장자리를 따라가는 것. 잔 떨림이 있는 곧은 줄이다 — 잡음의 등고선으로 그리면 물결 얼룩처럼 보였다 (WD-076 수정 1차).
// 거칠기는 바꾸지 않는다: 매끈하면 낮은 해에 밝게 번쩍여 물 자국으로 읽힌다.
float ck = floor(st.x / 11.0);
float c0 = H.H1(float2(ck, 3.0)); float c1 = H.H1(float2(ck, 19.0)); float c2 = H.H1(float2(ck, 37.0)); float c3 = H.H1(float2(ck, 53.0));
float jy = (H.Noise(float2(st.y * 0.8, ck * 5.3)) - 0.5) * 0.50 + (H.Noise(float2(st.y * 5.1, ck * 9.7 + 3.0)) - 0.5) * 0.13 + (H.Noise(float2(st.y * 23.0, ck * 3.1)) - 0.5) * 0.030;
float dT = abs(st.x - ck * 11.0 - (1.5 + 8.0 * c0) - jy);
float yc = (c2 - 0.5) * 4.0 * lw;
float onT = step(0.30, c1) * (1.0 - smoothstep(0.35, 0.60, abs(st.y - yc) / (lw * (0.6 + 1.6 * c3))));
float side = floor(st.y / lw + 0.5);
float jx = (H.Noise(float2(st.x * 0.7, side * 7.1 + 1.0)) - 0.5) * 0.22 + (H.Noise(float2(st.x * 4.7, side * 3.3)) - 0.5) * 0.09 + (H.Noise(float2(st.x * 21.0, side * 5.9)) - 0.5) * 0.025;
float dL = abs(st.y - side * lw - 0.24 - jx);
float onL = smoothstep(0.56, 0.66, H.Noise(float2(st.x * 0.075, side * 11.0 + 5.0)));
float pix = max(foot, 0.3) / 100.0;
float hwT = lerp(0.006, 0.022, step(0.72, c3)); float hwL = 0.006;   // 셋에 하나꼴은 타르로 메운 넓은 줄
float lineT = (1.0 - smoothstep(hwT, hwT + pix, dT)) * saturate(2.0 * hwT / pix);
float lineL = (1.0 - smoothstep(hwL, hwL + pix, dL)) * saturate(2.0 * hwL / pix);
float crack = max(lineT * onT, lineL * onL) * lane * nearK;
col *= 1.0 - 0.62 * crack;
float2 nxy = (Texture2DSample(TN, TNSampler, w / 210.0).rg * 2.0 - 1.0) * lerp(0.15, 0.75, nearK);
// w 의 축은 월드 XY. 접선 공간의 X 는 면의 T 다.
float2 T2 = Parameters.TangentToWorld[0].xy; float2 B2 = Parameters.TangentToWorld[1].xy;
Nrm = normalize(float3(dot(nxy, T2), dot(nxy, B2), 1.0));
Rough = saturate(rough);
AO = lerp(1.0, m.r, 0.7);
return col;
"""

# ---------------------------------------------------------------- 노면 도색. 버텍스 색 = 칠 색. 닳은 정도는 아스팔트의 돌기와 넓은 얼룩으로.
PAINT = r"""
float3 m = Texture2DSample(TM, TMSampler, WP.xy / 210.0).rgb;
float3 a = Texture2DSample(TA, TASampler, WP.xy / 210.0).rgb;
float3 mac = Texture2DSample(TG, TGSampler, WP.xy / 900.0).rgb;
float foot = length(fwidth(WP.xy));
float detail = saturate(1.0 - (foot - 0.4) / 2.5);
float n = H.Noise(WP.xy / 3.1) * 0.5 + H.Noise(WP.xy / 11.0) * 0.5;
float keep = lerp(0.9, saturate((n * 0.55 + m.r * 0.65 + (mac.g - 0.5) * 0.5 - 0.42) * 6.0), detail);
float lum = dot(a, float3(0.333, 0.334, 0.333)) / 0.155;
Mask = keep;
return VC.rgb * lerp(0.80, 1.0, mac.r) * lerp(1.0, lum, 0.18);
"""

# ---------------------------------------------------------------- 보도·연석·배수로. 월드 좌표를 면의 접선에 투영. 버텍스 색 RGB = 색, A = 줄눈 간격(m/10, 0 이면 없음)
CONCRETE = r"""
float2 uv = float2(dot(WP, Parameters.TangentToWorld[0]), dot(WP, Parameters.TangentToWorld[1]));
float foot = length(fwidth(uv));
float nearK = 1.0 - saturate((foot - 1.0) / 9.0);
float3 d = Texture2DSample(TD, TDSampler, uv / 300.0).rgb / float3(0.40, 0.37, 0.28);
float3 m = Texture2DSample(TM, TMSampler, uv / 300.0).rgb;
float3 mac = Texture2DSample(TG, TGSampler, uv / 1300.0).rgb;
float dl = dot(d, float3(0.333, 0.334, 0.333));
float3 col = VC.rgb * lerp(1.0, dl, 0.45 * nearK + 0.1) * lerp(0.84, 1.10, mac.r);
float gap = VC.a * 1000.0;
float joint = 0.0; float2 jn = 0;
if (gap > 1.0)
{
	float2 c = floor(uv / gap);
	float2 f = uv - c * gap;
	col *= lerp(0.88, 1.08, H.H1(c));
	float2 e = min(f, gap - f);
	float w = max(foot, 1.6);
	joint = 1.0 - smoothstep(0.35 * w, 0.75 * w, min(e.x, e.y));
	joint *= saturate(1.8 / w);
	// 껌 자국·얼룩
	float2 sp = floor(uv / 23.0); float2 sf = frac(uv / 23.0) - 0.5;
	float spot = step(0.90, H.H1(sp + 5.0)) * (1.0 - smoothstep(0.04, 0.09, length(sf - 0.5 * (float2(H.H1(sp), H.H1(sp + 9.0)) - 0.5))));
	col *= 1.0 - 0.35 * spot * nearK;
}
col *= 1.0 - 0.62 * joint;
float stain = smoothstep(0.55, 0.85, H.Noise(uv / 170.0) * 0.6 + mac.g * 0.5);
col *= 1.0 - 0.16 * stain;
float2 nxy = (Texture2DSample(TN, TNSampler, uv / 300.0).rg * 2.0 - 1.0) * 0.5 * nearK;
Nrm = normalize(float3(nxy, 1.0));
Rough = saturate(0.80 + (m.g - 0.5) * 0.3);
AO = lerp(1.0, m.r, 0.6) * (1.0 - 0.5 * joint);
return col;
"""

# ---------------------------------------------------------------- 건물 벽 (인스턴스). 버텍스 색 R = 구운 그늘, G = 테두리 색을 쓸지
WALL = r"""
float2 uv = float2(dot(WP, Parameters.TangentToWorld[0]), dot(WP, Parameters.TangentToWorld[1]));
float foot = length(fwidth(uv));
float trim = step(0.5, VC.g);
float3 tint = lerp(Wall, Trim, trim);
float style = trim > 0.5 ? 0.0 : floor(Style + 0.5);
float3 mac = Texture2DSample(TG, TGSampler, uv / 1700.0).rgb;
float3 mac2 = Texture2DSample(TG, TGSampler, float2(uv.x / 260.0, uv.y / 1900.0)).rgb;
float3 d = Texture2DSample(TD, TDSampler, uv / 260.0).rgb / float3(0.40, 0.37, 0.28);
float dl = dot(d, float3(0.333, 0.334, 0.333));
float2 nxy = (Texture2DSample(TN, TNSampler, uv / 170.0).rg * 2.0 - 1.0);
float nearK = 1.0 - saturate((foot - 1.0) / 8.0);
float3 col = tint;
float rough = 0.86;
float ao = 1.0;
float2 n2 = 0;
if (style < 0.5)
{
	col *= lerp(1.0, dl, 0.22);
	n2 = nxy * 0.45 * nearK;
}
else if (style < 1.5)
{
	// 벽돌 21.5 × 7.5 cm (줄눈 1 cm), 한 단마다 반 장씩 어긋나게
	float2 bs = float2(21.5, 7.5);
	float row = floor(uv.y / bs.y);
	float2 p = float2(uv.x / bs.x + 0.5 * fmod(abs(row), 2.0), uv.y / bs.y);
	float2 c = floor(p); float2 f = (p - c) * bs;
	float2 e = min(f, bs - f);
	float w = max(foot, 0.35);
	float mortar = 1.0 - smoothstep(0.45, 0.45 + w, min(e.x, e.y));
	mortar = lerp(mortar, 0.17, saturate((foot - 1.2) / 3.0));
	float r = H.H1(c);
	float3 brick = tint * lerp(0.62, 1.28, r) * lerp(float3(1.0, 1.0, 1.0), float3(1.12, 0.92, 0.84), H.H1(c + 11.0)) * lerp(1.0, dl, 0.5);
	brick = lerp(brick, tint, saturate((foot - 1.5) / 5.0));
	col = lerp(brick, float3(0.42, 0.40, 0.36), mortar);
	float2 g = float2(e.x < 1.0 ? (f.x < bs.x * 0.5 ? -1.0 : 1.0) : 0.0, e.y < 1.0 ? (f.y < bs.y * 0.5 ? -1.0 : 1.0) : 0.0);
	n2 = (g * 0.45 + nxy * 0.5) * nearK;
	ao = 1.0 - 0.35 * mortar;
	rough = 0.90;
}
else if (style < 2.5)
{
	// 판석 120 × 60 cm
	float2 bs = float2(120.0, 60.0);
	float row = floor(uv.y / bs.y);
	float2 p = float2(uv.x / bs.x + 0.5 * fmod(abs(row), 2.0), uv.y / bs.y);
	float2 c = floor(p); float2 f = (p - c) * bs;
	float2 e = min(f, bs - f);
	float w = max(foot, 0.5);
	float j = (1.0 - smoothstep(0.5, 0.5 + w, min(e.x, e.y))) * saturate(1.6 / w);
	col = tint * lerp(0.86, 1.10, H.H1(c)) * lerp(1.0, dl, 0.35) * (1.0 - 0.60 * j);
	n2 = nxy * 0.25 * nearK;
	rough = 0.62;
	ao = 1.0 - 0.5 * j;
}
else
{
	// 세로 판 18 cm
	float p = uv.x / 18.0; float c = floor(p); float f = (p - c) * 18.0;
	float e = min(f, 18.0 - f);
	float w = max(foot, 0.4);
	float j = (1.0 - smoothstep(0.5, 0.5 + w, e)) * saturate(1.4 / w);
	float grain = H.Noise(float2(uv.x / 0.9, uv.y / 46.0) + c * 13.0);
	col = tint * lerp(0.80, 1.16, H.H1(float2(c, 3.0))) * lerp(1.0, lerp(0.78, 1.16, grain), nearK) * (1.0 - 0.70 * j);
	n2 = float2((f < 9.0 ? -1.0 : 1.0) * step(e, 1.0) * 0.5, 0.0) * nearK;
	rough = 0.66;
	ao = 1.0 - 0.5 * j;
}
// 얼룩: 넓은 변화 + 위에서 흘러내린 물때 + 땅 가까이의 때
col *= lerp(0.90, 1.07, mac.r);
float streak = smoothstep(0.52, 0.86, mac2.g);
col *= 1.0 - 0.15 * streak;
float h = (WP.z - GroundZ) / 100.0;
float dirt = saturate(1.0 - h / 0.9) * (0.45 + 0.55 * mac2.r);
col = lerp(col, col * float3(0.60, 0.57, 0.52), dirt * 0.75);
Nrm = normalize(float3(n2, 1.0));
Rough = rough;
AO = ao * VC.r;
return col * lerp(0.55, 1.0, VC.r);
"""

# ---------------------------------------------------------------- 유리 + 실내 (interior mapping). UV0 = 그 창이 있는 칸 안의 위치 (m, 왼쪽 위가 0), UV1 = 칸의 크기 (m)
GLASS = r"""
float3 V = normalize(float3(dot(Cam, Parameters.TangentToWorld[0]), dot(Cam, Parameters.TangentToWorld[1]), dot(Cam, Parameters.TangentToWorld[2])));
float3 d = -V;
d.z = min(d.z, -0.06);
float shop = step(0.5, Kind);
float2 room = max(Size, 0.5);
float2 id = floor(UV / room) + Seed * 91.7 + float2(0.0, floor(WP.z / 330.0));
float2 p = UV - floor(UV / room) * room;
float R0 = H.H1(id); float R1 = H.H1(id + 3.1); float R2 = H.H1(id + 7.7); float R3 = H.H1(id + 12.9);
float depth = lerp(3.6 + 2.0 * R0, 7.0, shop);
float3 inv = 1.0 / float3(abs(d.x) < 1e-4 ? 1e-4 : d.x, abs(d.y) < 1e-4 ? 1e-4 : d.y, d.z);
float tx = (d.x > 0.0 ? room.x - p.x : -p.x) * inv.x;
float ty = (d.y > 0.0 ? room.y - p.y : -p.y) * inv.y;
float tz = -depth * inv.z;
float t = min(tx, min(ty, tz));
float3 h = float3(p, 0.0) + d * t;
float3 wallCol = lerp(float3(0.62, 0.58, 0.52), lerp(float3(0.42, 0.47, 0.50), float3(0.60, 0.44, 0.32), R2), step(0.55, R1));
float3 c;
float lit = lerp(step(0.74, R3), 1.0, shop);
if (t == tz)
{
	c = wallCol;
	// 뒷벽: 문·그림, 가게는 선반
	float2 q = h.xy / room;
	float pic = step(abs(q.x - lerp(0.3, 0.7, R1)), 0.14) * step(abs(q.y - 0.42), 0.13);
	c = lerp(c, lerp(float3(0.12, 0.16, 0.22), float3(0.50, 0.30, 0.14), R0), pic * (1.0 - shop));
	float2 sc = floor(float2(h.x / 0.34, h.y / 0.42));
	float goods = step(0.35, H.H1(sc + id)) * step(0.10, frac(h.y / 0.42)) * step(0.12, frac(h.x / 0.34));
	float3 gc = lerp(float3(0.55, 0.20, 0.12), lerp(float3(0.14, 0.30, 0.42), float3(0.70, 0.62, 0.42), H.H1(sc + 5.0)), H.H1(sc + id + 2.0));
	c = lerp(c, lerp(float3(0.20, 0.16, 0.12), gc, goods), shop * step(0.9, h.y));
}
else if (t == ty)
{
	c = d.y > 0.0 ? lerp(float3(0.24, 0.17, 0.11), float3(0.34, 0.33, 0.31), step(0.5, R2)) : float3(0.74, 0.73, 0.70);
	// 천장등
	float2 q = float2(h.x / room.x, -h.z / depth);
	float2 lp = frac(q * float2(1.0 + shop, 2.0 + shop)) - 0.5;
	float lamp = d.y > 0.0 ? 0.0 : step(abs(lp.x), 0.16) * step(abs(lp.y), 0.10);
	c += lamp * lit * float3(9.0, 7.6, 5.6);
}
else
{
	c = wallCol * 0.82;
}
// 깊이에 따라 어두워진다: 창으로 드는 빛 + 켜 둔 등
float day = 0.36 * exp(-h.z * h.z * 0.02) * saturate(1.0 + h.z / (depth * 1.6));
c *= day + lit * float3(0.34, 0.27, 0.18);
// 방 안의 가구: 1.4 m 뒤의 평면에 낮은 실루엣
float tf = 1.4 / -d.z;
if (tf < t)
{
	float2 q = p + d.xy * tf;
	float fh = 0.55 + 0.75 * H.H1(float2(floor(q.x / 0.62), R0 * 50.0));
	float solid = step(room.y - q.y, fh) * step(0.25, H.H1(float2(floor(q.x / 0.62) + 9.0, R1 * 50.0)));
	c = lerp(c, lerp(float3(0.030, 0.026, 0.022), float3(0.10, 0.075, 0.05), R3), solid * 0.9);
}
// 창가의 블라인드·커튼 (집·사무실만): 유리 바로 뒤의 불투명한 면
float2 q01 = p / room;
float drop = R1 < 0.45 ? R2 * 0.55 + 0.12 : (R1 < 0.60 ? 0.97 : 0.0);
float slat = 0.80 + 0.20 * smoothstep(0.1, 0.5, abs(frac(p.y / 0.06) - 0.5) * 2.0);
float side = R1 > 0.60 && R1 < 0.92 ? 0.10 + 0.18 * R3 : 0.0;
float fold = 0.72 + 0.28 * sin(p.x * 46.0);
float3 cloth = lerp(float3(0.62, 0.60, 0.55), float3(0.50, 0.44, 0.36), R0);
float blind = step(q01.y, drop) * (1.0 - shop);
float curtain = (step(q01.x, side) + step(1.0 - side, q01.x)) * (1.0 - shop);
c = lerp(c, cloth * slat * 0.42, blind);
c = lerp(c, cloth * fold * 0.36, saturate(curtain) * (1.0 - blind));
Emis = c * Glow;
// 유리면의 아주 약한 굴곡 — 창마다 비치는 하늘이 조금씩 다르다
float2 tilt = (float2(R2, R3) - 0.5) * 0.018 + (float2(H.Noise(UV * 1.7 + id), H.Noise(UV * 1.7 + id + 40.0)) - 0.5) * 0.012;
Nrm = normalize(float3(tilt, 1.0));
Rough = 0.045 + 0.05 * H.Noise(WP.xz / 60.0);
return float3(0.018, 0.024, 0.024);
"""

# ---------------------------------------------------------------- 금속·플라스틱·천 (창틀, 난간, 기둥, 차양): 버텍스 색 × 인스턴스 색
METAL = r"""
float n = H.Noise(WP.xy / 7.0 + WP.z / 5.0);
Rough = saturate(R0 + (n - 0.5) * 0.12);
return VC.rgb * Frame * lerp(0.92, 1.05, n);
"""

# ---------------------------------------------------------------- 기와 지붕: 골함석의 골을 기와의 골로 쓴다
TILE = r"""
float2 uv = float2(dot(WP, Parameters.TangentToWorld[0]), dot(WP, Parameters.TangentToWorld[1]));
float2 bs = float2(22.0, 34.0);
float2 p = uv / bs; float2 c = floor(p); float2 f = p - c;
float foot = length(fwidth(uv));
float nearK = 1.0 - saturate((foot - 2.0) / 12.0);
float hump = sin(f.x * 3.14159);
float lap = smoothstep(0.80, 1.0, f.y);
float3 col = float3(0.46, 0.165, 0.080) * lerp(0.62, 1.32, H.H1(c)) * lerp(0.90, 1.1, H.Noise(uv / 90.0));
col *= lerp(1.0, (0.45 + 0.55 * hump) * (1.0 - 0.55 * lap), 0.3 + 0.7 * nearK);
Nrm = normalize(float3(cos(f.x * 3.14159) * 0.9 * nearK, 0.25 * nearK, 1.0));
Rough = 0.80;
AO = lerp(1.0, 0.55 + 0.45 * hump, nearK);
return col;
"""

# ---------------------------------------------------------------- 잔디밭
LAWN = r"""
float foot = length(fwidth(WP.xy));
float nearK = 1.0 - saturate((foot - 2.0) / 14.0);
float3 d = Texture2DSample(TD, TDSampler, WP.xy / 240.0).rgb;
float3 d2 = Texture2DSample(TD, TDSampler, float2(WP.y, -WP.x) / 610.0).rgb;
float3 mac = Texture2DSample(TG, TGSampler, WP.xy / 1900.0).rgb;
float3 mac2 = Texture2DSample(TG, TGSampler, WP.xy / 7100.0).rgb;
float l = dot(lerp(d, d2, 0.4), float3(0.3, 0.6, 0.1)) / 0.105;
float3 col = lerp(float3(0.048, 0.092, 0.020), float3(0.115, 0.140, 0.040), saturate(mac.r * 0.8 + mac2.g * 0.5 - 0.15));
col = lerp(col, float3(0.21, 0.17, 0.075), saturate((mac.g * 0.7 + mac2.r * 0.6 - 0.72) * 3.0) * 0.6);
col *= lerp(1.0, l, 0.35 + 0.65 * nearK);
col = lerp(col, float3(0.150, 0.120, 0.080) * lerp(1.0, l, 0.4), VC.r);
float2 nxy = (Texture2DSample(TN, TNSampler, WP.xy / 240.0).rg * 2.0 - 1.0) * 0.6 * nearK;
Nrm = normalize(float3(nxy, 1.0));
Rough = 0.88;
return col;
"""


def simple(name, code, inputs, outputs, wire, instanced=True, setup=None, extra=None):
    g = Graph(name, instanced)
    if setup:
        setup(g)
    ins = inputs(g)
    n = g.custom(code, ins, outputs)
    g.out(n, MP.MP_BASE_COLOR)
    for prop, pin in wire.items():
        g.out(n, prop, pin)
    if extra:
        extra(g, n)
    g.finish()


def build_all():
    std = {MP.MP_NORMAL: "Nrm", MP.MP_ROUGHNESS: "Rough"}
    std_ao = dict(std)
    std_ao[MP.MP_AMBIENT_OCCLUSION] = "AO"
    outs = [("Nrm", F3), ("Rough", F1)]
    outs_ao = outs + [("AO", F1)]

    simple("M_WD_Street_Asphalt", ASPHALT,
           lambda g: {"WP": g.wp(), "UV": g.uv(), "VC": g.vc(), "TA": g.tex("As_D"), "TN": g.tex("As_N"), "TM": g.tex("As_M"), "TG": g.tex("Macro")},
           outs_ao, std_ao, instanced=False)

    def paint_setup(g):
        g.mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        g.mat.set_editor_property("opacity_mask_clip_value", 0.4)
    simple("M_WD_Street_Paint", PAINT,
           lambda g: {"WP": g.wp(), "VC": g.vc(), "TA": g.tex("As_D"), "TM": g.tex("As_M"), "TG": g.tex("Macro")},
           [("Mask", F1)], {MP.MP_OPACITY_MASK: "Mask"}, instanced=False, setup=paint_setup,
           extra=lambda g, n: g.out(g.const(0.62), MP.MP_ROUGHNESS))

    def concrete_inputs(g):
        vc = g.vc()
        rgba = g.node(unreal.MaterialExpressionAppendVector)
        g.link(vc, rgba, "A")
        g.link(vc, rgba, "B", "A")
        return {"WP": g.wp(), "VC": rgba, "TD": g.tex("Co_D"), "TN": g.tex("Co_N"), "TM": g.tex("Co_M"), "TG": g.tex("Macro")}
    simple("M_WD_Street_Concrete", CONCRETE, concrete_inputs, outs_ao, std_ao)

    simple("M_WD_Street_Wall", WALL,
           lambda g: {"WP": g.wp(), "VC": g.vc(), "Wall": g.data3(0, (0.7, 0.68, 0.64)), "Style": g.data1(3, 0.0), "GroundZ": g.data1(4, 0.0),
                      "Trim": g.data3(5, (0.75, 0.74, 0.70)), "TD": g.tex("Co_D"), "TN": g.tex("Co_N"), "TG": g.tex("Macro")},
           outs_ao, std_ao)

    simple("M_WD_Street_Glass", GLASS,
           lambda g: {"WP": g.wp(), "UV": g.uv(0), "Size": g.uv(1), "Cam": g.node(unreal.MaterialExpressionCameraVectorWS), "Seed": g.data1(11, 0.3),
                      "Kind": g.data1(12, 0.0), "Glow": g.scalar("Glow", 1.0)},
           outs + [("Emis", F3)], {**std, MP.MP_EMISSIVE_COLOR: "Emis"},
           extra=lambda g, n: g.out(g.const(1.0), MP.MP_SPECULAR))

    def metal_extra(g, n):
        g.out(g.scalar("Metallic", 0.0), MP.MP_METALLIC)
    simple("M_WD_Street_Metal", METAL,
           lambda g: {"WP": g.wp(), "VC": g.vc(), "Frame": g.data3(8, (1.0, 1.0, 1.0)), "R0": g.scalar("Roughness", 0.45)},
           [("Rough", F1)], {MP.MP_ROUGHNESS: "Rough"}, extra=metal_extra)

    simple("M_WD_Street_RoofTile", TILE, lambda g: {"WP": g.wp()}, outs_ao, std_ao)

    simple("M_WD_Street_Lawn", LAWN,
           lambda g: {"WP": g.wp(), "VC": g.vc(), "TD": g.tex("Gr_D"), "TN": g.tex("Gr_N"), "TG": g.tex("Macro")}, outs, std, instanced=False)

    # 야자 잎·풀잎: 모양이 메시로 돼 있어 불투명. 양면 잎 셰이딩. 버텍스 색 RGB = 색, A = 바람에 흔들리는 정도
    g = Graph("M_WD_Street_Frond")
    g.mat.set_editor_property("two_sided", True)
    g.mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    vc = g.vc()
    hue = g.vs(g.node(unreal.MaterialExpressionPerInstanceRandom))
    n = g.custom("Sub = VC * float3(0.62, 0.66, 0.22) * 0.8; return VC * lerp(float3(0.82, 0.86, 0.80), float3(1.16, 1.08, 1.0), Rnd);", {"VC": vc, "Rnd": hue}, [("Sub", F3)])
    g.out(n, MP.MP_BASE_COLOR)
    g.out(n, MP.MP_SUBSURFACE_COLOR, "Sub")
    g.out(g.const(0.52), MP.MP_ROUGHNESS)
    g.out(g.const(0.3), MP.MP_SPECULAR)
    sway = g.custom("float s = sin(Time * 1.7 + dot(WP.xy, float2(0.004, 0.006))) + 0.4 * sin(Time * 4.3 + dot(WP.xy, float2(0.021, 0.017))); return float3(s * 7.0, s * 4.0, -abs(s) * 2.0) * A;",
                    {"WP": g.wp(), "Time": g.node(unreal.MaterialExpressionTime), "A": (g.vc(), "A")}, [])
    g.out(sway, MP.MP_WORLD_POSITION_OFFSET)
    g.finish()

    # 신호등·간판의 빛: 버텍스 색 × Glow
    g = Graph("M_WD_Street_Light")
    vc = g.vc()
    n = g.custom("return VC * Glow;", {"VC": vc, "Glow": g.scalar("Glow", 6.0)}, [])
    g.out(vc, MP.MP_BASE_COLOR)
    g.out(n, MP.MP_EMISSIVE_COLOR)
    g.out(g.const(0.3), MP.MP_ROUGHNESS)
    g.finish()


def main():
    if "-wdrebuildstreetassets" not in unreal.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError("-WDRebuildStreetAssets 인자가 없습니다. Scripts/mac-create-street-assets.sh 로 실행하세요.")
    for key, (path, _) in TEXTURES.items():
        TEX[key] = EAL.load_asset(path)
        if not TEX[key]:
            raise RuntimeError("텍스처가 없습니다: " + path)
    build_all()
    unreal.log_warning("WORLDDRIVE_STREET_ASSETS_CREATED " + MAT_DIR)


try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_STREET_ASSETS_FAILED " + repr(e))
    raise
