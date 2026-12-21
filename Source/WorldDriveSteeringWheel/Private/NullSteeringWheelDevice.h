#pragma once

#include "SteeringWheelDevice.h"

/** 휠을 지원하지 않는 빌드용. 항상 연결 안 됨을 보고한다(가짜 입력을 만들지 않는다). */
class FNullSteeringWheelDevice final : public ISteeringWheelDevice
{
public:
	virtual FName GetBackendName() const override { return TEXT("None"); }
	virtual bool Initialize() override { return false; }
	virtual void Shutdown() override {}
	virtual bool IsConnected() const override { return false; }
	virtual bool Poll(FSteeringWheelRawState& OutState) override
	{
		OutState = FSteeringWheelRawState();
		return false;
	}
};
