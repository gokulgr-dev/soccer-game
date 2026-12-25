#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/SoccerCombatComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Referee/SoccerReferee.h"
#include "Rules/SoccerSetPieceComponent.h"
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
	enum class EFreeKickCase : uint8 { Idle, TakerGone, Restart, SecondFoul, RedNone, RedArgue, RedShove, RedHuman, BodyOnCardSpot, Shoot };

	/** The nearest outfielder of Team to Spot. */
	ASoccerCharacter* PickOutfielder(UWorld* World, ETeam Team, const FVector& Spot, const ASoccerCharacter* Not = nullptr)
	{
		ASoccerCharacter* Best = nullptr;
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			if (!It->bIsReferee && It->Team == Team && It->FormationRole != EFormationRole::Keeper && *It != Not
				&& (!Best || FVector::Dist2D(It->GetActorLocation(), Spot) < FVector::Dist2D(Best->GetActorLocation(), Spot)))
			{
				Best = *It;
			}
		}
		return Best;
	}
}

// A whole free kick in a match world, whatever goes wrong on the way: play is on again, the ball is live and nobody is still being steered.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFreeKickWorldTest, "SoccerGame.SetPiece.World", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFreeKickWorldTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 1.f / 30.f;
	const TPair<EFreeKickCase, const TCHAR*> Cases[] = {
		{ EFreeKickCase::Idle, TEXT("nobody presses anything") }, { EFreeKickCase::TakerGone, TEXT("the taker disappears while aiming") },
		{ EFreeKickCase::Restart, TEXT("the match restarts during the stoppage") }, { EFreeKickCase::SecondFoul, TEXT("a second foul while the ball is in flight") },
		{ EFreeKickCase::RedNone, TEXT("red card, walks off") }, { EFreeKickCase::RedArgue, TEXT("red card, argues") }, { EFreeKickCase::RedShove, TEXT("red card, shoves") },
		{ EFreeKickCase::RedHuman, TEXT("red card for the human") }, { EFreeKickCase::BodyOnCardSpot, TEXT("someone lies on the referee's card spot") },
		{ EFreeKickCase::Shoot, TEXT("the human shoots") } };
	for (const TPair<EFreeKickCase, const TCHAR*>& Case : Cases)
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
		World->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(0.f, 0.f, SoccerPitch::BallRestZ)));
		for (const float Side : { 1.f, -1.f })
		{
			World->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(Side * SoccerPitch::HalfLength, 0.f, 0.f)))->ScoringTeam = Side > 0.f ? ETeam::Cat : ETeam::Duck;
		}
		ASoccerGameMode* Mode = Wrapper.BeginPlayInTestWorld() ? World->GetAuthGameMode<ASoccerGameMode>() : nullptr;
		const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
		ASoccerReferee* Referee = TActorIterator<ASoccerReferee>(World) ? *TActorIterator<ASoccerReferee>(World) : nullptr;
		ASoccerCharacter* Cat = PickOutfielder(World, ETeam::Cat, FVector::ZeroVector);
		if (!TestTrue(Name + TEXT("a match starts with both teams and a referee"), Mode && GS && Referee && Cat && PickOutfielder(World, ETeam::Duck, FVector::ZeroVector)))
		{
			Wrapper.ForwardErrorMessages(this);
			continue;
		}
		ASoccerPlayerController* PC = World->SpawnActor<ASoccerPlayerController>();
		PC->SetAsLocalPlayerController(); // there is no ULocalPlayer in a test world
		PC->PlayerCameraManager->bUseClientSideCameraUpdates = false; // without one the fade would not run, either
		PC->Possess(Cat);
		for (TActorIterator<ASoccerAIController> It(World); It; ++It)
		{
			It->SetActorTickEnabled(false); // only the set piece moves players here, so what it leaves behind shows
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
		auto Playing = [GS]() { return GS->MatchPhase == EMatchPhase::Playing; };
		if (!TestTrue(Name + TEXT("kickoff"), RunUntil(10.f, Playing)))
		{
			continue;
		}

		const bool bRed = Case.Key >= EFreeKickCase::RedNone && Case.Key <= EFreeKickCase::RedHuman;
		const bool bCatFouls = Case.Key == EFreeKickCase::RedHuman;
		const FVector Spot(1400.f, 500.f, 0.f);
		FFoulCall Call;
		Call.Spot = USoccerFoulRules::ComputeFreeKickSpot(Spot);
		Call.FouledTeam = bCatFouls ? ETeam::Duck : ETeam::Cat;
		Call.Card = bRed ? ECardType::Red : (Case.Key == EFreeKickCase::BodyOnCardSpot ? ECardType::Yellow : ECardType::None);
		ASoccerCharacter* Offender = bCatFouls ? Cat : PickOutfielder(World, ASoccerGameMode::OtherTeam(Call.FouledTeam), Spot);
		ASoccerCharacter* Victim = PickOutfielder(World, Call.FouledTeam, Spot, Cat);
		Call.Offender = Offender;
		Call.Victim = Victim;
		Offender->SetActorLocation(FVector(Spot.X, Spot.Y, Offender->GetActorLocation().Z));
		Referee->SetActorLocation(FVector(Spot.X, Spot.Y - 1000.f, Referee->GetActorLocation().Z));
		if (Case.Key == EFreeKickCase::RedNone)  { Mode->Confrontation->SetDebugChoice(EConfrontationChoice::None); }
		if (Case.Key == EFreeKickCase::RedArgue) { Mode->Confrontation->SetDebugChoice(EConfrontationChoice::Argue); }
		if (Case.Key == EFreeKickCase::RedShove) { Mode->Confrontation->SetDebugChoice(EConfrontationChoice::Shove); }
		if (Case.Key == EFreeKickCase::BodyOnCardSpot)
		{
			const FVector CardSpot = ASoccerReferee::ComputeCardSpot(Offender->GetActorLocation(), Referee->ApproachDistance);
			Victim->SetActorLocation(FVector(CardSpot.X, CardSpot.Y, Victim->GetActorLocation().Z));
			Victim->Combat->DownTimeRange = FVector2f(12.f, 12.f);
			Victim->Combat->ReceiveHit(nullptr);
		}
		Mode->BeginFoulStoppage(Call);
		TestTrue(Name + TEXT("play is stopped"), GS->MatchPhase == EMatchPhase::Stoppage && Mode->SetPiece->IsDriving());

		if (Case.Key == EFreeKickCase::TakerGone || Case.Key == EFreeKickCase::Restart)
		{
			TestTrue(Name + TEXT("a taker is on the ball"), RunUntil(15.f, [Mode]() { return Mode->SetPiece->IsHumanAiming(); }));
			if (Case.Key == EFreeKickCase::Restart) { Mode->SoccerDebugMatch(TEXT("60")); }
			else if (ASoccerCharacter* Taker = Mode->SetPiece->GetTaker()) { Taker->Destroy(); }
			Wrapper.TickTestWorld(Dt);
		}
		if (Case.Key == EFreeKickCase::Shoot && TestTrue(Name + TEXT("the human aims"), RunUntil(15.f, [Mode]() { return Mode->SetPiece->IsHumanAiming(); })))
		{
			Mode->SetPiece->TurnAim(45.f); // from the far corner to well wide of the near one: a shot still goes for the nearest corner, and so must the marker
			const FVector Along = Mode->SetPiece->GetMarkerDirection(0.f), Marked = Mode->SetPiece->GetMarkerDirection(0.7f);
			TestTrue(Name + TEXT("the kick is accepted"), Mode->SetPiece->RequestKick(true, 0.7f));
			RunUntil(5.f, Playing);
			const FVector Went = TActorIterator<ASoccerBall>(World)->GetVelocity().GetSafeNormal2D();
			const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Marked, Went), -1.0, 1.0)));
			TestTrue(FString::Printf(TEXT("%sthe ball goes where the marker pointed (%.1f degrees off)"), *Name, Off), Off < 2.f);
			TestTrue(Name + TEXT("which is not where the aim pointed here"), FVector::DotProduct(Along, Marked) < 0.99f);
		}
		if (Case.Key == EFreeKickCase::BodyOnCardSpot)
		{
			float Seconds = 0.f;
			RunUntil(15.f, [&]() { Seconds += Dt; return Offender->CardState != ECardType::None; });
			TestTrue(FString::Printf(TEXT("%sthe card is up after %.1f s, long before the run-in times out"), *Name, Seconds), Seconds < 7.f);
		}
		if (bRed)
		{
			// Walking off: he looks where he goes. The first second is for the turn.
			float Walked = 0.f, Worst = 0.f;
			TWeakObjectPtr<ASoccerCharacter> Off = Offender;
			RunUntil(60.f, [&]()
			{
				if (!Off.IsValid()) { return true; }
				if (Off->CardState == ECardType::Red && !Referee->IsCarding() && Mode->Confrontation->IsActive() && Off->GetVelocity().Size2D() > 50.f)
				{
					Walked += Dt;
					if (Walked > 1.f)
					{
						Worst = FMath::Max(Worst, float(FMath::Abs(FMath::FindDeltaAngleDegrees(Off->GetActorRotation().Yaw, Off->GetVelocity().Rotation().Yaw))));
					}
				}
				return false;
			});
			TestFalse(Name + TEXT("he is sent off"), Off.IsValid());
			TestTrue(FString::Printf(TEXT("%she walks off (%.1f s) facing where he goes (worst %.0f degrees off)"), *Name, Walked, Worst), Walked > 2.f && Worst < 30.f);
		}
		TestTrue(Name + TEXT("play is on again"), RunUntil(40.f, Playing));
		if (Case.Key == EFreeKickCase::SecondFoul)
		{
			FFoulCall Second;
			Second.Offender = Victim;
			Second.Spot = USoccerFoulRules::ComputeFreeKickSpot(FVector(-900.f, -600.f, 0.f));
			Second.FouledTeam = ETeam::Duck;
			Mode->BeginFoulStoppage(Second);
			TestTrue(Name + TEXT("it stops play again"), GS->MatchPhase == EMatchPhase::Stoppage && Mode->SetPiece->IsDriving());
			TestTrue(Name + TEXT("and play is on again after that one, too"), RunUntil(40.f, Playing));
		}

		TestTrue(Name + TEXT("phase Playing"), Playing());
		TestFalse(Name + TEXT("the set piece steers nobody"), Mode->SetPiece->IsDriving());
		TestFalse(Name + TEXT("the ball is live"), TActorIterator<ASoccerBall>(World)->IsDead());
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			if (!It->bIsReferee)
			{
				TestTrue(Name + It->GetName() + TEXT(" turns with his run again"), It->GetCharacterMovement()->bOrientRotationToMovement);
			}
		}
		const APlayerCameraManager* Camera = PC->PlayerCameraManager;
		TestFalse(Name + TEXT("the screen is not left black"), Camera && Camera->bEnableFading && Camera->FadeAmount > 0.01f);
	}
	return true;
}

#endif
