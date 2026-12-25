#include "AI/SoccerFormation.h"
#include "Camera/SoccerGoalShots.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerNetTest, "SoccerGame.Goal.Net",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerNetTest::RunTest(const FString& Parameters)
{
	// Shoots a ball at the net under gravity and returns the deepest push of Panel. Position ends where the ball does.
	auto Shoot = [](FVector& Position, FVector Velocity, int32 Panel, float Fps, float Seconds)
	{
		FSoccerNetContact Contacts[ASoccerGoal::NumPanels];
		float Deepest = 0.f;
		for (int32 i = 0; i < FMath::RoundToInt(Seconds * Fps); ++i)
		{
			const FVector Last = Position;
			Velocity.Z -= 980.f / Fps;
			Position += Velocity / Fps;
			if (Position.Z < ASoccerGoal::BallRadius) { Position.Z = ASoccerGoal::BallRadius; Velocity.Z = FMath::Max(Velocity.Z, 0.f); }
			const bool bInGoal = ASoccerGoal::IsHeldInGoal(Contacts, Last);
			for (int32 P = 0; P < ASoccerGoal::NumPanels; ++P)
			{
				ASoccerGoal::StepNet(P, Contacts[P], bInGoal, Last, Position, Velocity, GetDefault<ASoccerGoal>()->NetStiffness, 1.f / Fps);
			}
			Deepest = FMath::Max(Deepest, Contacts[Panel].Depth);
		}
		return Deepest;
	};
	for (const float Fps : { 20.f, 30.f, 60.f, 144.f })
	{
		const FString At = FString::Printf(TEXT(" at %.0f fps"), Fps);
		FVector Hard(300.f, 40.f, 90.f), Soft = Hard;
		const float HardPush = Shoot(Hard, FVector(-3200.f, 300.f, 100.f), 0, Fps, 2.f), SoftPush = Shoot(Soft, FVector(-1200.f, 100.f, 200.f), 0, Fps, 2.f);
		TestTrue(*(TEXT("a hard shot pushes the back net out further than a soft one") + At), HardPush > SoftPush * 1.8f && SoftPush > 10.f);
		TestTrue(*(FString::Printf(TEXT("the net gives, but not like a rubber band (%.0f cm)"), HardPush) + At), HardPush > 50.f && HardPush < 120.f);
		TestTrue(*(TEXT("the ball is caught: on the grass, in the goal") + At), Hard.X > -ASoccerGoal::NetDepth && Hard.X < 0.f && Hard.Z < 40.f && ASoccerGoal::IsInGoal(Hard));

		// Hard and slanting into the corners: along the bulging back net into the side net, not round the end of it.
		int32 Escaped = 0;
		for (float Y = -300.f; Y <= 300.f; Y += 50.f)
		{
			for (const float Across : { -2600.f, -1500.f, -700.f, 700.f, 1500.f, 2600.f })
			{
				for (const float Up : { 0.f, 300.f, 600.f })
				{
					FVector Slant(-26.f, Y, 80.f);
					Shoot(Slant, FVector(-2200.f, Across, Up), 0, Fps, 2.f);
					if (!ASoccerGoal::IsInGoal(Slant))
					{
						++Escaped;
						AddInfo(FString::Printf(TEXT("out%s: from y %.0f, across %.0f, up %.0f: ends at %s"), *At, Y, Across, Up, *Slant.ToCompactString()));
					}
				}
			}
		}
		TestEqual(*(TEXT("slanting shots that got out of the net") + At), Escaped, 0);

		FVector Roof(60.f, -100.f, 150.f);
		TestTrue(*(TEXT("a rising shot lifts the roof") + At), Shoot(Roof, FVector(-1500.f, 0.f, 900.f), 1, Fps, 2.f) > 5.f);
		TestTrue(*(TEXT("and stays under it") + At), Roof.Z < SoccerPitch::GoalHeight && Roof.X > -ASoccerGoal::NetDepth && Roof.X < 0.f);

		FVector Wide(300.f, 700.f, 60.f);
		TestTrue(*(TEXT("a shot wide pushes the side net in") + At), Shoot(Wide, FVector(-1500.f, -1000.f, 150.f), 2, Fps, 2.f) > 10.f);
		TestTrue(*(TEXT("and stays outside: no goal") + At), Wide.Y > SoccerPitch::GoalHalfWidth && !ASoccerGoal::IsInGoal(Wide));

		FVector Over(300.f, 0.f, 420.f);
		TestTrue(*(TEXT("a ball dropping over the bar lands on the roof") + At), Shoot(Over, FVector(-600.f, 0.f, 0.f), 1, Fps, 0.9f) > 5.f);
		TestTrue(*(TEXT("and does not fall through into the goal") + At), Over.Z > SoccerPitch::GoalHeight - 40.f && !ASoccerGoal::IsInGoal(Over));
	}
	TestFalse(TEXT("on the line is not a goal"), ASoccerGoal::IsInGoal(FVector(-20.f, 0.f, 25.f)));
	TestTrue(TEXT("the whole ball over it is"), ASoccerGoal::IsInGoal(FVector(-30.f, 340.f, 200.f)));
	TestFalse(TEXT("against the outside of the side net is not"), ASoccerGoal::IsInGoal(FVector(-60.f, 380.f, 25.f)));
	TestFalse(TEXT("on the roof is not"), ASoccerGoal::IsInGoal(FVector(-60.f, 0.f, 262.f)));

	FSoccerNetWave Wave;
	Wave.Speed = 2500.f * GetDefault<ASoccerGoal>()->NetSwayKick;
	float Swing = 0.f, Back = 0.f, Rest = 0.f;
	for (float T = 0.f; T < 4.f && !(Rest > 0.f); T += 1.f / 30.f)
	{
		Wave.Step(GetDefault<ASoccerGoal>()->NetSwayRate, GetDefault<ASoccerGoal>()->NetSwayDamping, 1.f / 30.f);
		Swing = FMath::Max(Swing, Wave.Size);
		Back = FMath::Min(Back, Wave.Size);
		if (T > 0.2f && FMath::Abs(Wave.Size) < 1.5f && FMath::Abs(Wave.Speed) < 12.f) { Rest = T; }
	}
	TestTrue(FString::Printf(TEXT("the net swings out %.0f cm and back %.0f cm"), Swing, Back), Swing > 12.f && Back < -5.f);
	TestTrue(FString::Printf(TEXT("and settles in %.1f s (wanted 1 to 2)"), Rest), Rest >= 1.f && Rest <= 2.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerGoalCamerasTest, "SoccerGame.Goal.Cameras",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerGoalCamerasTest::RunTest(const FString& Parameters)
{
	using namespace SoccerGoalShots;
	const FVector Sun = FRotator(0.f, 220.f, 0.f).Vector(); // toward the sun in L_Match_Art
	const TConstArrayView<FVector> Nobody;
	for (const float End : { 1.f, -1.f })
	{
		for (float Y = -350.f; Y <= 350.f; Y += 50.f)
		{
			for (const float Z : { 25.f, 120.f, 215.f })
			{
				const FVector Ball(End * SoccerPitch::HalfLength, Y, Z);
				FVector Camera, LookAt;
				PlaceNetCamera(Ball, Sun, Nobody, Camera, LookAt);
				const FString At = FString::Printf(TEXT(" (end %.0f, ball y %.0f z %.0f)"), End, Y, Z);
				TestTrue(*(TEXT("net camera is on the pitch side, inside the ground") + At), End * Camera.X < SoccerPitch::HalfLength - 200.f && IsInsideGround(Camera));
				TestTrue(*(TEXT("it looks at the goal") + At), (LookAt - Camera).X * End > 0.f);
				// To the ball in the back of the net: the line goes in between the posts and under the bar.
				const FVector InNet(End * (SoccerPitch::HalfLength + ASoccerGoal::NetDepth), Y, Z);
				const FVector AtLine = FMath::LinePlaneIntersection(Camera, InNet, Ball, FVector::ForwardVector);
				TestTrue(*(TEXT("through the open mouth, not a post or the net") + At), FMath::Abs(AtLine.Y) < SoccerPitch::GoalHalfWidth - 15.f && AtLine.Z < SoccerPitch::GoalHeight);
				const FVector View = (InNet - Camera).GetSafeNormal2D();
				TestTrue(*(TEXT("from the side enough to see the bulge") + At), FMath::Abs(View.Y) > 0.3f);
			}
		}
	}
	// A defender standing where the first camera would look through: another angle.
	{
		const FVector Ball(SoccerPitch::HalfLength, 200.f, 100.f);
		FVector First, Second, LookAt;
		PlaceNetCamera(Ball, Sun, Nobody, First, LookAt);
		const TArray<FVector> Defender = { FMath::Lerp(First, Ball + FVector(ASoccerGoal::NetDepth, 0.f, 0.f), 0.4f) * FVector(1.f, 1.f, 0.f) + FVector(0.f, 0.f, 90.f) };
		PlaceNetCamera(Ball, Sun, Defender, Second, LookAt);
		TestFalse(TEXT("net camera avoids a defender in the way"), First.Equals(Second));
	}

	// Scorers all over both halves, with the other side spread around them.
	int32 Shots = 0, Unlit = 0, Sideways = 0;
	const float Run = 1300.f;
	for (int32 Seed = 0; Seed < 300; ++Seed)
	{
		FRandomStream Random(Seed);
		const float End = Seed % 2 ? 1.f : -1.f;
		const FVector Scorer(End * Random.FRandRange(200.f, 3050.f), Random.FRandRange(-1850.f, 1850.f), 92.f);
		TArray<FVector> Others;
		while (Others.Num() < 6)
		{
			const FVector Other(End * Random.FRandRange(0.f, 3000.f), Random.FRandRange(-1900.f, 1900.f), 92.f);
			if (FVector::Dist2D(Other, Scorer) > 100.f) { Others.Add(Other); }
		}
		float Length = 0.f;
		const FVector Dir = PickRunDirection(Scorer, Sun, Run, Others, Length);
		const FVector Stop = Scorer + Dir * Length;
		const FString At = FString::Printf(TEXT(" (seed %d: from (%.0f, %.0f) to (%.0f, %.0f))"), Seed, Scorer.X, Scorer.Y, Stop.X, Stop.Y);
		TestTrue(*(TEXT("the run ends on the pitch") + At), FMath::Abs(Stop.X) < SoccerPitch::HalfLength && FMath::Abs(Stop.Y) < SoccerPitch::HalfWidth);
		TestTrue(*(TEXT("it is a run, not a step") + At), Length >= 350.f && Length <= Run);
		TestFalse(*(TEXT("the run does not cross a goal") + At), CrossesGoal(Scorer, Stop));
		for (const TPair<FVector, float>& Shot : { TPair<FVector, float>(Scorer + Dir * 300.f, 440.f), TPair<FVector, float>(Stop, 470.f), TPair<FVector, float>(Stop, 620.f) })
		{
			float Turn = 0.f;
			TestTrue(*(TEXT("some angle is clear") + At), PickTurn(Shot.Key, Dir, Shot.Value, 140.f, Others, Sun, 14.f, Turn));
			const FVector Camera = PlaceSubjectCamera(Shot.Key, Dir, Shot.Value, 140.f, Turn);
			TestTrue(*(TEXT("scorer camera is inside the ground") + At), IsInsideGround(Camera));
			TestTrue(*(TEXT("head and waist in plain view") + At), SeesPlayer(Camera, Shot.Key, Others));
			++Shots;
			Sideways += FMath::Abs(Turn) > 60.f;
			Unlit += FVector::DotProduct((Camera - Shot.Key).GetSafeNormal2D(), Sun) <= 0.f;
		}
	}
	TestTrue(FString::Printf(TEXT("the camera is on the sunny side (%d of %d are not)"), Unlit, Shots), Unlit < Shots / 50);
	TestTrue(FString::Printf(TEXT("and in front of him (%d of %d are more than 60 degrees round)"), Sideways, Shots), Sideways < Shots / 10);

	const FVector Me(0.f, 0.f, 92.f), Front(330.f, 0.f, 140.f);
	TestTrue(TEXT("a man between: blocked"), IsBlockedByPlayer(Front, Me, TArray<FVector>{ FVector(150.f, 10.f, 92.f) }));
	TestFalse(TEXT("a man beside: clear"), IsBlockedByPlayer(Front, Me, TArray<FVector>{ FVector(-20.f, 115.f, 92.f) }));
	TestTrue(TEXT("a man against the lens: blocked"), IsBlockedByPlayer(Front, Me, TArray<FVector>{ FVector(390.f, 0.f, 92.f) }));
	TestTrue(TEXT("a man beside the lens fills the picture"), IsLensCrowded(Front, Me, TArray<FVector>{ FVector(230.f, 60.f, 92.f) }));
	TestFalse(TEXT("a man next to the subject does not"), IsLensCrowded(Front, Me, TArray<FVector>{ FVector(0.f, 115.f, 92.f) }));
	TestTrue(TEXT("a goal between: not seen"), CrossesGoal(FVector(SoccerPitch::HalfLength - 100.f, 0.f, 100.f), FVector(SoccerPitch::HalfLength + 400.f, 0.f, 100.f)));
	TestTrue(TEXT("shots in order"), ShotAt(0.f, 1.5f, 6.f) == EGoalShot::Net && ShotAt(2.f, 1.5f, 6.f) == EGoalShot::Scorer && ShotAt(8.f, 1.5f, 6.f) == EGoalShot::Group);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCelebrationPickTest, "SoccerGame.Goal.CelebrationNoRepeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCelebrationPickTest::RunTest(const FString& Parameters)
{
	using C = USoccerConfrontationComponent;
	for (const int32 Count : { 2, 3, 5 })
	{
		int32 Last = INDEX_NONE;
		TSet<int32> Seen;
		FRandomStream Random(7);
		for (int32 i = 0; i < 500; ++i)
		{
			const int32 Pick = C::PickIndexExcept(Count, Random.FRand(), Last);
			TestTrue(TEXT("a real clip"), Pick >= 0 && Pick < Count);
			TestNotEqual(TEXT("never the one just played"), Pick, Last);
			Seen.Add(Last = Pick);
		}
		TestEqual(TEXT("every clip gets its turn"), Seen.Num(), Count);
	}
	TestEqual(TEXT("one clip: it has to repeat"), C::PickIndexExcept(1, 0.5f, 0), 0);
	TestEqual(TEXT("no clips"), C::PickIndexExcept(0, 0.5f, 0), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("a roll of 1 stays in range"), C::PickIndexExcept(3, 1.f, 2), 1);
	return true;
}

// Skipping the goal moment has to land in the same kickoff as sitting through it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerGoalSkipTest, "SoccerGame.Goal.Skip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerGoalSkipTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("slow at the net"), ASoccerGameMode::ComputeSlowMotion(0.1f, 0.35f, 0.3f), 0.3f);
	TestEqual(TEXT("normal speed after it"), ASoccerGameMode::ComputeSlowMotion(1.f, 0.35f, 0.3f), 1.f);

	TArray<FString> Kickoffs[2];
	for (const bool bSkip : { false, true })
	{
		const FString Name = bSkip ? TEXT("skipped: ") : TEXT("watched: ");
		FTestWorldWrapper World;
		if (!TestTrue(*(Name + TEXT("world")), World.CreateTestWorld(EWorldType::Game)))
		{
			return false;
		}
		UWorld* W = World.GetTestWorld();
		ASoccerBall* Ball = W->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(SoccerPitch::CentreSpot));
		Ball->Mesh->SetEnableGravity(false); // no pitch in this world
		if (!TestTrue(*(Name + TEXT("begins play")), World.BeginPlayInTestWorld()))
		{
			World.ForwardErrorMessages(this);
			return false;
		}
		ASoccerGameMode* GM = W->GetAuthGameMode<ASoccerGameMode>();
		ASoccerGameState* GS = W->GetGameState<ASoccerGameState>();
		if (!TestNotNull(*(Name + TEXT("game mode")), GM) || !TestNotNull(*(Name + TEXT("game state")), GS))
		{
			return false;
		}
		for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { World.TickTestWorld(1.f / 30.f); }
		TestEqual(*(Name + TEXT("the match is on")), GS->MatchPhase, EMatchPhase::Playing);

		const ASoccerCharacter* Shooter = nullptr;
		for (TActorIterator<ASoccerCharacter> It(W); It && !Shooter; ++It)
		{
			if (It->Team == ETeam::Cat && It->FormationRole == EFormationRole::Forward) { Shooter = *It; Ball->LastToucher = *It; }
		}
		GM->OnGoalScored(ETeam::Cat, FVector(SoccerPitch::HalfLength + 30.f, 0.f, 50.f));
		TestTrue(*(Name + TEXT("the goal moment starts")), GM->IsCelebrating());
		TestTrue(*(Name + TEXT("the scorer is the one who shot")), GM->LastScorer.Get() == Shooter);
		TestFalse(*(Name + TEXT("too early to skip")), GM->SkipGoalMoment());
		World.TickTestWorld(1.f / 30.f);
		TestTrue(*(Name + TEXT("slow motion")), W->GetWorldSettings()->GetEffectiveTimeDilation() < 0.5f);
		int32 Frames = 1;
		for (; Frames < 900 && GM->IsCelebrating(); ++Frames)
		{
			World.TickTestWorld(1.f / 30.f);
			if (bSkip && Frames == 45) { TestTrue(*(Name + TEXT("a press after 1.5 s skips")), GM->SkipGoalMoment()); }
		}
		TestTrue(FString::Printf(TEXT("%sthe goal moment ends (%.1f s)"), *Name, Frames / 30.f), bSkip ? Frames < 50 : (Frames > 330 && Frames < 420));
		TestFalse(*(Name + TEXT("nothing left to skip")), GM->SkipGoalMoment());
		TestTrue(*(Name + TEXT("the countdown runs from the start")), FMath::IsNearlyEqual(GM->GetKickoffCountdown(), GM->KickoffDelaySeconds, 0.05f));

		TArray<FString>& State = Kickoffs[bSkip];
		State.Add(FString::Printf(TEXT("phase %d score %d-%d clock %.0f speed %.2f ball %s"), static_cast<int32>(GS->MatchPhase), GS->CatsScore, GS->DucksScore, GS->MatchTime,
			W->GetWorldSettings()->GetEffectiveTimeDilation(), *Ball->GetActorLocation().ToCompactString()));
		TArray<FString> Players;
		for (TActorIterator<ASoccerCharacter> It(W); It; ++It)
		{
			if (It->bIsReferee) { continue; }
			Players.Add(FString::Printf(TEXT("team %d role %d at %s yaw %.0f mode %d speed %.0f stamina %.0f ball %d brain %d turns %d"), static_cast<int32>(It->Team), static_cast<int32>(It->FormationRole),
				*It->GetActorLocation().ToCompactString(), FRotator::NormalizeAxis(It->GetActorRotation().Yaw), static_cast<int32>(It->GetCharacterMovement()->MovementMode), It->GetVelocity().Size(),
				It->Stamina, It->HasBall(), It->GetController() && It->GetController()->IsActorTickEnabled(), It->GetCharacterMovement()->bOrientRotationToMovement));
		}
		TestEqual(*(Name + TEXT("ten players")), Players.Num(), 10);
		Players.Sort();
		State.Append(Players);

		for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { World.TickTestWorld(1.f / 30.f); }
		TestEqual(*(Name + TEXT("and play goes on")), GS->MatchPhase, EMatchPhase::Playing);
	}
	for (int32 i = 0; i < FMath::Max(Kickoffs[0].Num(), Kickoffs[1].Num()); ++i)
	{
		TestEqual(TEXT("same kickoff"), Kickoffs[1].IsValidIndex(i) ? Kickoffs[1][i] : FString(), Kickoffs[0].IsValidIndex(i) ? Kickoffs[0][i] : FString());
	}
	return true;
}

#endif
