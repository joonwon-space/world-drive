#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "RoadGuide.h"
#include "RoadLaneModel.h"
#include "RoadNetwork.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WorldDriveCore.h"

/**
 * 차로 모델 (WD-054, D-20): 차를 놓고 안내·채점하는 차로의 자리를 방향별 차로 수와 회전 전용 차로로 정한다 — 충돌면의 폭과 별개.
 * 기본 차로의 규칙은 WD-056(D-20 보충 2)에서 고쳤다: 두 가정의 안쪽 값을, 어느 가정에서도 반대 방향 차로가 아닌 자리까지 올린다.
 * 물리·월드 없이 도는 순수 시험. 기대값은 손으로 계산한 것이다 (차로 폭 3.5 m: 한 차로 350 cm).
 * 생성기의 같은 시험: Scripts/Data/test_road_surface.py 의 test_lane_model_offsets.
 */
namespace RoadLaneModelTest
{
	static constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	static FRoadGraphEdge MakeEdge(int32 Lanes, float WidthM, bool bOneway = false, int32 Forward = -1, int32 Backward = -1,
		const TArray<FString>& TurnForward = {}, const TArray<FString>& TurnBackward = {})
	{
		FRoadGraphEdge Edge;
		Edge.Id = TEXT("e_test");
		Edge.Lanes = Lanes;
		Edge.WidthM = WidthM;
		Edge.bOneway = bOneway;
		Edge.LanesForward = Forward;
		Edge.LanesBackward = Backward;
		Edge.TurnLanesForward = TurnForward;
		Edge.TurnLanesBackward = TurnBackward;
		return Edge;
	}

	/** 몸통의 가운데 선에서 P 까지의 옆 거리 (cm, Forward 의 오른쪽이 +). */
	static double LateralCm(const FRoadSurfaceChain& Chain, const FVector& P, const FVector& Forward)
	{
		double BestD = TNumericLimits<double>::Max();
		FVector Nearest = P;
		for (int32 i = 0; i + 1 < Chain.Center.Num(); ++i)
		{
			const FVector Q = FMath::ClosestPointOnSegment(P, Chain.Center[i], Chain.Center[i + 1]);
			if (FVector::Dist2D(Q, P) < BestD)
			{
				BestD = FVector::Dist2D(Q, P);
				Nearest = Q;
			}
		}
		return FVector::DotProduct(P - Nearest, RoadLane::RightOf(Forward.GetSafeNormal2D()));
	}

	static FString WithLaneModel(const FString& Json, TFunctionRef<void(FJsonObject&)> Mutate)
	{
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
		{
			return FString();
		}
		Mutate(*Root);
		FString Out;
		FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Out));
		return Out;
	}

	static TSharedRef<FJsonObject> OverrideEntry(const TCHAR* Edge, double Lanes, double WidthM)
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("edge"), Edge);
		Entry->SetNumberField(TEXT("lanes"), Lanes);
		Entry->SetNumberField(TEXT("width_m"), WidthM);
		return Entry;
	}

	static void SetOverrides(FJsonObject& Root, const TArray<TSharedRef<FJsonObject>>& Entries)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		for (const TSharedRef<FJsonObject>& Entry : Entries)
		{
			Array.Add(MakeShared<FJsonValueObject>(Entry));
		}
		const TSharedRef<FJsonObject> Model = MakeShared<FJsonObject>();
		Model->SetNumberField(TEXT("lane_width_m"), 3.5);
		Model->SetArrayField(TEXT("overrides"), Array);
		Root.SetObjectField(TEXT("lane_model"), Model);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadLaneModelRulesTest, "WorldDrive.Road.LaneModel.Rules", RoadLaneModelTest::Flags)

bool FRoadLaneModelRulesTest::RunTest(const FString& Parameters)
{
	using namespace RoadLaneModelTest;
	auto Offset = [](const FRoadGraphEdge& Edge, bool bForward, ERoadLanePick Pick = ERoadLanePick::Default, double LaneCm = 350.0)
	{
		return RoadLaneModel::OffsetCm(Edge, bForward, Pick, LaneCm);
	};

	// 한 차로 이하·폭 없음: OSM 선 위.
	TestEqual(TEXT("한 차로: 0"), Offset(MakeEdge(1, 3.5f), true), 0.0, 0.01);
	TestEqual(TEXT("차로 수 0: 0"), Offset(MakeEdge(0, 3.5f), true), 0.0, 0.01);
	TestEqual(TEXT("폭 0: 0"), Offset(MakeEdge(2, 0.0f), true), 0.0, 0.01);

	// 태그 없음: 좌우 대칭 (WD-054 전의 식 — 폭/2 − 차로 반 개 — 과 같은 값).
	{
		const FRoadGraphEdge Two = MakeEdge(2, 7.0f), Four = MakeEdge(4, 14.0f), Three = MakeEdge(3, 10.5f);
		TestEqual(TEXT("2차로 대칭: 정방향 +1.75 m"), Offset(Two, true), 175.0, 0.01);
		TestEqual(TEXT("2차로 대칭: 역방향 +1.75 m"), Offset(Two, false), 175.0, 0.01);
		TestEqual(TEXT("4차로 대칭: 바깥 +5.25 m"), Offset(Four, true), 525.0, 0.01);
		TestEqual(TEXT("4차로 대칭: 안쪽 +1.75 m"), Offset(Four, false, ERoadLanePick::Leftmost), 175.0, 0.01);
		TestEqual(TEXT("4차로 대칭: 전의 식과 같다"), Offset(Four, true), static_cast<double>(RoadLane::RightmostLaneOffsetCm(1400.0f, 4)), 0.01);
		TestEqual(TEXT("3차로 대칭(1.5 차로씩): 바깥 +3.5 m"), Offset(Three, true), 350.0, 0.01);
		TestEqual(TEXT("3차로 대칭: 가운데 반쪽 차로는 고르지 않는다"), Offset(Three, true, ERoadLanePick::Leftmost), 350.0, 0.01);
		const FRoadLaneLayout L = RoadLaneModel::Layout(Three, true);
		TestTrue(TEXT("3차로 대칭의 배치: 1.5 차로, OSM 선에서부터, 방향 태그 안 씀"), FMath::IsNearlyEqual(L.Count, 1.5) && FMath::IsNearlyEqual(L.Inner, 0.0) && !L.bDirectional && !L.bTurnLanes);
	}

	// 방향별 비대칭: 그 방향의 차로만, OSM 선에서부터.
	{
		const FRoadGraphEdge Edge = MakeEdge(6, 21.0f, false, 2, 4);
		TestEqual(TEXT("6차로 f2/b4 정방향: 2차로의 바깥 = 3.5 × 1.5"), Offset(Edge, true), 525.0, 0.01);
		TestEqual(TEXT("6차로 f2/b4 정방향 안쪽 = 3.5 × 0.5"), Offset(Edge, true, ERoadLanePick::Leftmost), 175.0, 0.01);
		TestEqual(TEXT("6차로 f2/b4 역방향: 넷째(12.25 m)는 충돌면의 차도 밖 → 10.5 − 1.75"), Offset(Edge, false), 875.0, 0.01);
		TestEqual(TEXT("전의 식은 정방향을 3차로로 봤다 (+8.75 m)"), static_cast<double>(RoadLane::ResetLaneOffsetCm(2100.0f, 6, 2, {})), 875.0, 0.01);
		const FRoadLaneLayout L = RoadLaneModel::Layout(Edge, true);
		TestTrue(TEXT("배치: 2차로, OSM 선에서부터, 방향 태그 씀"), FMath::IsNearlyEqual(L.Count, 2.0) && FMath::IsNearlyEqual(L.Inner, 0.0) && L.bDirectional);
		// 가운데 공용 차로: 방향별 합이 전체보다 작으면 남는 차로의 절반만큼 띄운다.
		const FRoadGraphEdge Center = MakeEdge(5, 17.5f, false, 2, 2);
		TestEqual(TEXT("5차로 f2/b2 (가운데 공용 1): 바깥 = 3.5 × (0.5 + 1.5)"), Offset(Center, true), 700.0, 0.01);
		TestEqual(TEXT("5차로 f2/b2: 안쪽 = 3.5 × (0.5 + 0.5)"), Offset(Center, false, ERoadLanePick::Leftmost), 350.0, 0.01);
		// 어긋난 값(합이 전체보다 큼)·그 방향 0차로: 방향별 값과 회전 정보를 믿지 않고 대칭.
		const FRoadGraphEdge Broken = MakeEdge(4, 14.0f, false, 3, 3, { TEXT("left"), TEXT(""), TEXT("right") });
		TestEqual(TEXT("방향별 합이 전체보다 크면 대칭"), Offset(Broken, true), 525.0, 0.01);
		TestFalse(TEXT("어긋난 값: 회전 정보도 쓰지 않는다"), RoadLaneModel::Layout(Broken, true).bTurnLanes);
		TestEqual(TEXT("양방향인데 그 방향 0차로: 대칭"), Offset(MakeEdge(4, 14.0f, false, 4, 0), false), 525.0, 0.01);
	}

	// 회전 전용 차로: 직진 가능한 가장 오른쪽 차로.
	{
		const FRoadGraphEdge Edge = MakeEdge(6, 21.0f, false, 3, 3, { TEXT("left"), TEXT("through"), TEXT("right") }, { TEXT("left"), TEXT(""), TEXT("") });
		TestEqual(TEXT("left|through|right: 가운데 = 3.5 × 1.5"), Offset(Edge, true), 525.0, 0.01);
		TestEqual(TEXT("left|through|right: 가장 오른쪽은 +8.75 m 그대로"), Offset(Edge, true, ERoadLanePick::Rightmost), 875.0, 0.01);
		TestEqual(TEXT("left||: 가장 오른쪽 = 3.5 × 2.5"), Offset(Edge, false), 875.0, 0.01);
		TestEqual(TEXT("배치: 오른쪽에서 둘째"), RoadLaneModel::Layout(Edge, true).ThroughFromRight, 1);
		TestEqual(TEXT("through;right 는 직진 가능"), Offset(MakeEdge(6, 21.0f, false, 3, 3, { TEXT("left"), TEXT(""), TEXT("through;right") }), true), 875.0, 0.01);
		TestEqual(TEXT("직진 차로가 없으면 가장 오른쪽"), Offset(MakeEdge(6, 21.0f, false, 3, 3, { TEXT("left"), TEXT("left"), TEXT("right") }), true), 875.0, 0.01);
		TestEqual(TEXT("회전 태그의 개수가 차로 수와 다르면 무시"), Offset(MakeEdge(6, 21.0f, false, 3, 3, { TEXT("through"), TEXT("right") }), true), 875.0, 0.01);
	}

	// 일방통행: 차로 전부가 OSM 선의 좌우에 반씩.
	{
		const FRoadGraphEdge Two = MakeEdge(2, 7.0f, true, 2, 0, { TEXT("through"), TEXT("right") });
		TestEqual(TEXT("일방 2차로 through|right: 왼쪽 직진 차로 −1.75 m"), Offset(Two, true), -175.0, 0.01);
		TestEqual(TEXT("일방 2차로: 가장 오른쪽 +1.75 m"), Offset(Two, true, ERoadLanePick::Rightmost), 175.0, 0.01);
		TestEqual(TEXT("일방 2차로: 가장 왼쪽 −1.75 m"), Offset(Two, true, ERoadLanePick::Leftmost), -175.0, 0.01);
		TestEqual(TEXT("일방통행 역주행: 그 방향의 오른쪽 차로 (회전 정보 없음)"), Offset(Two, false), 175.0, 0.01);
		TestEqual(TEXT("일방 3차로: 가장 오른쪽 +3.5 m"), Offset(MakeEdge(3, 10.5f, true, 3, 0), true), 350.0, 0.01);
		const FRoadLaneLayout L = RoadLaneModel::Layout(Two, true);
		TestTrue(TEXT("일방 배치: 2차로, 안쪽 가장자리 −1 차로"), FMath::IsNearlyEqual(L.Count, 2.0) && FMath::IsNearlyEqual(L.Inner, -1.0) && !L.bDirectional && L.bTurnLanes);
	}

	// 차로 폭은 충돌면의 폭과 별개: 폭만 바꾸면 차로가 안쪽으로 모인다. 충돌면의 차도 밖으로는 나가지 않는다.
	{
		const FRoadGraphEdge Six = MakeEdge(6, 21.0f, false, 3, 3);
		TestEqual(TEXT("차로 폭 3.2 m: 3.2 × 2.5"), Offset(Six, true, ERoadLanePick::Default, 320.0), 800.0, 0.01);
		TestEqual(TEXT("차로 폭 3.0 m: 3.0 × 2.5"), Offset(Six, true, ERoadLanePick::Default, 300.0), 750.0, 0.01);
		// 기본 차로는 두 가정의 안쪽에서 시작한다: 차로가 많은 방향은 한가운데 가정(WD-054 전의 식)이 더 안쪽이다
		const FRoadGraphEdge Many = MakeEdge(6, 21.0f, false, 2, 4, {}, { TEXT("left"), TEXT(""), TEXT(""), TEXT("right") });
		TestEqual(TEXT("6차로 f2/b4 역방향 left|||right: 경계 가정 8.75, 한가운데 가정 5.25 → 5.25"), Offset(Many, false), 525.0, 0.01);
		TestEqual(TEXT("같은 길, 차로 폭 3.0 m: (3 − 1.5) × 3.0"), Offset(Many, false, ERoadLanePick::Default, 300.0), 450.0, 0.01);
		TestEqual(TEXT("같은 길 정방향(f2): 경계 가정 5.25, 한가운데 가정 8.75 → 5.25"), Offset(Many, true), 525.0, 0.01);
		const FRoadGraphEdge Three = MakeEdge(4, 14.0f, false, 3, 1, { TEXT("left"), TEXT("through"), TEXT("right") });
		TestEqual(TEXT("4차로 f3/b1 left|through|right 정방향: 경계 가정 5.25, 한가운데 가정 1.75 → 1.75 (전과 같다)"), Offset(Three, true), 175.0, 0.01);
		TestEqual(TEXT("같은 길 역방향(b1): 경계 가정 1.75 는 한가운데 가정에서 반대 방향 차로 → 한가운데 가정의 그 방향 차로 5.25 (D-20 보충 2)"), Offset(Three, false), 525.0, 0.01);
		TestEqual(TEXT("같은 길 역방향의 Leftmost 는 경계 가정 그대로 1.75"), Offset(Three, false, ERoadLanePick::Leftmost), 175.0, 0.01);
		TestEqual(TEXT("Rightmost 는 경계 가정 그대로 (차도 안으로 자름)"), Offset(Three, true, ERoadLanePick::Rightmost), 525.0, 0.01);
		TestEqual(TEXT("차도 밖으로 나가지 않는다: 폭 7 m 에 차로 폭 4.5 m → 3.5 − 2.25"), Offset(MakeEdge(2, 7.0f), true, ERoadLanePick::Default, 450.0), 125.0, 0.01);
		for (const double Bad : { 0.0, -350.0, 100.0, 1000.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
		{
			TestEqual(FString::Printf(TEXT("쓸 수 없는 차로 폭(%.0f)은 기본값으로"), Bad), Offset(Six, true, ERoadLanePick::Default, Bad), 875.0, 0.01);
			TestFalse(FString::Printf(TEXT("쓸 수 없는 차로 폭(%.0f) 판정"), Bad), RoadLaneModel::IsValidLaneWidthCm(Bad));
		}
		TestTrue(TEXT("3.0 ~ 3.5 m 는 쓸 수 있는 차로 폭"), RoadLaneModel::IsValidLaneWidthCm(300.0) && RoadLaneModel::IsValidLaneWidthCm(350.0));
	}

	// D-20 보충 2 (WD-056): 기본 차로 = 두 가정의 안쪽 값을, **어느 가정에서도 반대 방향 차로(·가운데 공용 차로)가 아닌 자리**까지 바깥으로 올린 것.
	//   경계 가정의 자리 b = Inner + M − k − 0.5, 한가운데 가정의 자리 c = L/2 − k − 0.5,
	//   받침: 한가운데 가정의 그 방향 차로 [L/2 − M, L/2] → L/2 − M + 0.5, 경계 가정의 그 방향 차로 [Inner, Inner + M] → Inner + 0.5.
	// 생성기의 같은 시험: test_road_surface.py 의 test_default_lane_rule_on_synthetic_edges (같은 엣지 · 같은 값).
	{
		struct FCase { FRoadGraphEdge Edge; bool bForward; double Cm; const TCHAR* Why; };
		const TArray<FString> ThroughRight = { TEXT("through"), TEXT("right") };
		const TArray<FString> ThroughRightRight = { TEXT("through"), TEXT("right"), TEXT("right") };
		const TArray<FString> ThroughRight4 = { TEXT("through"), TEXT("right"), TEXT("right"), TEXT("right"), TEXT("right") };
		const FCase Cases[] = {
			{ MakeEdge(4, 14.0f, false, 1, 3), true, 525.0, TEXT("f1/b3 의 1차로: b 0.5 < 받침 1.5 = c") },
			{ MakeEdge(4, 14.0f, false, 1, 3), false, 525.0, TEXT("b3: b 2.5, c 1.5 → 안쪽 1.5") },
			{ MakeEdge(3, 10.5f, false, 2, 1), false, 350.0, TEXT("f2/b1 의 1차로: 받침 1.0 = c") },
			{ MakeEdge(6, 21.0f, false, 2, 4), true, 525.0, TEXT("f2/b4 의 2차로: b 1.5 = 받침 1.5 (c 2.5)") },
			{ MakeEdge(6, 21.0f, false, 2, 4, ThroughRight), true, 525.0, TEXT("f2 through|right (k = 1): b 0.5, c 1.5, 받침 1.5") },
			{ MakeEdge(6, 21.0f, false, 1, 5), true, 875.0, TEXT("f1/b5: 받침 2.5 = c") },
			{ MakeEdge(7, 24.5f, false, 2, 5), true, 700.0, TEXT("f2/b5: b 1.5 < 받침 2.0 (c 3.0) — 반대 방향 차로만 벗어난 가장 안쪽") },
			{ MakeEdge(4, 14.0f, false, 3, 1, ThroughRightRight), true, 175.0, TEXT("TD-42 D — f3/b1 through|right|right (k = 2): c −0.5 는 경계 가정에서 반대 방향 차로 → Inner + 0.5") },
			{ MakeEdge(6, 21.0f, false, 5, 1, ThroughRight4), true, 175.0, TEXT("TD-42 D — k = 4: c −1.5 → 0.5") },
			{ MakeEdge(5, 17.5f, false, 2, 2), true, 700.0, TEXT("가운데 공용 1차로 f2/b2 (Inner 0.5): b 2.0 = c") },
			{ MakeEdge(5, 17.5f, false, 1, 3), true, 700.0, TEXT("공용 1 + f1/b3 (Inner 0.5): b 1.0 < 받침 2.0 = c — 한가운데 가정의 공용 차로 [0.5, 1.5] 밖") },
			{ MakeEdge(5, 17.5f, false, 1, 3), false, 700.0, TEXT("같은 길의 b3: b 3.0, c 2.0 → 안쪽 2.0") },
			{ MakeEdge(6, 21.0f, false, 3, 1, ThroughRightRight), true, 525.0, TEXT("공용 2 + f3/b1 (Inner 1.0) k = 2: c 0.5 는 경계 가정에서 공용 차로 [0, 1] 안 → Inner + 0.5 = 1.5") },
			{ MakeEdge(4, 14.0f, false, -1, -1), true, 525.0, TEXT("방향 태그 없음: 대칭 그대로") },
			{ MakeEdge(3, 10.5f, false, -1, -1), false, 350.0, TEXT("3차로 대칭(1.5 차로씩) 그대로") },
		};
		for (const FCase& Case : Cases)
		{
			TestEqual(FString::Printf(TEXT("보충 2 — %d차로 f%d/b%d %s: %s"), Case.Edge.Lanes, Case.Edge.LanesForward, Case.Edge.LanesBackward, Case.bForward ? TEXT("정방향") : TEXT("역방향"), Case.Why),
				Offset(Case.Edge, Case.bForward), Case.Cm, 0.01);
		}
		TestEqual(TEXT("받침도 차로 폭을 따른다: f1/b3 의 1차로, 차로 폭 3.0 m → 1.5 × 3.0"), Offset(MakeEdge(4, 14.0f, false, 1, 3), true, ERoadLanePick::Default, 300.0), 450.0, 0.01);

		// 모든 조합 (차로 2 ~ 8, 방향별 차로, 가운데 공용 차로, 직진 차로의 자리 k) — 차로 폭 단위로 본다
		int32 Count = 0, Bad = 0;
		FString FirstBad;
		for (int32 Lanes = 2; Lanes <= 8; ++Lanes)
		{
			for (int32 Mine = 1; Mine < Lanes; ++Mine)
			{
				for (int32 Other = 1; Other <= Lanes - Mine; ++Other)
				{
					for (int32 FromRight = 0; FromRight < Mine; ++FromRight)
					{
						TArray<FString> Turns;
						for (int32 i = 0; i < Mine; ++i) { Turns.Add(i < Mine - FromRight ? TEXT("through") : TEXT("right")); }
						const FRoadGraphEdge Edge = MakeEdge(Lanes, static_cast<float>(Lanes) * 3.5f, false, Mine, Other, Turns);
						const double Got = Offset(Edge, true) / 350.0;
						const double Half = Lanes * 0.5;
						const double Inner = (Lanes - Mine - Other) * 0.5;
						const double Boundary = Inner + Mine - FromRight - 0.5;
						const double Centered = Half - FromRight - 0.5;
						const double Tol = 1.0e-6;
						const bool bOk = Got >= Half - Mine + 0.5 - Tol        // 한가운데 가정: 그 방향 차로 (반대 방향·공용 차로가 아님)
							&& Got <= Half - 0.5 + Tol                           // 한가운데 가정: 포장 안 (= 충돌면의 차도 안)
							&& Got >= Inner + 0.5 - Tol                          // 경계 가정: 반대 방향·공용 차로가 아님 → 양수 (TD-42 D)
							&& Got >= FMath::Min(Boundary, Centered) - Tol       // WD-054 의 값보다 안쪽이 아님
							&& FMath::IsNearlyEqual(Got, FMath::Max3(FMath::Min(Boundary, Centered), Half - Mine + 0.5, Inner + 0.5), Tol)
							// 한가운데 가정의 자리(WD-054 전의 식)보다 바깥인 것은 그 자리가 경계 가정에서 반대 방향·공용 차로일 때뿐이다
							&& (Got <= Centered + Tol || (Centered < Inner + 0.5 && FMath::IsNearlyEqual(Got, Inner + 0.5, Tol)));
						++Count;
						if (!bOk)
						{
							++Bad;
							if (FirstBad.IsEmpty()) { FirstBad = FString::Printf(TEXT("%d차로 f%d/b%d k=%d: %.2f 차로"), Lanes, Mine, Other, FromRight, Got); }
						}
					}
				}
			}
		}
		TestEqual(TEXT("보충 2 — 조합의 수 (생성기 시험과 같다)"), Count, 210);
		TestEqual(FString::Printf(TEXT("보충 2 — 원칙에서 벗어난 조합 (첫 건: %s)"), *FirstBad), Bad, 0);
	}

	// 설정: 차로 폭의 기본값은 3.5 m 이고(값은 바꾸지 않았다), 범위를 벗어나면 기본값으로 돌아간다.
	{
		FRoadGuideConfig Config;
		TestEqual(TEXT("안내 설정의 차로 폭 기본값 3.5 m"), Config.LaneWidthCm, 350.0, 0.001);
		TestEqual(TEXT("복귀 설정의 차로 폭 기본값 3.5 m"), FRoadSurfaceRecoveryOptions().LaneWidthCm, 350.0, 0.001);
		Config.LaneWidthCm = 320.0;
		TestFalse(TEXT("3.2 m 는 받는다"), Config.Sanitize());
		Config.LaneWidthCm = 30.0;
		TestTrue(TEXT("0.3 m 는 기본값으로"), Config.Sanitize() && FMath::IsNearlyEqual(Config.LaneWidthCm, 350.0));
	}
	return true;
}

/** 캐시된 산타모니카 데이터의 실제 엣지로 본다. 주행면 파일의 lane_model.overrides(차로 수 물려받기)가 그래프에 덮어써지는지도 여기서 본다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadLaneModelRealEdgesTest, "WorldDrive.Road.LaneModel.RealEdges", RoadLaneModelTest::Flags)

bool FRoadLaneModelRealEdgesTest::RunTest(const FString& Parameters)
{
	using namespace RoadLaneModelTest;
	const FString Path = RoadSurfaceSelection::NetworkSurfacePath();
	FRoadSurfaceBundle Bundle;
	ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
	FString Message;
	if (!TestTrue(FString::Printf(TEXT("전체 주행면 읽기 (%s)"), *Message), FRoadSurfaceBundle::Load(Path, Bundle, Code, Message)))
	{
		return false;
	}
	struct FExpect
	{
		const TCHAR* Edge;
		bool bForward;
		ERoadLanePick Pick;
		double LaneCm;
		double Cm;
		const TCHAR* Why;
	};
	const FExpect Cases[] = {
		{ TEXT("e384964552_0_0"), true, ERoadLanePick::Default, 350.0, 525.0, TEXT("Ocean Ave 6차로 f2/b4: 정방향 2차로의 바깥 (전에는 8.75 m)") },
		{ TEXT("e384964552_0_0"), false, ERoadLanePick::Default, 350.0, 525.0, TEXT("b4 left|||right 의 셋째: 경계 가정 8.75, 한가운데 가정 (3 − 1.5) × 3.5 = 5.25 → 안쪽 (WD-054 전과 같다)") },
		{ TEXT("e384964552_0_0"), false, ERoadLanePick::Rightmost, 350.0, 875.0, TEXT("넷째(12.25 m)는 충돌면의 차도 밖 → 자른다") },
		{ TEXT("e384964552_0_0"), true, ERoadLanePick::Default, 300.0, 450.0, TEXT("차로 폭 3.0 m") },
		{ TEXT("e404024417_0_0"), true, ERoadLanePick::Default, 350.0, 875.0, TEXT("Wilshire Blvd 6차로 f3/b3 left||: 셋째") },
		{ TEXT("e404024417_0_0"), false, ERoadLanePick::Default, 350.0, 875.0, TEXT("b3, 회전 태그 없음") },
		{ TEXT("e404024417_0_0"), true, ERoadLanePick::Default, 320.0, 800.0, TEXT("차로 폭 3.2 m") },
		{ TEXT("e404024417_0_0"), true, ERoadLanePick::Default, 300.0, 750.0, TEXT("차로 폭 3.0 m") },
		{ TEXT("e42562004_0_0"), true, ERoadLanePick::Default, 350.0, 525.0, TEXT("4th St 4차로 f1/b3 의 한 차로: 경계 가정 1.75 는 한가운데 가정에서 반대 방향 차로 → (2 − 1 + 0.5) × 3.5 (D-20 보충 2. WD-054 는 1.75 m)") },
		{ TEXT("e42562004_0_0"), true, ERoadLanePick::Leftmost, 350.0, 175.0, TEXT("Leftmost · Rightmost 는 경계 가정 그대로") },
		{ TEXT("e42562004_0_0"), true, ERoadLanePick::Default, 300.0, 450.0, TEXT("차로 폭 3.0 m: 1.5 × 3.0") },
		{ TEXT("e397489020_0_0"), true, ERoadLanePick::Default, 350.0, 525.0, TEXT("Wilshire Blvd 4차로 f1/b3 (한 바퀴 A 의 경로): 5.25 m (WD-054 는 1.75 m — 실제 지도에서 반대 방향 차로)") },
		{ TEXT("e397532370_0_0"), false, ERoadLanePick::Default, 350.0, 350.0, TEXT("2nd St 3차로 f2/b1 의 1차로 방향: (1.5 − 1 + 0.5) × 3.5 (WD-054 는 1.75 m)") },
		{ TEXT("e397532370_0_0"), true, ERoadLanePick::Default, 350.0, 350.0, TEXT("같은 길의 2차로 방향 left|: 경계 가정 5.25, 한가운데 가정 3.5 → 안쪽 그대로") },
		{ TEXT("e662724291_0_0"), true, ERoadLanePick::Default, 350.0, 525.0, TEXT("Ocean Ave 5차로 f2/b3 (한 바퀴 A 의 첫 엣지): 경계 가정 5.25 ≥ 받침 3.5 → 그대로") },
		{ TEXT("e42562004_0_0"), false, ERoadLanePick::Default, 350.0, 525.0, TEXT("b3 의 셋째(8.75 m)는 차도(±7 m) 밖 → 7 − 1.75") },
		{ TEXT("e256206049_0_0"), true, ERoadLanePick::Default, 350.0, 175.0, TEXT("4th St 2차로, 방향 태그 없음: 대칭") },
		{ TEXT("e256206049_0_0"), false, ERoadLanePick::Default, 350.0, 175.0, TEXT("대칭") },
		{ TEXT("e256206049_0_0"), true, ERoadLanePick::Default, 300.0, 150.0, TEXT("차로 폭 3.0 m") },
		{ TEXT("e13463299_0_0"), true, ERoadLanePick::Default, 350.0, -175.0, TEXT("일방 2차로 through|right: 왼쪽 직진 차로") },
		{ TEXT("e168953783_0_0"), true, ERoadLanePick::Default, 350.0, 700.0, TEXT("물려받은 5차로 f3/b2: 셋째(8.75 m)는 차도(±8.75 m) 밖 → 8.75 − 1.75") },
		{ TEXT("e168953783_0_0"), false, ERoadLanePick::Default, 350.0, 525.0, TEXT("물려받은 b2 의 바깥") },
	};
	for (const FExpect& Case : Cases)
	{
		const int32 Index = Bundle.Graph.FindEdge(Case.Edge);
		if (TestTrue(FString::Printf(TEXT("엣지 %s 가 그래프에 있다"), Case.Edge), Index != INDEX_NONE))
		{
			TestEqual(FString::Printf(TEXT("%s %s (차로 폭 %.1f m): %s"), Case.Edge, Case.bForward ? TEXT("정방향") : TEXT("역방향"), Case.LaneCm / 100.0, Case.Why),
				RoadLaneModel::OffsetCm(Bundle.Graph.Edges[Index], Case.bForward, Case.Pick, Case.LaneCm), Case.Cm, 0.01);
		}
	}

	// 차로 수 물려받기: 주행면 파일의 덮어쓰기가 그래프 엣지에 실린다. 그래프 파일 자체에는 2차로·7 m 로 적혀 있다.
	const int32 Inherited = Bundle.Graph.FindEdge(TEXT("e168953783_0_0"));
	TestEqual(TEXT("주행면 파일의 lane_model.lane_width_m (생성기의 차로 폭) 3.5 m 를 읽었다"), Bundle.Surface.LaneModelWidthM, 3.5, 1.0e-9);
	if (TestTrue(TEXT("주행면 파일에 lane_model.overrides 가 있다"), Bundle.Surface.LaneOverrides.Num() >= 1) && Inherited != INDEX_NONE)
	{
		const FRoadGraphEdge& Edge = Bundle.Graph.Edges[Inherited];
		TestTrue(FString::Printf(TEXT("e168953783: 물려받은 5차로·17.5 m·f3/b2 (지금 %d차로 %.1f m f%d/b%d)"), Edge.Lanes, Edge.WidthM, Edge.LanesForward, Edge.LanesBackward),
			Edge.Lanes == 5 && FMath::IsNearlyEqual(Edge.WidthM, 17.5f) && Edge.LanesForward == 3 && Edge.LanesBackward == 2);
		FRoadGraphInfo Raw;
		if (TestTrue(TEXT("그래프 파일 읽기"), FRoadGraphInfo::LoadFromFile(FPaths::ProjectDir() / Bundle.Surface.NetworkFile, Bundle.Surface.NetworkSha256, Raw, Code, Message)))
		{
			const int32 RawIndex = Raw.FindEdge(TEXT("e168953783_0_0"));
			TestTrue(TEXT("그래프 파일의 값은 그대로다 (2차로·7 m, 방향별 차로 없음)"), RawIndex != INDEX_NONE && Raw.Edges[RawIndex].Lanes == 2 && FMath::IsNearlyEqual(Raw.Edges[RawIndex].WidthM, 7.0f) && Raw.Edges[RawIndex].LanesForward < 0);
			int32 Differ = 0;
			for (int32 i = 0; i < Raw.Edges.Num() && i < Bundle.Graph.Edges.Num(); ++i)
			{
				const FRoadGraphEdge& A = Raw.Edges[i];
				const FRoadGraphEdge& B = Bundle.Graph.Edges[i];
				Differ += A.Lanes != B.Lanes || A.WidthM != B.WidthM || A.LanesForward != B.LanesForward || A.LanesBackward != B.LanesBackward ? 1 : 0;
			}
			TestEqual(TEXT("덮어쓴 엣지의 수 = overrides 의 수"), Differ, Bundle.Surface.LaneOverrides.Num());
		}
	}

	// 덮어쓰기의 검증: 틀린 것은 거부한다.
	FString Json;
	if (TestTrue(TEXT("주행면 파일 글자 읽기"), FFileHelper::LoadFileToString(Json, *Path)))
	{
		auto ExpectLoad = [&](const TCHAR* What, const FString& Broken, ERoadSurfaceLoadError Expected)
		{
			FRoadSurfaceData Out;
			ERoadSurfaceLoadError Got = ERoadSurfaceLoadError::None;
			FString Why;
			TestFalse(FString::Printf(TEXT("%s: 거부"), What), FRoadSurfaceData::LoadFromString(Broken, Out, Got, Why));
			TestEqual(FString::Printf(TEXT("%s: 이유 (%s)"), What, *Why), static_cast<int32>(Got), static_cast<int32>(Expected));
			TestTrue(FString::Printf(TEXT("%s: 결과를 남기지 않음"), What), Out.VerticesMm.IsEmpty() && Out.LaneOverrides.IsEmpty());
		};
		ExpectLoad(TEXT("lane_model 이 객체가 아님"), WithLaneModel(Json, [](FJsonObject& O) { O.SetStringField(TEXT("lane_model"), TEXT("x")); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("overrides 가 배열이 아님"), WithLaneModel(Json, [](FJsonObject& O) { O.GetObjectField(TEXT("lane_model"))->SetStringField(TEXT("overrides"), TEXT("x")); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("덮어쓰기에 edge 가 없음"), WithLaneModel(Json, [](FJsonObject& O) { const TSharedRef<FJsonObject> E = OverrideEntry(TEXT("e1"), 4, 14.0); E->RemoveField(TEXT("edge")); SetOverrides(O, { E }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("차로 수가 0"), WithLaneModel(Json, [](FJsonObject& O) { SetOverrides(O, { OverrideEntry(TEXT("e1"), 0, 14.0) }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("차로 수가 정수가 아님"), WithLaneModel(Json, [](FJsonObject& O) { SetOverrides(O, { OverrideEntry(TEXT("e1"), 2.5, 14.0) }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("차로 수가 상한을 넘음"), WithLaneModel(Json, [](FJsonObject& O) { SetOverrides(O, { OverrideEntry(TEXT("e1"), 65, 14.0) }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("폭이 0"), WithLaneModel(Json, [](FJsonObject& O) { SetOverrides(O, { OverrideEntry(TEXT("e1"), 4, 0.0) }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("폭이 상한을 넘음"), WithLaneModel(Json, [](FJsonObject& O) { SetOverrides(O, { OverrideEntry(TEXT("e1"), 4, 500.0) }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("같은 엣지 두 번"), WithLaneModel(Json, [](FJsonObject& O) { SetOverrides(O, { OverrideEntry(TEXT("e1"), 4, 14.0), OverrideEntry(TEXT("e1"), 4, 14.0) }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("방향별 차로가 음수"), WithLaneModel(Json, [](FJsonObject& O) { const TSharedRef<FJsonObject> E = OverrideEntry(TEXT("e1"), 4, 14.0); E->SetNumberField(TEXT("lanes_forward"), -1); SetOverrides(O, { E }); }), ERoadSurfaceLoadError::BadLaneModel);
		ExpectLoad(TEXT("방향별 차로 합이 전체보다 큼"), WithLaneModel(Json, [](FJsonObject& O)
		{
			const TSharedRef<FJsonObject> E = OverrideEntry(TEXT("e1"), 4, 14.0);
			E->SetNumberField(TEXT("lanes_forward"), 3);
			E->SetNumberField(TEXT("lanes_backward"), 3);
			SetOverrides(O, { E });
		}), ERoadSurfaceLoadError::BadLaneModel);

		// lane_model 이 없는 파일(WD-054 전)은 그대로 읽힌다 — 덮어쓰기 없음.
		FRoadSurfaceData Plain;
		TestTrue(TEXT("lane_model 이 없어도 통과 (덮어쓰기 없음)"), FRoadSurfaceData::LoadFromString(WithLaneModel(Json, [](FJsonObject& O) { O.RemoveField(TEXT("lane_model")); }), Plain, Code, Message) && Plain.LaneOverrides.IsEmpty());

		// 그래프와의 대조 (Bind): 없는 엣지, 그래프보다 좁은 폭·적은 차로.
		FRoadGraphInfo Graph;
		FRoadSurfaceData Good;
		if (TestTrue(TEXT("대조용 읽기"), FRoadSurfaceData::LoadFromString(Json, Good, Code, Message)
			&& FRoadGraphInfo::LoadFromFile(FPaths::ProjectDir() / Good.NetworkFile, Good.NetworkSha256, Graph, Code, Message)))
		{
			auto ExpectBind = [&](const TCHAR* What, const FRoadSurfaceLaneOverride& Override, ERoadSurfaceLoadError Expected)
			{
				FRoadSurfaceData Changed = Good;
				Changed.LaneOverrides = { Override };
				FRoadSurfaceBundle Out;
				ERoadSurfaceLoadError Got = ERoadSurfaceLoadError::None;
				FString Why;
				TestFalse(FString::Printf(TEXT("%s: 거부"), What), FRoadSurfaceBundle::Bind(Changed, Graph, Out, Got, Why));
				TestEqual(FString::Printf(TEXT("%s: 이유 (%s)"), What, *Why), static_cast<int32>(Got), static_cast<int32>(Expected));
				TestTrue(FString::Printf(TEXT("%s: 결과를 남기지 않음"), What), Out.Graph.Edges.IsEmpty() && Out.Surface.VerticesMm.IsEmpty());
			};
			FRoadSurfaceLaneOverride Override;
			Override.Edge = TEXT("e_no_such_edge");
			Override.Lanes = 4;
			Override.WidthM = 14.0f;
			ExpectBind(TEXT("그래프에 없는 엣지의 덮어쓰기"), Override, ERoadSurfaceLoadError::GraphEdgeMissing);
			Override.Edge = TEXT("e384964552_0_0"); // 그래프: 6차로 21 m
			ExpectBind(TEXT("그래프보다 좁은 폭의 덮어쓰기"), Override, ERoadSurfaceLoadError::BadLaneModel);
			Override.WidthM = 21.0f;
			ExpectBind(TEXT("그래프보다 적은 차로 수의 덮어쓰기"), Override, ERoadSurfaceLoadError::BadLaneModel);
			// 방향별 값을 생략한 덮어쓰기: 그래프의 방향별 차로 수(f2 / b4)가 남는다 (−1 로 지워지지 않는다)
			{
				FRoadSurfaceData Changed = Good;
				FRoadSurfaceLaneOverride Wider;
				Wider.Edge = TEXT("e384964552_0_0");
				Wider.Lanes = 6;
				Wider.WidthM = 21.0f;
				Changed.LaneOverrides = { Wider };
				FRoadSurfaceBundle Bound;
				const int32 EdgeIndex = Graph.FindEdge(Wider.Edge);
				TestTrue(TEXT("방향별 값이 없는 덮어쓰기: 그래프의 f2 / b4 가 남는다"), FRoadSurfaceBundle::Bind(Changed, Graph, Bound, Code, Message) && EdgeIndex != INDEX_NONE
					&& Bound.Graph.Edges[EdgeIndex].LanesForward == 2 && Bound.Graph.Edges[EdgeIndex].LanesBackward == 4);
				// 한쪽만 준 값이 남는 쪽과 합쳐 전체를 넘으면 거부
				Wider.LanesForward = 3;
				ExpectBind(TEXT("한쪽만 준 방향별 값 + 그래프에 남는 값이 전체를 넘는 덮어쓰기"), Wider, ERoadSurfaceLoadError::BadLaneModel);
			}
			Override.Edge = TEXT("e13463299_0_0"); // 일방통행 2차로 7 m
			Override.Lanes = 2;
			Override.WidthM = 7.0f;
			Override.LanesForward = 1;
			Override.LanesBackward = 1;
			ExpectBind(TEXT("일방통행에 반대 방향 차로를 주는 덮어쓰기"), Override, ERoadSurfaceLoadError::BadLaneModel);
		}
	}
	return true;
}

/**
 * 복귀 자리가 새 차로 모델을 쓰는가 — 그리고 넓힌 구간(차로 이음)에서 **받는 엣지의 차로**를 쓰는가.
 * 전체 주행면의 모든 몸통에서: 몸통 가운데에서 찾은 복귀 자리의 옆 거리 = 그 엣지·그 방향의 RoadLaneModel 값.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadLaneModelRecoveryTest, "WorldDrive.Road.LaneModel.RecoveryUsesReceivingEdge", RoadLaneModelTest::Flags)

bool FRoadLaneModelRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace RoadLaneModelTest;
	FRoadSurfaceBundle Bundle;
	ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
	FString Message;
	FRoadSurfaceIndex Index;
	if (!TestTrue(FString::Printf(TEXT("전체 주행면 읽기·색인 (%s)"), *Message), FRoadSurfaceBundle::Load(RoadSurfaceSelection::NetworkSurfacePath(), Bundle, Code, Message) && Index.Build(Bundle, Message)))
	{
		return false;
	}
	const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
	auto ChainOf = [&](const TCHAR* EdgeId) -> const FRoadSurfaceChain*
	{
		const int32 Edge = Bundle.Graph.FindEdge(EdgeId);
		return Chains.FindByPredicate([Edge](const FRoadSurfaceChain& C) { return C.EdgeIndex == Edge; });
	};
	/** 몸통의 AlongCm 자리에서, 엣지 방향(bForward) 또는 그 반대로 복귀 자리를 찾아 옆 거리를 돌려준다. 못 찾으면 NaN. */
	auto RecoverAt = [&](const FRoadSurfaceChain& Chain, double AlongCm, bool bForward, double LaneCm, bool* bOutBackward = nullptr) -> double
	{
		FVector Point, Dir;
		Chain.PointAlong(AlongCm, Point, Dir);
		FRoadSurfaceRecoveryOptions Options;
		Options.LaneWidthCm = LaneCm;
		Options.bAvoidEndAhead = false;
		FRoadSurfaceRecoveryResult R;
		if (!Index.FindRecoveryPoint(Point + FVector(0.0, 0.0, 50.0), bForward ? Dir : -Dir, Options, R) || R.EdgeIndex != Chain.EdgeIndex)
		{
			return std::numeric_limits<double>::quiet_NaN();
		}
		if (bOutBackward) { *bOutBackward = R.bBackward; }
		return LateralCm(Chain, R.Location, R.Forward);
	};

	// 1) 모든 몸통: 복귀 자리의 차로 = 그 엣지·그 방향의 차로 모델 (차로 폭 3.5 / 3.0 m).
	int32 Checked = 0, Mismatch = 0, Changed = 0;
	FString First;
	for (const FRoadSurfaceChain& Chain : Chains)
	{
		const FRoadGraphEdge& Edge = Bundle.Graph.Edges[Chain.EdgeIndex];
		for (const bool bForward : { true, false })
		{
			for (const double LaneCm : { 350.0, 300.0 })
			{
				bool bBackward = false;
				const double Got = RecoverAt(Chain, Chain.LengthCm() * 0.5, bForward, LaneCm, &bBackward);
				if (FMath::IsNaN(Got)) { continue; }
				const double Want = RoadLaneModel::OffsetCm(Edge, !bBackward, ERoadLanePick::Default, LaneCm);
				++Checked;
				// 굽은 몸통에서는 가장 가까운 선분으로 잰 옆 거리가 몇 cm 다르다 (차로의 차이는 수십 cm 단위다)
				if (FMath::Abs(Got - Want) > 8.0)
				{
					++Mismatch;
					if (First.IsEmpty()) { First = FString::Printf(TEXT("%s %s 차로 폭 %.1f m: 복귀 자리 %.1f cm, 모델 %.1f cm"), *Edge.Id, bBackward ? TEXT("역방향") : TEXT("정방향"), LaneCm / 100.0, Got, Want); }
				}
				if (LaneCm == 350.0)
				{
					// WD-054 전의 식과 다른 자리의 수 (기록)
					const bool bConsistent = Edge.LanesForward < 0 || Edge.LanesBackward < 0 || Edge.LanesForward + Edge.LanesBackward <= Edge.Lanes;
					const double Old = RoadLane::ResetLaneOffsetCm(Edge.WidthM * 100.0f, Edge.Lanes, bConsistent ? (bBackward ? Edge.LanesBackward : Edge.LanesForward) : -1,
						bBackward ? Edge.TurnLanesBackward : Edge.TurnLanesForward);
					Changed += FMath::Abs(Old - Want) > 1.0 ? 1 : 0;
				}
			}
		}
	}
	TestTrue(FString::Printf(TEXT("몸통 %d개에서 복귀 자리 %d건을 봤다"), Chains.Num(), Checked), Checked >= Chains.Num() * 2);
	TestEqual(FString::Printf(TEXT("복귀 자리의 차로가 차로 모델과 다른 곳 (첫 건: %s)"), *First), Mismatch, 0);
	TestTrue(FString::Printf(TEXT("WD-054 전의 식과 자리가 달라진 (몸통, 방향) 이 있다 (%d건)"), Changed), Changed > 0);
	UE_LOG(LogWorldDrive, Display, TEXT("[차로모델시험] 복귀 자리 %d건 확인, 모델과 다른 곳 %d, WD-054 전의 식과 달라진 (몸통, 방향) %d건"), Checked, Mismatch, Changed);

	// 2) 숫자로 고정한 곳.
	if (const FRoadSurfaceChain* Ocean = ChainOf(TEXT("e384964552_0_0")))
	{
		TestEqual(TEXT("e384964552 정방향(f2): 복귀 자리 +5.25 m (전에는 8.75 m)"), RecoverAt(*Ocean, Ocean->LengthCm() * 0.5, true, 350.0), 525.0, 2.0);
		TestEqual(TEXT("e384964552 역방향(b4 left|||right): +5.25 m (두 가정의 안쪽 — 전과 같다)"), RecoverAt(*Ocean, Ocean->LengthCm() * 0.5, false, 350.0), 525.0, 2.0);
		TestEqual(TEXT("e384964552 정방향, 차로 폭 3.0 m: +4.5 m"), RecoverAt(*Ocean, Ocean->LengthCm() * 0.5, true, 300.0), 450.0, 2.0);
	}
	else
	{
		AddError(TEXT("e384964552_0_0 의 몸통이 없다"));
	}

	// 2-1) D-20 보충 2: 1차로 방향(반대 방향이 더 많음)의 복귀 자리는 한가운데 가정의 그 방향 차로다 — WD-054 의 1.75 m(실제 지도에서 반대 방향 차로)가 아니다.
	if (const FRoadSurfaceChain* Wilshire = ChainOf(TEXT("e397489020_0_0")))
	{
		TestEqual(TEXT("e397489020 정방향(Wilshire Blvd f1/b3): 복귀 자리 +5.25 m (WD-054 는 1.75 m)"), RecoverAt(*Wilshire, Wilshire->LengthCm() * 0.5, true, 350.0), 525.0, 2.0);
		TestEqual(TEXT("e397489020 역방향(b3 left||): +5.25 m (그대로)"), RecoverAt(*Wilshire, Wilshire->LengthCm() * 0.5, false, 350.0), 525.0, 2.0);
	}
	else
	{
		AddError(TEXT("e397489020_0_0 의 몸통이 없다"));
	}

	// 3) 넓힌 구간: 4th St 의 e256206049 (2차로) 는 4차로 e42562004 에서 이어지는 직진 때문에 반폭이 +2.5 m 넓다(차로 이음).
	//    그 넓힌 자리에서도 복귀 자리는 받는 엣지의 차로(+1.75 m)다 — 앞 엣지의 바깥 차로(+5.25 m)가 아니다.
	if (const FRoadSurfaceChain* Fourth = ChainOf(TEXT("e256206049_0_0")))
	{
		const FRoadGraphEdge& Edge = Bundle.Graph.Edges[Fourth->EdgeIndex];
		const double At = FMath::Min(1000.0, Fourth->LengthCm() * 0.5);
		FVector Point, Dir;
		Fourth->PointAlong(At, Point, Dir);
		int32 Triangle = INDEX_NONE;
		double Z = 0.0;
		const FVector Right = RoadLane::RightOf(Dir);
		const double BeyondOwnEdgeCm = Edge.WidthM * 50.0 + 100.0 + 100.0; // 제 반폭(차도 + 갓길 1 m)에서 1 m 더 바깥
		TestTrue(TEXT("e256206049: 그 자리의 면은 제 폭보다 넓다 (넓힌 구간)"), Index.FindTriangle(FVector2D(Point + Right * BeyondOwnEdgeCm), Triangle, Z));
		TestEqual(TEXT("e256206049 정방향: 받는 엣지의 차로 +1.75 m"), RecoverAt(*Fourth, At, true, 350.0), 175.0, 2.0);
		TestEqual(TEXT("e256206049 역방향: +1.75 m"), RecoverAt(*Fourth, At, false, 350.0), 175.0, 2.0);
		TestEqual(TEXT("e256206049 차로 폭 3.0 m: +1.5 m"), RecoverAt(*Fourth, At, true, 300.0), 150.0, 2.0);
	}
	else
	{
		AddError(TEXT("e256206049_0_0 의 몸통이 없다"));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
