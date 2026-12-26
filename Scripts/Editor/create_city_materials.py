"""구역 도시(WD-078 2단계)의 머티리얼 둘을 재현 가능하게 만든다: M_WD_City_Ground, M_WD_City_Shell (/Game/Street/Materials).

실행: Scripts/mac-create-city-assets.sh  (에디터 Python 을 직접 돌리지 않는다 — 인자가 없으면 거부한다)
이 스크립트가 원본이다. 새로 내려받는 것은 없다: 텍스처는 저장소에 이미 있는 CC0 (Art/ThirdParty/MANIFEST.md)와 T_WD_Macro 뿐이고,
창·층·벽돌·줄눈은 셰이더가 계산한다. 노면·연석·도색은 거리 견본의 머티리얼(create_street_materials.py)을 그대로 쓴다.

껍데기의 정점 값 (CityMeshes.cpp 의 CityShell::Append 가 넣는다. 길이는 m):
  UV0 = (창 칸의 번호, 바닥 위 높이)   UV1 = (1층 높이, 위층 높이)   UV2 = (창이 있는 벽의 꼭대기, 무늬 번호와 표시)   UV3 = (칸의 폭, 맞닿은 이웃의 높이)
  색 RGB = 벽·지붕 색, A = 건물의 씨앗
  무늬 번호 = 창 무늬(0-15) + 16 × 벽 종류(0 스터코 1 벽돌 2 판석 3 세로 판) + 64 길가 + 128 가게 + 256 칸마다 발코니 + 512 지붕(그때 0 평지붕 1 모임지붕 2 설비)
땅의 정점 색 (WD-081): R = 종류 × 10 (바이트. 번호는 CityLand.h 의 EKind), G = 마당(잔디·흙), B = 모래, A = 흙 비탈 — 뒤의 셋은 종류가 0(자료에 종류가 없는 땅)일 때만. RoadDistance = 도로 가장자리까지의 거리(0~8 m), 실행 중에 만든다 (CityDistrictActor.cpp).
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
    "Co_D": ("/Game/ThirdParty/PolyHaven/concrete_wall_007/T_concrete_wall_007_D", ST.SAMPLERTYPE_COLOR),
    "Co_N": ("/Game/ThirdParty/PolyHaven/concrete_wall_007/T_concrete_wall_007_N", ST.SAMPLERTYPE_NORMAL),
    "As_D": ("/Game/ThirdParty/PolyHaven/asphalt_track/T_asphalt_track_D", ST.SAMPLERTYPE_COLOR),
    "Gr_D": ("/Game/ThirdParty/ambientCG/Grass005/T_Grass005_D", ST.SAMPLERTYPE_COLOR),
    "Macro": ("/Game/Track/Textures/T_WD_Macro", ST.SAMPLERTYPE_MASKS),
}
TEX = {}


class Graph:
    def __init__(self, name):
        self.path = MAT_DIR + "/" + name
        if EAL.does_asset_exist(self.path):
            self.mat = EAL.load_asset(self.path)
            MEL.delete_all_material_expressions(self.mat)
        else:
            self.mat = TOOLS.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
        if not self.mat:
            raise RuntimeError("머티리얼 생성 실패: " + name)
        self.mat.set_editor_property("phys_material", None)

    def node(self, cls, **props):
        n = MEL.create_material_expression(self.mat, cls, 0, 0)
        for k, v in props.items():
            n.set_editor_property(k, v)
        return n

    def link(self, src, dst, pin, src_pin=""):
        if not MEL.connect_material_expressions(src, src_pin, dst, pin):
            raise RuntimeError("%s: 연결 실패 → %s" % (self.path, pin))

    def out(self, src, prop, src_pin=""):
        if not MEL.connect_material_property(src, src_pin, prop):
            raise RuntimeError("%s: 출력 연결 실패 %s" % (self.path, prop))

    def tex(self, key):
        return self.node(unreal.MaterialExpressionTextureObject, texture=TEX[key], sampler_type=TEXTURES[key][1])

    def uv(self, index):
        return self.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=index)

    def rgba(self):
        vc = self.node(unreal.MaterialExpressionVertexColor)
        n = self.node(unreal.MaterialExpressionAppendVector)
        self.link(vc, n, "A")
        self.link(vc, n, "B", "A")
        return n

    def custom(self, code, inputs, outputs, typ=F3):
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
            self.link(src, n, name)
        return n

    def finish(self):
        MEL.layout_material_expressions(self.mat)
        MEL.recompile_material(self.mat)
        if not EAL.save_loaded_asset(self.mat, False):
            raise RuntimeError("머티리얼 저장 실패: " + self.path)
        unreal.log("WORLDDRIVE_CITY_ASSET " + self.path)


# 커스텀 노드 안에서는 함수를 정의할 수 없다 — 구조체 안에 넣는다.
COMMON = r"""
struct FH
{
	float H1(float2 p) { p = frac(p * float2(0.1031, 0.1030) + 0.137); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * (p.x + 0.731)); }
	float Noise(float2 p)
	{
		float2 i = floor(p); float2 f = p - i; f = f * f * (3.0 - 2.0 * f);
		return lerp(lerp(H1(i), H1(i + float2(1, 0)), f.x), lerp(H1(i + float2(0, 1)), H1(i + float2(1, 1)), f.x), f.y);
	}
	// 폭 w 의 상자로 거른 [a, b] 의 덮은 정도
	float Box(float x, float a, float b, float w) { return saturate((min(b, x + 0.5 * w) - max(a, x - 0.5 * w)) / w); }
	float Rect(float2 p, float4 r, float2 w) { return Box(p.x, r.x, r.z, w.x) * Box(p.y, r.y, r.w, w.y); }
};
FH H;
"""

# ---------------------------------------------------------------- 땅
# 종류는 세 점이 같은 값이라 삼각형 안에서 바뀌지 않는다. 텍스처는 갈래 밖에서 한 번씩만 읽는다 (갈래마다 읽으면 비싸고 미분이 틀린다).
GROUND = r"""
// 종류의 번호 (CityLand.h 의 EKind. 시험이 대조한다): 0:ground 1:bluff 2:scrub 3:sand 4:park 5:grass 6:verge 7:paved 8:pitch 9:track 10:water 11:parking 12:service 13:path 14:steps 15:plaza 16:sidewalk 17:cycleway 18:road 19:(curb) 20:(deck) 21:(post) ;
float kind = floor(VC.r * 25.5 + 0.5);
#define K(n) (abs(kind - n) < 0.5)
float foot = length(fwidth(WP.xy));
float nearK = 1.0 - saturate((foot - 2.0) / 14.0);
float3 mac = Texture2DSample(TG, TGSampler, WP.xy / 1900.0).rgb;
float3 mac2 = Texture2DSample(TG, TGSampler, WP.xy / 7100.0).rgb;
float gl = dot(Texture2DSample(TGr, TGrSampler, WP.xy / 240.0).rgb, float3(0.3, 0.6, 0.1)) / 0.105;
float cl = dot(Texture2DSample(TC, TCSampler, WP.xy / 300.0).rgb / float3(0.40, 0.37, 0.28), float3(0.333, 0.334, 0.333));
float al = dot(Texture2DSample(TA, TASampler, WP.xy / 210.0).rgb, float3(0.333, 0.334, 0.333)) / 0.155;
float w = max(foot / 100.0, 0.05);

float3 lush = lerp(float3(0.055, 0.092, 0.024), float3(0.125, 0.140, 0.048), saturate(mac.r * 0.8 + mac2.g * 0.5 - 0.15));
float3 green = lush * lerp(1.0, gl, 0.3 + 0.6 * nearK);
float3 dry = lerp(lush, float3(0.155, 0.150, 0.062), saturate((mac.g * 0.7 + mac2.r * 0.6 - 0.72) * 3.0) * 0.6) * lerp(1.0, gl, 0.3 + 0.7 * nearK);
float3 sand = float3(0.460, 0.390, 0.285) * lerp(0.90, 1.08, mac.r) * lerp(0.93, 1.05, mac2.g);
sand *= lerp(1.0, 0.92 + 0.12 * (sin((WP.x + WP.y * 0.4) / 9.0 + H.Noise(WP.xy / 130.0) * 9.0) * 0.5 + 0.5), nearK);
float gully = H.Noise(WP.xy / 260.0) * 0.6 + H.Noise(WP.xy / 70.0) * 0.4;
float3 bluff = lerp(float3(0.255, 0.190, 0.120), float3(0.090, 0.098, 0.045), smoothstep(0.48, 0.66, gully + 0.3 * (mac.b - 0.5)));
// 판의 줄눈은 길의 축(북서로 약 45도)을 따른다
float2 st = float2(dot(WP.xy, Axis.xy), dot(WP.xy, float2(-Axis.y, Axis.x)));
float2 q = st / 152.0; float2 e = min(frac(q), 1.0 - frac(q)) * 152.0;
float jw = max(foot, 1.6);
float joint = (1.0 - smoothstep(0.35 * jw, 0.75 * jw, min(e.x, e.y))) * saturate(1.8 / jw);
float3 slab = float3(0.455, 0.440, 0.408) * lerp(1.0, cl, 0.35 * nearK) * lerp(0.88, 1.08, mac.r) * lerp(0.93, 1.05, H.H1(floor(q))) * (1.0 - 0.6 * joint);
// 달릴 수 없는 보이는 차도: 주행면과 같은 아스팔트지만 차선·바퀴 자국·메운 자국이 없다
float3 asphalt = float3(0.118, 0.115, 0.110) * lerp(1.0, al, 0.35 + 0.65 * nearK) * lerp(0.88, 1.12, mac.r) * lerp(0.94, 1.06, mac2.g);

float3 col = slab;
Rough = 0.88;
if (kind < 0.5)
{
	// 종류가 없는 땅. 포장: 콘크리트와 아스팔트가 땅마다 섞인다. 마당: 푸른 잔디와 흙이 칸마다
	float lot = smoothstep(0.42, 0.58, H.Noise(WP.xy / 2300.0 + 7.0) * 0.6 + mac2.r * 0.4);
	float3 paved = lerp(float3(0.300, 0.290, 0.265), float3(0.120, 0.118, 0.113), lot) * lerp(1.0, cl, 0.4 * nearK) * lerp(0.85, 1.12, mac.r);
	float yard = H.Noise(WP.xy / 1100.0 + 31.0);
	float3 home = lerp(green, float3(0.185, 0.150, 0.105) * lerp(1.0, gl, 0.3 + 0.6 * nearK), smoothstep(0.52, 0.66, yard + 0.25 * (mac.g - 0.5)));
	col = lerp(paved, home, smoothstep(0.30, 0.70, VC.g + 0.45 * (yard - 0.5)));
	// 경계는 삼각망의 모양대로 번지므로 잡음으로 흩는다
	col = lerp(col, sand, smoothstep(0.25, 0.75, VC.b + 0.5 * (gully - 0.5)));
	col = lerp(col, bluff, smoothstep(0.20, 0.80, VC.a + 0.7 * (gully - 0.5) + 0.25 * (mac.g - 0.5)));
	// 자료에 보도가 없는 주행면 옆의 보도: 도로 가장자리에서의 거리로. 집들 앞은 연석 옆에 잔디 띠를 두고 1.5 m 폭, 그 밖은 연석부터 3.4 m
	float2 duv = (WP.xy / 100.0 - DistAt.xy) / DistAt.zw;
	float inside = step(0.0, duv.x) * step(0.0, duv.y) * step(duv.x, 1.0) * step(duv.y, 1.0);
	float dist = lerp(8.0, Texture2DSampleLevel(TD, TDSampler, duv, 0).r * 8.0, inside);
	float homeWalk = smoothstep(0.45, 0.55, VC.g);
	col = lerp(col, green, homeWalk * H.Box(dist, -1.0, 1.7, w));
	float walk = lerp(H.Box(dist, -1.0, 3.4, w), H.Box(dist, 1.7, 3.2, w), homeWalk);
	col = lerp(col, slab, walk);
	Rough = lerp(0.90, 0.80, walk);
	// 아주 먼 땅: 되풀이되는 무늬를 지우고 한 빛깔로
	col = lerp(col, lerp(float3(0.165, 0.160, 0.125), float3(0.440, 0.375, 0.275), smoothstep(0.3, 0.7, VC.b)), saturate((foot - 150.0) / 900.0) * 0.9 * (1.0 - smoothstep(0.2, 0.6, VC.a)));
}
else if (K(18.0)) { col = asphalt; Rough = 0.84; }
else if (K(12.0) || K(11.0))
{
	// 골목·진입로와 주차장: 더 바래고 얼룩졌다
	float stain = smoothstep(0.50, 0.75, H.Noise(WP.xy / 210.0) * 0.6 + mac.g * 0.5);
	col = asphalt * (K(12.0) ? 1.32 : 1.14) * (1.0 - 0.10 * stain);
	Rough = 0.86;
}
else if (K(3.0))
{
	// 물가의 젖은 모래: 물의 높이(접평면)에서 60 cm 위까지
	float up = WP.z - SeaZ + dot(WP.xy, WP.xy) / 1.2742e9;
	float wet = 1.0 - smoothstep(10.0, 60.0, up + 22.0 * (mac.r - 0.5));
	col = sand * lerp(1.0, 0.52, wet); Rough = lerp(0.92, 0.45, wet);
}
else if (K(1.0)) { col = bluff; Rough = 0.92; }
else if (K(2.0)) { col = lerp(bluff, float3(0.080, 0.088, 0.040), 0.6); Rough = 0.92; }
else if (K(4.0)) { col = dry; Rough = 0.90; }
else if (K(5.0) || K(6.0)) { col = green; Rough = 0.90; }
else if (K(8.0)) { col = green * float3(0.95, 1.06, 0.90); Rough = 0.90; }
else if (K(9.0)) { col = float3(0.255, 0.105, 0.065) * lerp(0.90, 1.08, mac.r); }
else if (K(10.0)) { col = float3(0.012, 0.036, 0.042); Rough = 0.12; }
else if (K(13.0)) { col = float3(0.350, 0.325, 0.275) * lerp(1.0, cl, 0.4 * nearK) * lerp(0.88, 1.08, mac.r); }
else if (K(7.0)) { col = slab * float3(0.93, 0.92, 0.90); Rough = 0.80; }
else if (K(14.0)) { col = slab * lerp(1.0, lerp(0.70, 1.05, step(0.25, frac(st.y / 36.0))), nearK); }
else if (K(15.0)) { col = slab * float3(1.00, 0.95, 0.87); Rough = 0.80; }
else if (K(16.0)) { Rough = 0.80; }
else if (K(17.0)) { col = float3(0.235, 0.230, 0.218) * lerp(1.0, al, 0.5 * nearK) * lerp(0.90, 1.08, mac.r); }
else if (K(20.0))
{
	// 부두의 판자 (폭 28 cm). 멀리서도 판자로 읽히게 3 m 마다 이은 자리와 빛깔의 차이를 둔다
	float b = st.x / 28.0; float f = min(frac(b), 1.0 - frac(b)) * 28.0;
	float bay = st.x / 308.0; float bf = min(frac(bay), 1.0 - frac(bay)) * 308.0;
	float bw = max(foot, 7.0);
	float seam = (1.0 - smoothstep(0.4 * bw, 0.9 * bw, bf)) * saturate(30.0 / bw);
	float gap = (1.0 - smoothstep(0.35 * jw, 0.75 * jw, f)) * saturate(1.4 / jw);
	float far = saturate((foot - 6.0) / 12.0);
	col = float3(0.112, 0.099, 0.086) * lerp(0.80, 1.22, H.H1(float2(floor(bay), floor(st.y / 610.0)) + 0.5)) * (1.0 - 0.5 * seam) * lerp(lerp(0.70, 1.20, H.H1(float2(floor(b), floor(st.y / 420.0 + floor(b) * 0.37)))), 1.0, far) * lerp(0.88, 1.10, mac.r) * (1.0 - 0.65 * gap);
}
else if (K(21.0)) { col = float3(0.150, 0.125, 0.100) * lerp(0.85, 1.12, mac.r); }
else { col = float3(0.470, 0.460, 0.430) * lerp(0.90, 1.06, mac.r); }
#undef K
return col;
"""

# ---------------------------------------------------------------- 건물 껍데기
SHELL = r"""
float code = floor(U2.y + 0.5);
float seed = VC.a * 255.0;
float footCm = length(fwidth(WP));
float3 mac = Texture2DSample(TG, TGSampler, float2(dot(WP, Parameters.TangentToWorld[0]), WP.z) / 1700.0).rgb;
float3 col = VC.rgb;
float3 nrm = float3(0, 0, 1);
float rough = 0.86;
float ao = 1.0;
float spec = 0.35;
if (code > 511.5)
{
	float kind = code - 512.0;
	float2 uv = float2(dot(WP, Parameters.TangentToWorld[0]), dot(WP, Parameters.TangentToWorld[1]));
	float nearK = 1.0 - saturate((footCm - 2.0) / 14.0);
	if (kind < 0.5)
	{
		// 평지붕: 이은 자리와 물 고인 얼룩
		float3 m2 = Texture2DSample(TG, TGSampler, WP.xy / 900.0).rgb;
		float2 q = float2(uv.x / 300.0, uv.y / 900.0);
		float2 e = min(frac(q), 1.0 - frac(q)) * float2(300.0, 900.0);
		float jw = max(footCm, 3.0);
		float seam = (1.0 - smoothstep(0.4 * jw, 0.9 * jw, min(e.x, e.y))) * saturate(5.0 / jw);
		col *= lerp(0.80, 1.12, m2.r) * lerp(0.94, 1.05, H.H1(floor(q) + seed)) * (1.0 - 0.28 * seam);
		col *= 1.0 - 0.22 * smoothstep(0.55, 0.8, m2.g);
		rough = 0.92;
	}
	else if (kind < 1.5)
	{
		// 모임지붕: 기와·싱글의 단
		float2 q = uv / float2(26.0, 30.0); q.x += 0.5 * fmod(abs(floor(q.y)), 2.0);
		float2 f = frac(q);
		float shade = lerp(0.72, 1.22, H.H1(floor(q) + seed)) * (1.0 - 0.45 * smoothstep(0.78, 1.0, f.y));
		col *= lerp(0.94, shade, 0.15 + 0.85 * nearK) * lerp(0.88, 1.1, mac.r);
	}
	else
	{
		// 설비: 가로 살
		float s = frac(WP.z / 14.0);
		col *= lerp(0.92, lerp(0.62, 1.05, smoothstep(0.1, 0.5, abs(s - 0.5) * 2.0)), nearK * step(abs(Parameters.TangentToWorld[2].z), 0.5));
		rough = 0.55;
	}
	Nrm = nrm; Rough = rough; AO = ao; Spec = spec;
	return col;
}
float pat = fmod(code, 16.0);
float wall = fmod(floor(code / 16.0), 4.0);
float front = fmod(floor(code / 64.0), 2.0);
float shopWall = fmod(floor(code / 128.0), 2.0);
float accent = fmod(floor(code / 256.0), 2.0);
float bay = floor(U0.x);
float bw = max(U3.x, 0.3);
float2 fw = max(fwidth(float2(U0.x * bw, U0.y)), 0.0015);
float h = U0.y;
float G = U1.x; float F = max(U1.y, 0.5);
float level = h < G ? 0.0 : 1.0 + floor((h - G) / F);
float fy = level < 0.5 ? 0.0 : G + (level - 1.0) * F;
float fh = level < 0.5 ? G : F;
float2 p = float2((frac(U0.x) - 0.5) * bw, h - fy);
float shop = shopWall * step(level, 0.5);
float r0 = H.H1(float2(seed, 3.0)); float r1 = H.H1(float2(seed, 11.0)); float r2 = H.H1(float2(seed, 23.0));
float2 id = float2(bay + seed * 3.0, level * 7.0 + seed);
float w0 = H.H1(id); float w1 = H.H1(id + 5.0); float w2 = H.H1(id + 9.0);

// 창의 네모 (칸의 가운데에서 m, 층 바닥에서 m): (왼, 아래, 오른, 위)
float s = fh / 3.3;
float hb = 0.5 * bw;
float4 a = float4(-0.62, 0.95 * s, 0.62, 2.45 * s);
float4 b = float4(0, 0, 0, 0);
float depth = 0.14;
float bars = 1.0;
if (pat > 14.5) { a = 0; }
else if (pat > 6.5) { a = fmod(abs(bay + floor(seed)), 3.0) < 0.5 ? float4(-0.7, 2.0 * s, 0.7, 2.7 * s) : float4(0, 0, 0, 0); }
else if (pat > 5.5) { a = float4(-min(hb - 0.35, 1.45), 0.06, min(hb - 0.35, 1.45), 2.35 * s); }
else if (pat > 4.5) { a = float4(-hb + 0.25, 1.10, hb - 0.25, fh - 0.42); depth = 0.9; bars = 0.0; }
else if (pat > 3.5) { a = float4(-hb + 0.035, 0.85 * s, hb - 0.035, fh - 0.03); b = float4(-hb + 0.035, 0.03, hb - 0.035, 0.85 * s - 0.06); depth = 0.03; bars = 0.0; }
else if (pat > 2.5) { a = float4(-hb - 0.01, 0.98 * s, hb + 0.01, 2.55 * s); depth = 0.12; }
else if (pat > 1.5) { a = float4(-hb + 0.48, 0.85 * s, hb - 0.48, 2.55 * s); }
else if (pat > 0.5) { a = float4(-1.12, 0.92 * s, -0.12, 2.45 * s); b = float4(0.12, 0.92 * s, 1.12, 2.45 * s); }
a.x = max(a.x, -hb + (pat > 2.5 && pat < 3.5 ? -0.01 : 0.03)); a.z = min(a.z, hb + (pat > 2.5 && pat < 3.5 ? 0.01 : -0.03));
float balcony = step(5.5, pat) * step(pat, 6.5);
if (accent > 0.5 && level > 0.5 && pat < 3.5 && fmod(abs(bay), 3.0) > 1.5)
{
	a = float4(-min(hb - 0.30, 1.30), 0.06, min(hb - 0.30, 1.30), 2.35 * s); b = 0; balcony = 1.0; depth = 0.45;
}
if (shop > 0.5)
{
	a = float4(-hb + 0.16, 0.45, hb - 0.16, fh - 1.05); b = 0; depth = 0.18; balcony = 0.0; bars = 1.0;
}
// 1층의 주차장 문·현관: 길가의 칸 가운데 하나씩
float door = 0.0;
if (level < 0.5 && shop < 0.5 && front > 0.5 && pat < 14.5 && (pat < 3.5 || pat > 5.5))
{
	float pick = fmod(abs(bay + floor(seed)), 5.0);
	if (pick < 0.5) { a = float4(-0.52, 0.0, 0.52, 2.15 * s); b = 0; door = 1.0; balcony = 0.0; }
	else if (pick < 1.5 && r1 > 0.45) { float gw = min(hb - 0.12, 1.45); a = float4(-gw, 0.0, gw, 2.25 * s); b = 0; door = 2.0; balcony = 0.0; }
}
// 창을 두지 않는 곳: 기단, 벽의 꼭대기 위, 더 높은 이웃에 가린 층
float keep = step(0.0, h) * step(fy + fh - 0.02, U2.x + 0.12) * step(U3.y, fy + a.y + 0.05);
float2 cell = float2(bw, fh);
float2 dim = a.zw - a.xy;
float2 dimB = b.zw - b.xy;
float cover = saturate((dim.x * dim.y + dimB.x * dimB.y) / max(cell.x * cell.y, 0.1));
float farK = saturate((max(fw.x / bw, fw.y / fh) - 0.35) / 0.45);
float opening = saturate(H.Rect(p, a, fw) + H.Rect(p, b, fw));
opening = lerp(opening, cover, farK) * keep;
// 안으로 물린 유리: 보는 방향으로 자리를 밀어 다시 본다. 벗어난 곳은 창의 옆벽이다
float3 V = normalize(Cam);
float vn = max(dot(V, Parameters.TangentToWorld[2]), 0.22);
float2 shift = -float2(dot(V, Parameters.TangentToWorld[0]), V.z) * depth / vn;
float nearW = 1.0 - saturate((max(fw.x, fw.y) - 0.05) / 0.12);
float2 pg = p + shift * nearW;
float4 fr = float4(0.055, 0.055, -0.055, -0.055);
float glassIn = saturate(H.Rect(pg, a, fw) + H.Rect(pg, b, fw));
float pane = saturate(H.Rect(pg, a + fr, fw) + H.Rect(pg, b + fr, fw));
if (bars > 0.5)
{
	// 창살: 넓은 창은 세로로 나누고, 작은 창은 위아래로 나눈다
	float n = max(1.0, floor((a.z - a.x) / 1.25 + 0.5));
	float x = frac((pg.x - a.x) / (a.z - a.x) * n) * (a.z - a.x) / n;
	float bx = b.z > b.x ? 0.0 : (n > 1.5 ? H.Box(min(x, (a.z - a.x) / n - x), -0.03, 0.022, fw.x) : 0.0);
	float mid = lerp(a.y, a.w, shop > 0.5 ? 0.78 : 0.52);
	float by = balcony > 0.5 || (shop < 0.5 && n > 1.5) ? 0.0 : H.Box(pg.y, mid - 0.022, mid + 0.022, fw.y);
	pane *= 1.0 - saturate(bx + by);
}
glassIn = lerp(glassIn, 1.0, farK); pane = lerp(pane, 0.86, farK);

// ---- 벽
float2 uv = float2(dot(WP, Parameters.TangentToWorld[0]), WP.z);
float nearK = 1.0 - saturate((footCm - 1.0) / 8.0);
float dl = dot(Texture2DSample(TD, TDSampler, uv / 260.0).rgb / float3(0.40, 0.37, 0.28), float3(0.333, 0.334, 0.333));
float2 nxy = (Texture2DSample(TN, TNSampler, uv / 170.0).rg * 2.0 - 1.0) * 0.4 * nearK;
if (wall > 2.5)
{
	float f = frac(uv.y / 18.0) * 18.0; float jw = max(footCm, 0.5);
	float j = (1.0 - smoothstep(0.5, 0.5 + jw, min(f, 18.0 - f))) * saturate(1.4 / jw);
	col *= lerp(0.90, 1.08, H.H1(float2(floor(uv.y / 18.0), seed))) * (1.0 - 0.5 * j);
}
else if (wall > 1.5)
{
	float2 bs = float2(120.0, 60.0); float2 q = uv / bs; q.x += 0.5 * fmod(abs(floor(q.y)), 2.0);
	float2 f = frac(q) * bs; float2 e = min(f, bs - f); float jw = max(footCm, 0.6);
	float j = (1.0 - smoothstep(0.5, 0.5 + jw, min(e.x, e.y))) * saturate(1.6 / jw);
	col *= lerp(0.90, 1.08, H.H1(floor(q))) * lerp(1.0, dl, 0.3) * (1.0 - 0.5 * j);
	rough = 0.66;
}
else if (wall > 0.5)
{
	float2 bs = float2(21.5, 7.5); float2 q = uv / bs; q.x += 0.5 * fmod(abs(floor(q.y)), 2.0);
	float2 f = frac(q) * bs; float2 e = min(f, bs - f); float jw = max(footCm, 0.4);
	float m = lerp(1.0 - smoothstep(0.45, 0.45 + jw, min(e.x, e.y)), 0.17, saturate((footCm - 1.2) / 3.0));
	float3 brick = col * lerp(1.0, lerp(0.66, 1.26, H.H1(floor(q))), saturate(1.4 - footCm / 4.0));
	col = lerp(brick, float3(0.42, 0.40, 0.36), m * 0.85);
	rough = 0.90;
}
else
{
	col *= lerp(1.0, dl, 0.22);
}
// 띠: 1층 위의 돌림띠와 난간 아래의 처마 띠, 가게의 간판 자리
float3 trim = lerp(col * 0.62, lerp(float3(0.66, 0.64, 0.58), col * 1.25, 0.4), step(0.4, r0));
float band = max(H.Box(h, G - 0.12, G + 0.10, fw.y) * step(1.2 * G, U2.x) * step(0.35, r2), H.Box(h, U2.x - 0.28, U2.x, fw.y) * step(3.0, U2.x));
band *= step(U3.y, h);
col = lerp(col, trim, band * step(pat, 3.5) * 0.9);
if (shop > 0.5)
{
	float unit = floor((U0.x + r0 * 2.0) / (2.0 + floor(r1 * 2.0)));
	float t = H.H1(float2(unit, seed)); float t2 = H.H1(float2(unit + 7.0, seed));
	float3 board = lerp(lerp(float3(0.10, 0.12, 0.13), float3(0.34, 0.10, 0.07), step(0.55, t)), lerp(float3(0.06, 0.16, 0.17), float3(0.55, 0.50, 0.40), t2), step(0.5, t2));
	col = lerp(col, board, H.Box(p.y, fh - 0.98, fh - 0.30, fw.y) * (1.0 - farK) * step(U3.y, fy));
}
col *= lerp(0.88, 1.08, mac.r);
col *= 1.0 - 0.14 * smoothstep(0.52, 0.86, Texture2DSample(TG, TGSampler, uv / float2(260.0, 1900.0)).g);
col = lerp(col, col * float3(0.60, 0.57, 0.52), saturate(1.0 - h / 0.9) * 0.55);
// 창 밑의 물때와 위의 그늘
ao *= 1.0 - 0.25 * H.Box(p.y, a.w, a.w + 0.10, fw.y + 0.05) * step(a.x, p.x) * step(p.x, a.z) * keep * (1.0 - farK);

// ---- 창
float3 frame = lerp(lerp(float3(0.60, 0.59, 0.56), float3(0.045, 0.043, 0.040), step(0.45, r2)), float3(0.17, 0.10, 0.06), step(0.85, r1));
float3 V2 = float3(shift / max(depth, 0.01), 0.0);
// 유리 뒤: 어두운 방, 일부는 블라인드나 커튼
float drop = w0 < 0.42 ? (0.15 + 0.6 * w1) : (w0 < 0.55 ? 1.0 : 0.0);
float yy = saturate((a.w - pg.y) / max(a.w - a.y, 0.1));
float blind = (1.0 - H.Box(yy, drop, 2.0, fw.y / max(a.w - a.y, 0.1) + 0.001)) * step(0.01, drop) * (1.0 - shop);
float3 cloth = lerp(float3(0.42, 0.40, 0.36), float3(0.30, 0.26, 0.20), w2);
float3 room = lerp(float3(0.018, 0.022, 0.024), float3(0.050, 0.044, 0.036), w1);
if (shop > 0.5)
{
	float2 g2 = float2(floor((pg.x + V2.x * 0.8 + bay * bw) / 0.55), floor((pg.y + V2.y * 0.8) / 0.62));
	float goods = step(0.45, H.H1(g2 + seed)) * step(pg.y, a.y + 1.5);
	room = lerp(float3(0.060, 0.052, 0.042), lerp(float3(0.120, 0.078, 0.050), float3(0.075, 0.092, 0.100), H.H1(g2 + 3.0)) * lerp(0.6, 1.3, H.H1(g2 + 8.0)), goods * 0.8 * (1.0 - farK));
}
float3 glass = lerp(room, cloth * 0.62, blind * 0.85);
float gr = lerp(0.07, 0.16, blind);
float3 tint = float3(0.030, 0.042, 0.046) * lerp(0.7, 1.5, w1);
if (pat > 3.5 && pat < 4.5) { glass = lerp(glass, tint, 0.65); gr = 0.05; if (p.y < 0.85 * s - 0.03) { glass = tint * 1.3; gr = 0.12; } }
if (door > 0.5)
{
	float3 dc = door > 1.5 ? lerp(float3(0.50, 0.49, 0.46), float3(0.23, 0.15, 0.10), step(0.6, w2)) : lerp(float3(0.16, 0.07, 0.05), float3(0.08, 0.12, 0.13), w1);
	float slat = door > 1.5 ? 0.86 + 0.14 * step(0.06, frac(pg.y / 0.52)) : 1.0;
	glass = dc * slat; gr = 0.55; pane = lerp(pane, 1.0, 0.7);
}
float3 inner = lerp(frame, glass, pane);
float ir = lerp(0.45, gr, pane);
if (pat > 4.5 && pat < 5.5)
{
	// 주차장: 유리 없는 어두운 틈, 안쪽의 천장 등
	inner = float3(0.020, 0.019, 0.018); ir = 0.9;
}
float wJamb = rough;
float top = saturate((a.w - p.y) / 0.35);
inner *= lerp(0.45, 1.0, lerp(top, 1.0, farK));
float3 jamb = col * 0.55;
// 깊은 틈의 옆벽·바닥에는 벽의 벽돌·판 무늬와 얼룩을 잇지 않는다 — 먼 그림자 얼룩으로 보였다. 무늬 없는 한 빛깔로 (CONSULT-075)
if (pat > 4.5 && pat < 5.5) { jamb = VC.rgb * 0.38; wJamb = 0.9; }
float3 win = lerp(jamb, inner, glassIn);
float wr = lerp(wJamb, ir, glassIn);
// 발코니 난간: 벽 앞의 것이므로 창 위에 덧그린다
if (balcony > 0.5)
{
	float barX = frac(p.x / 0.11) * 0.11;
	float solid = step(0.55, r0);
	float rail = max(H.Box(p.y, 0.98, 1.05, fw.y), H.Box(p.y, -0.12, 0.10, fw.y));
	float body = H.Box(p.y, 0.0, 1.0, fw.y) * (solid > 0.5 ? 0.85 : lerp(H.Box(barX, 0.0, 0.022, fw.x), 0.2, saturate(fw.x / 0.05)));
	float railK = saturate(rail + body) * keep * H.Box(p.x, a.x - 0.12, a.z + 0.12, fw.x) * (1.0 - farK);
	float3 rc = solid > 0.5 ? col * 0.92 : frame;
	win = lerp(win, rc, railK); wr = lerp(wr, 0.6, railK); glassIn *= 1.0 - railK; opening = max(opening, railK);
}
float glassK = opening * glassIn * pane * (door > 0.5 ? 0.0 : 1.0) * (pat > 4.5 && pat < 5.5 ? 0.0 : 1.0);
col = lerp(col, win, opening);
rough = lerp(rough, wr, opening);
spec = lerp(spec, 1.0, glassK);
float2 tilt = (float2(w1, w2) - 0.5) * 0.022;
nrm = normalize(float3(lerp(nxy, tilt, saturate(glassK * 1.2)), 1.0));
Nrm = nrm; Rough = saturate(rough); AO = ao; Spec = spec;
return col;
"""


def build_all():
    g = Graph("M_WD_City_Ground")
    dist = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="RoadDistance", texture=TEX["Macro"], sampler_type=ST.SAMPLERTYPE_MASKS)
    at = g.node(unreal.MaterialExpressionVectorParameter, parameter_name="RoadDistanceAt", default_value=unreal.LinearColor(1.0e6, 1.0e6, 1.0, 1.0))
    at4 = g.node(unreal.MaterialExpressionAppendVector)
    g.link(at, at4, "A")
    g.link(at, at4, "B", "A")
    n = g.custom(GROUND, {"WP": g.node(unreal.MaterialExpressionWorldPosition), "VC": g.rgba(), "TG": g.tex("Macro"), "TGr": g.tex("Gr_D"), "TC": g.tex("Co_D"), "TA": g.tex("As_D"),
                          "TD": dist, "DistAt": at4,
                          "SeaZ": g.node(unreal.MaterialExpressionScalarParameter, parameter_name="SeaZ", default_value=-1935.6),
                          "Axis": g.node(unreal.MaterialExpressionVectorParameter, parameter_name="StreetAxis", default_value=unreal.LinearColor(1.0, 0.0, 0.0, 0.0))}, [("Rough", F1)])
    g.out(n, MP.MP_BASE_COLOR)
    g.out(n, MP.MP_ROUGHNESS, "Rough")
    g.finish()

    g = Graph("M_WD_City_Shell")
    n = g.custom(SHELL, {"WP": g.node(unreal.MaterialExpressionWorldPosition), "VC": g.rgba(), "U0": g.uv(0), "U1": g.uv(1), "U2": g.uv(2), "U3": g.uv(3),
                         "Cam": g.node(unreal.MaterialExpressionCameraVectorWS), "TG": g.tex("Macro"), "TD": g.tex("Co_D"), "TN": g.tex("Co_N")},
                 [("Nrm", F3), ("Rough", F1), ("AO", F1), ("Spec", F1)])
    g.out(n, MP.MP_BASE_COLOR)
    for prop, pin in {MP.MP_NORMAL: "Nrm", MP.MP_ROUGHNESS: "Rough", MP.MP_AMBIENT_OCCLUSION: "AO", MP.MP_SPECULAR: "Spec"}.items():
        g.out(n, prop, pin)
    g.finish()


def main():
    if "-wdrebuildstreetassets" not in unreal.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError("-WDRebuildStreetAssets 인자가 없습니다. Scripts/mac-create-city-assets.sh 로 실행하세요.")
    for key, (path, _) in TEXTURES.items():
        TEX[key] = EAL.load_asset(path)
        if not TEX[key]:
            raise RuntimeError("텍스처가 없습니다: " + path)
    build_all()
    unreal.log_warning("WORLDDRIVE_CITY_ASSETS_CREATED " + MAT_DIR)


try:
    main()
except Exception as e:
    unreal.log_error("WORLDDRIVE_CITY_ASSETS_FAILED " + repr(e))
    raise
