#pragma once

#include "SteeringWheelDevice.h"

/**
 * 자동화 테스트 전용 가짜 휠 장치. 게임 실행 경로에서는 만들지 않는다.
 * 테스트가 원시 값과 연결 상태를 직접 바꿔 정규화·폴백을 검증한다.
 */
class FFakeSteeringWheelDevice final : public ISteeringWheelDevice
{
public:
	FSteeringWheelRawState State;
	bool bConnected = true;
	bool bPollFails = false;
	int32 PollCount = 0;

	virtual FName GetBackendName() const override { return TEXT("FakeForTest"); }
	virtual bool Initialize() override { return true; }
	virtual void Shutdown() override {}
	virtual bool IsConnected() const override { return bConnected; }
	virtual bool Poll(FSteeringWheelRawState& OutState) override
	{
		++PollCount;
		if (!bConnected || bPollFails)
		{
			OutState = FSteeringWheelRawState();
			return false;
		}
		OutState = State;
		return true;
	}
};
