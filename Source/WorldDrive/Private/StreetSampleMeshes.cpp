#include "StreetSampleMeshes.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "HAL/PlatformProperties.h"
#include "MeshDescription.h"
#include "MeshUVChannelInfo.h"
#include "Misc/App.h"
#include "StaticMeshAttributes.h"

namespace StreetMesh
{
	namespace
	{
		const FVector X(1.0, 0.0, 0.0);
		const FVector Y(0.0, 1.0, 0.0);
		const FVector Z(0.0, 0.0, 1.0);

		FLinearColor Grey(double V, double A = 1.0) { return FLinearColor(float(V), float(V), float(V), float(A)); }
		/** 벽의 버텍스 색: R = 구운 그늘, G = 테두리 색을 쓸지. */
		FLinearColor WallC(double Shade, bool bTrim = false) { return FLinearColor(float(Shade), bTrim ? 1.0f : 0.0f, 0.0f, 1.0f); }

		/** 벽면(Y=0)에 네모 구멍 하나를 낸다. Reveal = 창이 안으로 들어간 깊이. */
		void WallHole(FBuilder& B, double W, double H, double X0, double X1, double Z0, double Z1, double Reveal)
		{
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0);
			auto Panel = [&](double A0, double A1, double C0, double C1)
			{
				if (A1 - A0 > 0.01 && C1 - C0 > 0.01)
				{
					B.Quad(FVector(A0, 0, C0), FVector(A1, 0, C0), FVector(A1, 0, C1), FVector(A0, 0, C1), Y, X);
				}
			};
			Panel(0, X0, 0, H);
			Panel(X1, W, 0, H);
			Panel(X0, X1, 0, Z0);
			Panel(X0, X1, Z1, H);
			const FLinearColor Shade[] = { WallC(0.92), WallC(0.92), WallC(0.50), WallC(0.50) };
			const FLinearColor TopShade[] = { WallC(0.70), WallC(0.70), WallC(0.34), WallC(0.34) };
			B.Quad(FVector(X0, 0, Z0), FVector(X0, 0, Z1), FVector(X0, -Reveal, Z1), FVector(X0, -Reveal, Z0), X, -Y, Shade);
			B.Quad(FVector(X1, 0, Z0), FVector(X1, 0, Z1), FVector(X1, -Reveal, Z1), FVector(X1, -Reveal, Z0), -X, Y, Shade);
			B.Quad(FVector(X0, 0, Z1), FVector(X1, 0, Z1), FVector(X1, -Reveal, Z1), FVector(X0, -Reveal, Z1), -Z, X, TopShade);
			B.Quad(FVector(X0, 0, Z0), FVector(X1, 0, Z0), FVector(X1, -Reveal, Z0), FVector(X0, -Reveal, Z0), Z, X, Shade);
		}

		/** 창틀·창살의 상자에서 뺄 면: 가까이는 뒷면만, 멀리는 앞면만 남긴다 — 멀리서 통째로 빼면 창살이 건물 덩어리째 사라졌다 (CONSULT-071 N2). */
		uint32 BarSkip(int32 Lod) { return Lod > 0 ? 0x3Fu & ~(1u << 3) : 1u << 2; }

		/** 창틀 + 유리. Vertical·Horizontal = 칸막이의 위치(0~1). */
		void Window(FBuilder& B, double X0, double X1, double Z0, double Z1, double Depth, double RoomH, int32 Lod,
			TConstArrayView<double> Vertical, TConstArrayView<double> Horizontal, double Frame = 6.0)
		{
			B.Glass(X0, X1, Z0, Z1, -Depth, RoomH);
			const uint32 Skip = BarSkip(Lod);
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(1.0);
			const double Y0 = -Depth, Y1 = -Depth + 7.0;
			B.Box(FVector(X0, Y0, Z0), FVector(X0 + Frame, Y1, Z1), Skip);
			B.Box(FVector(X1 - Frame, Y0, Z0), FVector(X1, Y1, Z1), Skip);
			B.Box(FVector(X0 + Frame, Y0, Z0), FVector(X1 - Frame, Y1, Z0 + Frame), Skip);
			B.Box(FVector(X0 + Frame, Y0, Z1 - Frame), FVector(X1 - Frame, Y1, Z1), Skip);
			for (const double V : Vertical)
			{
				const double C = FMath::Lerp(X0, X1, V);
				B.Box(FVector(C - Frame * 0.45, Y0, Z0 + Frame), FVector(C + Frame * 0.45, Y1 - 1.5, Z1 - Frame), Skip);
			}
			for (const double V : Horizontal)
			{
				const double C = FMath::Lerp(Z0, Z1, V);
				B.Box(FVector(X0 + Frame, Y0, C - Frame * 0.4), FVector(X1 - Frame, Y1 - 2.0, C + Frame * 0.4), Skip);
			}
		}

		void Sill(FBuilder& B, double X0, double X1, double Z0)
		{
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			B.Box(FVector(X0 - 9.0, -4.0, Z0 - 9.0), FVector(X1 + 9.0, 9.0, Z0), 1 << 2);
		}

		void Balcony(FBuilder& B, bool bGlass, int32 Lod)
		{
			WallHole(B, BayW, FloorH, 40, 320, 4, 262, 24);
			Window(B, 40, 320, 4, 262, 22, FloorH, Lod, { 0.5 }, {});
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			B.Box(FVector(4, 0, -16), FVector(356, 145, 3), 1 << 2);
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(1.0);
			const double Top = 108.0;
			B.Box(FVector(6, 138, Top - 5), FVector(354, 143, Top));
			B.Box(FVector(6, 0, Top - 5), FVector(11, 138, Top));
			B.Box(FVector(349, 0, Top - 5), FVector(354, 138, Top));
			if (bGlass)
			{
				// 유리 난간: 불투명한 반투명 유리처럼 보이는 옅은 청록 판 (진짜 투명은 비싸다)
				B.Color = FLinearColor(0.34f, 0.42f, 0.42f, 1.0f);
				B.Box(FVector(8, 139.5, 8), FVector(352, 141.5, Top - 5));
				B.Box(FVector(7.5, 4, 8), FVector(9.5, 139, Top - 5));
				B.Box(FVector(350.5, 4, 8), FVector(352.5, 139, Top - 5));
				return;
			}
			B.Box(FVector(6, 138, 8), FVector(354, 142, 11));
			const int32 Count = Lod > 0 ? 8 : 26;
			for (int32 i = 0; i <= Count; ++i)
			{
				const double C = FMath::Lerp(8.0, 352.0, double(i) / Count);
				const double R = Lod > 0 ? 1.6 : 0.9;
				B.Box(FVector(C - R, 139, 3), FVector(C + R, 141, Top - 5), (1 << 4) | (1 << 5));
			}
			for (int32 i = 1; i < Count / 3; ++i)
			{
				const double C = 138.0 * i / (Count / 3);
				B.Box(FVector(7.5, C - 0.9, 3), FVector(9.5, C + 0.9, Top - 5), (1 << 4) | (1 << 5));
				B.Box(FVector(350.5, C - 0.9, 3), FVector(352.5, C + 0.9, Top - 5), (1 << 4) | (1 << 5));
			}
		}

		void ArchWindow(FBuilder& B, int32 Lod)
		{
			const double X0 = 95, X1 = 265, Z0 = 70, Spring = 190, R = 85, Rev = 26;
			const double Cx = 180;
			const int32 Seg = Lod > 0 ? 6 : 14;
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0);
			B.Quad(FVector(0, 0, 0), FVector(X0, 0, 0), FVector(X0, 0, FloorH), FVector(0, 0, FloorH), Y, X);
			B.Quad(FVector(X1, 0, 0), FVector(BayW, 0, 0), FVector(BayW, 0, FloorH), FVector(X1, 0, FloorH), Y, X);
			B.Quad(FVector(X0, 0, 0), FVector(X1, 0, 0), FVector(X1, 0, Z0), FVector(X0, 0, Z0), Y, X);
			const FLinearColor Shade[] = { WallC(0.92), WallC(0.92), WallC(0.50), WallC(0.50) };
			B.Quad(FVector(X0, 0, Z0), FVector(X0, 0, Spring), FVector(X0, -Rev, Spring), FVector(X0, -Rev, Z0), X, -Y, Shade);
			B.Quad(FVector(X1, 0, Z0), FVector(X1, 0, Spring), FVector(X1, -Rev, Spring), FVector(X1, -Rev, Z0), -X, Y, Shade);
			B.Quad(FVector(X0, 0, Z0), FVector(X1, 0, Z0), FVector(X1, -Rev, Z0), FVector(X0, -Rev, Z0), Z, X, Shade);
			const double GlassY = -Rev + 2.0;
			B.Glass(X0, X1, Z0, Spring, GlassY, FloorH);
			for (int32 i = 0; i < Seg; ++i)
			{
				const double A0 = PI * (1.0 - double(i) / Seg), A1 = PI * (1.0 - double(i + 1) / Seg);
				const FVector P0(Cx + R * FMath::Cos(A0), 0, Spring + R * FMath::Sin(A0));
				const FVector P1(Cx + R * FMath::Cos(A1), 0, Spring + R * FMath::Sin(A1));
				B.Slot = EStreetSlot::Wall;
				B.Color = WallC(1.0);
				B.Quad(P0, P1, FVector(P1.X, 0, FloorH), FVector(P0.X, 0, FloorH), Y, X);
				const FVector Back(0, -Rev, 0);
				const FVector Nr = (FVector(Cx, 0, Spring) - (P0 + P1) * 0.5).GetSafeNormal();
				B.Quad(P0, P1, P1 + Back, P0 + Back, Nr, (P1 - P0).GetSafeNormal(), Shade);
				// 테두리 돌림띠
				const double R2 = R + 13.0;
				const FVector Q0(Cx + R2 * FMath::Cos(A0), 0, Spring + R2 * FMath::Sin(A0));
				const FVector Q1(Cx + R2 * FMath::Cos(A1), 0, Spring + R2 * FMath::Sin(A1));
				const FVector Fwd(0, 4, 0);
				B.Color = WallC(1.0, true);
				B.Quad(P0 + Fwd, P1 + Fwd, Q1 + Fwd, Q0 + Fwd, Y, X);
				B.Quad(Q0, Q1, Q1 + Fwd, Q0 + Fwd, -Nr, (P1 - P0).GetSafeNormal());
				B.Slot = EStreetSlot::Glass;
				FSection& S = B.Cur();
				const FVector C(Cx, GlassY, Spring);
				auto GlassVert = [&](const FVector& P)
				{
					return B.Vert(FVector(P.X, GlassY, P.Z), Y, X, FVector2D(P.X / 100.0, (FloorH - P.Z) / 100.0), FVector2D(BayW / 100.0, FloorH / 100.0), FLinearColor::White);
				};
				const int32 Va = GlassVert(C), Vb = GlassVert(P0), Vc = GlassVert(P1);
				(void)S;
				B.Tri(Va, Vb, Vc);
				{
					// 둥근 창틀 (멀리는 앞면만)
					B.Slot = EStreetSlot::Metal;
					B.Color = Grey(1.0);
					const double Ri = R - 6.0;
					const FVector I0(Cx + Ri * FMath::Cos(A0), GlassY + 6, Spring + Ri * FMath::Sin(A0));
					const FVector I1(Cx + Ri * FMath::Cos(A1), GlassY + 6, Spring + Ri * FMath::Sin(A1));
					B.Quad(FVector(P0.X, GlassY + 6, P0.Z), FVector(P1.X, GlassY + 6, P1.Z), I1, I0, Y, X);
					if (Lod == 0)
					{
						B.Quad(I0, I1, FVector(I1.X, GlassY, I1.Z), FVector(I0.X, GlassY, I0.Z), Nr, (P1 - P0).GetSafeNormal());
					}
				}
			}
			const uint32 Skip = BarSkip(Lod);
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(1.0);
			B.Box(FVector(X0, GlassY, Z0), FVector(X0 + 6, GlassY + 7, Spring), Skip);
			B.Box(FVector(X1 - 6, GlassY, Z0), FVector(X1, GlassY + 7, Spring), Skip);
			B.Box(FVector(X0, GlassY, Z0), FVector(X1, GlassY + 7, Z0 + 6), Skip);
			B.Box(FVector(X0, GlassY, Spring - 3), FVector(X1, GlassY + 6, Spring + 3), Skip);
			B.Box(FVector(Cx - 3, GlassY, Z0), FVector(Cx + 3, GlassY + 6, Spring + R - 4), Skip);
			Sill(B, X0, X1, Z0);
		}

		void Shop(FBuilder& B, bool bDoor, int32 Lod)
		{
			const double W = BayW, H = ShopH, X0 = 16, X1 = 344, Z0 = bDoor ? 2.0 : 42.0, Z1 = 350.0;
			const double Rev = bDoor ? 90.0 : 30.0;
			WallHole(B, W, H, X0, X1, Z0, Z1, Rev);
			B.Glass(X0, X1, Z0, Z1, -Rev + 2.0, H);
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(1.0);
			const double Yb = -Rev + 2.0, Yf = Yb + 9.0;
			auto Bar = [&](double A0, double A1, double C0, double C1) { B.Box(FVector(A0, Yb, C0), FVector(A1, Yf, C1), 1 << 2); };
			Bar(X0, X0 + 7, Z0, Z1);
			Bar(X1 - 7, X1, Z0, Z1);
			Bar(X0, X1, Z1 - 7, Z1);
			Bar(X0, X1, Z0, Z0 + (bDoor ? 5.0 : 10.0));
			Bar(X0, X1, 268, 275);
			if (bDoor)
			{
				Bar(120, 127, Z0, Z1);
				Bar(233, 240, Z0, Z1);
				Bar(176.5, 183.5, Z0, 270);
				if (Lod == 0)
				{
					B.Color = Grey(0.55);
					B.Box(FVector(168, Yf, 90), FVector(171, Yf + 6, 135));
					B.Box(FVector(189, Yf, 90), FVector(192, Yf + 6, 135));
				}
				// 들어간 문간의 바닥
				B.Slot = EStreetSlot::Concrete;
				B.Color = FLinearColor(0.20f, 0.19f, 0.18f, 0.0f);
				B.Quad(FVector(X0, 0, 2.2), FVector(X1, 0, 2.2), FVector(X1, -Rev, 2.2), FVector(X0, -Rev, 2.2), Z, X);
			}
			else
			{
				Bar(176.5, 183.5, Z0, Z1);
				// 유리 아래 턱의 판
				B.Color = Grey(0.8);
				B.Box(FVector(X0 + 6, 0, 6), FVector(X1 - 6, 3, Z0 - 6), 1 << 2);
			}
			// 간판띠: 위아래 돌림 + 안으로 들어간 판
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.9);
			B.Box(FVector(0, 0, 362), FVector(W, 7, 432), 1 << 2);
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			B.Box(FVector(0, 0, 354), FVector(W, 13, 362), 1 << 2);
			B.Box(FVector(0, 0, 432), FVector(W, 20, H), 1 << 2);
		}

		/** 옆모습(Y 밖, Z 위)을 X 로 밀어낸 띠. */
		void Extrude(FBuilder& B, TConstArrayView<FVector2D> Profile, double X0, double X1)
		{
			for (int32 i = 0; i + 1 < Profile.Num(); ++i)
			{
				const FVector A(X0, Profile[i].X, Profile[i].Y), C(X0, Profile[i + 1].X, Profile[i + 1].Y);
				const FVector D = C - A;
				FVector N = FVector(0, D.Z, -D.Y).GetSafeNormal();
				B.Quad(A, FVector(X1, A.Y, A.Z), FVector(X1, C.Y, C.Z), C, N, X);
			}
		}

		/** 부채꼴 야자 잎 하나 (Washingtonia 꼴). Base 에서 Dir 로 뻗는다. */
		void FanLeaf(FBuilder& B, const FVector& Base, const FVector& Dir, double Petiole, double Radius, double Droop, int32 Fingers, const FLinearColor& C)
		{
			const FVector Side = FVector::CrossProduct(Z, Dir).GetSafeNormal();
			const FVector Up = FVector::CrossProduct(Dir, Side).GetSafeNormal();
			const FVector Hub = Base + Dir * Petiole - Z * (Droop * Petiole * 0.25);
			FLinearColor Stem = C * 0.8f; Stem.A = 0.3f;
			B.Color = Stem;
			B.Quad(Base - Side * 1.6, Base + Side * 1.6, Hub + Side * 1.2, Hub - Side * 1.2, Up, Dir);
			for (int32 i = 0; i < Fingers; ++i)
			{
				const double A = FMath::Lerp(-1.95, 1.95, (i + 0.5) / Fingers);
				const FVector D = (Dir * FMath::Cos(A) + Side * FMath::Sin(A)).GetSafeNormal();
				const FVector W = FVector::CrossProduct(Up, D).GetSafeNormal();
				const double Len = Radius * (0.80 + 0.20 * FMath::Cos(A)) * (0.94 + 0.12 * FMath::Frac(i * 0.618));
				const double Hw = Len * 1.95 / Fingers * 1.05;
				const FVector Mid = Hub + D * Len * 0.58 + Up * (Len * 0.06) - Z * (Droop * Len * 0.10);
				const FVector Tip = Hub + D * Len * 0.96 - Z * (Droop * Len * 0.46);
				const FVector N = (Up + W * ((i & 1) ? 0.35 : -0.35)).GetSafeNormal();
				FLinearColor In = C * 0.75f, Out = C, End = C * 1.25f;
				In.A = 0.35f; Out.A = 0.7f; End.A = 1.0f;
				const int32 V0 = B.Vert(Hub, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, In);
				const int32 V1 = B.Vert(Mid - W * Hw, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, Out);
				const int32 V2 = B.Vert(Mid + W * Hw, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, Out);
				const int32 V3 = B.Vert(Tip, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, End);
				B.Tri(V0, V1, V2);
				B.Tri(V1, V3, V2);
			}
		}

		/** 깃꼴 야자 잎 하나 (Phoenix 꼴): 휘어진 잎줄기와 양쪽의 작은잎. */
		void FeatherLeaf(FBuilder& B, const FVector& Base, double Yaw, double Pitch, double Length, int32 Leaflets, double Wide, const FLinearColor& C, FRandomStream& R)
		{
			const FVector Flat(FMath::Cos(Yaw), FMath::Sin(Yaw), 0);
			const FVector Side(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0);
			auto At = [&](double T)
			{
				// 처음엔 Pitch 로 오르다가 무게로 처진다
				const double S = T * Length;
				return Base + Flat * (S * FMath::Cos(Pitch) * (1.0 - 0.12 * T)) + Z * (S * FMath::Sin(Pitch) - Length * 0.62 * T * T * FMath::Cos(Pitch * 0.7));
			};
			FLinearColor Rib = FLinearColor(0.20f, 0.19f, 0.07f, 0.5f);
			FVector Prev = At(0);
			const int32 Seg = 8;
			for (int32 i = 1; i <= Seg; ++i)
			{
				const FVector Cur = At(double(i) / Seg);
				const double W0 = FMath::Lerp(4.5, 0.6, double(i - 1) / Seg), W1 = FMath::Lerp(4.5, 0.6, double(i) / Seg);
				const FVector D = (Cur - Prev).GetSafeNormal();
				B.Color = Rib;
				B.Quad(Prev - Side * W0, Prev + Side * W0, Cur + Side * W1, Cur - Side * W1, FVector::CrossProduct(D, Side).GetSafeNormal(), D);
				Prev = Cur;
			}
			for (int32 i = 0; i < Leaflets; ++i)
			{
				const double T = FMath::Lerp(0.14, 0.995, (i + 0.5) / Leaflets);
				const FVector P = At(T);
				const FVector D = (At(FMath::Min(T + 0.02, 1.02)) - At(T - 0.02)).GetSafeNormal();
				const FVector Up = FVector::CrossProduct(D, Side).GetSafeNormal() * (FVector::CrossProduct(D, Side).Z < 0 ? -1.0 : 1.0);
				const double Len = Length * 0.17 * FMath::Sin(PI * FMath::Clamp(0.16 + T * 0.80, 0.0, 1.0)) + 7.0;
				for (const double S : { -1.0, 1.0 })
				{
					const FVector Out = (Side * S * 0.86 + D * 0.55 + Up * (0.32 + R.FRandRange(-0.14f, 0.14f))).GetSafeNormal();
					const FVector W = D * (Wide * 0.5);
					const FVector M = P + Out * Len * 0.5;
					const FVector E = P + Out * Len - Z * (Len * 0.20);
					const FVector N = (Up + Side * S * -0.25).GetSafeNormal();
					FLinearColor C0 = C * 0.70f, C1 = C * float(R.FRandRange(0.90f, 1.12f)), C2 = C * 1.25f;
					C0.A = float(T * 0.6); C1.A = float(T * 0.8); C2.A = float(FMath::Min(1.0, T));
					const int32 V0 = B.Vert(P, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, C0);
					const int32 V1 = B.Vert(M - W, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, C1);
					const int32 V2 = B.Vert(M + W, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, C1);
					const int32 V3 = B.Vert(E, N, D, FVector2D::ZeroVector, FVector2D::ZeroVector, C2);
					B.Tri(V0, V1, V2);
					B.Tri(V1, V3, V2);
				}
			}
		}

		/** 줄기의 UV 를 저장소의 나무껍질 텍스처(오른쪽 아래 부분)에 맞춘 관. */
		void BarkTube(FBuilder& B, TConstArrayView<FVector> Path, TConstArrayView<double> Radii, int32 Sides)
		{
			B.Slot = EStreetSlot::Bark;
			B.Color = FLinearColor::White;
			const int32 First = B.Cur().P.Num();
			B.Tube(Path, Radii, Sides, false);
			FSection& S = B.Cur();
			for (int32 i = First; i < S.P.Num(); ++i)
			{
				// Tube 의 Uv0 = (둘레 0~1, 길이 cm)
				const double U = S.Uv0[i].X, V = S.Uv0[i].Y / 260.0;
				const double Tri01 = FMath::Abs(FMath::Frac(V * 0.5) * 2.0 - 1.0);
				S.Uv0[i] = FVector2D(0.67 + 0.31 * (1.0 - FMath::Abs(U * 2.0 - 1.0)), FMath::Lerp(0.36, 0.97, Tri01));
			}
		}

		void Palm(FBuilder& B, bool bFan, int32 Lod)
		{
			FRandomStream R(bFan ? 71 : 113);
			const double H = bFan ? 1650.0 : 760.0;
			TArray<FVector> Path;
			TArray<double> Rad;
			const int32 Rings = Lod > 0 ? 6 : 14;
			for (int32 i = 0; i <= Rings; ++i)
			{
				const double T = double(i) / Rings;
				Path.Add(FVector(bFan ? 55.0 * T * T : 12.0 * FMath::Sin(T * 2.0), bFan ? 18.0 * FMath::Sin(T * 2.6) : 0.0, H * T - 20.0 * (1.0 - T)));
				Rad.Add(bFan ? (T < 0.05 ? 34.0 : FMath::Lerp(25.0, 14.0, T)) : (T < 0.06 ? 48.0 : FMath::Lerp(37.0, 33.0, T)) * (i & 1 ? 1.05 : 0.97));
			}
			BarkTube(B, Path, Rad, Lod > 0 ? 7 : 12);
			const FVector Top = Path.Last();
			B.Slot = EStreetSlot::Frond;
			if (bFan)
			{
				const int32 Leaves = Lod > 0 ? 30 : 46;
				const int32 Fingers = Lod > 0 ? 9 : 22;
				for (int32 i = 0; i < Leaves; ++i)
				{
					const double T = (i + 0.5) / Leaves;
					const double Pitch = FMath::Lerp(1.35, -0.55, FMath::Pow(T, 0.85)) + R.FRandRange(-0.10f, 0.10f);
					const double Yaw = i * 2.39996 + R.FRandRange(-0.2f, 0.2f);
					const FVector Dir(FMath::Cos(Yaw) * FMath::Cos(Pitch), FMath::Sin(Yaw) * FMath::Cos(Pitch), FMath::Sin(Pitch));
					const FLinearColor C = FMath::Lerp(FLinearColor(0.115f, 0.165f, 0.040f), FLinearColor(0.150f, 0.150f, 0.050f), float(T * T));
					const double Petiole = R.FRandRange(75.0f, 105.0f);   // 난수는 한 문장에 하나씩: C++ 은 인자를 계산하는 순서를 정하지 않는다 (WD-076 P2-5)
					const double Radius = R.FRandRange(88.0f, 108.0f);
					FanLeaf(B, Top - Z * (T * 55.0), Dir, Petiole, Radius, 0.55 + 0.9 * T, Fingers, C);
				}
				// 마른 잎 치마
				const int32 Dead = Lod > 0 ? 18 : 40;
				for (int32 i = 0; i < Dead; ++i)
				{
					const double Yaw = i * 2.39996;
					const double Pitch = R.FRandRange(-1.35f, -1.05f);
					const FVector Dir(FMath::Cos(Yaw) * FMath::Cos(Pitch), FMath::Sin(Yaw) * FMath::Cos(Pitch), FMath::Sin(Pitch));
					const double Down = R.FRandRange(50.0f, 170.0f);
					const double Radius = R.FRandRange(65.0f, 85.0f);
					const float Shade = R.FRandRange(0.7f, 1.15f);
					FanLeaf(B, Top - Z * Down, Dir, 45.0, Radius, 0.4, Lod > 0 ? 6 : 11, FLinearColor(0.26f, 0.175f, 0.085f) * Shade);
				}
				return;
			}
			const int32 Leaves = Lod > 0 ? 38 : 58;
			for (int32 i = 0; i < Leaves; ++i)
			{
				const double T = (i + 0.5) / Leaves;
				const double Pitch = FMath::Lerp(1.38, -0.30, FMath::Pow(T, 0.9)) + R.FRandRange(-0.07f, 0.07f);
				const FLinearColor C = FMath::Lerp(FLinearColor(0.085f, 0.140f, 0.034f), FLinearColor(0.120f, 0.135f, 0.040f), float(T));
				const double Yaw = i * 2.39996 + R.FRandRange(-0.15f, 0.15f);
				const double Length = R.FRandRange(330.0f, 400.0f);
				FeatherLeaf(B, Top + Z * (18.0 - 40.0 * T), Yaw, Pitch, Length, Lod > 0 ? 15 : 40, Lod > 0 ? 9.0 : 4.6, C, R);
			}
			// 잎이 나는 자리의 두툼한 밑동
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.17f, 0.115f, 0.060f, 1.0f);
			B.Tube(TArray<FVector>{ Top - Z * 75.0, Top - Z * 25.0, Top + Z * 25.0 }, TArray<double>{ 34.0, 52.0, 26.0 }, 10);
		}

		/** 가로수의 꼴 (지어낸 것). 길이는 cm. */
		struct FTreeForm
		{
			int32 Seed;
			int32 Branches;
			/** 줄기가 갈라지는 높이 */
			double Fork;
			/** 가지 끝: 줄기에서 바깥으로, 갈라진 곳에서 위로 */
			double OutMin, OutMax, UpMin, UpMax;
			/** 가운데 가지의 높이 */
			double Leader;
			/** 잎 덩어리의 반지름과 납작한 정도 */
			double Clump, Flat;
		};

		void Tree(FBuilder& B, int32 Lod, const FTreeForm& Form)
		{
			// 저장소의 CC0 잎 그림(searsia_lucida)에서 잎 서너 장이 함께 들어가는 자리 (0~1 UV). 한 장씩 쓰면 잎 하나가 20 cm 로 커 보였다.
			static const FBox2D SprigUv[] = {
				FBox2D(FVector2D(0.026, 0.070), FVector2D(0.178, 0.394)), FBox2D(FVector2D(0.178, 0.234), FVector2D(0.502, 0.396)), FBox2D(FVector2D(0.026, 0.070), FVector2D(0.502, 0.396)) };
			FRandomStream R(Form.Seed);
			const double Fork = Form.Fork;
			BarkTube(B, TArray<FVector>{ FVector(0, 0, -15), FVector(0, 0, 20), FVector(5, 2, Fork * 0.54), FVector(2, 6, Fork) }, TArray<double>{ 21.0, 14.0, 11.5, 11.0 }, Lod > 0 ? 6 : 10);
			TArray<FVector> Blobs;
			for (int32 i = 0; i < Form.Branches; ++i)
			{
				const double Yaw = i * 2.39996 + R.FRandRange(-0.3f, 0.3f);
				const double Out = i == 0 ? 20.0 : R.FRandRange(float(Form.OutMin), float(Form.OutMax));
				const double Up = i == 0 ? Form.Leader : R.FRandRange(float(Form.UpMin), float(Form.UpMax));
				const FVector Tip(FMath::Cos(Yaw) * Out, FMath::Sin(Yaw) * Out, Fork + Up);
				const FVector Mid = FVector(2, 6, Fork) * 0.5 + Tip * 0.5 + FVector(FMath::Cos(Yaw) * 18.0, FMath::Sin(Yaw) * 18.0, -14.0);
				BarkTube(B, TArray<FVector>{ FVector(2, 6, Fork - 12), Mid, Tip }, TArray<double>{ 7.5, 4.5, 1.6 }, Lod > 0 ? 4 : 7);
				Blobs.Add(Tip);
				const double Jx = R.FRandRange(-60.0f, 60.0f);
				const double Jy = R.FRandRange(-60.0f, 60.0f);
				const double Jz = R.FRandRange(10.0f, 70.0f);
				Blobs.Add(Mid * 0.35 + Tip * 0.65 + FVector(Jx, Jy, Jz));
			}
			B.Slot = EStreetSlot::Leaf;
			FVector Center = FVector::ZeroVector;
			for (const FVector& Blob : Blobs)
			{
				Center += Blob / Blobs.Num();
			}
			Center.Z -= 25.0;
			const int32 Leaves = Lod > 0 ? 1100 : 4200;
			// 잎 한 장(그림에서 약 0.17)의 길이: 가까이 약 8 cm, 멀리 약 14 cm
			const double PerUv = Lod > 0 ? 82.0 : 47.0;
			for (int32 i = 0; i < Leaves; ++i)
			{
				const FVector& Blob = Blobs[i % Blobs.Num()];
				const FVector Dir = R.VRand();
				const double Rr = Form.Clump * FMath::Pow(R.FRand(), 0.40f);
				const FVector P = Blob + FVector(Dir.X * Rr, Dir.Y * Rr, Dir.Z * Rr * Form.Flat);
				// 잎의 법선은 우듬지 바깥을 향하게 — 덩어리로 빛을 받는다
				const FVector Outward = ((P - Center).GetSafeNormal() * 0.55 + Dir * 0.35 + Z * 0.35).GetSafeNormal();
				const FVector Face = (Outward + R.VRand() * 0.75).GetSafeNormal();
				const FVector A = FVector::CrossProduct(Face, R.VRand()).GetSafeNormal();
				const FVector C = FVector::CrossProduct(Face, A).GetSafeNormal();
				const FBox2D& Uv = SprigUv[R.RandHelper(UE_ARRAY_COUNT(SprigUv))];
				const double S = PerUv * R.FRandRange(0.8f, 1.2f);
				const bool bFlip = R.FRand() < 0.5f;
				const FVector2D UvSize = Uv.GetSize();
				const double Sx = S * UvSize.X * 0.5, Sy = S * UvSize.Y * 0.5;
				const double U0 = bFlip ? Uv.Max.X : Uv.Min.X, U1 = bFlip ? Uv.Min.X : Uv.Max.X;
				const double Deep = FMath::Clamp(Rr / Form.Clump, 0.0, 1.0);
				const FLinearColor Col = Grey(FMath::Lerp(0.35, 1.0, Deep));
				const FVector2D Zero = FVector2D::ZeroVector;
				const int32 V0 = B.Vert(P - A * Sx - C * Sy, Outward, A, FVector2D(U0, Uv.Min.Y), Zero, Col);
				const int32 V1 = B.Vert(P + A * Sx - C * Sy, Outward, A, FVector2D(U1, Uv.Min.Y), Zero, Col);
				const int32 V2 = B.Vert(P + A * Sx + C * Sy, Outward, A, FVector2D(U1, Uv.Max.Y), Zero, Col);
				const int32 V3 = B.Vert(P - A * Sx + C * Sy, Outward, A, FVector2D(U0, Uv.Max.Y), Zero, Col);
				B.Tri(V0, V1, V2);
				B.Tri(V0, V2, V3);
			}
		}

	}

	int32 FBuilder::Vert(const FVector& P, const FVector& N, const FVector& T, const FVector2D& Uv0, const FVector2D& Uv1, const FLinearColor& C)
	{
		FSection& S = Cur();
		S.N.Add(N);
		// 접선은 법선에 수직으로 다듬는다
		FVector Tan = (T - N * FVector::DotProduct(T, N)).GetSafeNormal();
		if (Tan.IsNearlyZero())
		{
			Tan = FVector::CrossProduct(N, FMath::Abs(N.Z) < 0.9 ? FVector(0, 0, 1) : FVector(1, 0, 0)).GetSafeNormal();
		}
		S.T.Add(Tan);
		S.Uv0.Add(Uv0);
		S.Uv1.Add(Uv1);
		S.C.Add(C);
		return S.P.Add(P);
	}

	void FBuilder::Tri(int32 A, int32 B, int32 C)
	{
		FSection& S = Cur();
		// 언리얼(왼손 좌표)의 앞면: (B-A)×(C-A) 가 법선의 반대를 향한다
		const FVector G = FVector::CrossProduct(S.P[B] - S.P[A], S.P[C] - S.P[A]);
		if (FVector::DotProduct(G, S.N[A] + S.N[B] + S.N[C]) > 0.0)
		{
			Swap(B, C);
		}
		S.I.Append({ A, B, C });
	}

	void FBuilder::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N, const FVector& T, const FLinearColor* Colors)
	{
		const FVector Bi = FVector::CrossProduct(N, T);
		const FVector Pts[] = { A, B, C, D };
		int32 V[4];
		for (int32 i = 0; i < 4; ++i)
		{
			V[i] = Vert(Pts[i], N, T, FVector2D(FVector::DotProduct(Pts[i], T) / 100.0, FVector::DotProduct(Pts[i], Bi) / 100.0), FVector2D(1.0, 1.0), Colors ? Colors[i] : Color);
		}
		Tri(V[0], V[1], V[2]);
		Tri(V[0], V[2], V[3]);
	}

	void FBuilder::Box(const FVector& Min, const FVector& Max, uint32 Skip)
	{
		const FVector A = Min, B = Max;
		if (!(Skip & 1)) { Quad(FVector(A.X, A.Y, A.Z), FVector(A.X, B.Y, A.Z), FVector(A.X, B.Y, B.Z), FVector(A.X, A.Y, B.Z), -X, Y); }
		if (!(Skip & 2)) { Quad(FVector(B.X, A.Y, A.Z), FVector(B.X, B.Y, A.Z), FVector(B.X, B.Y, B.Z), FVector(B.X, A.Y, B.Z), X, -Y); }
		if (!(Skip & 4)) { Quad(FVector(A.X, A.Y, A.Z), FVector(B.X, A.Y, A.Z), FVector(B.X, A.Y, B.Z), FVector(A.X, A.Y, B.Z), -Y, -X); }
		if (!(Skip & 8)) { Quad(FVector(A.X, B.Y, A.Z), FVector(B.X, B.Y, A.Z), FVector(B.X, B.Y, B.Z), FVector(A.X, B.Y, B.Z), Y, X); }
		if (!(Skip & 16)) { Quad(FVector(A.X, A.Y, A.Z), FVector(B.X, A.Y, A.Z), FVector(B.X, B.Y, A.Z), FVector(A.X, B.Y, A.Z), -Z, X); }
		if (!(Skip & 32)) { Quad(FVector(A.X, A.Y, B.Z), FVector(B.X, A.Y, B.Z), FVector(B.X, B.Y, B.Z), FVector(A.X, B.Y, B.Z), Z, X); }
	}

	void FBuilder::Tube(TConstArrayView<FVector> Path, TConstArrayView<double> Radii, int32 Sides, bool bCap)
	{
		check(Path.Num() == Radii.Num() && Path.Num() >= 2 && Sides >= 3);
		const FVector Axis = (Path.Last() - Path[0]).GetSafeNormal();
		const FVector Ref = FMath::Abs(Axis.Z) < 0.95 ? Z : X;
		const FVector E1 = FVector::CrossProduct(Axis, Ref).GetSafeNormal();
		const FVector E2 = FVector::CrossProduct(Axis, E1).GetSafeNormal();
		const int32 First = Cur().P.Num();
		double Along = 0.0;
		for (int32 i = 0; i < Path.Num(); ++i)
		{
			Along += i > 0 ? FVector::Dist(Path[i], Path[i - 1]) : 0.0;
			const int32 A = FMath::Max(i - 1, 0), C = FMath::Min(i + 1, Path.Num() - 1);
			const double Slope = (Radii[C] - Radii[A]) / FMath::Max(FVector::Dist(Path[C], Path[A]), 0.01);
			for (int32 s = 0; s <= Sides; ++s)
			{
				const double Ang = 2.0 * PI * s / Sides;
				const FVector D = E1 * FMath::Cos(Ang) + E2 * FMath::Sin(Ang);
				Vert(Path[i] + D * Radii[i], (D - Axis * Slope).GetSafeNormal(), Axis, FVector2D(double(s) / Sides, Along), FVector2D(1.0, 1.0), Color);
			}
		}
		for (int32 i = 0; i + 1 < Path.Num(); ++i)
		{
			for (int32 s = 0; s < Sides; ++s)
			{
				const int32 A = First + i * (Sides + 1) + s, C = A + Sides + 1;
				Tri(A, A + 1, C + 1);
				Tri(A, C + 1, C);
			}
		}
		if (bCap)
		{
			for (const int32 End : { 0, Path.Num() - 1 })
			{
				const FVector N = End == 0 ? -Axis : Axis;
				const int32 Center = Vert(Path[End], N, E1, FVector2D::ZeroVector, FVector2D(1.0, 1.0), Color);
				for (int32 s = 0; s < Sides; ++s)
				{
					const double A0 = 2.0 * PI * s / Sides, A1 = 2.0 * PI * (s + 1) / Sides;
					const int32 V0 = Vert(Path[End] + (E1 * FMath::Cos(A0) + E2 * FMath::Sin(A0)) * Radii[End], N, E1, FVector2D::ZeroVector, FVector2D(1.0, 1.0), Color);
					const int32 V1 = Vert(Path[End] + (E1 * FMath::Cos(A1) + E2 * FMath::Sin(A1)) * Radii[End], N, E1, FVector2D::ZeroVector, FVector2D(1.0, 1.0), Color);
					Tri(Center, V0, V1);
				}
			}
		}
	}

	void FBuilder::Glass(double X0, double X1, double Z0, double Z1, double Depth, double RoomH)
	{
		Slot = EStreetSlot::Glass;
		const FVector2D Room(BayW / 100.0, RoomH / 100.0);
		auto V = [&](double Px, double Pz) { return Vert(FVector(Px, Depth, Pz), Y, X, FVector2D(Px / 100.0, (RoomH - Pz) / 100.0), Room, FLinearColor::White); };
		const int32 A = V(X0, Z0), B = V(X1, Z0), C = V(X1, Z1), D = V(X0, Z1);
		Tri(A, B, C);
		Tri(A, C, D);
	}

	int32 FBuilder::NumTriangles() const
	{
		int32 Count = 0;
		for (const FSection& S : Sections)
		{
			Count += S.I.Num() / 3;
		}
		return Count;
	}

	void BuildPart(EStreetPart Part, int32 Lod, FBuilder& B)
	{
		const FLinearColor Steel(0.10f, 0.105f, 0.11f, 1.0f);
		switch (Part)
		{
		case EStreetPart::WallBlank:
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0);
			B.Quad(FVector(0, 0, 0), FVector(BayW, 0, 0), FVector(BayW, 0, FloorH), FVector(0, 0, FloorH), Y, X);
			break;
		case EStreetPart::WindowPunched:
			WallHole(B, BayW, FloorH, 100, 260, 92, 262, 22);
			Window(B, 100, 260, 92, 262, 20, FloorH, Lod, { 0.5 }, { 0.68 });
			Sill(B, 100, 260, 92);
			break;
		case EStreetPart::WindowPair:
			// 구멍 하나를 넓게 내고 가운데 기둥을 다시 채운다
			WallHole(B, BayW, FloorH, 62, 298, 78, 270, 24);
			Window(B, 62, 164, 78, 270, 22, FloorH, Lod, {}, { 0.5 });
			Window(B, 196, 298, 78, 270, 22, FloorH, Lod, {}, { 0.5 });
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(0.97);
			B.Box(FVector(164, -24, 78), FVector(196, 0, 270), (1 << 2) | (1 << 4) | (1 << 5));
			Sill(B, 62, 298, 78);
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			B.Box(FVector(50, -2, 270), FVector(310, 6, 288), 1 << 2);
			break;
		case EStreetPart::WindowWide:
			WallHole(B, BayW, FloorH, 22, 338, 82, 272, 20);
			Window(B, 22, 338, 82, 272, 18, FloorH, Lod, { 0.25, 0.75 }, {});
			Sill(B, 22, 338, 82);
			break;
		case EStreetPart::WindowArch:
			ArchWindow(B, Lod);
			break;
		case EStreetPart::BalconyBars:
			Balcony(B, false, Lod);
			break;
		case EStreetPart::BalconyGlass:
			Balcony(B, true, Lod);
			break;
		case EStreetPart::CurtainBay:
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.75);
			B.Quad(FVector(0, 0, 0), FVector(BayW, 0, 0), FVector(BayW, 0, 62), FVector(0, 0, 62), Y, X);
			B.Glass(0, BayW, 62, FloorH, -2.0, FloorH);
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(1.0);
			for (const double C : { 0.0, 120.0, 240.0 })
			{
				B.Box(FVector(C - 2.5, -2, 0), FVector(C + 2.5, 12, FloorH), (1 << 2) | (1 << 4) | (1 << 5));
			}
			B.Box(FVector(0, -2, 58), FVector(BayW, 8, 64), (1 << 2) | 3);
			B.Box(FVector(0, -2, FloorH - 5), FVector(BayW, 8, FloorH), (1 << 2) | 3);
			if (Lod == 0)
			{
				B.Box(FVector(0, -2, 248), FVector(BayW, 4, 252), (1 << 2) | 3);
			}
			break;
		case EStreetPart::ParkingBay:
			// 열린 주차 건물: 허리벽 위로 어두운 속이 보인다
			WallHole(B, BayW, FloorH, 0, BayW, 112, 268, 60);
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.02f, 0.02f, 0.021f, 1.0f);
			B.Quad(FVector(0, -60, 112), FVector(BayW, -60, 112), FVector(BayW, -60, 268), FVector(0, -60, 268), Y, X);
			break;
		case EStreetPart::ShopBay:
			Shop(B, false, Lod);
			break;
		case EStreetPart::ShopDoor:
			Shop(B, true, Lod);
			break;
		case EStreetPart::Cornice:
		{
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			const FVector2D Profile[] = { { 0, 0 }, { 6, 4 }, { 6, 14 }, { 14, 22 }, { 26, 27 }, { 30, 33 }, { 40, 36 }, { 42, 50 }, { 0, 54 } };
			Extrude(B, Profile, 0, BayW);
			if (Lod == 0)
			{
				// 받침(덴틸)
				for (int32 i = 0; i < 12; ++i)
				{
					B.Box(FVector(6 + i * 30.0, 5, 15), FVector(20 + i * 30.0, 22, 27), 1 << 2);
				}
			}
			break;
		}
		case EStreetPart::BeltCourse:
		{
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			const FVector2D Profile[] = { { 0, -8 }, { 7, -5 }, { 9, 4 }, { 0, 8 } };
			Extrude(B, Profile, 0, BayW);
			break;
		}
		case EStreetPart::Parapet:
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0);
			B.Quad(FVector(0, 0, 0), FVector(BayW, 0, 0), FVector(BayW, 0, 95), FVector(0, 0, 95), Y, X);
			B.Quad(FVector(0, -22, 0), FVector(BayW, -22, 0), FVector(BayW, -22, 95), FVector(0, -22, 95), -Y, -X);
			B.Color = WallC(1.0, true);
			B.Box(FVector(0, -26, 95), FVector(BayW, 5, 103));
			break;
		case EStreetPart::Pilaster:
			B.Slot = EStreetSlot::Wall;
			B.Color = WallC(1.0, true);
			B.Box(FVector(-24, -2, 0), FVector(24, 13, FloorH), (1 << 2) | (1 << 4) | (1 << 5));
			break;
		case EStreetPart::Awning:
		{
			B.Slot = EStreetSlot::Metal;
			const int32 Stripes = 12;
			for (int32 i = 0; i < Stripes; ++i)
			{
				const double A0 = 8.0 + (BayW - 16.0) * i / Stripes, A1 = 8.0 + (BayW - 16.0) * (i + 1) / Stripes;
				B.Color = (i & 1) ? Grey(1.0) : FLinearColor(0.95f, 0.92f, 0.85f, 1.0f);
				const FVector N = FVector(0, 0.42, 1.0).GetSafeNormal();
				B.Quad(FVector(A0, 10, 346), FVector(A1, 10, 346), FVector(A1, 150, 287), FVector(A0, 150, 287), N, X);
				B.Quad(FVector(A0, 10, 345), FVector(A1, 10, 345), FVector(A1, 149, 286), FVector(A0, 149, 286), -N, X);
				B.Quad(FVector(A0, 150, 287), FVector(A1, 150, 287), FVector(A1, 151, 262), FVector(A0, 151, 262), Y, X);
				B.Quad(FVector(A0, 149, 287), FVector(A1, 149, 287), FVector(A1, 150, 262), FVector(A0, 150, 262), -Y, X);
			}
			break;
		}
		case EStreetPart::Fin:
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(1.0);
			B.Box(FVector(-4, 0, 0), FVector(4, 45, FloorH), (1 << 2) | (1 << 4) | (1 << 5));
			break;
		case EStreetPart::RoofUnit:
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.42f, 0.43f, 0.43f, 1.0f);
			B.Box(FVector(-110, -80, 14), FVector(110, 80, 150));
			B.Color = Grey(0.10);
			for (int32 i = 0; i < 7; ++i)
			{
				B.Box(FVector(-98, 79, 28 + i * 16.0), FVector(98, 82, 37 + i * 16.0));
				B.Box(FVector(109, -66, 28 + i * 16.0), FVector(112, 66, 37 + i * 16.0));
			}
			B.Color = Grey(0.3);
			B.Tube(TArray<FVector>{ FVector(-45, 0, 150), FVector(-45, 0, 168) }, TArray<double>{ 46.0, 46.0 }, 16);
			B.Box(FVector(-100, -70, 0), FVector(-80, 70, 14));
			B.Box(FVector(80, -70, 0), FVector(100, 70, 14));
			break;
		case EStreetPart::Lamp:
			B.Slot = EStreetSlot::Metal;
			B.Color = Steel;
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 55), FVector(0, 0, 65) }, TArray<double>{ 17.0, 15.0, 8.5 }, 12);
			B.Tube(TArray<FVector>{ FVector(0, 0, 60), FVector(0, 0, 780) }, TArray<double>{ 8.0, 5.0 }, 10);
			// 도로 쪽(+Y)으로 뻗는 팔
			B.Tube(TArray<FVector>{ FVector(0, 0, 740), FVector(0, 45, 800), FVector(0, 120, 826), FVector(0, 185, 830) }, TArray<double>{ 4.0, 3.6, 3.2, 3.0 }, 8);
			B.Box(FVector(-15, 170, 823), FVector(15, 250, 836));
			B.Slot = EStreetSlot::Light;
			B.Color = FLinearColor(0.42f, 0.42f, 0.40f, 1.0f);
			B.Quad(FVector(-12, 178, 822.5), FVector(12, 178, 822.5), FVector(12, 246, 822.5), FVector(-12, 246, 822.5), -Z, X);
			break;
		case EStreetPart::SignalPole:
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.34);
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 30), FVector(0, 0, 32) }, TArray<double>{ 24.0, 24.0, 14.0 }, 12);
			B.Tube(TArray<FVector>{ FVector(0, 0, 20), FVector(0, 0, 640) }, TArray<double>{ 13.0, 9.5 }, 12);
			B.Tube(TArray<FVector>{ FVector(0, 0, 560), FVector(0, 320, 598), FVector(0, 720, 612) }, TArray<double>{ 8.5, 6.5, 4.5 }, 10);
			break;
		case EStreetPart::SignalHead:
		{
			// 등이 +X 를 본다. 원점 = 몸통 가운데
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.018);
			B.Box(FVector(-12, -17, -52), FVector(9, 17, 52));
			B.Box(FVector(-13, -27, -62), FVector(-10, 27, 62));
			const FLinearColor Lights[] = { FLinearColor(0.10f, 0.004f, 0.002f), FLinearColor(0.09f, 0.045f, 0.002f), FLinearColor(0.02f, 0.80f, 0.42f) };
			for (int32 i = 0; i < 3; ++i)
			{
				const double C = 33.0 - i * 33.0;
				B.Slot = EStreetSlot::Light;
				B.Color = Lights[i];
				B.Tube(TArray<FVector>{ FVector(9, 0, C), FVector(10.5, 0, C) }, TArray<double>{ 12.5, 12.0 }, 16);
				B.Slot = EStreetSlot::Metal;
				B.Color = Grey(0.018);
				for (int32 s = 0; s < 10; ++s)
				{
					const double A0 = FMath::Lerp(-0.25, PI + 0.25, s / 10.0), A1 = FMath::Lerp(-0.25, PI + 0.25, (s + 1) / 10.0);
					const FVector D0(0, FMath::Cos(A0) * 14.0, FMath::Sin(A0) * 14.0), D1(0, FMath::Cos(A1) * 14.0, FMath::Sin(A1) * 14.0);
					const FVector C0(9, 0, C), C1(27, 0, C);
					B.Quad(C0 + D0, C0 + D1, C1 + D1, C1 + D0, (D0 + D1).GetSafeNormal(), X);
					B.Quad(C0 + D0 * 0.95, C0 + D1 * 0.95, C1 + D1 * 0.95, C1 + D0 * 0.95, -(D0 + D1).GetSafeNormal(), X);
				}
			}
			break;
		}
		case EStreetPart::Bench:
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.23f, 0.125f, 0.058f, 1.0f);
			for (int32 i = 0; i < 5; ++i)
			{
				B.Box(FVector(-90, -22 + i * 9.5, 43), FVector(90, -14.5 + i * 9.5, 46.5));
			}
			for (int32 i = 0; i < 4; ++i)
			{
				B.Box(FVector(-90, -29 - i * 1.6, 54 + i * 10.0), FVector(90, -26 - i * 1.6, 61.5 + i * 10.0));
			}
			B.Color = Steel;
			for (const double C : { -72.0, 72.0 })
			{
				B.Box(FVector(C - 3, -26, 0), FVector(C + 3, -21, 43));
				B.Box(FVector(C - 3, 18, 0), FVector(C + 3, 23, 43));
				B.Box(FVector(C - 3, -36, 39), FVector(C + 3, 25, 43));
				B.Box(FVector(C - 3, -38, 39), FVector(C + 3, -33, 94));
				B.Box(FVector(C - 3, -30, 62), FVector(C + 3, 22, 66));
			}
			break;
		case EStreetPart::Bin:
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.035f, 0.065f, 0.05f, 1.0f);
			B.Tube(TArray<FVector>{ FVector(0, 0, 3), FVector(0, 0, 86), FVector(0, 0, 92) }, TArray<double>{ 27.0, 30.0, 32.0 }, 18);
			B.Color = Grey(0.02);
			B.Tube(TArray<FVector>{ FVector(0, 0, 92), FVector(0, 0, 100), FVector(0, 0, 108) }, TArray<double>{ 25.0, 25.0, 12.0 }, 18);
			break;
		case EStreetPart::Meter:
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.36);
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 112) }, TArray<double>{ 3.0, 3.0 }, 8);
			B.Color = FLinearColor(0.12f, 0.13f, 0.14f, 1.0f);
			B.Tube(TArray<FVector>{ FVector(0, 0, 110), FVector(0, 0, 118), FVector(0, 0, 134), FVector(0, 0, 144) }, TArray<double>{ 5.0, 9.0, 9.5, 4.0 }, 12);
			break;
		case EStreetPart::Hydrant:
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.62f, 0.44f, 0.04f, 1.0f);
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 6), FVector(0, 0, 7), FVector(0, 0, 54), FVector(0, 0, 57), FVector(0, 0, 62), FVector(0, 0, 72), FVector(0, 0, 78) },
				TArray<double>{ 17.0, 17.0, 11.0, 11.0, 15.0, 15.0, 9.0, 4.0 }, 14);
			B.Tube(TArray<FVector>{ FVector(-20, 0, 40), FVector(20, 0, 40) }, TArray<double>{ 6.0, 6.0 }, 10);
			B.Tube(TArray<FVector>{ FVector(0, 0, 38), FVector(0, 20, 38) }, TArray<double>{ 8.0, 8.0 }, 10);
			break;
		case EStreetPart::Umbrella:
		{
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.30f, 0.20f, 0.10f, 1.0f);
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 262) }, TArray<double>{ 2.4, 2.4 }, 8);
			const int32 Panels = 8;
			for (int32 i = 0; i < Panels; ++i)
			{
				const double A0 = 2.0 * PI * i / Panels, A1 = 2.0 * PI * (i + 1) / Panels;
				const FVector P0(FMath::Cos(A0) * 140, FMath::Sin(A0) * 140, 212), P1(FMath::Cos(A1) * 140, FMath::Sin(A1) * 140, 212), Apex(0, 0, 262);
				const FVector N = ((P0 + P1) * 0.5 - FVector(0, 0, 212) + Z * 260.0).GetSafeNormal();
				B.Color = Grey((i & 1) ? 0.95 : 0.86);
				for (const double S : { 1.0, -1.0 })
				{
					const FVector Off = N * (S < 0 ? -0.6 : 0.0);
					const FLinearColor C = B.Color * (S < 0 ? 0.6f : 1.0f);
					const int32 V0 = B.Vert(P0 + Off, N * S, (P1 - P0).GetSafeNormal(), FVector2D::ZeroVector, FVector2D(1, 1), C);
					const int32 V1 = B.Vert(P1 + Off, N * S, (P1 - P0).GetSafeNormal(), FVector2D::ZeroVector, FVector2D(1, 1), C);
					const int32 V2 = B.Vert(Apex + Off, N * S, (P1 - P0).GetSafeNormal(), FVector2D::ZeroVector, FVector2D(1, 1), C);
					B.Tri(V0, V1, V2);
				}
				const FVector No = ((P0 + P1) * 0.5 - FVector(0, 0, 212)).GetSafeNormal();
				B.Quad(P0, P1, P1 - Z * 16.0, P0 - Z * 16.0, No, (P1 - P0).GetSafeNormal());
				B.Quad(P0, P1, P1 - Z * 16.0, P0 - Z * 16.0, -No, (P1 - P0).GetSafeNormal());
			}
			break;
		}
		case EStreetPart::CafeSet:
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.55);
			B.Tube(TArray<FVector>{ FVector(0, 0, 72), FVector(0, 0, 75) }, TArray<double>{ 38.0, 38.0 }, 20);
			B.Color = Steel;
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 3), FVector(0, 0, 4), FVector(0, 0, 72) }, TArray<double>{ 22.0, 22.0, 3.0, 3.0 }, 12);
			for (const double S : { -1.0, 1.0 })
			{
				const double C = 72.0 * S;
				B.Color = FLinearColor(0.24f, 0.13f, 0.06f, 1.0f);
				B.Box(FVector(C - 20, -20, 43), FVector(C + 20, 20, 46));
				B.Box(FVector(C + 18 * S - 1.5, -20, 58), FVector(C + 18 * S + 1.5, 20, 86));
				B.Color = Steel;
				for (const double Lx : { -18.0, 18.0 })
				{
					for (const double Ly : { -18.0, 18.0 })
					{
						B.Box(FVector(C + Lx - 1.2, Ly - 1.2, 0), FVector(C + Lx + 1.2, Ly + 1.2, Lx * S > 0 ? 84.0 : 43.0));
					}
				}
			}
			break;
		case EStreetPart::FencePanel:
			// 절벽 가장자리의 난간: 콘크리트 기둥 + 통나무꼴 가로대 (길이 300)
			B.Slot = EStreetSlot::Concrete;
			B.Color = FLinearColor(0.42f, 0.38f, 0.32f, 0.0f);
			B.Box(FVector(-10, -10, -20), FVector(10, 10, 112));
			B.Box(FVector(10, -5, 84), FVector(290, 5, 96));
			B.Box(FVector(10, -5, 46), FVector(290, 5, 57));
			break;
		case EStreetPart::SignPost:
			B.Slot = EStreetSlot::Metal;
			B.Color = Grey(0.45);
			B.Tube(TArray<FVector>{ FVector(0, 0, 0), FVector(0, 0, 265) }, TArray<double>{ 2.6, 2.6 }, 8);
			B.Color = Grey(0.80);
			B.Box(FVector(2.6, -15, 208), FVector(3.4, 15, 255));
			B.Color = FLinearColor(0.02f, 0.20f, 0.07f, 1.0f);
			B.Box(FVector(3.4, -12.5, 236), FVector(3.7, 12.5, 252));
			B.Box(FVector(3.4, -12.5, 212), FVector(3.7, 12.5, 216));
			B.Box(FVector(3.4, -9, 221), FVector(3.7, 9, 231));
			break;
		case EStreetPart::UtilityBox:
			B.Slot = EStreetSlot::Metal;
			B.Color = FLinearColor(0.20f, 0.25f, 0.20f, 1.0f);
			B.Box(FVector(-42, -28, 8), FVector(42, 28, 130));
			B.Box(FVector(-45, -31, 130), FVector(45, 31, 134));
			B.Color = Grey(0.05);
			B.Box(FVector(-0.6, 27.5, 14), FVector(0.6, 28.6, 126));
			B.Slot = EStreetSlot::Concrete;
			B.Color = FLinearColor(0.38f, 0.37f, 0.35f, 0.0f);
			B.Box(FVector(-50, -36, 0), FVector(50, 36, 8));
			break;
		case EStreetPart::Planter:
			B.Slot = EStreetSlot::Concrete;
			B.Color = FLinearColor(0.40f, 0.385f, 0.36f, 0.0f);
			B.Box(FVector(-75, -30, 0), FVector(75, -24, 52));
			B.Box(FVector(-75, 24, 0), FVector(75, 30, 52));
			B.Box(FVector(-75, -24, 0), FVector(-69, 24, 52));
			B.Box(FVector(69, -24, 0), FVector(75, 24, 52));
			B.Color = FLinearColor(0.045f, 0.032f, 0.022f, 0.0f);
			B.Quad(FVector(-69, -24, 45), FVector(69, -24, 45), FVector(69, 24, 45), FVector(-69, 24, 45), Z, X);
			break;
		case EStreetPart::PalmFan:
			Palm(B, true, Lod);
			break;
		case EStreetPart::PalmDate:
			Palm(B, false, Lod);
			break;
		case EStreetPart::StreetTree:
			// 잎 덩어리의 넓이가 비슷하고 가지의 꼴이 다른 세 그루 (지어낸 것)
			Tree(B, Lod, { 29, 7, 260.0, 105.0, 185.0, 130.0, 270.0, 330.0, 92.0, 0.72 });
			break;
		case EStreetPart::StreetTreeTall:
			Tree(B, Lod, { 57, 8, 285.0, 55.0, 125.0, 120.0, 400.0, 450.0, 84.0, 1.05 });
			break;
		case EStreetPart::StreetTreeWide:
			Tree(B, Lod, { 83, 8, 225.0, 150.0, 250.0, 125.0, 215.0, 235.0, 96.0, 0.58 });
			break;
		case EStreetPart::GrassTuft:
		{
			B.Slot = EStreetSlot::Frond;
			FRandomStream R(5);
			const int32 Blades = Lod > 0 ? 9 : 26;
			for (int32 i = 0; i < Blades; ++i)
			{
				const double Yaw = R.FRandRange(0.0f, 6.28f), Rad = 26.0 * FMath::Sqrt(R.FRand());
				const FVector P(FMath::Cos(Yaw) * Rad, FMath::Sin(Yaw) * Rad, -1.0);
				const double A = R.FRandRange(0.0f, 6.28f), H = R.FRandRange(5.0f, 11.0f), W = Lod > 0 ? 1.4 : 0.55;
				const FVector Side(FMath::Cos(A), FMath::Sin(A), 0);
				const double LeanX = R.FRandRange(0.5f, 4.5f);
				const double LeanY = R.FRandRange(0.5f, 4.5f);
				const FVector Lean(-Side.Y * LeanX, Side.X * LeanY, 0);
				FLinearColor C0(0.045f, 0.080f, 0.018f, 0.0f), C1(0.120f, 0.165f, 0.045f, 0.10f);
				// 풀잎의 법선은 위 — 잔디밭과 같은 밝기로 이어진다
				const int32 V0 = B.Vert(P - Side * W, Z, Side, FVector2D::ZeroVector, FVector2D::ZeroVector, C0);
				const int32 V1 = B.Vert(P + Side * W, Z, Side, FVector2D::ZeroVector, FVector2D::ZeroVector, C0);
				const int32 V2 = B.Vert(P + Lean + Z * H, Z, Side, FVector2D::ZeroVector, FVector2D::ZeroVector, C1);
				B.Tri(V0, V1, V2);
			}
			break;
		}
		case EStreetPart::Num:
			break;
		}
	}

	const TCHAR* PartName(EStreetPart Part)
	{
		static const TCHAR* const Names[] = {
			TEXT("WallBlank"), TEXT("WindowPunched"), TEXT("WindowPair"), TEXT("WindowWide"), TEXT("WindowArch"), TEXT("BalconyBars"), TEXT("BalconyGlass"), TEXT("CurtainBay"), TEXT("ParkingBay"), TEXT("ShopBay"), TEXT("ShopDoor"),
			TEXT("Cornice"), TEXT("BeltCourse"), TEXT("Parapet"), TEXT("Pilaster"), TEXT("Awning"), TEXT("Fin"),
			TEXT("RoofUnit"), TEXT("Lamp"), TEXT("SignalPole"), TEXT("SignalHead"), TEXT("Bench"), TEXT("Bin"), TEXT("Meter"), TEXT("Hydrant"), TEXT("Umbrella"), TEXT("CafeSet"), TEXT("FencePanel"), TEXT("SignPost"), TEXT("UtilityBox"), TEXT("Planter"),
			TEXT("PalmFan"), TEXT("PalmDate"), TEXT("StreetTree"), TEXT("StreetTreeTall"), TEXT("StreetTreeWide"), TEXT("GrassTuft") };
		static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EStreetPart::Num), "부품 이름의 수가 종류의 수와 다릅니다");
		return Part < EStreetPart::Num ? Names[static_cast<int32>(Part)] : TEXT("?");
	}

	bool CanBuildMeshes()
	{
		return FApp::CanEverRender() || !FPlatformProperties::RequiresCookedData();
	}

	double WorldTileCm(EStreetSlot Slot)
	{
		return Slot == EStreetSlot::Wall ? 260.0 : Slot == EStreetSlot::Concrete ? 300.0 : 0.0;
	}

	/** 텍스처 한 장이 덮는 크기 (cm): 월드 타일이 있으면 그것, 없으면 UV0 에서 (면적의 비). UV 가 없으면 100. */
	static double TextureCm(EStreetSlot Slot, const FSection& Sec)
	{
		const double World = WorldTileCm(Slot);
		if (World > 0.0)
		{
			return World;
		}
		double Area = 0.0, UvArea = 0.0;
		for (int32 i = 0; i + 2 < Sec.I.Num(); i += 3)
		{
			const int32 A = Sec.I[i], B = Sec.I[i + 1], C = Sec.I[i + 2];
			Area += FVector::CrossProduct(Sec.P[B] - Sec.P[A], Sec.P[C] - Sec.P[A]).Size();
			UvArea += FMath::Abs(FVector2D::CrossProduct(FVector2D(Sec.Uv0[B] - Sec.Uv0[A]), FVector2D(Sec.Uv0[C] - Sec.Uv0[A])));
		}
		return UvArea > 1.0e-9 && Area > 0.0 ? FMath::Sqrt(Area / UvArea) : 100.0;
	}

	UStaticMesh* MakeStaticMesh(UObject* Outer, EStreetPart Part, TConstArrayView<UMaterialInterface*> Materials, uint32* InOutHash)
	{
		constexpr int32 Lods = 2;
		FBuilder Built[Lods];
		for (int32 Lod = 0; Lod < Lods; ++Lod)
		{
			BuildPart(Part, Lod, Built[Lod]);
			for (int32 s = 0; InOutHash && s < static_cast<int32>(EStreetSlot::Num); ++s)
			{
				const FSection& Sec = Built[Lod].Sections[s];
				TArray<int32> Q;
				Q.Reserve(Sec.P.Num() * 3 + 1);
				Q.Add(Sec.I.Num());
				for (const FVector& P : Sec.P)
				{
					Q.Add(Quantize(P.X, 0.1));
					Q.Add(Quantize(P.Y, 0.1));
					Q.Add(Quantize(P.Z, 0.1));
				}
				*InOutHash = FCrc::MemCrc32(Q.GetData(), Q.Num() * sizeof(int32), *InOutHash);
			}
		}
		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
		TArray<int32> Used;
		for (int32 s = 0; s < static_cast<int32>(EStreetSlot::Num); ++s)
		{
			if (Built[0].Sections[s].I.Num() > 0)
			{
				const FName Name(*FString::Printf(TEXT("Slot%d"), s));
				// 세 번째 인자(가져온 칸 이름)는 에디터 빌드에만 있다 — 패키지에서 컴파일되지 않았다 (WD-076 수정 1차)
				FStaticMaterial Slot(Materials.IsValidIndex(s) ? Materials[s] : nullptr, Name);
				Slot.ImportedMaterialSlotName = Name;
				// 텍스처 스트리밍이 쓰는 값. 에디터는 비어 있으면 스스로 재지만 패키지는 재지 않아 엔진 ensure 가 났다 (CONSULT-071 N1). 고정해 두어 둘이 같은 값을 쓴다.
				Slot.UVChannelData = FMeshUVChannelInfo(static_cast<float>(TextureCm(static_cast<EStreetSlot>(s), Built[0].Sections[s])));
				Slot.UVChannelData.bOverrideDensities = true;
				Mesh->GetStaticMaterials().Add(MoveTemp(Slot));
				Used.Add(s);
			}
		}
		FMeshDescription Desc[Lods];
		TArray<const FMeshDescription*> Pointers;
		for (int32 Lod = 0; Lod < Lods; ++Lod)
		{
			FStaticMeshAttributes Attr(Desc[Lod]);
			Attr.Register();
			Attr.GetVertexInstanceUVs().SetNumChannels(2);
			// 뺀 재질 칸이 있어도 두 단계의 칸 번호가 같게, 쓰는 칸 전부에 묶음을 만든다
			for (const int32 s : Used)
			{
				const FPolygonGroupID Group = Desc[Lod].CreatePolygonGroup();
				Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(*FString::Printf(TEXT("Slot%d"), s));
				const FSection& Sec = Built[Lod].Sections[s];
				TArray<FVertexInstanceID> Ids;
				Ids.Reserve(Sec.P.Num());
				for (int32 i = 0; i < Sec.P.Num(); ++i)
				{
					const FVertexID V = Desc[Lod].CreateVertex();
					Attr.GetVertexPositions()[V] = FVector3f(Sec.P[i]);
					const FVertexInstanceID Vi = Desc[Lod].CreateVertexInstance(V);
					Attr.GetVertexInstanceNormals()[Vi] = FVector3f(Sec.N[i]);
					Attr.GetVertexInstanceTangents()[Vi] = FVector3f(Sec.T[i]);
					Attr.GetVertexInstanceBinormalSigns()[Vi] = 1.0f;
					// 메시 만들기는 색을 sRGB 바이트로 바꿔 넣고 셰이더는 바이트를 그대로 읽는다 — 셰이더가 우리가 쓴 값을 보게 미리 되돌린다
					const FColor Raw = Sec.C[i].GetClamped().ToFColor(false);
					Attr.GetVertexInstanceColors()[Vi] = FVector4f(FLinearColor::FromSRGBColor(Raw));
					Attr.GetVertexInstanceUVs().Set(Vi, 0, FVector2f(Sec.Uv0[i]));
					Attr.GetVertexInstanceUVs().Set(Vi, 1, FVector2f(Sec.Uv1[i]));
					Ids.Add(Vi);
				}
				for (int32 i = 0; i + 2 < Sec.I.Num(); i += 3)
				{
					Desc[Lod].CreateTriangle(Group, { Ids[Sec.I[i]], Ids[Sec.I[i + 1]], Ids[Sec.I[i + 2]] });
				}
			}
			Pointers.Add(&Desc[Lod]);
		}
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;              // 실행 중에 만든다 (쿠킹된 게임에서도 되는 길)
		Params.bMarkPackageDirty = false;
		Params.bCommitMeshDescription = false;
		if (!Mesh->BuildFromMeshDescriptions(Pointers, Params) || !Mesh->GetRenderData())
		{
			return nullptr;
		}
		// 가는 부품과 나무는 화면에서 작아지면 가벼운 단계로
		Mesh->GetRenderData()->ScreenSize[0].Default = 1.0f;
		Mesh->GetRenderData()->ScreenSize[1].Default = Part >= EStreetPart::PalmFan ? (Part == EStreetPart::GrassTuft ? 0.03f : 0.22f) : 0.10f;
		return Mesh;
	}
}
