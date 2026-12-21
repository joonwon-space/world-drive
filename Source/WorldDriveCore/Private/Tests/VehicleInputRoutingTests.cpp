#include "VehicleInputSource.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	class FTestSource final : public IVehicleInputSource
	{
	public:
		FTestSource(FName InName, bool bInAvailable) : Name(InName), bAvailable(bInAvailable) {}
		virtual FName GetSourceName() const override { return Name; }
		virtual bool IsAvailable() const override { return bAvailable; }
		virtual void Poll(float) override {}
		virtual FVehicleControlInput GetControlInput() const override { return FVehicleControlInput(); }
		FName Name;
		bool bAvailable;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveInputRoutingTest, "WorldDrive.Core.Input.SelectActiveSource",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveInputRoutingTest::RunTest(const FString& Parameters)
{
	FTestSource Wheel(TEXT("Wheel"), false);
	FTestSource Keyboard(TEXT("Keyboard"), true);
	IVehicleInputSource* Sources[] = { &Wheel, &Keyboard };

	TestEqual(TEXT("휠 미연결 → 키보드"), VehicleInputRouting::SelectActiveSource(Sources), static_cast<IVehicleInputSource*>(&Keyboard));
	Wheel.bAvailable = true;
	TestEqual(TEXT("휠 연결 → 휠 우선"), VehicleInputRouting::SelectActiveSource(Sources), static_cast<IVehicleInputSource*>(&Wheel));
	Wheel.bAvailable = false;
	Keyboard.bAvailable = false;
	TestNull(TEXT("모두 불가 → nullptr"), VehicleInputRouting::SelectActiveSource(Sources));
	TestNull(TEXT("빈 목록 → nullptr"), VehicleInputRouting::SelectActiveSource({}));
	return true;
}

#endif
