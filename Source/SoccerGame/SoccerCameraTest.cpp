#include "Camera/SoccerCrowdManager.h"
#include "AI/SoccerFormation.h"
#include "SoccerPlayerController.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	ECrowdMood Mood(const ECrowdMood (&Moods)[4], EStand Stand) { return Moods[static_cast<int32>(Stand)]; }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdMoodTest, "SoccerGame.Camera.CrowdMood",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdMoodTest::RunTest(const FString& Parameters)
{
	const float HL = SoccerPitch::HalfLength;
	ECrowdMood M[4];

	// First half: Cats attack +X, so a goal at +X is a Cat goal.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Goal, FVector(HL, 0.f, 50.f), false, M);
	TestEqual(TEXT("Cat goal: East (Cat fans) cheers"), Mood(M, EStand::East), ECrowdMood::Cheer);
	TestEqual(TEXT("Cat goal: West (Duck fans) boos"), Mood(M, EStand::West), ECrowdMood::Boo);
	TestEqual(TEXT("Cat goal: touchline stands cheer"), Mood(M, EStand::North), ECrowdMood::Cheer);

	// Second half the ends swap: a goal at +X is now a Duck goal.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Goal, FVector(HL, 0.f, 50.f), true, M);
	TestEqual(TEXT("Duck goal: West cheers"), Mood(M, EStand::West), ECrowdMood::Cheer);
	TestEqual(TEXT("Duck goal: East boos"), Mood(M, EStand::East), ECrowdMood::Boo);

	// A foul boos only the nearest stand.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Foul, FVector(0.f, SoccerPitch::HalfWidth - 50.f, 0.f), false, M);
	TestEqual(TEXT("Foul near +Y: North boos"), Mood(M, EStand::North), ECrowdMood::Boo);
	TestEqual(TEXT("Foul near +Y: South idle"), Mood(M, EStand::South), ECrowdMood::Idle);
	TestEqual(TEXT("Foul near +Y: East idle"), Mood(M, EStand::East), ECrowdMood::Idle);

	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Taunt, FVector(-HL + 100.f, 0.f, 0.f), false, M);
	TestEqual(TEXT("Taunt near -X: West is taunted"), Mood(M, EStand::West), ECrowdMood::Taunted);

	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Whistle, FVector::ZeroVector, false, M);
	for (int32 i = 0; i < 4; ++i)
	{
		TestEqual(TEXT("Whistle: every stand idle"), M[i], ECrowdMood::Idle);
	}

	TestEqual(TEXT("Nearest stand to the +X line"), ASoccerCrowdManager::NearestStand(FVector(HL - 10.f, 0.f, 0.f)), EStand::East);
	TestEqual(TEXT("Nearest stand to the -Y line"), ASoccerCrowdManager::NearestStand(FVector(0.f, -SoccerPitch::HalfWidth + 10.f, 0.f)), EStand::South);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCutCameraTest, "SoccerGame.Camera.Cuts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCutCameraTest::RunTest(const FString& Parameters)
{
	FVector Pos, Look;
	TestTrue(TEXT("A goal has a cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Goal, FVector(SoccerPitch::HalfLength, 100.f, 50.f), Pos, Look));
	TestTrue(TEXT("Goal camera is behind the +X line"), Pos.X > SoccerPitch::HalfLength);
	TestTrue(TEXT("Goal camera looks back toward the pitch (-X)"), (Look - Pos).X < 0.f);

	TestTrue(TEXT("A goal at -X has a cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Goal, FVector(-SoccerPitch::HalfLength, 0.f, 50.f), Pos, Look));
	TestTrue(TEXT("Goal camera is behind the -X line"), Pos.X < -SoccerPitch::HalfLength);

	const FVector Player(500.f, 200.f, 0.f);
	TestTrue(TEXT("A card has a cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Card, Player, Pos, Look));
	TestTrue(TEXT("Card camera is within 6 m of the player"), FVector::Dist(Pos, Player) < 600.f);

	FVector ScorerPos, ScorerLook;
	const FVector Scorer(1000.f, 200.f, 0.f);
	ASoccerPlayerController::ComputeScorerCut(Scorer, FVector(0.f, 1.f, 0.f), ScorerPos, ScorerLook);
	TestTrue(TEXT("Scorer camera is in front of the scorer"), ScorerPos.Y > Scorer.Y);
	TestTrue(TEXT("Scorer camera is a wide shot, 10 m away"), FMath::IsNearlyEqual(FVector::Dist2D(ScorerPos, Scorer), 1050.f, 1.f));
	TestTrue(TEXT("Scorer camera looks back at them"), (ScorerLook - ScorerPos).Y < 0.f);
	TestTrue(TEXT("Scorer camera looks at the chest, not the feet"), ScorerLook.Z > 60.f);

	// A scorer at the goal line facing the net: the camera must not end up in the stands behind it.
	const FVector AtGoal(SoccerPitch::HalfLength - 100.f, 100.f, 0.f);
	ASoccerPlayerController::ComputeScorerCut(AtGoal, FVector(1.f, 0.f, 0.f), ScorerPos, ScorerLook);
	TestTrue(TEXT("Goal-line scorer: camera stays inside the stadium"), FMath::Abs(ScorerPos.X) <= SoccerPitch::HalfLength + 500.f);
	TestTrue(TEXT("Goal-line scorer: still 10 m away"), FMath::IsNearlyEqual(FVector::Dist2D(ScorerPos, AtGoal), 1050.f, 1.f));

	TestTrue(TEXT("Auto-switch: a team-mate much closer to the ball takes over"), ASoccerPlayerController::ShouldAutoSwitch(1200.f, 500.f, 0.65f));
	TestFalse(TEXT("Auto-switch: a slightly closer team-mate does not (no flicker)"), ASoccerPlayerController::ShouldAutoSwitch(1200.f, 1000.f, 0.65f));
	TestFalse(TEXT("Auto-switch: both on the ball, no switch"), ASoccerPlayerController::ShouldAutoSwitch(120.f, 20.f, 0.65f));

	TestFalse(TEXT("A whistle has no cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Whistle, FVector::ZeroVector, Pos, Look));
	TestFalse(TEXT("A taunt has no cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Taunt, FVector::ZeroVector, Pos, Look));
	return true;
}

#endif
