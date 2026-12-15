#include "Confrontation/SoccerConfrontationComponent.h"
#include "AI/SoccerFormation.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

using C = USoccerConfrontationComponent;
using Choice = EConfrontationChoice;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerConfrontWindowTest, "SoccerGame.Confrontation.Window", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerConfrontWindowTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Open at 0 s"), C::IsWindowOpen(0.f, 4.f, Choice::None));
	TestTrue(TEXT("Open just before 4 s"), C::IsWindowOpen(3.99f, 4.f, Choice::None));
	TestFalse(TEXT("Closed at exactly 4 s"), C::IsWindowOpen(4.f, 4.f, Choice::None));
	TestFalse(TEXT("Closed after 4 s"), C::IsWindowOpen(5.f, 4.f, Choice::None));
	TestFalse(TEXT("Argue closes it"), C::IsWindowOpen(1.f, 4.f, Choice::Argue));
	TestFalse(TEXT("Shove closes it"), C::IsWindowOpen(1.f, 4.f, Choice::Shove));
	TestFalse(TEXT("A zero-length window is never open"), C::IsWindowOpen(0.f, 0.f, Choice::None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerConfrontAIRollTest, "SoccerGame.Confrontation.AIRoll", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerConfrontAIRollTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Low roll argues"), C::RollAIChoice(0.f, 0.4f, 0.2f), Choice::Argue);
	TestEqual(TEXT("Just under the argue chance argues"), C::RollAIChoice(0.39f, 0.4f, 0.2f), Choice::Argue);
	TestEqual(TEXT("At the argue chance shoves"), C::RollAIChoice(0.4f, 0.4f, 0.2f), Choice::Shove);
	TestEqual(TEXT("Just under the shove band shoves"), C::RollAIChoice(0.59f, 0.4f, 0.2f), Choice::Shove);
	TestEqual(TEXT("A high roll walks off quietly"), C::RollAIChoice(0.9f, 0.4f, 0.2f), Choice::None);
	TestEqual(TEXT("Zero chances never react"), C::RollAIChoice(0.f, 0.f, 0.f), Choice::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerConfrontSendOffTest, "SoccerGame.Confrontation.SendOffLimit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerConfrontSendOffTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("A full team of 5 may lose one"), C::CanSendOff(5, 3));
	TestTrue(TEXT("4 may lose one (3 is left)"), C::CanSendOff(4, 3));
	TestFalse(TEXT("3 may not lose one"), C::CanSendOff(3, 3));
	TestFalse(TEXT("2 may not"), C::CanSendOff(2, 3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerConfrontPickTest, "SoccerGame.Confrontation.PickIndex", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerConfrontPickTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("No celebrations: none"), C::PickIndex(0, 0.5f), (int32)INDEX_NONE);
	TestEqual(TEXT("Roll 0 is the first"), C::PickIndex(4, 0.f), 0);
	TestEqual(TEXT("Roll 0.5 of 4 is index 2"), C::PickIndex(4, 0.5f), 2);
	TestEqual(TEXT("Roll 1 stays in range"), C::PickIndex(4, 1.f), 3);
	TestEqual(TEXT("A roll above 1 is clamped"), C::PickIndex(4, 7.f), 3);
	TestEqual(TEXT("A negative roll is clamped"), C::PickIndex(4, -1.f), 0);
	TestEqual(TEXT("One item is always picked"), C::PickIndex(1, 0.9f), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerConfrontTouchlineTest, "SoccerGame.Confrontation.Touchline", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerConfrontTouchlineTest::RunTest(const FString& Parameters)
{
	const float W = SoccerPitch::HalfWidth;
	TestTrue(TEXT("On the +Y line"), C::IsNearTouchline(FVector(0.f, W, 0.f), 300.f));
	TestTrue(TEXT("On the -Y line"), C::IsNearTouchline(FVector(500.f, -W, 0.f), 300.f));
	TestTrue(TEXT("Exactly at the band edge"), C::IsNearTouchline(FVector(0.f, W - 300.f, 0.f), 300.f));
	TestFalse(TEXT("Just outside the band"), C::IsNearTouchline(FVector(0.f, W - 301.f, 0.f), 300.f));
	TestFalse(TEXT("Mid-pitch"), C::IsNearTouchline(FVector::ZeroVector, 300.f));
	TestTrue(TEXT("Just off the pitch still counts"), C::IsNearTouchline(FVector(0.f, W + 200.f, 0.f), 300.f));
	TestFalse(TEXT("Far behind the line does not"), C::IsNearTouchline(FVector(0.f, W + 400.f, 0.f), 300.f));
	TestFalse(TEXT("Past the goal line does not"), C::IsNearTouchline(FVector(SoccerPitch::HalfLength + 100.f, W, 0.f), 300.f));

	TestFalse(TEXT("Standing on the line has not left the pitch"), C::HasLeftPitch(FVector(0.f, W, 0.f), 150.f));
	TestFalse(TEXT("Inside the margin has not left"), C::HasLeftPitch(FVector(0.f, W + 150.f, 0.f), 150.f));
	TestTrue(TEXT("Past the margin on +Y has left"), C::HasLeftPitch(FVector(0.f, W + 151.f, 0.f), 150.f));
	TestTrue(TEXT("Past the margin on -Y has left"), C::HasLeftPitch(FVector(0.f, -W - 151.f, 0.f), 150.f));
	return true;
}

#endif
