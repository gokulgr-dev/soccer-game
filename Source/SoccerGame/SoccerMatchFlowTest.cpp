#include "AI/SoccerFormation.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerOutOfBoundsTest, "SoccerGame.MatchFlow.OutOfBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerOutOfBoundsTest::RunTest(const FString& Parameters)
{
	FVector Spot, Inward;
	const float HL = SoccerPitch::HalfLength, HW = SoccerPitch::HalfWidth;
	TestFalse(TEXT("Centre spot is in play"), ASoccerGameMode::ComputeOutOfBounds(FVector(0.f, 0.f, 11.f), Spot, Inward));
	TestFalse(TEXT("On the touchline is still in play"), ASoccerGameMode::ComputeOutOfBounds(FVector(0.f, SoccerPitch::HalfWidth, 11.f), Spot, Inward));

	TestTrue(TEXT("Past the +Y touchline"), ASoccerGameMode::ComputeOutOfBounds(FVector(1000.f, SoccerPitch::HalfWidth + 150.f, 25.f), Spot, Inward));
	TestEqual(TEXT("Touchline spot X is kept"), Spot.X, 1000.0);
	TestEqual(TEXT("Touchline spot is 100 cm inside"), Spot.Y, double(SoccerPitch::HalfWidth - 100.f));
	TestTrue(TEXT("Inward points back to -Y"), Inward.Equals(FVector(0.f, -1.f, 0.f)));

	TestTrue(TEXT("Past the -Y touchline"), ASoccerGameMode::ComputeOutOfBounds(FVector(-200.f, -4000.f, 300.f), Spot, Inward));
	TestEqual(TEXT("Restart spot is on the ground"), Spot.Z, double(SoccerPitch::BallRestZ));
	TestTrue(TEXT("Inward points back to +Y"), Inward.Equals(FVector(0.f, 1.f, 0.f)));

	TestTrue(TEXT("Past the goal line beside the goal"), ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 150.f, 1500.f, 25.f), Spot, Inward));
	TestEqual(TEXT("Goal-line spot is 100 cm inside"), Spot.X, double(SoccerPitch::HalfLength - 100.f));
	TestTrue(TEXT("Inward points back to -X"), Inward.Equals(FVector(-1.f, 0.f, 0.f)));

	TestFalse(TEXT("Over the line inside the mouth is the goal trigger's call"),
		ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 50.f, 100.f, 50.f), Spot, Inward));
	TestFalse(TEXT("Other end too"), ASoccerGameMode::ComputeOutOfBounds(FVector(-HL - 50.f, -300.f, 200.f), Spot, Inward));
	TestTrue(TEXT("Resting behind the net is out (no dead ball)"), ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 250.f, 0.f, 25.f), Spot, Inward));
	TestTrue(TEXT("Over the bar is out"), ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 50.f, 0.f, 400.f), Spot, Inward));
	TestTrue(TEXT("Resting on the roof of the net is out"), ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 50.f, 0.f, 264.f), Spot, Inward));
	TestTrue(TEXT("Just wide of the post is out"), ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 50.f, 400.f, 25.f), Spot, Inward));

	TestTrue(TEXT("Corner"), ASoccerGameMode::ComputeOutOfBounds(FVector(HL + 150.f, HW + 150.f, 25.f), Spot, Inward));
	TestTrue(TEXT("Corner spot is inside both lines"), Spot.X < SoccerPitch::HalfLength && Spot.Y < SoccerPitch::HalfWidth);
	TestTrue(TEXT("Corner inward points back diagonally"), Inward.X < 0.f && Inward.Y < 0.f && FMath::IsNearlyEqual(Inward.Size(), 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSidesTest, "SoccerGame.MatchFlow.Sides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSidesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("First half: Cats attack +X"), ASoccerGameState::AttackSignFor(ETeam::Cat, false), 1.f);
	TestEqual(TEXT("First half: Ducks attack -X"), ASoccerGameState::AttackSignFor(ETeam::Duck, false), -1.f);
	TestEqual(TEXT("Second half: Cats attack -X"), ASoccerGameState::AttackSignFor(ETeam::Cat, true), -1.f);
	TestEqual(TEXT("Second half: Ducks attack +X"), ASoccerGameState::AttackSignFor(ETeam::Duck, true), 1.f);
	TestEqual(TEXT("Other team of Cat"), ASoccerGameMode::OtherTeam(ETeam::Cat), ETeam::Duck);
	TestEqual(TEXT("Other team of Duck"), ASoccerGameMode::OtherTeam(ETeam::Duck), ETeam::Cat);
	return true;
}

#endif
