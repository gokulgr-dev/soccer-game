#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFormationTest, "SoccerGame.AI.Formation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFormationTest::RunTest(const FString& Parameters)
{
	const USoccerFormation* F = GetDefault<USoccerFormation>();
	TestEqual(TEXT("5 slots"), F->Slots.Num(), 5);
	int32 Keepers = 0, Defenders = 0, Forwards = 0;
	for (const FFormationSlot& S : F->Slots)
	{
		Keepers += S.Role == EFormationRole::Keeper;
		Defenders += S.Role == EFormationRole::Defender;
		Forwards += S.Role == EFormationRole::Forward;
		const FVector Cat = USoccerFormation::SlotToWorld(S, ETeam::Cat, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 92.f);
		const FVector Duck = USoccerFormation::SlotToWorld(S, ETeam::Duck, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 92.f);
		TestTrue(TEXT("Cats start in the -X half"), Cat.X < 0.f);
		TestTrue(TEXT("Ducks are the mirror image"), Duck.Equals(FVector(-Cat.X, -Cat.Y, 92.f)));
	}
	TestEqual(TEXT("1 keeper"), Keepers, 1);
	TestEqual(TEXT("2 defenders"), Defenders, 2);
	TestEqual(TEXT("2 forwards"), Forwards, 2);
	TestTrue(TEXT("Keeper stands 155 cm off the line"), FMath::IsNearlyEqual(
		USoccerFormation::SlotToWorld(F->Slots[0], ETeam::Cat, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 0.f).X, -SoccerPitch::HalfLength + 0.025f * 2.f * SoccerPitch::HalfLength));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIStateTest, "SoccerGame.AI.ChooseState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIStateTest::RunTest(const FString& Parameters)
{
	FAIContext C;
	C.bPlaying = true;
	C.Role = EFormationRole::Defender;
	TestEqual(TEXT("Not playing: everyone goes home"), ASoccerAIController::ChooseState(FAIContext()), EAIState::ReturnToPosition);
	C.bPlaying = false;
	C.Role = EFormationRole::Keeper;
	TestEqual(TEXT("Not playing: the keeper too"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.bPlaying = true;
	TestEqual(TEXT("Keeper keeps"), ASoccerAIController::ChooseState(C), EAIState::Keeper);

	C.Role = EFormationRole::Forward;
	C.bHasBall = true;
	TestEqual(TEXT("Dribbler carries"), ASoccerAIController::ChooseState(C), EAIState::Carry);
	C.bHasBall = false;
	C.bFoeCarrierInTackleRange = true;
	C.bNearestToBall = true;
	TestEqual(TEXT("Foe in range beats chasing"), ASoccerAIController::ChooseState(C), EAIState::Tackle);
	C.bFoeCarrierInTackleRange = false;
	TestEqual(TEXT("Nearest chases a loose ball"), ASoccerAIController::ChooseState(C), EAIState::ChaseBall);
	C.bNearestToBall = false;
	TestEqual(TEXT("Others without the ball: a forward holds"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.Role = EFormationRole::Defender;
	TestEqual(TEXT("Others without the ball: a defender marks"), ASoccerAIController::ChooseState(C), EAIState::Mark);
	C.bSecondNearest = true;
	TestEqual(TEXT("Second nearest covers behind the chaser, whatever its role"), ASoccerAIController::ChooseState(C), EAIState::Cover);
	C.bNearestToBall = true;
	TestEqual(TEXT("Nearest outranks second nearest"), ASoccerAIController::ChooseState(C), EAIState::ChaseBall);
	C.bNearestToBall = false;
	C.bFoeCarrierInTackleRange = true;
	TestEqual(TEXT("A foe in range beats covering"), ASoccerAIController::ChooseState(C), EAIState::Tackle);
	C.bFoeCarrierInTackleRange = false;
	C.bTeamHasBall = true;
	TestEqual(TEXT("Team has the ball: no cover, a defender holds"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.bSecondNearest = false;
	C.bNearestToBall = true;
	TestEqual(TEXT("Team has the ball: a defender holds, even the nearest"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.Role = EFormationRole::Forward;
	TestEqual(TEXT("Team has the ball: a forward supports"), ASoccerAIController::ChooseState(C), EAIState::Support);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIChaseTest, "SoccerGame.AI.WinsChase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIChaseTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Closer wins"), ASoccerAIController::WinsChase(100.f, TEXT("B"), 200.f, TEXT("A")));
	TestFalse(TEXT("Further loses"), ASoccerAIController::WinsChase(200.f, TEXT("A"), 100.f, TEXT("B")));
	// A tie must have exactly one winner, whichever side asks.
	TestTrue(TEXT("Tie: lower name wins"), ASoccerAIController::WinsChase(100.f, TEXT("A"), 100.f, TEXT("B")));
	TestFalse(TEXT("Tie: higher name loses"), ASoccerAIController::WinsChase(100.f, TEXT("B"), 100.f, TEXT("A")));
	return true;
}

#endif
