#include "SoccerHUD.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerHUDMathTest, "SoccerGame.HUD.ClockAndPossession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerHUDMathTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("A full half"), ASoccerHUD::FormatClock(180.f), FString(TEXT("3:00")));
	TestEqual(TEXT("Rounds partial seconds up, like a stadium clock"), ASoccerHUD::FormatClock(64.2f), FString(TEXT("1:05")));
	TestEqual(TEXT("Zero"), ASoccerHUD::FormatClock(0.f), FString(TEXT("0:00")));
	TestEqual(TEXT("Never negative"), ASoccerHUD::FormatClock(-3.f), FString(TEXT("0:00")));

	TestEqual(TEXT("Nobody held the ball yet: even split"), ASoccerHUD::PossessionShare(0.f, 0.f), 0.5f);
	TestEqual(TEXT("Cats had it 30 s, Ducks 10 s"), ASoccerHUD::PossessionShare(30.f, 10.f), 0.75f);
	TestEqual(TEXT("Only the Ducks had it"), ASoccerHUD::PossessionShare(0.f, 12.f), 0.f);

	TestTrue(TEXT("The two teams have different colours"), !ASoccerHUD::TeamColor(ETeam::Cat).Equals(ASoccerHUD::TeamColor(ETeam::Duck), 0.1f));

	TestEqual(TEXT("Goal minute rounds up"), ASoccerHUD::FormatMatchMinute(64.f), FString(TEXT("2'")));
	TestEqual(TEXT("A full minute is not yet the next one"), ASoccerHUD::FormatMatchMinute(60.f), FString(TEXT("1'")));
	TestEqual(TEXT("First minute tick"), ASoccerHUD::FormatMatchMinute(5.f), FString(TEXT("1'")));
	TestEqual(TEXT("Keeper label"), ASoccerHUD::PlayerLabel(EFormationRole::Keeper), FString(TEXT("KEEPER")));
	return true;
}

#endif
