#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerPlayerController.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	enum class ESwitchCase : uint8 { KeeperCollects, OldPassTarget, SwitchedAway, HumanKickoff, Presses };
}

// Who the player controls in a real match world. The AI is parked, so only the switching rules move control.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSwitchWorldTest, "SoccerGame.Controls.SwitchWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSwitchWorldTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 1.f / 30.f;
	const TPair<ESwitchCase, const TCHAR*> Cases[] = {
		{ ESwitchCase::KeeperCollects, TEXT("keeper collects") }, { ESwitchCase::OldPassTarget, TEXT("tackle won with an old pass target") },
		{ ESwitchCase::SwitchedAway, TEXT("switched away from the ball") }, { ESwitchCase::HumanKickoff, TEXT("human kickoff") }, { ESwitchCase::Presses, TEXT("repeated presses") } };
	for (const TPair<ESwitchCase, const TCHAR*>& Case : Cases)
	{
		const FString Name = FString::Printf(TEXT("%s: "), Case.Value);
		FTestWorldWrapper Wrapper;
		if (!TestTrue(Name + TEXT("world is created"), Wrapper.CreateTestWorld(EWorldType::Game)))
		{
			continue;
		}
		UWorld* World = Wrapper.GetTestWorld();
		AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>();
		Floor->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->SetActorTransform(FTransform(FQuat::Identity, FVector(0.f, 0.f, -50.f), FVector(120.f, 100.f, 1.f)));
		ASoccerBall* Ball = World->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(0.f, 0.f, SoccerPitch::BallRestZ)));
		for (const float Side : { 1.f, -1.f })
		{
			World->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(Side * SoccerPitch::HalfLength, 0.f, 0.f)))->ScoringTeam = Side > 0.f ? ETeam::Cat : ETeam::Duck;
		}
		ASoccerGameMode* Mode = Wrapper.BeginPlayInTestWorld() ? World->GetAuthGameMode<ASoccerGameMode>() : nullptr;
		const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
		TArray<ASoccerCharacter*> Cats, Ducks; // outfielders
		ASoccerCharacter* Keeper = nullptr;
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			if (It->bIsReferee) { continue; }
			if (It->FormationRole != EFormationRole::Keeper) { (It->Team == ETeam::Cat ? Cats : Ducks).Add(*It); }
			else if (It->Team == ETeam::Cat) { Keeper = *It; }
		}
		if (!TestTrue(Name + TEXT("a match starts with both teams"), Mode && GS && Keeper && Cats.Num() == 4 && Ducks.Num() == 4))
		{
			Wrapper.ForwardErrorMessages(this);
			continue;
		}
		Cats.Sort([](const ASoccerCharacter& A, const ASoccerCharacter& B) { return A.GetActorLocation().SizeSquared2D() < B.GetActorLocation().SizeSquared2D(); });
		ASoccerPlayerController* PC = World->SpawnActor<ASoccerPlayerController>();
		PC->SetAsLocalPlayerController(); // there is no ULocalPlayer in a test world
		PC->Possess(Cats[0]); // the kickoff taker
		for (TActorIterator<ASoccerAIController> It(World); It; ++It)
		{
			It->SetActorTickEnabled(false);
		}
		auto RunUntil = [&Wrapper](float Seconds, TFunctionRef<bool()> Until)
		{
			for (float T = 0.f; T < Seconds; T += Dt)
			{
				if (Until()) { return true; }
				Wrapper.TickTestWorld(Dt);
			}
			return Until();
		};
		auto Run = [&RunUntil](float Seconds) { RunUntil(Seconds, []() { return false; }); };
		auto Leaves = [&RunUntil, PC](float Seconds) { const APawn* Mine = PC->GetPawn(); return RunUntil(Seconds, [PC, Mine]() { return PC->GetPawn() != Mine; }); };
		auto Put = [](ASoccerCharacter* Who, float X, float Y) { Who->SetActorLocation(FVector(X, Y, Who->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics); };
		auto Give = [Ball](ASoccerCharacter* Who)
		{
			Ball->Release();
			Ball->SetActorLocation(Who->GetActorLocation() + Who->GetActorForwardVector() * 80.f - FVector(0.f, 0.f, 60.f), false, nullptr, ETeleportType::TeleportPhysics);
			Ball->AttachToDribbler(Who);
		};
		TestFalse(Name + TEXT("the button waits for the whistle"), PC->SwitchPlayer());
		if (!TestTrue(Name + TEXT("kickoff"), RunUntil(10.f, [GS]() { return GS->MatchPhase == EMatchPhase::Playing; })))
		{
			continue;
		}

		if (Case.Key == ESwitchCase::HumanKickoff)
		{
			TestTrue(Name + TEXT("the player takes it"), Cats[0]->HasBall() && Mode->KickoffTaker == Cats[0]);
			Run(0.2f);
			TestTrue(Name + TEXT("he passes"), Cats[0]->Pass(Cats[1]->GetActorLocation() - Cats[0]->GetActorLocation()));
			TestTrue(Name + TEXT("the ball leaves"), RunUntil(2.f, [&Cats]() { return !Cats[0]->HasBall(); }));
			TestFalse(Name + TEXT("nobody is the taker any more"), Mode->KickoffTaker.IsValid());
			TestTrue(Name + TEXT("control follows the pass"), RunUntil(1.f, [PC, &Cats]() { return PC->GetPawn() == Cats[1]; }));
			continue;
		}

		// Everyone out of the way, on known spots, past the time control stays put after a kickoff.
		for (int32 i = 0; i < 4; ++i)
		{
			Put(Cats[i], 800.f + 300.f * i, 600.f * i - 900.f);
			Put(Ducks[i], 2500.f, 400.f * i - 600.f);
		}
		Give(Ducks[0]);
		Run(4.5f);

		switch (Case.Key)
		{
		case ESwitchCase::KeeperCollects:
			Give(Keeper);
			TestFalse(Name + TEXT("control never goes to the keeper by itself"), Leaves(7.f));
			TestTrue(Name + TEXT("he clears it"), Keeper->Pass(FVector(1.f, 0.f, 0.f)) && Keeper->IsKickPending());
			Run(0.1f);
			TestTrue(Name + TEXT("the button does not offer a keeper who is kicking"), Keeper->IsKickPending() && PC->GetSwitchTarget() != Keeper);
			break;

		case ESwitchCase::OldPassTarget:
		{
			ASoccerCharacter* Me = Cats[0];
			PC->SwitchTo(Me);
			Put(Me, 0.f, 0.f);
			Put(Cats[1], 900.f, 0.f);
			Me->SetActorRotation(FRotator::ZeroRotator);
			Give(Me);
			TestTrue(Name + TEXT("a pass"), Me->Pass(FVector(1.f, 0.f, 0.f)));
			TestTrue(Name + TEXT("control follows it"), RunUntil(4.f, [PC, &Cats]() { return PC->GetPawn() == Cats[1]; }));
			// Another team-mate steps in and takes that pass.
			Give(Cats[2]);
			TestTrue(Name + TEXT("a third man picks the pass up on its way: control goes to him"), RunUntil(4.f, [PC, &Cats]() { return PC->GetPawn() == Cats[2]; }));
			// Later on his passer wins the ball back from a Duck: nobody has passed it this time.
			PC->SwitchTo(Me);
			Put(Me, 0.f, 0.f);
			Put(Cats[1], 1500.f, 1200.f);
			Put(Ducks[0], 190.f, 0.f);
			Ducks[0]->SetActorRotation(FRotator(0.f, 180.f, 0.f));
			Me->SetActorRotation(FRotator::ZeroRotator);
			Give(Ducks[0]);
			Run(2.5f);
			TestTrue(Name + TEXT("still his man, and he tackles"), PC->GetPawn() == Me && Me->Tackle());
			TestTrue(Name + TEXT("he wins it"), RunUntil(0.5f, [&Ducks]() { return !Ducks[0]->HasBall(); }));
			TestFalse(Name + TEXT("control stays with the man who won it"), Leaves(1.f));
			Put(Me, 0.f, 0.f);
			Give(Me);
			Run(0.2f);
			Ball->Release(); // the dribble breaks and the ball runs loose, away from the old receiver
			Ball->Mesh->SetPhysicsLinearVelocity(FVector(0.f, -900.f, 0.f));
			TestFalse(Name + TEXT("nor does it go to him when the dribble breaks"), Leaves(0.7f));
			break;
		}

		case ESwitchCase::SwitchedAway:
		{
			PC->SwitchTo(Cats[0]);
			Give(Cats[0]);
			Run(0.5f);
			TestTrue(Name + TEXT("the player leaves the man on the ball"), PC->SwitchPlayer() && PC->GetPawn() != Cats[0]);
			TestFalse(Name + TEXT("and is not pulled back"), Leaves(6.f));
			ASoccerCharacter* Other = Cats[1] == PC->GetPawn() ? Cats[2] : Cats[1];
			Give(Other);
			TestFalse(Name + TEXT("nor along with a pass between team-mates"), Leaves(3.f));
			Give(Ducks[0]);
			Run(0.2f);
			Give(Other);
			TestTrue(Name + TEXT("a team-mate who wins it back is followed"), RunUntil(1.f, [PC, Other]() { return PC->GetPawn() == Other; }));
			break;
		}

		case ESwitchCase::Presses:
		{
			TSet<const APawn*> Seen = { PC->GetPawn() };
			for (int32 Press = 1; Press <= 3; ++Press)
			{
				const ASoccerCharacter* Shown = PC->GetSwitchTarget();
				TestTrue(FString::Printf(TEXT("%spress %d gives the man with the marker"), *Name, Press), PC->SwitchPlayer() && PC->GetPawn() == Shown);
				TestTrue(FString::Printf(TEXT("%spress %d: the marker has moved on"), *Name, Press), PC->GetSwitchTarget() && PC->GetSwitchTarget() != PC->GetPawn());
				TestFalse(FString::Printf(TEXT("%spress %d goes to a new man"), *Name, Press), Seen.Contains(PC->GetPawn()));
				Seen.Add(PC->GetPawn());
				Run(0.3f);
			}
			TestTrue(Name + TEXT("a fourth press starts again"), PC->SwitchPlayer() && Seen.Contains(PC->GetPawn()));
			TestFalse(Name + TEXT("never the keeper"), Seen.Contains(Keeper));
			break;
		}
		default:
			break;
		}
	}
	return true;
}

#endif
