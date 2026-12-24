#pragma once

#include "CoreMinimal.h"

/**
 * 스로틀 연동 자동 변속의 판단부 (순수 함수 — 엔진·물리 상태에 의존하지 않는다).
 *
 * Chaos 의 자동변속은 업시프트 RPM 이 하나뿐이라(스로틀 무관) 정속 주행에서도 낮은 단·높은 rpm 에 머문다.
 * 그래서 전진 중에는 Chaos 를 수동 변속으로 두고 여기서 단수를 정한다 (AWorldDriveVehiclePawn).
 *
 * 판단은 엔진 rpm 이 아니라 **차속으로 계산한 각 단의 예상 rpm** 으로 한다: 변속 중·휠스핀 중의 rpm 흔들림에 끌려가지 않게.
 */
struct WORLDDRIVEVEHICLE_API FShiftSchedulerConfig
{
	/** 전진 기어비 (1단부터). */
	TArray<float> ForwardRatios;
	float FinalRatio = 1.0f;
	/** 구동 바퀴 반지름 (cm). */
	float WheelRadiusCm = 40.0f;

	/** 가볍게 밟을 때 / 끝까지 밟을 때 올려 변속하는 rpm. 사이는 스로틀로 보간. */
	float UpshiftRpmLight = 2200.0f;
	float UpshiftRpmFull = 6000.0f;
	/** 가볍게 밟을 때 / 끝까지 밟을 때 내려 변속하는 rpm (킥다운은 Full 쪽 값으로 자연히 생긴다). */
	float DownshiftRpmLight = 1100.0f;
	float DownshiftRpmFull = 3000.0f;
	/** 내려 변속한 뒤 낮은 단의 rpm 이 이 값을 넘으면 내리지 않는다 (과회전 방지). */
	float MaxRpmAfterDownshift = 5800.0f;
	/** 올려 변속한 뒤 높은 단의 rpm 이 이 값보다 낮으면 올리지 않는다 (엔진이 힘을 못 내는 구간 방지). */
	float MinRpmAfterUpshift = 1150.0f;
	/** 내려 변속한 직후 바로 다시 올라가지 않도록: 낮은 단 rpm 이 (그 스로틀의 업시프트 rpm × 이 값) 미만일 때만 내린다. */
	float DownshiftHeadroom = 0.85f;
	/** 이 스로틀 이하는 "가볍게", 이 스로틀 이상은 "끝까지" 로 본다. */
	float LightThrottle = 0.5f;
	float FullThrottle = 0.95f;
	/** 변속 사이 최소 간격 (초). */
	float MinShiftIntervalSeconds = 0.6f;

	bool IsValid() const;
};

namespace ShiftScheduler
{
	/** 그 단에서 이 차속일 때의 엔진 rpm (클러치 완전 연결, 슬립 없음 가정). 단이 범위 밖이면 0. */
	WORLDDRIVEVEHICLE_API float RpmInGear(const FShiftSchedulerConfig& Config, int32 Gear, float SpeedCmPerSec);

	/** 스로틀 → 0(가볍게)~1(끝까지). */
	WORLDDRIVEVEHICLE_API float LoadFactor(const FShiftSchedulerConfig& Config, float Throttle);
	WORLDDRIVEVEHICLE_API float UpshiftRpm(const FShiftSchedulerConfig& Config, float Throttle);
	WORLDDRIVEVEHICLE_API float DownshiftRpm(const FShiftSchedulerConfig& Config, float Throttle);

	/**
	 * 지금 들어가 있어야 할 전진 단을 고른다. 한 번에 한 단만 움직인다.
	 * @param CurrentGear 현재 전진 단 (1 이상). 중립·후진·범위 밖이면 그대로 돌려준다.
	 * @param SpeedCmPerSec 전진 속도 (음수는 0 으로 본다)
	 * @param Throttle 0~1. 호출 쪽에서 짧은 입력 흔들림을 걸러 넘긴다 (키보드는 0/1 로만 들어온다).
	 * @param SecondsSinceLastShift 마지막 변속 뒤 지난 시간
	 */
	WORLDDRIVEVEHICLE_API int32 ChooseForwardGear(const FShiftSchedulerConfig& Config, int32 CurrentGear,
		float SpeedCmPerSec, float Throttle, float SecondsSinceLastShift);

	/**
	 * 화면(계기판)에 보일 기어 (WD-057). **표시 전용이다 — 변속 판단·주행 기록은 이 값을 쓰지 않는다.**
	 * Chaos 는 변속하는 동안(GearChangeTime) 현재 기어를 0 으로 내놓는다. 그것을 그대로 그리면 달리는 중에 기어 칸이 "N" 으로 깜박인다.
	 * 그래서 현재 기어가 0 인데 목표 기어가 0 이 아니면(= 변속 중) 목표 기어를 돌려준다. 그 밖에는 현재 기어 그대로:
	 *  - 실제 중립(목표도 0)은 0, 후진은 음수 그대로.
	 *  - 목표가 방금 바뀌었고 현재 기어가 아직 옛 단이면 옛 단 (물리 쪽이 변속을 시작하면 목표로 넘어간다).
	 */
	WORLDDRIVEVEHICLE_API int32 DisplayGear(int32 CurrentGear, int32 TargetGear);
}
