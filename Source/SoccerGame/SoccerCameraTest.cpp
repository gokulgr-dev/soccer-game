#include "Camera/SoccerCrowdManager.h"
#include "Camera/SoccerCrowdSection.h"
#include "AI/SoccerFormation.h"
#include "SoccerPlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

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

	// A shove (BigHit) boos only the nearest stand, like a foul.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::BigHit, FVector(HL - 50.f, 0.f, 0.f), false, M);
	TestEqual(TEXT("BigHit near +X: East boos"), Mood(M, EStand::East), ECrowdMood::Boo);
	TestEqual(TEXT("BigHit near +X: West idle"), Mood(M, EStand::West), ECrowdMood::Idle);
	TestEqual(TEXT("BigHit near +X: North idle"), Mood(M, EStand::North), ECrowdMood::Idle);
	TestEqual(TEXT("BigHit near +X: South idle"), Mood(M, EStand::South), ECrowdMood::Idle);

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

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdSeatsTest, "SoccerGame.Camera.CrowdSeats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdSeatsTest::RunTest(const FString& Parameters)
{
	int32 Total = 0;
	for (EStand Stand : TEnumRange<EStand>())
	{
		TArray<FCrowdSeat> Seats;
		ASoccerCrowdSection::BuildSeats(Stand, Seats);
		Total += Seats.Num();
		const bool bLong = Stand == EStand::North || Stand == EStand::South;
		TestEqual(TEXT("Seats per stand"), Seats.Num(), bLong ? 7 * 34 : 7 * 20);
		TSet<FIntVector> Spots;
		for (const FCrowdSeat& Seat : Seats)
		{
			Spots.Add(FIntVector(FMath::RoundToInt(Seat.Location.X), FMath::RoundToInt(Seat.Location.Y), FMath::RoundToInt(Seat.Location.Z)));
			// every fan looks onto the pitch: straight out of the stand, so corner seats are off the centre spot by up to ~56 degrees
			const FVector Face = FRotator(0.f, Seat.Yaw, 0.f).Vector();
			TestTrue(TEXT("Fan faces the pitch"), FVector::DotProduct(Face, -Seat.Location.GetSafeNormal2D()) > 0.4f);
			TestTrue(TEXT("Team in range"), Seat.Team >= 0 && Seat.Team < 4);
			if (Stand == EStand::East) { TestTrue(TEXT("East is Cat red/white"), Seat.Team < 2); }
			if (Stand == EStand::West) { TestTrue(TEXT("West is Duck green/brown"), Seat.Team >= 2); }
		}
		TestEqual(TEXT("No two fans share a seat"), Spots.Num(), Seats.Num());
	}
	TestEqual(TEXT("756 fans in the ground"), Total, 756);

	// Every mood maps to the right kind of clip, and each mood differs from idle.
	for (int32 Salt = 0; Salt < 200; ++Salt)
	{
		const int32 Idle = ASoccerCrowdSection::ClipFor(ECrowdMood::Idle, Salt);
		TestTrue(TEXT("Idle is a seated idle"), Idle == ASoccerCrowdSection::IdleA || Idle == ASoccerCrowdSection::IdleB);
		TestEqual(TEXT("Boo is the boo clip"), ASoccerCrowdSection::ClipFor(ECrowdMood::Boo, Salt), static_cast<int32>(ASoccerCrowdSection::Boo));
		const int32 Cheer = ASoccerCrowdSection::ClipFor(ECrowdMood::Cheer, Salt);
		TestTrue(TEXT("Cheer is a clap or a stand cheer"), Cheer == ASoccerCrowdSection::Clap || Cheer >= ASoccerCrowdSection::CheerA);
		TestTrue(TEXT("Taunted is a stand cheer"), ASoccerCrowdSection::ClipFor(ECrowdMood::Taunted, Salt) >= ASoccerCrowdSection::CheerA);
	}
	return true;
}

// SEN-185: motion blur smeared the players at a sprint. Off by default; a replay camera (SEN-182) can still override it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerMotionBlurTest, "SoccerGame.Camera.NoMotionBlur",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerMotionBlurTest::RunTest(const FString& Parameters)
{
	const IConsoleVariable* Blur = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DefaultFeature.MotionBlur"));
	return TestNotNull(TEXT("Motion blur default exists"), Blur) && TestEqual(TEXT("Motion blur is off by default"), Blur->GetInt(), 0);
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBehindCameraTest, "SoccerGame.Camera.Behind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBehindCameraTest::RunTest(const FString& Parameters)
{
	// Every spot on the pitch, every way round, looking down, level and up.
	for (float X = -SoccerPitch::HalfLength; X <= SoccerPitch::HalfLength; X += 620.f)
	{
		for (float Y = -SoccerPitch::HalfWidth; Y <= SoccerPitch::HalfWidth; Y += 390.f)
		{
			for (float Yaw = -180.f; Yaw < 180.f; Yaw += 30.f)
			{
				for (const float Pitch : { -40.f, -12.f, 5.f })
				{
					const FVector Pivot(X, Y, 150.f);
					const FRotator View(Pitch, Yaw, 0.f);
					const FVector Camera = ASoccerPlayerController::ComputeBehindPosition(Pivot, View, 560.f);
					const FString At = FString::Printf(TEXT("(%.0f, %.0f) yaw %.0f pitch %.0f"), X, Y, Yaw, Pitch);
					// The real stands: 8 rows, 80 cm deep, each 40 cm above the last, the first 50 cm high.
					const float Row = FMath::Max(FMath::Abs(Camera.X) - 3600.f, FMath::Abs(Camera.Y) - 2210.f) / 80.f;
					TestTrue(*(TEXT("above the stands ") + At), Row < 0.f || Camera.Z > 50.f + 40.f * FMath::FloorToFloat(Row) + 20.f);
					TestTrue(*(TEXT("not in the player's back ") + At), FVector::Dist(Camera, Pivot) > 250.f);
					TestTrue(*(TEXT("above the grass ") + At), Camera.Z >= 35.f);
					TestTrue(*(TEXT("the player is ahead ") + At), FVector::DotProduct((Pivot - Camera).GetSafeNormal(), View.Vector()) > 0.95f);
				}
			}
		}
	}
	const FVector Open = ASoccerPlayerController::ComputeBehindPosition(FVector(0.f, 0.f, 150.f), FRotator(-12.f, 0.f, 0.f), 560.f);
	TestTrue(TEXT("In the open it keeps its distance"), FMath::IsNearlyEqual(FVector::Dist(Open, FVector(0.f, 0.f, 150.f)), 560.f, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdSwitchTest, "SoccerGame.Camera.CrowdSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdSwitchTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("Soccer.Crowd"));
	if (!TestNotNull(TEXT("Soccer.Crowd exists"), Switch)) { return false; }
	const int32 Before = Switch->GetInt();
	for (const int32 On : { 0, 1 })
	{
		Switch->SetWithCurrentPriority(On);
		FTestWorldWrapper World;
		if (!TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld())) { break; }
		const ASoccerCrowdSection* Stand = World.GetTestWorld()->SpawnActor<ASoccerCrowdSection>();
		TestEqual(TEXT("The stand is hidden exactly when the crowd is off"), Stand->IsHidden(), On == 0);
	}
	Switch->SetWithCurrentPriority(Before);
	return true;
}
#endif
