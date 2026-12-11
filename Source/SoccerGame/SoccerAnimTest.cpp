#include "SoccerAnimInstance.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAnimSpeedMappingTest, "SoccerGame.Anim.SpeedMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAnimSpeedMappingTest::RunTest(const FString& Parameters)
{
	float AnimSpeed = 0.f, PlayRate = 0.f;

	// Duck: gameplay speeds are its natural clip speeds.
	USoccerAnimInstance::MapLocomotionSpeed(178.f, 1.f, AnimSpeed, PlayRate);
	TestEqual(TEXT("Duck jog maps to its clip jog"), AnimSpeed, 178.f);
	TestEqual(TEXT("Duck plays at 1x"), PlayRate, 1.f);

	// Cat (scale 1.5): gameplay jog 178 lands on its clip jog (~119) and the clip plays 1.5x, so stride x rate = capsule speed.
	USoccerAnimInstance::MapLocomotionSpeed(178.f, 1.5f, AnimSpeed, PlayRate);
	TestNearlyEqual(TEXT("Cat jog maps near its clip jog"), AnimSpeed, 118.67f, 0.1f);
	TestNearlyEqual(TEXT("Cat feet cover capsule speed"), AnimSpeed * PlayRate, 178.f, 0.01f);

	// Guard: a zero scale must not divide by zero.
	USoccerAnimInstance::MapLocomotionSpeed(0.f, 1.5f, AnimSpeed, PlayRate);
	TestEqual(TEXT("Standing Cat idles at 1x"), PlayRate, 1.f);

	USoccerAnimInstance::MapLocomotionSpeed(100.f, 0.f, AnimSpeed, PlayRate);
	TestTrue(TEXT("Zero scale stays finite"), FMath::IsFinite(AnimSpeed) && PlayRate > 0.f);
	return true;
}

#endif
