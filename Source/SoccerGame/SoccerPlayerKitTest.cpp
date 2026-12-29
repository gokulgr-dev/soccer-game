#include "SoccerPlayerKit.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerPlayerKitTest, "SoccerGame.Kit.ShirtNumbers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerPlayerKitTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Keeper"), SoccerPlayerKit::ShirtNumberForSlot(0), 1);
	TestEqual(TEXT("Defenders"), SoccerPlayerKit::ShirtNumberForSlot(1), 2);
	TestEqual(TEXT("Defender 2"), SoccerPlayerKit::ShirtNumberForSlot(2), 3);
	TestEqual(TEXT("Forward"), SoccerPlayerKit::ShirtNumberForSlot(3), 9);
	TestEqual(TEXT("Forward 2"), SoccerPlayerKit::ShirtNumberForSlot(4), 10);
	TestEqual(TEXT("Cat names"), SoccerPlayerKit::ShirtNameFor(ETeam::Cat, 9), FString(TEXT("Stripe")));
	TestEqual(TEXT("Duck names"), SoccerPlayerKit::ShirtNameFor(ETeam::Duck, 1), FString(TEXT("Quackers")));
	return true;
}

#endif