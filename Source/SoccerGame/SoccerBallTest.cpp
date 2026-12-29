#include "SoccerBall.h"
#include "SoccerGameMode.h"
#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "SoccerCharacter.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerPlayerController.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** A world with grass, a ball at rest and, if asked for, one player beside it. */
	struct FBallWorld
	{
		FTestWorldWrapper Wrapper;
		ASoccerBall* Ball = nullptr;
		ASoccerCharacter* Player = nullptr;

		bool Start(FAutomationTestBase& Test, const TCHAR* Side = nullptr)
		{
			UClass* Class = Side ? LoadClass<ASoccerCharacter>(nullptr, *FString::Printf(TEXT("/Game/Characters/Player/BP_%s_Player.BP_%s_Player_C"), Side, Side)) : nullptr;
			if (!Test.TestTrue(TEXT("world starts"), (Class || !Side) && Wrapper.CreateTestWorld(EWorldType::Game) && Wrapper.BeginPlayInTestWorld()))
			{
				Wrapper.ForwardErrorMessages(&Test);
				return false;
			}
			UWorld* World = Wrapper.GetTestWorld();
			AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FVector(0.f, 0.f, -50.f)));
			Floor->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Floor->SetActorScale3D(FVector(100.f, 100.f, 1.f));
			Ball = World->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(80.f, 0.f, SoccerPitch::BallRestZ)));
			if (Class)
			{
				Player = World->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
				if (Player) { Player->SpawnDefaultController(); }
			}
			return Test.TestTrue(TEXT("ball and player"), Ball && (Player || !Class));
		}

		/** The kickoff of a new world comes after 3 s and stops everybody: a longer run starts after it. */
		void StartRun(int32 Fps)
		{
			for (int32 i = 0; i < 4 * Fps; ++i) { Wrapper.TickTestWorld(1.f / Fps); }
			Ball->Release();
			Player->SetActorLocationAndRotation(FVector(0.f, 0.f, Player->GetActorLocation().Z), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Ball->SetActorLocation(FRotator(0.f, Ball->DribbleAngle, 0.f).Vector() * Ball->DribbleLead + FVector(0.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			Ball->AttachToDribbler(Player);
		}
	};
}

// Issue 17: a ball over his head was trapped at once by pressing pass or shoot.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallHeightTest, "SoccerGame.Ball.KickHeight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallHeightTest::RunTest(const FString& Parameters)
{
	for (const bool bShoot : { false, true })
	{
		for (const float Height : { SoccerPitch::BallRestZ, 45.f, 55.f, 100.f, 220.f })
		{
			const FString Name = FString::Printf(TEXT("%s, ball %.0f cm up: "), bShoot ? TEXT("shot") : TEXT("pass"), Height);
			FBallWorld World;
			if (!World.Start(*this, TEXT("Cat"))) { return false; }
			World.Wrapper.GetTestWorld()->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(SoccerPitch::HalfLength, 0.f, 0.f)))->ScoringTeam = World.Player->Team;
			World.Ball->Mesh->SetEnableGravity(false);
			World.Ball->SetActorLocation(FVector(100.f, 0.f, Height), false, nullptr, ETeleportType::TeleportPhysics); // too far for a standing player to pick it up by himself
			World.Wrapper.TickTestWorld(1.f / 60.f);
			TestNull(Name + TEXT("nobody has it yet"), World.Ball->Dribbler.Get());
			const bool bKicks = bShoot ? World.Player->Shoot(0.8f, FVector::ForwardVector) : World.Player->Pass(FVector::ForwardVector);
			const bool bAtFeet = Height < World.Ball->PickupMaxHeight;
			TestEqual(Name + TEXT("he can kick it"), bKicks, bAtFeet);
			TestEqual(Name + TEXT("he has it"), World.Player->HasBall(), bAtFeet);
		}
	}
	return true;
}

// A shot released while the ball is still dropping to his feet waits for it, as a pass does.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallDropShotTest, "SoccerGame.Ball.DropShot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallDropShotTest::RunTest(const FString& Parameters)
{
	FBallWorld World;
	if (!World.Start(*this, TEXT("Cat"))) { return false; }
	UWorld* W = World.Wrapper.GetTestWorld();
	W->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(SoccerPitch::HalfLength, 0.f, 0.f)))->ScoringTeam = World.Player->Team;
	ASoccerPlayerController* PC = W->SpawnActor<ASoccerPlayerController>();
	PC->SetAsLocalPlayerController();
	PC->Possess(World.Player);
	if (ASoccerGameState* GS = W->GetGameState<ASoccerGameState>()) { GS->SetMatchPhase(EMatchPhase::Playing); } // controls are frozen before a kickoff
	World.Ball->SetActorLocation(FVector(100.f, 0.f, 65.f), false, nullptr, ETeleportType::TeleportPhysics);
	World.Ball->Mesh->SetPhysicsLinearVelocity(FVector(0.f, 0.f, -100.f));
	PC->ShootBuffered(0.8f);
	TestFalse(TEXT("not while it is above his feet"), World.Player->IsKickPending());
	for (int32 i = 0; i < 8 && !World.Player->IsKickPending(); ++i) { World.Wrapper.TickTestWorld(1.f / 60.f); }
	TestTrue(TEXT("he shoots as it comes down"), World.Player->IsKickPending());
	return true;
}

// The roll of the dribble must not bend the pass that ends it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallSquarePassTest, "SoccerGame.Ball.SquarePass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallSquarePassTest::RunTest(const FString& Parameters)
{
	FBallWorld World;
	if (!World.Start(*this, TEXT("Cat"))) { return false; }
	World.Ball->AttachToDribbler(World.Player);
	World.Player->SetSprinting(true);
	for (int32 i = 0; i < 90; ++i)
	{
		World.Player->AddMovementInput(FVector::ForwardVector, 1.f);
		World.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("he sprints with the ball"), World.Player->HasBall() && World.Player->GetVelocity().X > 450.f);
	const FVector From = World.Ball->GetActorLocation();
	World.Ball->Kick(FVector(0.f, 1300.f, 0.f), World.Player);
	for (int32 i = 0; i < 60; ++i) { World.Wrapper.TickTestWorld(1.f / 60.f); }
	const FVector Way = World.Ball->GetActorLocation() - From;
	TestTrue(FString::Printf(TEXT("it goes square: %.0f cm across, %.0f cm forward"), Way.Y, Way.X), Way.Y > 700.f && FMath::Abs(Way.X) < 0.03f * Way.Y);
	return true;
}

// Issue 20: under 30 fps the ball was slower than the clock.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallClockTest, "SoccerGame.Ball.FrameRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallClockTest::RunTest(const FString& Parameters)
{
	float Reference = 0.f;
	for (const int32 Fps : { 60, 30, 20, 12 })
	{
		FBallWorld World;
		if (!World.Start(*this)) { return false; }
		World.Wrapper.TickTestWorld(1.f / 60.f);
		const float From = World.Ball->GetActorLocation().X;
		World.Ball->Kick(FVector(900.f, 0.f, 300.f), nullptr); // a bounce on the way
		for (int32 i = 0; i < 2 * Fps; ++i) { World.Wrapper.TickTestWorld(1.f / Fps); }
		const float Way = World.Ball->GetActorLocation().X - From;
		if (Fps == 60) { Reference = Way; }
		TestTrue(FString::Printf(TEXT("%d fps: %.0f cm in 2 s, %.0f at 60 fps"), Fps, Way, Reference), Reference > 500.f && FMath::Abs(Way - Reference) < 0.03f * Reference);
	}
	return true;
}

// Issue 13: at a dribbler's feet the ball slid over the grass. How far it turns has to follow from how far it goes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallRollTest, "SoccerGame.Ball.Rolls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallRollTest::RunTest(const FString& Parameters)
{
	for (const int32 Fps : { 60, 30 })
	{
		for (const bool bSprint : { false, true })
		{
			FBallWorld World;
			if (!World.Start(*this, TEXT("Cat"))) { return false; }
			World.StartRun(Fps);
			World.Player->SetSprinting(bSprint);
			float Way = 0.f, Rolled = 0.f;
			int32 Frames = 0, Slides = 0;
			for (int32 i = 0; i < 5 * Fps; ++i)
			{
				const FTransform Was = World.Ball->GetActorTransform();
				World.Player->AddMovementInput(FRotator(0.f, i < 2 * Fps ? 0.f : (i < 4 * Fps ? 90.f : -90.f), 0.f).Vector(), 1.f); // straight on, a quarter turn, then back the way he came
				World.Wrapper.TickTestWorld(1.f / Fps);
				const FVector Step = (World.Ball->GetActorLocation() - Was.GetLocation()) * FVector(1.f, 1.f, 0.f);
				if (i < Fps / 2 || Step.Size() * Fps < 100.f) { continue; } // off the mark
				// The part of the turn that is about the axis a ball rolls round when it goes that way.
				FQuat Turned = World.Ball->GetActorQuat() * Was.GetRotation().Inverse();
				Turned.EnforceShortestArcWith(FQuat::Identity);
				const FVector Turn = Turned.ToRotationVector();
				const float Roll = FVector::DotProduct(Turn, FVector::CrossProduct(FVector::UpVector, Step.GetSafeNormal())) * SoccerPitch::BallRestZ; // backwards counts as minus
				Way += Step.Size();
				Rolled += Roll;
				++Frames;
				Slides += FMath::Abs(Roll / Step.Size() - 1.f) > 0.3f;
			}
			const FString Name = FString::Printf(TEXT("%s at %d fps: "), bSprint ? TEXT("sprint") : TEXT("run"), Fps);
			TestTrue(Name + TEXT("he keeps the ball"), World.Player->HasBall());
			TestTrue(Name + FString::Printf(TEXT("the ball rolls %.0f cm on a way of %.0f"), Rolled, Way), Way > 800.f && FMath::Abs(Rolled / FMath::Max(Way, 1.f) - 1.f) < 0.05f);
			TestTrue(Name + FString::Printf(TEXT("it slides in %d of %d frames"), Slides, Frames), Slides * 20 <= Frames);
		}
	}
	return true;
}

// A man who takes the ball on the run plays it his own way: nothing of the last dribbler's run is left in it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallTakeOverTest, "SoccerGame.Ball.TakeOver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallTakeOverTest::RunTest(const FString& Parameters)
{
	constexpr int32 Fps = 60;
	for (const float Turn : { 45.f, 90.f, 180.f })
	{
		FBallWorld World;
		if (!World.Start(*this, TEXT("Cat"))) { return false; }
		World.StartRun(Fps);
		ASoccerCharacter* Next = World.Wrapper.GetTestWorld()->SpawnActor<ASoccerCharacter>(World.Player->GetClass(), FTransform(FRotator(0.f, Turn, 0.f), FVector(0.f, -1500.f, 92.f)));
		if (!TestNotNull(TEXT("the next man"), Next)) { return false; }
		Next->SpawnDefaultController();
		for (ASoccerCharacter* Man : { World.Player, Next })
		{
			Man->GetBodyMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // nothing is drawn in a test
			Man->GetBodyMesh()->bEnableUpdateRateOptimizations = false;
		}
		const FVector Way = FRotator(0.f, Turn, 0.f).Vector(), Side(-Way.Y, Way.X, 0.f);
		auto Run = [&](int32 Frames, TFunctionRef<void()> Look)
		{
			for (int32 i = 0; i < Frames; ++i)
			{
				World.Player->AddMovementInput(FVector::ForwardVector, 1.f);
				Next->AddMovementInput(Way, 1.f);
				World.Wrapper.TickTestWorld(1.f / Fps);
				Look();
			}
		};
		Run(60, []() {});
		World.Ball->Release();
		World.Ball->SetActorLocation(FVector(0.f, 1500.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		Run(48, []() {}); // a pass takes a while
		World.Ball->SetActorLocation(Next->GetActorLocation() * FVector(1.f, 1.f, 0.f) + Way * 55.f + FVector(0.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		World.Ball->AttachToDribbler(Next);
		float Aside = 0.f;
		Run(45, [&]() { Aside = FMath::Max(Aside, FMath::Abs(float(FVector::DotProduct(World.Ball->Mesh->GetPhysicsLinearVelocity(), Side)))); });
		TestTrue(FString::Printf(TEXT("%.0f degrees off the last man's run: the ball goes %.0f cm/s sideways"), Turn, Aside), Aside < 120.f);
		TestTrue(TEXT("he keeps it"), Next->HasBall());
	}
	return true;
}

// Issue 18: a hard or high ball does not go through a man. It comes off him, and past him it goes on.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallBodyTest, "SoccerGame.Ball.Body",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallBodyTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; float Aside, High, Speed; bool bHits; };
	for (const int32 Fps : { 60, 20 })
	{
		FBallWorld World;
		if (!World.Start(*this, TEXT("Cat"))) { return false; }
		World.StartRun(Fps);
		ASoccerCharacter* Shooter = World.Wrapper.GetTestWorld()->SpawnActor<ASoccerCharacter>(World.Player->GetClass(), FTransform(FVector(2000.f, 1500.f, 92.f)));
		if (!TestNotNull(TEXT("shooter"), Shooter)) { return false; }
		Shooter->SpawnDefaultController();
		for (const FCase& Case : { FCase{ TEXT("shot along the grass at his shins"), 0.f, 0.f, 2600.f, true }, FCase{ TEXT("shot at his chest"), 0.f, 90.f, 2600.f, true },
			FCase{ TEXT("lofted ball at his belly"), 0.f, 70.f, 1000.f, true }, FCase{ TEXT("shot off his side"), 30.f, 60.f, 2600.f, true },
			FCase{ TEXT("shot past him"), 70.f, 60.f, 2600.f, false }, FCase{ TEXT("shot over his head"), 0.f, 230.f, 2600.f, false } })
		{
			const FString Name = FString::Printf(TEXT("%s, %d fps: "), Case.Name, Fps);
			World.Ball->Release();
			World.Ball->SetActorLocation(FVector(-2000.f, -1200.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			World.Player->SetActorLocationAndRotation(FVector(0.f, 0.f, World.Player->GetActorLocation().Z), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			for (int32 i = 0; i < Fps; ++i) { World.Wrapper.TickTestWorld(1.f / Fps); }
			const FVector At = World.Player->GetActorLocation();
			World.Ball->SetActorLocation(FVector(At.X + 400.f, At.Y + Case.Aside, SoccerPitch::BallRestZ + Case.High), false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->Kick(FVector(-Case.Speed, 0.f, Case.High > 0.f ? 0.5f * 980.f * 400.f / Case.Speed : 0.f), Shooter); // at that height again when it gets to him
			float Through = 1000.f;
			for (int32 i = 0; i < Fps / 2; ++i)
			{
				World.Wrapper.TickTestWorld(1.f / Fps);
				Through = FMath::Min(Through, float(World.Ball->GetActorLocation().X - At.X));
			}
			const FVector Velocity = World.Ball->Mesh->GetPhysicsLinearVelocity();
			AddInfo(FString::Printf(TEXT("%sgets to %.0f cm of him, then %.0f %.0f cm/s"), *Name, Through, Velocity.X, Velocity.Y));
			if (Case.bHits)
			{
				TestTrue(Name + TEXT("it does not go through him"), Case.Aside > 0.f ? Velocity.Y > 200.f : Through > 25.f);
				TestTrue(Name + TEXT("it loses most of its speed"), Velocity.Size2D() < 0.75f * Case.Speed);
				TestTrue(Name + TEXT("he touched it last"), World.Ball->LastToucher == World.Player);
				TestTrue(Name + TEXT("but it is still the shooter's shot"), World.Ball->GetLastKicker() == Shooter);
			}
			else
			{
				TestTrue(Name + TEXT("it goes on"), World.Ball->LastToucher == Shooter && Through < -300.f);
			}
		}

		const FString At = FString::Printf(TEXT(", %d fps"), Fps);
		auto Chest = [&](ASoccerCharacter* Kicker, float Wait)
		{
			World.Player->SetActorLocationAndRotation(FVector(0.f, 0.f, World.Player->GetActorLocation().Z), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->Release();
			World.Ball->SetActorLocation(FVector(-2000.f, -1200.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->Kick(FVector::ZeroVector, Kicker);
			for (int32 i = 0; i < Wait * Fps; ++i) { World.Wrapper.TickTestWorld(1.f / Fps); }
			World.Ball->SetActorLocation(World.Player->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(400.f, 0.f, 115.f), false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->Mesh->SetPhysicsLinearVelocity(FVector(-2600.f, 0.f, 75.f));
			for (int32 i = 0; i < Fps / 2; ++i) { World.Wrapper.TickTestWorld(1.f / Fps); }
			return World.Ball->GetActorLocation().X > World.Player->GetActorLocation().X;
		};
		TestTrue(TEXT("his own shot, back off the post, does not go through him") + At, Chest(World.Player, 0.6f));
		World.Player->bIsReferee = true;
		TestTrue(TEXT("it comes off the referee too") + At, Chest(Shooter, 0.6f));
		TestTrue(TEXT("who is nobody's last touch") + At, World.Ball->LastToucher == Shooter);
		World.Player->bIsReferee = false;

		// In off an opponent: the shooter's goal, not that of the team-mate who stands nearest.
		ASoccerGameMode* Mode = World.Wrapper.GetTestWorld()->GetAuthGameMode<ASoccerGameMode>();
		ASoccerCharacter* Mate = World.Wrapper.GetTestWorld()->SpawnActor<ASoccerCharacter>(World.Player->GetClass(), FTransform(FVector(0.f, 400.f, 92.f)));
		if (!TestNotNull(TEXT("game mode"), Mode) || !TestNotNull(TEXT("team-mate"), Mate)) { return false; }
		Shooter->Team = Mate->Team = ETeam::Duck;
		World.Player->Team = ETeam::Cat;
		TestTrue(TEXT("a shot off an opponent") + At, Chest(Shooter, 0.6f) && World.Ball->LastToucher == World.Player);
		Mode->OnGoalScored(ETeam::Duck, World.Player->GetActorLocation());
		TestTrue(TEXT("a deflected goal is the shooter's") + At, Mode->LastScorer == Shooter);
		World.Ball->AttachToDribbler(World.Player);
		TestNull(TEXT("once somebody has had it at his feet, no old shot counts") + At, World.Ball->GetLastKicker());
	}
	return true;
}

// Issue 19: a shot struck across his run bends the way he swings, and still comes to the corner he aimed at.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallCurlTest, "SoccerGame.Ball.Curl",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallCurlTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; float RunY, AimY, Bend; FVector2f From = FVector2f(1000.f, 0.f); float Charge = 0.8f; }; // Bend: which way, + = right
	for (const int32 Fps : { 60, 20 })
	{
		for (const FCase& Case : { FCase{ TEXT("runs right, shoots left"), 1.f, -1.f, -1.f }, FCase{ TEXT("runs left, shoots right"), -1.f, 1.f, 1.f }, FCase{ TEXT("runs at the corner he shoots at"), 0.18f, 1.f, 0.f },
			FCase{ TEXT("up the wing, near corner"), 0.f, 1.f, -1.f, FVector2f(2000.f, 1500.f), 0.3f }, FCase{ TEXT("up the wing, near corner, hard"), 0.f, 1.f, -1.f, FVector2f(2300.f, 1500.f) },
			FCase{ TEXT("up the wing, far corner"), 0.f, -1.f, -1.f, FVector2f(1700.f, 1300.f), 0.3f } })
		{
			const FString Name = FString::Printf(TEXT("%s, %d fps: "), Case.Name, Fps);
			FBallWorld World;
			if (!World.Start(*this, TEXT("Cat"))) { return false; }
			World.StartRun(Fps);
			ASoccerGoal* Goal = World.Wrapper.GetTestWorld()->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(SoccerPitch::HalfLength, 0.f, 0.f)));
			Goal->ScoringTeam = World.Player->Team;
			World.Player->SetActorLocation(FVector(Case.From.X, Case.From.Y, World.Player->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->SetActorLocation(FVector(Case.From.X + 60.f, Case.From.Y, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->AttachToDribbler(World.Player);
			const FVector Run = FVector(1.f, Case.RunY, 0.f).GetSafeNormal();
			auto Step = [&]() { World.Player->AddMovementInput(Run, 1.f); World.Wrapper.TickTestWorld(1.f / Fps); };
			for (int32 i = 0; i < Fps / 2; ++i) { Step(); }
			const FVector Corner(SoccerPitch::HalfLength, Case.AimY * World.Player->ShotCornerOffset, 0.f);
			TestTrue(Name + TEXT("he shoots"), World.Player->Shoot(Case.Charge, Corner - World.Player->GetActorLocation()));
			for (int32 i = 0; i < 2 * Fps && World.Player->HasBall(); ++i) { Step(); }
			TArray<FVector> Way = { World.Ball->GetActorLocation() };
			for (int32 i = 0; i < 2 * Fps && Way.Last().X < SoccerPitch::HalfLength - 60.f; ++i)
			{
				World.Wrapper.TickTestWorld(1.f / Fps);
				Way.Add(World.Ball->GetActorLocation());
			}
			const FVector Chord = (Way.Last() - Way[0]).GetSafeNormal2D();
			const float Length = FVector::Dist2D(Way.Last(), Way[0]);
			float Bow = 0.f; // how far the flight is from a straight line, + = it bends to the right
			for (const FVector& At : Way)
			{
				const float Off = -FVector::DotProduct(At - Way[0], FVector(-Chord.Y, Chord.X, 0.f));
				if (FMath::Abs(Off) > FMath::Abs(Bow)) { Bow = Off; }
			}
			const FVector Last = Way.Num() > 1 ? Way.Last() - Way.Last(1) : FVector::ForwardVector, End = Way.Last() + Last * ((SoccerPitch::HalfLength - Way.Last().X) / FMath::Max(Last.X, 0.1f));
			AddInfo(FString::Printf(TEXT("%sfrom %.0f %.0f, bow %.0f cm, crosses at %.0f, aimed at %.0f"), *Name, Way[0].X, Way[0].Y, Bow, End.Y, Corner.Y));
			TestTrue(Name + TEXT("it bends the way he swings"), Case.Bend == 0.f ? FMath::Abs(Bow) < 0.005f * Length : Bow * Case.Bend > 0.01f * Length && Bow * Case.Bend < 0.06f * Length); // a short shot has less time to bend

			TestTrue(Name + TEXT("it comes to the corner he aimed at"), Way.Last().X >= SoccerPitch::HalfLength - 60.f && FMath::Abs(End.Y - Corner.Y) < 40.f);
		}
	}
	return true;
}

// The goal actors of L_Match stand at X = +-3200, a metre behind the line they guard. Shots were aimed there, so they crossed the line beside the corner: short of it from the middle, wide of it from the wing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerShotAimTest, "SoccerGame.Ball.ShotAim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerShotAimTest::RunTest(const FString& Parameters)
{
	// Seen by the attacker: how far the run-up starts from the goal line, how far to his right, and which corner (+1 = his right).
	struct FCase { const TCHAR* Name; float Out, Right, Corner, Charge; bool bTight = false; }; // tight: the target is further in than the corner
	const FCase Cases[] = {
		{ TEXT("central, 22 m, right corner"), 2200.f, 0.f, 1.f, 0.8f }, { TEXT("central, 15 m, left corner"), 1500.f, 0.f, -1.f, 0.5f }, { TEXT("central, 10 m, right corner"), 1000.f, 0.f, 1.f, 1.f },
		{ TEXT("left, 17 m, near post"), 1700.f, -900.f, -1.f, 0.8f }, { TEXT("left, 17 m, far post"), 1700.f, -900.f, 1.f, 0.8f },
		{ TEXT("left wing, 19 m, near post"), 1900.f, -1400.f, -1.f, 0.6f }, { TEXT("left wing, 21 m, far post"), 2100.f, -1300.f, 1.f, 1.f },
		{ TEXT("right, 17 m, near post"), 1700.f, 900.f, 1.f, 0.4f }, { TEXT("right, 17 m, far post"), 1700.f, 900.f, -1.f, 0.8f },
		{ TEXT("right wing, 19 m, near post"), 1900.f, 1400.f, 1.f, 1.f }, { TEXT("right wing, 21 m, far post"), 2100.f, 1300.f, -1.f, 0.6f },
		{ TEXT("right of the box, 12 m, near post"), 1200.f, 600.f, 1.f, 0.3f },
		{ TEXT("right wing, tight, near post"), 750.f, 1400.f, 1.f, 0.8f, true }, { TEXT("right wing, tight, far post"), 1000.f, 1400.f, -1.f, 0.8f, true }, { TEXT("central, point-blank"), 400.f, 0.f, -1.f, 0.8f, true } };
	for (const int32 Fps : { 60, 30 })
	{
		for (const float End : { 1.f, -1.f })
		{
			for (const FCase& Case : Cases)
			{
				const FString Name = FString::Printf(TEXT("%s, attacking %sX, %d fps: "), Case.Name, End > 0.f ? TEXT("+") : TEXT("-"), Fps);
				FBallWorld World;
				if (!World.Start(*this, TEXT("Cat"))) { return false; }
				World.StartRun(Fps);
				World.Wrapper.GetTestWorld()->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(End * 3200.f, 0.f, 122.f)))->ScoringTeam = World.Player->Team; // as in L_Match
				const FVector Start(End * (SoccerPitch::HalfLength - Case.Out), End * Case.Right, 0.f), Run(End, 0.f, 0.f);
				World.Ball->Release();
				World.Player->SetActorLocationAndRotation(FVector(Start.X, Start.Y, World.Player->GetActorLocation().Z), Run.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				World.Ball->SetActorLocation(Start + Run * 60.f + FVector(0.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
				World.Ball->AttachToDribbler(World.Player);
				auto Step = [&]() { World.Player->AddMovementInput(Run, 1.f); World.Wrapper.TickTestWorld(1.f / Fps); };
				for (int32 i = 0; i < Fps / 3; ++i) { Step(); }
				const FVector Corner(End * SoccerPitch::HalfLength, End * Case.Corner * World.Player->ShotCornerOffset, 0.f);
				TestTrue(Name + TEXT("he shoots"), World.Player->Shoot(Case.Charge, Corner - World.Player->GetActorLocation()));
				for (int32 i = 0; i < 2 * Fps && World.Player->HasBall(); ++i) { Step(); }
				const FVector From = World.Ball->GetActorLocation();
				float Target = Corner.Y;
				if (Case.bTight)
				{
					const FVector Way = ASoccerCharacter::ComputeShotVelocity(From, FVector(Corner.X, 0.f, 0.f), Corner - From, Case.Charge, World.Player->ShotCornerOffset, World.Player->ShotSpeedRange, World.Player->ShotHeightRange, 980.f);
					Target = From.Y + Way.Y / Way.X * (Corner.X - From.X);
					TestTrue(FString::Printf(TEXT("%sthe target is further in than the corner (%.0f)"), *Name, Target), FMath::Abs(Target) < World.Player->ShotCornerOffset - 5.f);
				}
				FVector Before = From, After = From;
				for (int32 i = 0; i < 3 * Fps && After.X * End < SoccerPitch::HalfLength; ++i)
				{
					Before = After;
					World.Wrapper.TickTestWorld(1.f / Fps);
					After = World.Ball->GetActorLocation();
				}
				if (!TestTrue(Name + TEXT("it gets to the goal line"), After.X * End >= SoccerPitch::HalfLength && After.X != Before.X)) { continue; }
				const FVector AtLine = FMath::Lerp(Before, After, (End * SoccerPitch::HalfLength - Before.X) / (After.X - Before.X));
				const float Miss = AtLine.Y - Target;
				AddInfo(FString::Printf(TEXT("%sfrom %.0f %.0f, crosses the line at %.0f, aimed at %.0f, off by %.1f cm, %.0f cm high"), *Name, From.X, From.Y, AtLine.Y, Target, Miss, AtLine.Z));
				TestTrue(FString::Printf(TEXT("%sit crosses the goal line within 15 cm of its target (%.1f)"), *Name, Miss), FMath::Abs(Miss) <= 15.f);
				TestTrue(FString::Printf(TEXT("%sand under the bar (%.0f)"), *Name, AtLine.Z), AtLine.Z < SoccerPitch::GoalHeight - ASoccerGoal::BallRadius);
			}
		}
	}
	return true;
}

// The AI counts its shooting distance from the goal line too, not from the actor a metre behind it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIShootRangeTest, "SoccerGame.AI.ShootRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIShootRangeTest::RunTest(const FString& Parameters)
{
	for (const float End : { 1.f, -1.f })
	{
		const FString Name = FString::Printf(TEXT("attacking %sX: "), End > 0.f ? TEXT("+") : TEXT("-"));
		FBallWorld World;
		if (!World.Start(*this, TEXT("Cat"))) { return false; }
		World.StartRun(60);
		UWorld* W = World.Wrapper.GetTestWorld();
		W->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(End * 3200.f, 0.f, 122.f)))->ScoringTeam = World.Player->Team;
		if (ASoccerGameState* GS = W->GetGameState<ASoccerGameState>()) { GS->SetMatchPhase(EMatchPhase::Playing); }
		for (TActorIterator<ASoccerCharacter> It(W); It; ++It) { if (*It != World.Player) { It->Destroy(); } } // nobody to pass to: all he can do is shoot
		World.Player->DetachFromControllerPendingDestroy(); // a plain AAIController
		World.Player->AIControllerClass = ASoccerAIController::StaticClass();
		World.Player->SpawnDefaultController();
		World.Ball->Release();
		World.Player->SetActorLocationAndRotation(FVector(End * (SoccerPitch::HalfLength - 2150.f), 0.f, World.Player->GetActorLocation().Z), FRotator(0.f, End > 0.f ? 0.f : 180.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		World.Ball->SetActorLocation(World.Player->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(End * 60.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		World.Ball->AttachToDribbler(World.Player);
		for (int32 i = 0; i < 240 && !World.Player->IsKickPending(); ++i) { World.Wrapper.TickTestWorld(1.f / 60.f); }
		const float Left = SoccerPitch::HalfLength - World.Player->GetActorLocation().X * End;
		TestTrue(Name + TEXT("he shoots"), World.Player->IsKickPending());
		TestTrue(FString::Printf(TEXT("%sfrom 20 m of the line (%.0f cm)"), *Name, Left), Left > 1940.f && Left <= 2000.f);
	}
	return true;
}

// Issue 16: a pass rolls on until it is at his feet, a normal one is under control at once, a very hard one gets away from him.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBallFirstTouchTest, "SoccerGame.Ball.FirstTouch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBallFirstTouchTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; float Speed; bool bRuns; bool bHeavy; };
	for (const FCase& Case : { FCase{ TEXT("standing, normal pass"), 1100.f, false, false }, FCase{ TEXT("running on to a normal pass"), 900.f, true, false },
		FCase{ TEXT("running on to a hard one"), 1700.f, true, true } })
	{
		for (const int32 Fps : { 60, 30 })
		{
			FBallWorld World;
			if (!World.Start(*this, TEXT("Cat"))) { return false; }
			World.StartRun(Fps);
			const FString Name = FString::Printf(TEXT("%s, %d fps: "), Case.Name, Fps);
			auto Step = [&]()
			{
				if (Case.bRuns) { World.Player->AddMovementInput(FVector::ForwardVector, 1.f); }
				World.Wrapper.TickTestWorld(1.f / Fps);
			};
			World.Ball->Release();
			World.Ball->SetActorLocation(FVector(0.f, 1500.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			for (int32 i = 0; i < Fps; ++i) { Step(); }
			const FVector At = World.Player->GetActorLocation();
			World.Ball->SetActorLocation(FVector(At.X + 800.f, At.Y, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			World.Ball->Mesh->SetPhysicsLinearVelocity(FVector(-Case.Speed, 0.f, 0.f));
			World.Ball->Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
			World.Ball->PassTarget = World.Player;
			World.Player->GetBodyMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // nothing is drawn in a test
			const UAnimInstance* Anim = World.Player->GetBodyMesh()->GetAnimInstance();
			const float Contact = ASoccerCharacter::GetContactTime(World.Player->ReceiveMontage);
			float Taken = -1.f, Loose = 0.f, FootUp = -1.f; // Taken: how near it was coming in that frame. FootUp: where the receive clip is when he takes it
			for (int32 i = 0; i < 3 * Fps; ++i)
			{
				const float Gap = FVector::Dist2D(World.Ball->GetActorLocation(), World.Player->GetActorLocation());
				Step();
				const bool bHis = World.Player->HasBall();
				const float Near = FVector::Dist2D(World.Ball->GetActorLocation(), World.Player->GetActorLocation());
				if (Taken < 0.f && (bHis || World.Ball->LastToucher == World.Player && World.Ball->Mesh->GetPhysicsLinearVelocity().X > 0.f)) { Taken = Near - FMath::Max(Gap - Near, 0.f); FootUp = Anim->Montage_IsPlaying(World.Player->ReceiveMontage) ? Anim->Montage_GetPosition(World.Player->ReceiveMontage) : -1.f; }
				if (Taken >= 0.f && !bHis) { Loose += 1.f / Fps; }
			}
			AddInfo(FString::Printf(TEXT("%staken from %.0f cm, loose for %.2f s"), *Name, Taken, Loose));
			TestTrue(Name + TEXT("it rolls until it is at his feet"), World.Ball->LastToucher == World.Player && Taken < World.Ball->FirstTouchReach + 2.f);
			TestTrue(Name + (Case.bHeavy ? TEXT("it gets away from him") : TEXT("he has it under control")), Case.bHeavy ? Loose > 0.25f : Loose == 0.f);
			TestTrue(Name + TEXT("in the end it is his"), World.Player->HasBall());
			TestTrue(Name + FString::Printf(TEXT("standing his foot is up for it, running he plays on: clip at %.2f s, contact %.2f s"), FootUp, Contact),
				Case.bRuns ? FootUp < 0.f : Contact > 0.f && FMath::Abs(FootUp - Contact) < 0.08f);
			TestFalse(Name + TEXT("and the clip has ended"), Anim->Montage_IsPlaying(World.Player->ReceiveMontage));

			// Not his: no foot gets to a ball that far to his side, nor to one that has just been played away from him.
			struct FMiss { const TCHAR* Name; float Ahead, Aside, Speed; };
			for (const FMiss& Miss : { FMiss{ TEXT("a metre aside"), 700.f, 100.f, -900.f }, FMiss{ TEXT("hard, 90 cm aside"), 700.f, 90.f, -1700.f }, FMiss{ TEXT("played away from him"), 50.f, 0.f, 1300.f } })
			{
				World.Ball->Release();
				World.Ball->LastToucher = nullptr;
				World.Ball->SetActorLocation(World.Player->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(Miss.Ahead, Miss.Aside, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
				World.Ball->Mesh->SetPhysicsLinearVelocity(FVector(Miss.Speed, 0.f, 0.f));
				World.Ball->Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				for (int32 i = 0; i < Fps; ++i) { Step(); }
				TestTrue(Name + Miss.Name + TEXT(" it goes on"), !World.Ball->LastToucher.IsValid() && FMath::Abs(World.Ball->Mesh->GetPhysicsLinearVelocity().Y) < 50.f && World.Ball->Mesh->GetPhysicsLinearVelocity().X * FMath::Sign(Miss.Speed) > 300.f);
			}
		}
	}
	return true;
}

// Issues 12, 14, 15: the feet move the ball. Each touch comes from a toe that is at the ball, left and right take turns, and in between nothing steers it.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FSoccerBallTouchTest, "SoccerGame.Ball.Touches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FSoccerBallTouchTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	for (const TCHAR* Case : { TEXT("Cat run"), TEXT("Cat sprint"), TEXT("Duck run"), TEXT("Duck sprint") }) { OutNames.Add(Case); OutCommands.Add(Case); }
}

bool FSoccerBallTouchTest::RunTest(const FString& Case)
{
	TestNearlyEqual(TEXT("a touch gets the ball there: 300 cm in 0.5 s against 400 cm/s2"), float(ASoccerBall::ComputeTouchVelocity(FVector::ZeroVector, FVector(300.f, 0.f, 0.f), 0.5f, 400.f).X), 700.f, 0.1f);
	for (const int32 Fps : { 60, 30 })
	{
		for (const bool bCurve : { false, true })
		{
			FBallWorld World;
			if (!World.Start(*this, Case.StartsWith(TEXT("Cat")) ? TEXT("Cat") : TEXT("Duck"))) { return false; }
			USkeletalMeshComponent* Body = World.Player->GetBodyMesh();
			Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // nothing is drawn in a test
			Body->bEnableUpdateRateOptimizations = false;
			World.StartRun(Fps);
			World.Player->SetSprinting(Case.EndsWith(TEXT("sprint")));
			int32 Feet[2] = { 0, 0 }, Clock = 0, Frames = 0, Free = 0;
			float Worst = 0.f, Furthest = 0.f, Deepest = 0.f, DeepAt = 0.f, Last = World.Ball->GetTouch().Time;
			for (int32 i = 0; i < 6 * Fps; ++i)
			{
				const float T = float(i) / Fps;
				World.Player->Stamina = 100.f;
				World.Player->AddMovementInput(FRotator(0.f, bCurve ? 60.f * T : 0.f, 0.f).Vector(), 1.f);
				World.Wrapper.TickTestWorld(1.f / Fps);
				const ASoccerBall::FTouch& Touch = World.Ball->GetTouch();
				const bool bNew = Touch.Time != Last && World.Ball->IsRollingFree();
				Last = Touch.Time;
				for (const TCHAR* Toe : { TEXT("ball_l"), TEXT("ball_r") }) { const float In = SoccerPitch::BallRestZ - float(FVector::Dist(Body->GetBoneLocation(Toe), World.Ball->GetActorLocation())); if (In > Deepest) { Deepest = In; DeepAt = T; } }
				if (T < 1.5f) { continue; } // off the mark
				++Frames;
				Free += World.Ball->IsRollingFree();
				Furthest = FMath::Max(Furthest, float(FVector::Dist2D(World.Ball->GetActorLocation(), World.Player->GetActorLocation())));
				if (bNew)
				{
					const float Gap = FVector::Dist(Body->GetBoneLocation(Touch.bRight ? TEXT("ball_r") : TEXT("ball_l")), World.Ball->GetActorLocation()) - SoccerPitch::BallRestZ;
					if (Touch.bFoot) { ++Feet[Touch.bRight]; Worst = FMath::Max(Worst, Gap); } else { ++Clock; }
				}
			}
			const int32 All = Feet[0] + Feet[1] + Clock;
			const FString Name = FString::Printf(TEXT("%s, %s, %d fps: "), *Case, bCurve ? TEXT("curve") : TEXT("straight"), Fps);
			AddInfo(Name + FString::Printf(TEXT("left %d, right %d, by the clock %d, toe at most %.1f cm off, free %d of %d frames, ball at most %.0f cm away, toe at most %.1f cm into it (at %.2f s)"), Feet[0], Feet[1], Clock, Worst, Free, Frames, Furthest, Deepest, DeepAt));
			TestTrue(Name + TEXT("he keeps the ball"), World.Player->HasBall());
			TestTrue(Name + TEXT("he plays it"), All >= 4);
			TestTrue(Name + TEXT("a foot does it, not the clock"), Clock * 10 <= All);
			TestTrue(Name + TEXT("the toe is at the ball"), Worst < 10.f);
			TestTrue(Name + TEXT("both feet"), FMath::Min(Feet[0], Feet[1]) * 4 >= All);
			TestTrue(Name + TEXT("it rolls free in between"), Free * 10 >= Frames * 9);
			TestTrue(Name + TEXT("it stays near him"), Furthest < 130.f);
			TestTrue(Name + TEXT("no foot sinks into it, from the first step on"), Deepest < 6.f);
		}
	}
	return true;
}

#endif
