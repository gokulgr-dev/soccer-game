#include "AI/SoccerFormation.h"
#include "AIController.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/SoccerGoalShots.h"
#include "Combat/SoccerCombatComponent.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "Replay/SoccerReplay.h"
#include "Effects/SoccerTurf.h"
#include "SoccerAnimInstance.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerPlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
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
	bool bCounted = false; // did the last Shoot count as a goal on any frame?
	// Shoots a ball at the net under gravity and returns the deepest push of Panel. Position ends where the ball does.
	auto Shoot = [&bCounted](FVector& Position, FVector Velocity, int32 Panel, float Fps, float Seconds)
	{
		FSoccerNetContact Contacts[ASoccerGoal::NumPanels];
		float Deepest = 0.f;
		bCounted = false;
		for (int32 i = 0; i < FMath::RoundToInt(Seconds * Fps); ++i)
		{
			const FVector Last = Position;
			Velocity.Z -= 980.f / Fps;
			Position += Velocity / Fps;
			if (Position.Z < ASoccerGoal::BallRadius) { Position.Z = ASoccerGoal::BallRadius; Velocity.Z = FMath::Max(Velocity.Z, 0.f); }
			const bool bInGoal = ASoccerGoal::IsHeldInGoal(Contacts, Last);
			for (int32 P = 0; P < ASoccerGoal::NumPanels; ++P)
			{
				ASoccerGoal::StepNet(P, Contacts, bInGoal, Last, Position, Velocity, GetDefault<ASoccerGoal>()->NetStiffness, 1.f / Fps);
			}
			Deepest = FMath::Max(Deepest, Contacts[Panel].Depth);
			bCounted |= ASoccerGoal::CountsAsGoal(Contacts, Position);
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
		TestTrue(*(TEXT("and it counts") + At), bCounted);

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
					if (!bCounted || !ASoccerGoal::IsInGoal(Slant))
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
		TestTrue(*(FString::Printf(TEXT("and stays outside, beside the net or slid off behind it: no goal (%s)"), *Wide.ToCompactString()) + At), (Wide.Y > SoccerPitch::GoalHalfWidth || Wide.X < -ASoccerGoal::NetDepth) && !bCounted);
		int32 Wrong = 0;
		for (const float Side : { 1.f, -1.f })
		{
			for (float X = -40.f; X >= -180.f; X -= 20.f)
			{
				for (const float Across : { 900.f, 1500.f, 2200.f, 3000.f })
				{
					for (const float Along : { -300.f, -1200.f, -2200.f })
					{
						// From 0.12 s before it meets the side net, with 0 to 3 parts of a frame to spare.
						for (int32 Part = 0; Part < 4; ++Part)
						{
							const float Time = 0.12f + Part / (4.f * Fps);
							FVector Out(X - Along * Time, Side * (SoccerPitch::GoalHalfWidth + ASoccerGoal::BallRadius + Across * Time), 100.f);
							Shoot(Out, FVector(Along, -Side * Across, 100.f), 2, Fps, 1.f);
							if (bCounted && ++Wrong < 4) { AddInfo(FString::Printf(TEXT("counts%s: x %.0f, across %.0f, along %.0f, ends at %s"), *At, X, Side * Across, Along, *Out.ToCompactString())); }
						}
					}
				}
			}
		}
		TestEqual(*(TEXT("shots at the outside of the side net that count on some frame") + At), Wrong, 0);

		FVector Over(300.f, 0.f, 420.f);
		TestTrue(*(TEXT("a ball dropping over the bar lands on the roof") + At), Shoot(Over, FVector(-600.f, 0.f, 0.f), 1, Fps, 0.9f) > 5.f);
		TestTrue(*(TEXT("and does not fall through into the goal") + At), Over.Z > SoccerPitch::GoalHeight - 40.f && !ASoccerGoal::IsInGoal(Over) && !bCounted);
		FVector Back(-120.f, 0.f, 262.f), Aside(-100.f, 300.f, 262.f);
		Shoot(Back, FVector(-150.f, 0.f, 0.f), 1, Fps, 2.5f);
		TestTrue(*(FString::Printf(TEXT("a ball rolling off the back of the roof falls to the grass (%s)"), *Back.ToCompactString()) + At), Back.Z < 30.f && Back.X < -ASoccerGoal::NetDepth);
		Shoot(Aside, FVector(0.f, 150.f, 0.f), 1, Fps, 2.5f);
		TestTrue(*(FString::Printf(TEXT("and off the side of it (%s)"), *Aside.ToCompactString()) + At), Aside.Z < 30.f && Aside.Y > SoccerPitch::GoalHalfWidth);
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
	// The captured run covers 2.5 m a second up to 7 s: it starts as early as the room allows, and not at all if there is none.
	auto Travel = [](float Start) { return 250.f * (7.f - Start); };
	TestEqual(TEXT("room enough: the whole run"), C::PickRunClipStart(1300.f, Travel), C::RunClipFrom);
	const float Late = C::PickRunClipStart(1000.f, Travel);
	TestTrue(TEXT("less room: it starts later and fits"), Late > C::RunClipFrom && Travel(Late) <= 1000.f);
	TestTrue(TEXT("no room: no run"), C::PickRunClipStart(300.f, Travel) < 0.f);
	return true;
}

namespace
{
	/** A match world with a floor, a ball, both goals and nobody thinking. Null if it cannot be made. */
	ASoccerGameMode* MakeGoalWorld(FAutomationTestBase& Test, FTestWorldWrapper& Wrapper)
	{
		if (!Test.TestTrue(TEXT("world"), Wrapper.CreateTestWorld(EWorldType::Game)))
		{
			return nullptr;
		}
		UWorld* World = Wrapper.GetTestWorld();
		AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>();
		Floor->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->SetActorTransform(FTransform(FQuat::Identity, FVector(0.f, 0.f, -50.f), FVector(120.f, 100.f, 1.f)));
		World->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(SoccerPitch::CentreSpot));
		for (const float Side : { 1.f, -1.f })
		{
			World->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(Side * SoccerPitch::HalfLength, 0.f, 0.f)))->ScoringTeam = Side > 0.f ? ETeam::Cat : ETeam::Duck;
		}
		ASoccerGameMode* GM = Wrapper.BeginPlayInTestWorld() ? World->GetAuthGameMode<ASoccerGameMode>() : nullptr;
		if (!Test.TestNotNull(TEXT("game mode"), GM))
		{
			Wrapper.ForwardErrorMessages(&Test);
			return nullptr;
		}
		for (TActorIterator<AAIController> It(World); It; ++It) { It->SetActorTickEnabled(false); }
		GM->KickoffDelaySeconds = 0.01f;
		GM->GoalSkipAfterSeconds = 0.f;
		return GM;
	}
}

// The whole of it in a match world, at the frame rates the game really runs at: what is a goal, what is not, and that play always goes on.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerNetWorldTest, "SoccerGame.Goal.NetWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerNetWorldTest::RunTest(const FString& Parameters)
{
	for (const float Fps : { 20.f, 22.f, 30.f, 60.f, 144.f })
	{
		const FString At = FString::Printf(TEXT(" at %.0f fps"), Fps);
		FTestWorldWrapper Wrapper;
		ASoccerGameMode* GM = MakeGoalWorld(*this, Wrapper);
		if (!GM)
		{
			return false;
		}
		UWorld* World = Wrapper.GetTestWorld();
		ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
		ASoccerBall* Ball = *TActorIterator<ASoccerBall>(World);
		const ASoccerGoal* Goal = nullptr;
		for (TActorIterator<ASoccerGoal> It(World); It; ++It) { if (It->ScoringTeam == ETeam::Cat) { Goal = *It; } }
		// One player a side, far from the ball: somebody to score, to be scored against and to take the restart.
		bool bKept[2] = { false, false };
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			bool& bSide = bKept[It->Team == ETeam::Cat ? 0 : 1];
			if (It->bIsReferee || It->FormationRole == EFormationRole::Keeper || bSide) { It->Destroy(); }
			else { bSide = true; }
		}
		const FTransform Frame = Goal->GetGoalTransform();
		auto Tick = [&Wrapper, Fps]() { Wrapper.TickTestWorld(1.f / Fps); };
		auto Playing = [GS]() { return GS->MatchPhase == EMatchPhase::Playing; };
		// Puts the ball at goal-local From with Velocity, in play and with nothing left over from the shot before.
		auto Place = [&](const FVector& From, const FVector& Velocity)
		{
			GM->SkipGoalMoment();
			for (int32 i = 0; i < 400 && !Playing(); ++i) { Tick(); }
			for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { It->SetActorLocation(FVector(-1500.f, It->Team == ETeam::Cat ? 1500.f : -1500.f, 92.f)); }
			GS->SetMatchPhase(EMatchPhase::Kickoff);
			Ball->Release();
			Ball->SetActorLocation(SoccerPitch::CentreSpot, false, nullptr, ETeleportType::TeleportPhysics);
			Tick();
			GS->SetMatchTime(1000.f);
			GS->SetMatchPhase(EMatchPhase::Playing);
			Ball->SetActorLocation(Frame.TransformPosition(From), false, nullptr, ETeleportType::TeleportPhysics);
			Ball->Mesh->SetPhysicsLinearVelocity(Frame.TransformVectorNoScale(Velocity));
		};
		// Shoots From so that the ball passes through To; true if it counts as a goal within Seconds.
		auto Scores = [&](const FVector& From, const FVector& To, float Speed, float Seconds)
		{
			const float Time = FVector::Dist2D(From, To) / Speed;
			Place(From, (To - From) / Time + FVector(0.f, 0.f, 490.f * Time));
			const int32 Before = GS->CatsScore;
			for (float T = 0.f; T < Seconds && GS->CatsScore == Before; T += 1.f / Fps) { Tick(); }
			return GS->CatsScore > Before;
		};

		int32 Wrong = 0, Lost = 0, Wide = 0, Good = 0;
		for (const float Side : { 1.f, -1.f })
		{
			for (const FVector2D& Start : { FVector2D(500.f, 750.f), FVector2D(500.f, 1000.f), FVector2D(200.f, 1000.f), FVector2D(200.f, 1300.f) })
			{
				for (const float X : { -28.f, -40.f, -80.f, -165.f })
				{
					for (const float Z : { 60.f, 160.f })
					{
						for (const float Speed : { 1500.f, 2700.f, 3400.f })
						{
							// Onto the outside of the side net, clear of the post. Steep and fast ones are over the line and at the net within one frame.
							const FVector From(Start.X, Side * Start.Y, 60.f), To(X, Side * (SoccerPitch::GoalHalfWidth + ASoccerGoal::BallRadius), Z);
							++Wide;
							if (Scores(From, To, Speed, 0.75f))
							{
								++Wrong;
								AddInfo(FString::Printf(TEXT("goal from outside%s: from y %.0f to (%.0f, %.0f) at %.0f cm/s"), *At, From.Y, X, Z, Speed));
							}
						}
					}
				}
			}
			for (const float Y : { 0.f, 170.f, 325.f })
			{
				for (const float Z : { 30.f, 120.f, 212.f })
				{
					for (const float StartY : { 0.f, 800.f })
					{
						for (const float Speed : { 900.f, 1500.f, 3000.f })
						{
							++Good;
							if (!Scores(FVector(700.f, Side * StartY, 40.f), FVector(-5.f, Side * Y, Z), Speed, 2.5f * FMath::Max(1.f, 30.f / Fps))) // under 30 fps the ball is slower than the clock (physics steps are at most 1/30 s)
							{
								++Lost;
								AddInfo(FString::Printf(TEXT("lost goal%s: from y %.0f to (%.0f, %.0f) at %.0f cm/s"), *At, Side * StartY, Side * Y, Z, Speed));
							}
						}
					}
				}
			}
			// Rolling over the line, down to a crawl, in the middle and just inside the post.
			for (const float Y : { 0.f, 335.f })
			{
				for (const float Speed : { 60.f, 150.f, 400.f, 900.f })
				{
					++Good;
					Place(FVector(10.f, Side * Y, ASoccerGoal::BallRadius), FVector(-Speed, 0.f, 0.f));
					const int32 Before = GS->CatsScore;
					for (float T = 0.f; T < 2.f && GS->CatsScore == Before; T += 1.f / Fps) { Tick(); }
					if (GS->CatsScore == Before) { ++Lost; AddInfo(FString::Printf(TEXT("lost goal%s: rolling at %.0f cm/s, y %.0f, ball at %s"), *At, Speed, Side * Y, *Frame.InverseTransformPosition(Ball->GetActorLocation()).ToCompactString())); }
				}
			}
			// Steep, just under the bar: it lifts the roof as it crosses the line.
			for (const float Up : { 500.f, 800.f, 1100.f })
			{
				++Good;
				Place(FVector(100.f, Side * 150.f, 215.f - 100.f * Up / 900.f), FVector(-900.f, 0.f, Up));
				const int32 Before = GS->CatsScore;
				for (float T = 0.f; T < 1.5f && GS->CatsScore == Before; T += 1.f / Fps) { Tick(); }
				if (GS->CatsScore == Before) { ++Lost; AddInfo(FString::Printf(TEXT("lost goal%s: steep, %.0f cm/s up"), *At, Up)); }
			}
		}
		TestEqual(*(FString::Printf(TEXT("goals off the outside of the side net, of %d shots"), Wide) + At), Wrong, 0);
		TestEqual(*(FString::Printf(TEXT("real goals lost, of %d"), Good) + At), Lost, 0);

		// Slow over the bar onto the roof: a restart, and the ball stays where the restart put it.
		for (const float Speed : { 50.f, 90.f, 140.f })
		{
			Place(FVector(-2.f, 100.f, 285.f), FVector(-Speed, 0.f, 0.f));
			const int32 Before = GS->CatsScore;
			auto Restarted = [&]() { return FMath::Abs(Ball->GetActorLocation().X) < SoccerPitch::HalfLength - 60.f && Ball->GetActorLocation().Z < 60.f; };
			float T = 0.f;
			for (; T < 4.f && !Restarted(); T += 1.f / Fps) { Tick(); }
			TestTrue(*(FString::Printf(TEXT("%.0f cm/s over the bar: a restart (%.1f s, ball at %s)"), Speed, T, *Ball->GetActorLocation().ToCompactString()) + At), Restarted());
			bool bStays = true;
			for (float More = 0.f; More < 0.7f; More += 1.f / Fps) { Tick(); bStays &= Restarted(); }
			TestTrue(*(FString::Printf(TEXT("%.0f cm/s over the bar: the ball stays there (%s)"), Speed, *Ball->GetActorLocation().ToCompactString()) + At), bStays);
			TestEqual(*(TEXT("and it is no goal") + At), GS->CatsScore, Before);
		}

		// Carried out beside the goal: the restart comes at once. Loose there: nobody takes it while it waits.
		ASoccerCharacter* Cat = nullptr;
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (It->Team == ETeam::Cat) { Cat = *It; } }
		Place(FVector(-40.f, 450.f, 25.f), FVector::ZeroVector);
		Cat->SetActorLocation(Frame.TransformPosition(FVector(-20.f, 480.f, 92.f)));
		Ball->AttachToDribbler(Cat);
		Tick(); Tick();
		TestTrue(*(TEXT("carried out beside the goal: the other side has it at once") + At), Ball->Dribbler && Ball->Dribbler->Team == ETeam::Duck);
		Place(FVector(-40.f, 450.f, 25.f), FVector::ZeroVector);
		Cat->SetActorLocation(Frame.TransformPosition(FVector(-20.f, 480.f, 92.f)));
		bool bTaken = false;
		for (float T = 0.f; T < 0.6f; T += 1.f / Fps) { Tick(); bTaken |= Ball->Dribbler != nullptr; }
		TestFalse(*(TEXT("out beside the goal: nobody picks it up before the restart") + At), bTaken);
	}
	return true;
}

// The art map puts its row of advertising boards through the goal, 70 cm behind the line. With the moving net they stand behind it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerNetBoardsTest, "SoccerGame.Goal.Boards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerNetBoardsTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!MakeGoalWorld(*this, Wrapper)) { return false; }
	UWorld* World = Wrapper.GetTestWorld();
	auto Put = [World](const TCHAR* Path, const FVector& At)
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator);
		Actor->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Path));
		Actor->SetActorLocation(At);
		Actor->SetMobility(EComponentMobility::Static); // as in the map
		return Actor;
	};
	const TCHAR* Board = TEXT("/Game/Environments/Stadium/SM_LedBoard.SM_LedBoard");
	for (const float End : { 1.f, -1.f })
	{
		Put(TEXT("/Game/Environments/Stadium/SM_GoalNet.SM_GoalNet"), FVector(End * SoccerPitch::HalfLength, 0.f, 0.f));
		const AStaticMeshActor* InGoal = Put(Board, FVector(End * (SoccerPitch::HalfLength + 70.f), 200.f, 0.f));
		const AStaticMeshActor* Touchline = Put(Board, FVector(End * 3000.f, 2020.f, 0.f));
		for (int32 i = 0; i < 40; ++i) { Wrapper.TickTestWorld(1.f / 30.f); } // the goal looks for its net twice a second
		const float Behind = End * InGoal->GetActorLocation().X - SoccerPitch::HalfLength;
		TestTrue(FString::Printf(TEXT("end %.0f: the board stands behind the net and the room it needs (%.0f cm)"), End, Behind), Behind > ASoccerGoal::NetDepth + 100.f && Behind < 450.f);
		TestEqual(TEXT("it stays where it was across the goal"), InGoal->GetActorLocation().Y, 200.0);
		TestEqual(TEXT("a board along the touchline stays"), Touchline->GetActorLocation(), FVector(End * 3000.f, 2020.f, 0.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerReplayRulesTest, "SoccerGame.Replay.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerReplayRulesTest::RunTest(const FString& Parameters)
{
	const float Times[] = { 1.f, 2.f, 3.f, 4.f, 5.f };
	const bool Carried[] = { true, true, false, false, true };
	TestEqual(TEXT("the shot is when the ball last left a foot"), SoccerReplay::FindShot(Times, Carried, 3.5f), 2.f);
	TestEqual(TEXT("a ball that rolled for ever"), SoccerReplay::FindShot(Times, Carried, 4.5f), 2.5f);
	TestEqual(TEXT("a ball nobody had"), SoccerReplay::FindShot(Times, MakeArrayView(Carried).Slice(2, 2), 4.f), 2.8f);
	float Blend = 0.f;
	TestEqual(TEXT("before the first picture"), SoccerReplay::FindFrame(Times, 0.f, Blend), 0);
	TestEqual(TEXT("nothing to blend"), Blend, 0.f);
	TestEqual(TEXT("between two"), SoccerReplay::FindFrame(Times, 2.25f, Blend), 1);
	TestEqual(TEXT("a quarter on"), Blend, 0.25f);
	TestEqual(TEXT("after the last"), SoccerReplay::FindFrame(Times, 9.f, Blend), 4);
	for (const float Flight : { 0.1f, 0.5f, 1.2f, 2.f })
	{
		const SoccerReplay::FPass Side = SoccerReplay::GetPass(0, 10.f - Flight, 10.f, 6.f, 10.65f), Net = SoccerReplay::GetPass(1, 10.f - Flight, 10.f, 6.f, 10.65f);
		const FString At = FString::Printf(TEXT(" (%.1f s in the air)"), Flight);
		TestTrue(TEXT("both show the shot and the goal") + At, Side.From < 10.f - Flight && Net.From < 10.f - Flight && Side.To > 10.f && Net.To > Side.To);
		TestTrue(TEXT("the second is slower") + At, Net.Rate < Side.Rate);
		TestTrue(TEXT("neither outstays its welcome") + At, Side.Length() <= 3.01f && Net.Length() <= 2.81f);
	}
	for (const float End : { 1.f, -1.f })
	{
		for (const float Y : { -1500.f, 0.f, 1500.f })
		{
			for (const float Touchline : { 1.f, -1.f })
			{
				const FVector Shot(End * 1900.f, Y, 25.f), Net(End * 3120.f, 200.f, 80.f);
				const FVector Lens = SoccerReplay::PlaceCamera(0, Shot, Net, Touchline);
				TestTrue(TEXT("the first camera is inside the ground"), SoccerGoalShots::IsInsideGround(Lens));
				TestFalse(TEXT("and sees the man past the goal"), SoccerGoalShots::CrossesGoal(Lens, Shot));
				TestTrue(TEXT("the second one too"), SoccerGoalShots::IsInsideGround(SoccerReplay::PlaceCamera(1, Shot, Net, Touchline)));
			}
		}
	}
	return true;
}

// A goal in a match world, watched and skipped: the replay puts people where they were, then hands over a clean kickoff.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerReplayWorldTest, "SoccerGame.Replay.World",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerReplayWorldTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	ASoccerGameMode* GM = MakeGoalWorld(*this, Wrapper);
	if (!GM)
	{
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
	ASoccerCharacter* Scorer = nullptr;
	for (TActorIterator<ASoccerCharacter> It(World); It && !Scorer; ++It) { if (It->Team == ETeam::Cat && It->FormationRole == EFormationRole::Forward) { Scorer = *It; } }
	ASoccerPlayerController* PC = World->SpawnActor<ASoccerPlayerController>();
	PC->SetAsLocalPlayerController();
	PC->PlayerCameraManager->bUseClientSideCameraUpdates = false;
	PC->Possess(Scorer);
	const TActorIterator<ASoccerBall> Ball(World);
	// The world parks every brain; the far keeper's is on here, to see that he gets it back.
	const ASoccerCharacter* Thinker = nullptr;
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (It->Team == ETeam::Cat && It->FormationRole == EFormationRole::Keeper) { Thinker = *It; } }
	if (!TestTrue(TEXT("the far keeper has a brain"), Thinker && Thinker->GetController())) { return false; }
	Thinker->GetController()->SetActorTickEnabled(true);
	auto Tick = [&Wrapper]() { Wrapper.TickTestWorld(1.f / 30.f); };
	for (const bool bSkip : { false, true })
	{
		const FString Name = bSkip ? TEXT("skipped: ") : TEXT("watched: ");
		for (int32 i = 0; i < 300 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Tick(); }
		const AActor* Play = PC->GetViewTarget();
		for (int32 i = 0; i < 90; ++i) { Tick(); }
		const FVector Shot(1500.f, 300.f, Scorer->GetActorLocation().Z);
		Scorer->SetActorLocation(Shot, false, nullptr, ETeleportType::TeleportPhysics);
		Ball->AttachToDribbler(Scorer);
		Tick(); Tick();
		Ball->Release();
		Ball->LastToucher = Scorer;
		Ball->SetActorLocation(FVector(SoccerPitch::HalfLength + 30.f, 0.f, 50.f), false, nullptr, ETeleportType::TeleportPhysics);
		GM->OnGoalScored(ETeam::Cat, FVector(SoccerPitch::HalfLength + 30.f, 0.f, 50.f));
		for (int32 i = 0; i < 450 && !GM->Replay->IsShowing() && GM->IsCelebrating(); ++i) { Tick(); }
		if (!TestTrue(Name + TEXT("there is a replay"), GM->Replay->IsShowing())) { return false; }
		float Nearest = TNumericLimits<float>::Max();
		bool bPosed = false;
		int32 Frames = 0;
		for (; Frames < 400 && GM->IsCelebrating(); ++Frames)
		{
			Tick();
			Nearest = FMath::Min(Nearest, float(FVector::Dist2D(Scorer->GetActorLocation(), Shot)));
			const USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(Scorer->GetBodyMesh()->GetAnimInstance());
			bPosed |= Anim && Anim->ReplayPose.Num() > 0;
			if (bSkip && Frames == 20) { TestTrue(Name + TEXT("a press ends it"), GM->SkipGoalMoment()); }
		}
		TestTrue(FString::Printf(TEXT("%sthe scorer is back where he shot (%.0f cm off)"), *Name, Nearest), bSkip || Nearest < 60.f);
		TestTrue(Name + TEXT("in the pose he had"), bPosed);
		TestTrue(FString::Printf(TEXT("%sit is over after %.1f s"), *Name, Frames / 30.f), bSkip ? Frames < 40 : Frames > 60 && Frames < 200);
		TestTrue(Name + TEXT("the match has its ball and its view back"), Ball->Mesh->IsSimulatingPhysics() && Ball->IsActorTickEnabled() && PC->GetViewTarget() == Play);
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			const USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(It->GetBodyMesh()->GetAnimInstance());
			TestTrue(Name + It->GetName() + TEXT(" moves by himself again"), It->IsActorTickEnabled() && (!Anim || Anim->ReplayPose.IsEmpty()));
			if (!It->bIsReferee)
			{
				const float Off = FVector::Dist2D(It->GetActorLocation(), It->HomeLocation), Centre = It->GetActorLocation().Size2D();
				TestTrue(FString::Printf(TEXT("%s%s is on his spot (%.0f cm off) or at the ball"), *Name, *It->GetName(), Off), Off < 5.f || Centre < 600.f); // the taker's partner stands 544 out
			}
		}
		TestTrue(Name + TEXT("the countdown runs"), GM->GetKickoffCountdown() > GM->KickoffDelaySeconds - 0.2f);
		for (int32 i = 0; i < 300 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Tick(); }
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			TestTrue(Name + It->GetName() + TEXT(" can walk"), It->GetCharacterMovement()->MovementMode != MOVE_None);
		}
		TestTrue(Name + TEXT("the far keeper thinks again"), Thinker->GetController()->IsActorTickEnabled());
	}

	// A new match in the middle of a replay.
	for (int32 i = 0; i < 90; ++i) { Tick(); }
	Ball->LastToucher = Scorer;
	GM->OnGoalScored(ETeam::Cat, FVector(SoccerPitch::HalfLength + 30.f, 0.f, 50.f));
	for (int32 i = 0; i < 450 && !GM->Replay->IsShowing() && GM->IsCelebrating(); ++i) { Tick(); }
	TestTrue(TEXT("restarted: the replay is on"), GM->Replay->IsShowing());
	GM->SoccerDebugMatch(TEXT("180"));
	for (int32 i = 0; i < 30; ++i) { Tick(); }
	TestFalse(TEXT("restarted: the replay is over"), GM->Replay->IsPlaying());
	TestTrue(TEXT("restarted: the ball is back"), Ball->Mesh->IsSimulatingPhysics());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerMomentRulesTest, "SoccerGame.Replay.MomentRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerMomentRulesTest::RunTest(const FString& Parameters)
{
	const SoccerReplay::FPass Action = SoccerReplay::GetMomentPass(EReplayMoment::Block, 0, 10.f, 6.f, 10.8f), Face = SoccerReplay::GetMomentPass(EReplayMoment::Block, 1, 10.f, 6.f, 10.8f);
	TestTrue(TEXT("the action shows what led to it and what came of it"), Action.From < 9.5f && Action.To > 10.3f);
	TestTrue(TEXT("the close-up is slower and has the moment in it"), Face.Rate < Action.Rate && Face.From < 10.f && Face.To > 10.4f);
	TestTrue(FString::Printf(TEXT("%.1f s in all"), Action.Length() + Face.Length()), Action.Length() + Face.Length() < 5.5f);
	for (const EReplayMoment Kind : { EReplayMoment::Dribble, EReplayMoment::Tackle, EReplayMoment::Block, EReplayMoment::Save })
	{
		const SoccerReplay::FPass Close = SoccerReplay::GetMomentPass(Kind, 1, 10.f, 6.f, 10.8f);
		TestTrue(TEXT("every close-up has the moment in it and lasts one and a half to two and a half seconds"), Close.From < 10.f && Close.To > 10.f && Close.Length() > 1.5f && Close.Length() < 2.5f);
	}
	const SoccerReplay::FPass Short = SoccerReplay::GetMomentPass(EReplayMoment::Block, 0, 10.f, 9.8f, 10.1f);
	TestTrue(TEXT("never outside what was recorded"), Short.From >= 9.8f && Short.To <= 10.1f && Short.Length() > 0.f);

	TestTrue(TEXT("past him"), SoccerReplay::IsBeaten(15.f, -5.f, 90.f));
	TestFalse(TEXT("still in front"), SoccerReplay::IsBeaten(60.f, 30.f, 90.f));
	TestFalse(TEXT("was behind already"), SoccerReplay::IsBeaten(-5.f, -40.f, 90.f));
	TestFalse(TEXT("too far aside to be a duel"), SoccerReplay::IsBeaten(15.f, -5.f, -260.f));
	TestFalse(TEXT("the runner turned round, he did not pass him"), SoccerReplay::IsBeaten(300.f, -300.f, 20.f));
	TestTrue(TEXT("the same again has to wait longer"), SoccerReplay::GetCooldown(EReplayMoment::Tackle, EReplayMoment::Tackle, 30.f) > SoccerReplay::GetCooldown(EReplayMoment::Save, EReplayMoment::Tackle, 30.f));

	// He faces +X and a man stands right in front of him: the close-up looks past that man, still at his face, and never at his back.
	SoccerReplay::FLook Look { FVector(0.f, 0.f, 92.f), FVector::ForwardVector, {} };
	auto Angle = [&Look]() { return FMath::Abs(SoccerReplay::PickCloseUp(MakeArrayView(&Look, 1), FVector(0.f, 1.f, 0.f)).Rotation().Yaw); };
	TestTrue(TEXT("alone: his face"), Angle() <= 45.f);
	Look.Others = { FVector(110.f, 0.f, 92.f) };
	TestTrue(FString::Printf(TEXT("past the man in front (%.0f degrees)"), Angle()), Angle() >= 45.f && Angle() <= 90.f);
	Look.Others = { FVector(480.f, 0.f, 92.f) }; // the man whose shot he blocked
	TestTrue(TEXT("not inside the man further off"), FVector::Dist2D(SoccerReplay::PickCloseUp(MakeArrayView(&Look, 1), FVector::ForwardVector) * 430.f, Look.Others[0]) >= 140.f);
	Look.At = FVector(SoccerPitch::HalfLength - 50.f, SoccerPitch::HalfWidth - 50.f, 92.f);
	Look.Others.Reset();
	TestTrue(TEXT("never in the seats"), SoccerGoalShots::IsInsideGround(Look.At + SoccerReplay::PickCloseUp(MakeArrayView(&Look, 1), FVector::RightVector) * 430.f));

	const FVector Hero(500.f, 200.f, 92.f), Way = FVector::ForwardVector, Other(620.f, 220.f, 92.f), Ball(580.f, 210.f, 25.f);
	for (const EReplayMoment Kind : { EReplayMoment::Dribble, EReplayMoment::Tackle, EReplayMoment::Block, EReplayMoment::Save })
	{
		for (const float Side : { 1.f, -1.f })
		{
			const SoccerReplay::FShot Shot = SoccerReplay::FrameAction(Kind, Hero, Way, Other, Ball, Side);
			const FVector View = (Shot.Aim - Shot.Lens).GetSafeNormal();
			auto Off = [&](const FVector& At) { return FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(View, (At - Shot.Lens).GetSafeNormal()))); };
			const FString Name = FString::Printf(TEXT("kind %d side %.0f: "), int32(Kind), Side);
			TestTrue(Name + TEXT("from the grass"), Shot.Lens.Z > 20.f && Shot.Lens.Z < 60.f);
			TestTrue(Name + TEXT("the man and the ball are in the picture"), Off(Hero) < 0.5f * Shot.Fov && Off(Ball) < 0.5f * Shot.Fov);
			TestTrue(Name + TEXT("not in anybody's legs"), FVector::Dist2D(Shot.Lens, Hero) > 130.f && FVector::Dist2D(Shot.Lens, Other) > 130.f);
		}
	}
	return true;
}

// A tackle in a match world, watched and skipped: shown at once, and then the match goes on from the very frame it stopped in.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerMomentWorldTest, "SoccerGame.Replay.MomentWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerMomentWorldTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	ASoccerGameMode* GM = MakeGoalWorld(*this, Wrapper);
	if (!GM) { return false; }
	UWorld* World = Wrapper.GetTestWorld();
	const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
	ASoccerCharacter *Hero = nullptr, *Foe = nullptr;
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (!It->bIsReferee && It->FormationRole == EFormationRole::Forward) { (It->Team == ETeam::Cat ? Hero : Foe) = *It; } }
	// The world parks every brain; the Cats' keeper's is on, to see that he gets it back.
	ASoccerCharacter* Keeper = nullptr;
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (!It->bIsReferee && It->Team == ETeam::Cat && It->FormationRole == EFormationRole::Keeper) { Keeper = *It; } }
	if (!TestTrue(TEXT("the keeper has a brain"), Keeper && Keeper->GetController())) { return false; }
	Keeper->GetController()->SetActorTickEnabled(true);
	ASoccerPlayerController* PC = World->SpawnActor<ASoccerPlayerController>();
	PC->SetAsLocalPlayerController();
	PC->PlayerCameraManager->bUseClientSideCameraUpdates = false;
	PC->Possess(Hero);
	const TActorIterator<ASoccerBall> Ball(World);
	auto Tick = [&Wrapper]() { Wrapper.TickTestWorld(1.f / 30.f); };
	for (int32 i = 0; i < 300 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Tick(); }
	Ball->Release();
	for (int32 i = 0; i < 60; ++i) { Tick(); }
	auto State = [&]()
	{
		float Near = TNumericLimits<float>::Max();
		const ASoccerCharacter* Who = nullptr;
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (*It != Hero && It->GetDistanceTo(Hero) < Near) { Near = It->GetDistanceTo(Hero); Who = *It; } }
		return FString::Printf(TEXT(" [at %.0f %.0f, %.0f cm/s, mode %d, downed %d, clip %s, %s at %.0f cm]"), Hero->GetActorLocation().X, Hero->GetActorLocation().Y, Hero->GetVelocity().Size2D(),
			int32(Hero->GetCharacterMovement()->MovementMode), Hero->IsDowned(), *GetNameSafe(Hero->GetCurrentMontage()), *GetNameSafe(Who), Near);
	};
	for (const bool bSkip : { false, true })
	{
		const FString Name = bSkip ? TEXT("skipped: ") : TEXT("watched: ");
		GM->Replay->MomentCooldown = 0.f;
		// The ball rolls and the hero runs while it happens, so there is something to get wrong. On the empty wing: a team-mate in his way would stop him too.
		Ball->SetActorLocation(FVector(-800.f, 1200.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		Hero->SetActorLocation(FVector(-600.f, -1600.f, Hero->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		Foe->SetActorLocation(FVector(-300.f, -1300.f, Foe->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		for (int32 i = 0; i < 20; ++i) { Hero->AddMovementInput(FVector::ForwardVector); Tick(); }
		Ball->Mesh->SetPhysicsLinearVelocity(FVector(500.f, 0.f, 0.f));
		const FVector Then = Hero->GetActorLocation();
		GM->Replay->MarkMoment(EReplayMoment::Tackle, Hero, Foe);
		int32 Wait = 0;
		for (; Wait < 60 && !GM->Replay->IsPlaying(); ++Wait) { Hero->AddMovementInput(FVector::ForwardVector); Tick(); }
		if (!TestTrue(Name + TEXT("it is shown"), GM->Replay->IsFrozen())) { return false; }
		TestTrue(Name + FString::Printf(TEXT("at once (%.1f s later)"), Wait / 30.f), Wait <= 26);
		// The match as it stopped.
		struct FWas { ASoccerCharacter* Who; FTransform At; FVector Speed; };
		TArray<FWas> Was;
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { Was.Add({ *It, It->GetActorTransform(), It->GetVelocity() }); }
		const FVector BallAt = Ball->GetActorLocation();
		const float Clock = GS->MatchTime, Now = World->GetTimeSeconds();
		const AActor* Play = PC->GetViewTarget();
		TestTrue(Name + TEXT("he runs as it stops") + State(), Hero->GetVelocity().Size2D() > 200.f);
		TestTrue(Name + TEXT("the match waits, and nobody thinks"), !GM->SkipGoalMoment() && GM->IsCelebrating() && !Keeper->GetController()->IsActorTickEnabled());
		float Nearest = TNumericLimits<float>::Max();
		bool bOther = false, bPosed = false;
		int32 Frames = 0;
		for (; Frames < 400 && GM->Replay->IsFrozen(); ++Frames)
		{
			Tick();
			if (GM->Replay->IsShowing())
			{
				Nearest = FMath::Min(Nearest, float(FVector::Dist2D(Hero->GetActorLocation(), Then)));
				bOther |= PC->GetViewTarget() != Play;
				const USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(Hero->GetBodyMesh()->GetAnimInstance());
				bPosed |= Anim && Anim->ReplayPose.Num() > 0;
			}
			if (bSkip && Frames == 20) { TestTrue(Name + TEXT("a press ends it"), GM->SkipGoalMoment()); }
			if (!GM->Replay->IsFrozen()) { break; }
		}
		TestTrue(Name + FString::Printf(TEXT("over after %.1f s"), Frames / 30.f), bSkip ? Frames < 50 : Frames > 100 && Frames < 200);
		TestTrue(Name + TEXT("another camera, and he was where it happened, in his pose"), bOther && bPosed && (bSkip || Nearest < 15.f));
		// One frame of play may have passed by now.
		TestTrue(Name + TEXT("no time has passed"), World->GetTimeSeconds() - Now < 0.08f && FMath::Abs(GS->MatchTime - Clock) <= 1.f);
		TestEqual(Name + TEXT("the clock runs at its own speed"), World->GetWorldSettings()->TimeDilation, 1.f);
		TestTrue(Name + TEXT("the view is back"), PC->GetViewTarget() == Play);
		for (const FWas& One : Was)
		{
			const float Off = FVector::Dist(One.Who->GetActorLocation(), One.At.GetLocation());
			const USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(One.Who->GetBodyMesh()->GetAnimInstance());
			TestTrue(Name + One.Who->GetName() + FString::Printf(TEXT(" stands where he was (%.0f cm off)"), Off), Off < 30.f);
			TestTrue(Name + One.Who->GetName() + TEXT(" is himself again"), One.Who->IsActorTickEnabled() && One.Who->GetCharacterMovement()->IsComponentTickEnabled() && (!Anim || Anim->ReplayPose.IsEmpty()));
		}
		TestTrue(Name + TEXT("the keeper thinks again"), Keeper->GetController()->IsActorTickEnabled());
		TestTrue(Name + TEXT("he runs on") + State(), Hero->GetVelocity().Size2D() > 200.f);
		TestTrue(Name + FString::Printf(TEXT("so does the ball (%.0f cm off, %.0f cm/s)"), FVector::Dist(Ball->GetActorLocation(), BallAt), Ball->Mesh->GetPhysicsLinearVelocity().Size2D()),
			Ball->Mesh->IsSimulatingPhysics() && Ball->IsActorTickEnabled() && FVector::Dist(Ball->GetActorLocation(), BallAt) < 40.f && Ball->Mesh->GetPhysicsLinearVelocity().Size2D() > 200.f);
		const FVector Before = Hero->GetActorLocation();
		for (int32 i = 0; i < 15; ++i) { Hero->AddMovementInput(FVector::ForwardVector); Tick(); }
		TestTrue(Name + TEXT("and he can be steered") + State(), Hero->GetActorLocation().X - Before.X > 80.f);
	}

	// The game itself sees the moments. Each is staged on the empty wing, with nothing but the two men and the ball.
	const float Floor = Hero->GetActorLocation().Z;
	auto Stage = [&](ASoccerCharacter* Man, const FVector2D& At, float Yaw)
	{
		Man->CancelKick();
		Man->SetActorLocationAndRotation(FVector(At, Floor), FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		Man->GetCharacterMovement()->StopMovementImmediately();
	};
	auto Give = [&](ASoccerCharacter* Man)
	{
		Ball->Release();
		Ball->SetActorLocation(FVector(FVector2D(Man->GetActorLocation() + Man->GetActorForwardVector() * 60.f), 27.f), false, nullptr, ETeleportType::TeleportPhysics);
		Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Ball->AttachToDribbler(Man);
	};
	auto Expect = [&](const TCHAR* Title, TFunctionRef<void(int32)> Act)
	{
		for (int32 i = 0; i < 90 && !GM->Replay->IsPlaying(); ++i) { Act(i); Tick(); }
		TestTrue(FString::Printf(TEXT("the game sees a %s (%s)"), Title, GM->Replay->IsPlaying() ? *GM->Replay->GetTitle() : TEXT("nothing")), GM->Replay->IsFrozen() && GM->Replay->GetTitle() == Title);
		for (int32 i = 0; i < 400 && GM->Replay->IsPlaying(); ++i) { Tick(); GM->SkipGoalMoment(); }
		TestFalse(TEXT("and it ends"), GM->Replay->IsPlaying());
		for (int32 i = 0; i < 30; ++i) { Tick(); }
	};
	Stage(Hero, FVector2D(-900.f, -1500.f), 0.f);
	Stage(Foe, FVector2D(-300.f, -1420.f), 180.f);
	Give(Hero);
	Expect(TEXT("SKILL"), [&](int32) { Hero->AddMovementInput(FVector::ForwardVector); });
	Stage(Foe, FVector2D(-600.f, -1500.f), 0.f);
	Stage(Hero, FVector2D(-380.f, -1500.f), 180.f);
	Give(Foe);
	Expect(TEXT("TACKLE"), [&](int32 i) { if (i == 15) { Hero->Tackle(false); } });
	// The Duck shoots at the Cats' goal: first a man in the way, then nobody but the keeper.
	for (const bool bInTheWay : { true, false })
	{
		const FVector2D Spot = bInTheWay ? FVector2D(-900.f, -1500.f) : FVector2D(-1700.f, -700.f); // near: a ball that only rolls to him is no save
		const FVector2D ToGoal = (FVector2D(-SoccerPitch::HalfLength, 0.f) - Spot).GetSafeNormal();
		const float Aim = FMath::RadiansToDegrees(FMath::Atan2(ToGoal.Y, ToGoal.X));
		// The others wait on the far wing: one of them could be in the way too.
		float Along = -1400.f;
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (*It != Keeper) { Stage(*It, FVector2D(Along += 250.f, 1600.f), 0.f); } }
		Stage(Foe, Spot, Aim);
		Stage(Hero, bInTheWay ? Spot + ToGoal * 350.f : FVector2D(600.f, -1500.f), Aim + 180.f);
		Give(Foe);
		// Straight from the ball: a player's own shot goes a little astray, and not always into the man.
		Expect(bInTheWay ? TEXT("BLOCK") : TEXT("SAVE"), [&](int32 i) { if (i == 15) { Ball->Kick(FVector(ToGoal * 2600.f, 250.f), Foe); } });
	}

	// The keeper has it in his hands: he still has it afterwards, and it does not drop.
	Keeper->GetController()->SetActorTickEnabled(false); // else he throws it, and no replay starts during a throw
	Ball->Release();
	Ball->HoldBy(Keeper);
	for (int32 i = 0; i < 25; ++i) { Tick(); }
	GM->Replay->MarkMoment(EReplayMoment::Save, Keeper, Foe);
	for (int32 i = 0; i < 40 && !GM->Replay->IsPlaying(); ++i) { Tick(); }
	const bool bShown = GM->Replay->IsFrozen();
	for (int32 i = 0; i < 400 && GM->Replay->IsPlaying(); ++i) { Tick(); GM->SkipGoalMoment(); }
	TestTrue(TEXT("a held ball is still held"), bShown && Ball->IsHeld() && Ball->Dribbler == Keeper && !Ball->Mesh->IsSimulatingPhysics());
	Ball->Release();
	for (int32 i = 0; i < 30; ++i) { Tick(); }

	// Grass thrown up in play flies in the replay too, and lies still by the end of it.
	SoccerTurf::FBit Bit;
	Bit.Born = 5.f; Bit.Life = 1.f; Bit.From = FVector(0.f, 0.f, 2.f); Bit.Speed = FVector(200.f, 0.f, 200.f);
	TestTrue(TEXT("a blade: not before, up, down on the grass, gone"), SoccerTurf::GetBit(Bit, 4.9f).GetScale3D().IsZero() && SoccerTurf::GetBit(Bit, 5.3f).GetLocation().Z > 20.f
		&& FMath::IsNearlyEqual(SoccerTurf::GetBit(Bit, 5.9f).GetLocation().Z, 1.f, 0.1f) && SoccerTurf::GetBit(Bit, 6.f).GetScale3D().IsZero());

	// Too soon after the last one, and a match started again in the middle of one.
	GM->Replay->MomentCooldown = 30.f;
	GM->Replay->MarkMoment(EReplayMoment::Save, Foe, Hero);
	for (int32 i = 0; i < 40; ++i) { Tick(); }
	TestFalse(TEXT("not one after the other"), GM->Replay->IsPlaying());
	GM->Replay->MomentCooldown = 0.f;
	GM->Replay->MarkMoment(EReplayMoment::Save, Foe, Hero);
	for (int32 i = 0; i < 60 && !GM->Replay->IsShowing(); ++i) { Tick(); }
	TestTrue(TEXT("restarted: it is on"), GM->Replay->IsShowing());
	GM->SoccerDebugMatch(TEXT("180"));
	Tick();
	TestTrue(TEXT("restarted: the clock runs, the ball is back"), !GM->Replay->IsPlaying() && World->GetWorldSettings()->TimeDilation == 1.f && Ball->Mesh->IsSimulatingPhysics());
	return true;
}

// The captured run-off: it plays, carries him without leaving the pitch, and hands over to the hug, also when something stops him on the way.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCelebrationRunTest, "SoccerGame.Goal.CelebrationRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCelebrationRunTest::RunTest(const FString& Parameters)
{
	using C = USoccerConfrontationComponent;
	for (const ETeam Team : { ETeam::Cat, ETeam::Duck })
	{
		for (const bool bBlocked : { false, true })
		{
			const FString Name = FString::Printf(TEXT("%s%s: "), Team == ETeam::Cat ? TEXT("Cat") : TEXT("Duck"), bBlocked ? TEXT(", somebody in the way") : TEXT(""));
			FTestWorldWrapper Wrapper;
			ASoccerGameMode* GM = MakeGoalWorld(*this, Wrapper);
			if (!GM) { return false; }
			UWorld* World = Wrapper.GetTestWorld();
			const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
			auto Tick = [&Wrapper]() { Wrapper.TickTestWorld(1.f / 30.f); };
			for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Tick(); }
			ASoccerCharacter* Scorer = nullptr;
			for (TActorIterator<ASoccerCharacter> It(World); It && !Scorer; ++It) { if (It->Team == Team && It->FormationRole == EFormationRole::Forward) { Scorer = *It; } }
			if (!TestNotNull(*(Name + TEXT("scorer")), Scorer) || !TestNotNull(*(Name + TEXT("his run clip")), Scorer->CelebrationRunMontage.Get())) { return false; }
			for (int32 i = 0; C::StyleOf(Scorer->GetName()) != C::ERunStyle::FistPump; ++i) { Scorer->Rename(*FString::Printf(TEXT("Pumper_%d"), i)); } // the style goes by the name
			TestTrue(*(Name + TEXT("at the clip's mark he has stopped")), Scorer->GetMontageTravel(Scorer->CelebrationRunMontage, C::RunClipStands).Size2D() < 25.f);
			const float Sign = GS->GetAttackSign(Team);
			Scorer->SetActorLocation(FVector(Sign * (SoccerPitch::HalfLength - 900.f), 100.f, 92.f), false, nullptr, ETeleportType::TeleportPhysics);
			TActorIterator<ASoccerBall>(World)->LastToucher = Scorer;
			GM->OnGoalScored(Team, FVector(Sign * (SoccerPitch::HalfLength + 30.f), 0.f, 50.f));
			const UAnimInstance* Anim = Scorer->GetBodyMesh()->GetAnimInstance();
			bool bPlayed = false, bHuddled = false, bOut = false;
			float Ran = 0.f, EndedAt = -1.f, Apart = 0.f;
			int32 Arrived = 0;
			FVector From = FVector::ZeroVector;
			for (int32 i = 0; i < 400 && GM->IsCelebrating(); ++i)
			{
				Tick();
				if (!GM->Confrontation->IsCelebrating()) { continue; }
				const FVector At = Scorer->GetActorLocation();
				if (!bPlayed && Anim->Montage_IsPlaying(Scorer->CelebrationRunMontage))
				{
					bPlayed = true;
					From = At;
					if (bBlocked)
					{
						AStaticMeshActor* Post = World->SpawnActor<AStaticMeshActor>(At + GM->Confrontation->GetCelebrationFacing() * 260.f, GM->Confrontation->GetCelebrationFacing().Rotation());
						Post->SetMobility(EComponentMobility::Movable);
						Post->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
						Post->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
						Post->SetActorScale3D(FVector(0.6f, 0.6f, 2.f));
					}
				}
				bOut |= FMath::Abs(At.X) > SoccerPitch::HalfLength || FMath::Abs(At.Y) > SoccerPitch::HalfWidth;
				bHuddled |= GM->Confrontation->IsHuddling();
				TArray<const ASoccerCharacter*> Party;
				GM->Confrontation->GetArrivedMates(Party);
				Arrived = FMath::Max(Arrived, Party.Num());
				if (GM->Confrontation->IsHuddling() && Party.Num() == 3)
				{
					Apart = FMath::Max(FVector::Dist2D(At, Party[0]->GetActorLocation()), FVector::Dist2D(At, Party[1]->GetActorLocation())); // the last one counts
				}
				if (bPlayed && EndedAt < 0.f)
				{
					Ran = FVector::Dist2D(At, From);
					if (GM->Confrontation->HasRunOff()) { EndedAt = GM->Confrontation->GetCelebrationTime(); }
				}
			}
			AddInfo(FString::Printf(TEXT("%sran %.0f cm, done after %.1f s"), *Name, Ran, EndedAt));
			TestTrue(*(Name + TEXT("the captured run plays")), bPlayed);
			TestTrue(FString::Printf(TEXT("%sit takes him %.0f cm"), *Name, Ran), bBlocked ? Ran > 50.f && Ran < 260.f : Ran > 400.f);
			TestTrue(FString::Printf(TEXT("%sand it is over in time, after %.1f s"), *Name, EndedAt), EndedAt > 0.f && EndedAt < (bBlocked ? 4.f : 6.5f));
			TestFalse(*(Name + TEXT("he stays on the pitch")), bOut);
			TestTrue(FString::Printf(TEXT("%sand all three join him (%d) for the hug"), *Name, Arrived), bHuddled && Arrived == 3);
			TestTrue(FString::Printf(TEXT("%snear enough for an arm round each other: %.0f cm"), *Name, Apart), Apart > 60.f && Apart < 90.f);
		}
	}
	return true;
}

// The cameras of the goal moment in a match world: they come on, look at the scorer's chest and give the view back, watched or skipped.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerGoalViewTest, "SoccerGame.Goal.View",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerGoalViewTest::RunTest(const FString& Parameters)
{
	for (const bool bInNet : { false, true })
	{
		const FString Name = bInNet ? TEXT("scorer who followed the ball in: ") : TEXT("scorer on the pitch: ");
		FTestWorldWrapper Wrapper;
		ASoccerGameMode* GM = MakeGoalWorld(*this, Wrapper);
		if (!GM)
		{
			return false;
		}
		UWorld* World = Wrapper.GetTestWorld();
		const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
		ASoccerCharacter* Scorer = nullptr;
		for (TActorIterator<ASoccerCharacter> It(World); It && !Scorer; ++It) { if (It->Team == ETeam::Cat && It->FormationRole == EFormationRole::Forward) { Scorer = *It; } }
		ASoccerPlayerController* PC = World->SpawnActor<ASoccerPlayerController>();
		PC->SetAsLocalPlayerController(); // there is no ULocalPlayer in a test world
		PC->PlayerCameraManager->bUseClientSideCameraUpdates = false;
		PC->Possess(Scorer);
		auto Run = [&Wrapper](float Seconds) { for (float T = 0.f; T < Seconds; T += 1.f / 30.f) { Wrapper.TickTestWorld(1.f / 30.f); } };
		for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Run(0.03f); }
		const AActor* Play = PC->GetViewTarget();
		for (const bool bSkip : { true, false })
		{
			for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Run(0.03f); }
			Scorer->SetActorLocation(FVector(SoccerPitch::HalfLength + (bInNet ? 110.f : -500.f), 100.f, 92.f), false, nullptr, ETeleportType::TeleportPhysics);
			TActorIterator<ASoccerBall>(World)->LastToucher = Scorer;
			GM->OnGoalScored(ETeam::Cat, FVector(SoccerPitch::HalfLength + 30.f, 0.f, 50.f));
			Run(0.1f);
			const AActor* Cut = PC->GetViewTarget();
			TestTrue(*(Name + TEXT("the goal camera is on")), Cut && Cut != Play);
			TestTrue(*(Name + TEXT("looking at the goal")), Cut && Cut->GetActorForwardVector().X > 0.3f);
			if (!bInNet && !bSkip)
			{
				// Somebody runs into the lens: during the net shot, then again right after the cut that gives.
				ASoccerCharacter* Duck = nullptr;
				for (TActorIterator<ASoccerCharacter> It(World); It && !Duck; ++It) { if (It->Team == ETeam::Duck) { Duck = *It; } }
				for (int32 i = 0; i < 2; ++i)
				{
					Duck->SetActorLocation(PC->GetViewTarget()->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(0.f, 0.f, 92.f), false, nullptr, ETeleportType::TeleportPhysics);
					Run(0.4f);
					const float Gap = FVector::Dist2D(PC->GetViewTarget()->GetActorLocation(), Duck->GetActorLocation());
					TestTrue(FString::Printf(TEXT("%sa player at the lens: the camera is elsewhere 0.4 s later (%.0f cm)"), *Name, Gap), Gap > 85.f);
				}
			}
			Run(5.f);
			const FVector Lens = PC->GetViewTarget()->GetActorLocation(), Chest = Scorer->GetActorLocation() + FVector(0.f, 0.f, 25.f);
			const float Off = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(PC->GetViewTarget()->GetActorForwardVector(), (Chest - Lens).GetSafeNormal())));
			TestTrue(FString::Printf(TEXT("%sthen on the scorer's chest and face (%.0f degrees off, %.0f cm away)"), *Name, Off, FVector::Dist(Lens, Chest)), Off < 12.f && FVector::Dist(Lens, Chest) < 600.f);
			TArray<FVector> Others;
			for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (*It != Scorer) { Others.Add(It->GetActorLocation()); } }
			TestTrue(*(Name + TEXT("in plain view")), SoccerGoalShots::SeesPlayer(Lens, Scorer->GetActorLocation(), Others));
			TestFalse(FString::Printf(TEXT("%sand he is out on the pitch (%s)"), *Name, *Scorer->GetActorLocation().ToCompactString()), FMath::Abs(Scorer->GetActorLocation().X) > SoccerPitch::HalfLength);
			if (bSkip) { TestTrue(*(Name + TEXT("skipped")), GM->SkipGoalMoment()); }
			// They celebrate where they stopped: a clip that carries them off ends outside the picture, or outside the pitch.
			TMap<const ASoccerCharacter*, FVector> Stood;
			float Drift = 0.f;
			bool bHuddled = false;
			for (int32 i = 0; i < 400 && GM->IsCelebrating(); ++i)
			{
				bHuddled |= GM->Confrontation->IsHuddling();
				TArray<const ASoccerCharacter*> Party;
				GM->Confrontation->GetArrivedMates(Party);
				if (GM->Confrontation->HasRunOff()) { Party.Add(Scorer); }
				for (const ASoccerCharacter* Who : Party)
				{
					if (Who->GetVelocity().Size2D() < 5.f || Stood.Contains(Who)) { Drift = FMath::Max(Drift, float(FVector::Dist2D(Stood.FindOrAdd(Who, Who->GetActorLocation()), Who->GetActorLocation()))); }
				}
				Run(0.03f);
			}
			TestEqual(*(Name + TEXT("they end up in each other's arms, unless it is skipped")), bHuddled, !bSkip);
			if (!bSkip) { TestTrue(FString::Printf(TEXT("%s%d of them celebrate on the spot (moved %.0f cm at most)"), *Name, Stood.Num(), Drift), Stood.Num() > 1 && Drift < 30.f); }
			TestTrue(*(Name + (bSkip ? TEXT("the view is back after a skip") : TEXT("the view is back"))), !GM->IsCelebrating() && PC->GetViewTarget() == Play);
		}

		for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Run(0.03f); }

		// A taunt with the stick held: he stands still for it instead of gliding along the line in the pose.
		ASoccerCharacter* Me = PC->GetPawn<ASoccerCharacter>();
		Me->SetActorLocation(FVector(-1000.f, 100.f - SoccerPitch::HalfWidth, Me->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		TestTrue(*(Name + TEXT("he taunts")), GM->Confrontation->TryTaunt(Me));
		const FVector TauntSpot = Me->GetActorLocation();
		for (int32 i = 0; i < 15; ++i) { Me->AddMovementInput(FVector::ForwardVector); Run(0.03f); }
		TestTrue(FString::Printf(TEXT("%she taunts on the spot (moved %.0f cm)"), *Name, FVector::Dist2D(TauntSpot, Me->GetActorLocation())),
			Me->GetBodyMesh()->GetAnimInstance()->IsAnyMontagePlaying() && FVector::Dist2D(TauntSpot, Me->GetActorLocation()) < 30.f);

		// A restart ends whatever the taker is doing: a slide or a fall would carry him on, with the ball at his feet.
		for (const bool bDowned : { false, true })
		{
			ASoccerBall* Ball = *TActorIterator<ASoccerBall>(World);
			ASoccerCharacter* Taker = nullptr;
			for (TActorIterator<ASoccerCharacter> It(World); It && !Taker; ++It) { if (It->Team == ETeam::Duck && It->FormationRole != EFormationRole::Keeper && !It->IsDowned()) { Taker = *It; } }
			Taker->SetActorLocation(FVector(1000.f, 100.f - SoccerPitch::HalfWidth, Taker->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			if (bDowned) { Taker->Combat->ReceiveHit(nullptr); } else { TestTrue(*(Name + TEXT("he slides")), Taker->Tackle(false)); }
			Run(0.1f);
			TestTrue(*(Name + TEXT("his clip carries him")), Taker->IsPlayingRootMotion());
			Ball->Release(); // a Cat puts it over the touchline next to him
			Ball->LastToucher = Scorer;
			Ball->SetActorLocation(FVector(1000.f, -40.f - SoccerPitch::HalfWidth, 25.f), false, nullptr, ETeleportType::TeleportPhysics);
			Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
			Run(0.03f);
			TestTrue(*(Name + (bDowned ? TEXT("restart: the man on the ground is up with the ball, and nothing carries him") : TEXT("restart: the slide is over, he has the ball"))),
				Taker->HasBall() && !Taker->IsDowned() && !Taker->IsTackling() && !Taker->GetBodyMesh()->GetAnimInstance()->GetCurrentActiveMontage());
			Run(3.f); // before the next tackle
		}
	}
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
		// Two are on the ground when it goes in: a defender, and a team-mate of the scorer.
		for (const ETeam Team : { ETeam::Cat, ETeam::Duck })
		{
			for (TActorIterator<ASoccerCharacter> It(W); It; ++It)
			{
				if (It->Team == Team && !It->bIsReferee && It->FormationRole == EFormationRole::Defender)
				{
					It->Combat->DownTimeRange = FVector2f(2.5f, 2.5f);
					It->Combat->ReceiveHit(nullptr);
					break;
				}
			}
		}
		World.TickTestWorld(1.f / 30.f);
		GM->OnGoalScored(ETeam::Cat, FVector(SoccerPitch::HalfLength + 30.f, 0.f, 50.f));
		TestTrue(*(Name + TEXT("the goal moment starts")), GM->IsCelebrating());
		TestTrue(*(Name + TEXT("the scorer is the one who shot")), GM->LastScorer.Get() == Shooter);
		TestFalse(*(Name + TEXT("too early to skip")), GM->SkipGoalMoment());
		World.TickTestWorld(1.f / 30.f);
		TestTrue(*(Name + TEXT("slow motion")), W->GetWorldSettings()->GetEffectiveTimeDilation() < 0.5f);
		int32 Frames = 1, Clips = 0;
		auto CountClips = [W]()
		{
			int32 Count = 0;
			for (TActorIterator<ASoccerCharacter> It(W); It; ++It)
			{
				const UAnimInstance* Anim = It->bIsReferee ? nullptr : It->GetBodyMesh()->GetAnimInstance();
				Count += Anim && Anim->GetCurrentActiveMontage();
			}
			return Count;
		};
		for (; Frames < 900 && GM->IsCelebrating(); ++Frames)
		{
			World.TickTestWorld(1.f / 30.f);
			Clips = FMath::Max(Clips, CountClips());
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
			Players.Add(FString::Printf(TEXT("team %d role %d at %s yaw %.0f mode %d speed %.0f stamina %.0f ball %d brain %d turns %d down %d"), static_cast<int32>(It->Team), static_cast<int32>(It->FormationRole),
				*It->GetActorLocation().ToCompactString(), FRotator::NormalizeAxis(It->GetActorRotation().Yaw), static_cast<int32>(It->GetCharacterMovement()->MovementMode), It->GetVelocity().Size(),
				It->Stamina, It->HasBall(), It->GetController() && It->GetController()->IsActorTickEnabled(), It->GetCharacterMovement()->bOrientRotationToMovement, It->IsDowned()));
			TestFalse(*(Name + It->GetName() + TEXT(" lies on the ground at the kickoff")), It->IsDowned());
		}
		TestEqual(*(Name + TEXT("ten players")), Players.Num(), 10);
		Players.Sort();
		State.Append(Players);

		TestTrue(FString::Printf(TEXT("%sthere were celebrations and sad walks to stop (%d at once)"), *Name, Clips), Clips > 0);
		int32 Left = -1;
		for (int32 i = 0; i < 200 && GS->MatchPhase != EMatchPhase::Playing; ++i) { Left = CountClips(); World.TickTestWorld(1.f / 30.f); }
		TestEqual(*(Name + TEXT("celebrations and sad walks still running when play starts")), Left, 0);
		TestEqual(*(Name + TEXT("and play goes on")), GS->MatchPhase, EMatchPhase::Playing);
	}
	for (int32 i = 0; i < FMath::Max(Kickoffs[0].Num(), Kickoffs[1].Num()); ++i)
	{
		TestEqual(TEXT("same kickoff"), Kickoffs[1].IsValidIndex(i) ? Kickoffs[1][i] : FString(), Kickoffs[0].IsValidIndex(i) ? Kickoffs[0][i] : FString());
	}
	return true;
}

#endif
