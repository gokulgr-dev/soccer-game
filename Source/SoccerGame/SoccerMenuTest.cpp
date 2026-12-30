#include "SoccerSaveGame.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerMenuSaveTest, "SoccerGame.Menu.SaveClamp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerMenuSaveTest::RunTest(const FString& Parameters)
{
	USoccerSaveGame* Save = NewObject<USoccerSaveGame>();
	Save->HalfLengthSeconds = -5.f;
	Save->Difficulty = 9;
	Save->MasterVolume = 4.f;
	Save->ClampValues();
	TestEqual(TEXT("half length clamped"), Save->HalfLengthSeconds, 60.f);
	TestEqual(TEXT("difficulty clamped"), Save->Difficulty, 2);
	TestEqual(TEXT("volume clamped"), Save->MasterVolume, 1.f);
	return true;
}

#endif