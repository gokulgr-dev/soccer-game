#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/SoccerCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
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
	enum class EFreeKickCase : uint8 { Idle, AILive, TakerGone, Restart, RestartInDip, SecondFoul, RedNone, RedArgue, RedShove, RedHuman, BodyOnCardSpot, Shoot };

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
		{ EFreeKickCase::Idle, TEXT("nobody presses anything") }, { EFreeKickCase::AILive, TEXT("the AI thinks for itself meanwhile") }, { EFreeKickCase::TakerGone, TEXT("the taker disappears while aiming") },
		{ EFreeKickCase::Restart, TEXT("the match restarts during the stoppage") }, { EFreeKickCase::RestartInDip, TEXT("the match restarts while the screen is black") }, { EFreeKickCase::SecondFoul, TEXT("a second foul while the ball is in flight") },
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
			It->SetActorTickEnabled(Case.Key == EFreeKickCase::AILive); // elsewhere only the set piece moves players, so what it leaves behind shows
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
		const ASoccerBall* Ball = *TActorIterator<ASoccerBall>(World);
		const APlayerCameraManager* Camera = PC->PlayerCameraManager;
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
		if (Case.Key == EFreeKickCase::Idle)
		{
			TestTrue(Name + TEXT("the player leaves the man on the ball just before the foul"), PC->SwitchPlayer()); // from then on control does not follow the ball by itself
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
		// Seen from the spot, where it will cross the goal line: a curling shot starts off beside its aim. Short of the line: the way it goes now.
		auto Comes = [&]()
		{
			const FVector At = Ball->GetActorLocation(), Velocity = Ball->GetVelocity();
			const float End = Velocity.X > 0.f ? 1.f : -1.f;
			const SoccerKeeper::FCrossing Line = SoccerKeeper::PredictCrossing(At, Velocity, FVector(End * SoccerPitch::HalfLength, 0.f, 0.f), FVector(-End, 0.f, 0.f),
				Ball->Mesh->GetLinearDamping(), -World->GetGravityZ(), 3.f, Ball->GetCurl());
			return Line.bCrosses ? (Line.Point - USoccerFoulRules::ComputeFreeKickSpot(Spot)).GetSafeNormal2D() : Velocity.GetSafeNormal2D();
		};
		if (Case.Key == EFreeKickCase::RestartInDip)
		{
			TestTrue(Name + TEXT("the screen goes black for the cut"), RunUntil(15.f, [Camera]() { return Camera->bEnableFading && Camera->FadeAmount > 0.5f; }));
			Mode->SoccerDebugMatch(TEXT("60"));
			Wrapper.TickTestWorld(Dt);
		}
		if ((Case.Key == EFreeKickCase::Idle || Case.Key == EFreeKickCase::AILive) && TestTrue(Name + TEXT("a taker waits for the human"), RunUntil(15.f, [Mode]() { return Mode->SetPiece->IsHumanAiming(); })))
		{
			const bool bAimsWide = Case.Key == EFreeKickCase::Idle; // the other case keeps the aim he is offered: a shot
			if (bAimsWide) { Mode->SetPiece->TurnAim(80.f); }
			if (ASoccerCharacter* Taker = Mode->SetPiece->GetTaker()) { Taker->ShotError.Scale = 0.f; } // the marker shows the aim, not the miss
			const FVector Aimed = Mode->SetPiece->GetMarkerDirection(bAimsWide ? 0.f : 0.7f);
			TMap<const ASoccerCharacter*, FVector> Stood;
			for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
			{
				if (!It->bIsReferee && *It != Mode->SetPiece->GetTaker()) { Stood.Add(*It, It->GetActorLocation()); }
			}
			float Worst = 0.f;
			RunUntil(20.f, [&]()
			{
				if (!Mode->SetPiece->IsHumanAiming()) { return true; }
				for (const TPair<const ASoccerCharacter*, FVector>& Man : Stood) { Worst = FMath::Max(Worst, float(FVector::Dist2D(Man.Key->GetActorLocation(), Man.Value))); }
				return false;
			});
			TestTrue(FString::Printf(TEXT("%severyone keeps his place until the kick (worst %.0f cm)"), *Name, Worst), Worst < 60.f);
			const ASoccerCharacter* Kicker = Mode->SetPiece->GetTaker();
			RunUntil(5.f, Playing);
			TestTrue(FString::Printf(TEXT("%sthe kick is taken for him (ball at %.0f cm/s)"), *Name, Ball->GetVelocity().Size()), Kicker && Ball->LastToucher.Get() == Kicker && Ball->GetVelocity().Size() > 300.f);
			const float AimOff = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Aimed, Comes()), -1.0, 1.0)));
			TestTrue(FString::Printf(TEXT("%sand it goes where he aimed (%.0f degrees off)"), *Name, AimOff), AimOff < (bAimsWide ? 45.f : 5.f)); // a pass bends to a team-mate
			if (bAimsWide)
			{
				auto Mine = [PC]() { return Cast<ASoccerCharacter>(PC->GetPawn()); };
				TestTrue(Name + TEXT("control follows his pass to the team-mate who gets it"), RunUntil(5.f, [&]() { return Mine() && Mine() != Kicker && Mine()->Team == ETeam::Cat && Mine()->HasBall(); }));
			}
		}
		if (Case.Key == EFreeKickCase::Shoot && TestTrue(Name + TEXT("the human aims"), RunUntil(15.f, [Mode]() { return Mode->SetPiece->IsHumanAiming(); })))
		{
			Mode->SetPiece->TurnAim(80.f); // from the far corner to well wide of the near one: a shot still goes for the nearest corner, and so must the marker
			const FVector Along = Mode->SetPiece->GetMarkerDirection(0.f), Marked = Mode->SetPiece->GetMarkerDirection(0.7f);
			if (ASoccerCharacter* Taker = Mode->SetPiece->GetTaker()) { Taker->ShotError.Scale = 0.f; } // the marker shows the aim, not the miss
			TestTrue(Name + TEXT("the kick is accepted"), Mode->SetPiece->RequestKick(true, 0.7f));
			RunUntil(5.f, Playing);
			const FVector Went = Ball->GetVelocity().GetSafeNormal2D();
			const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Marked, Comes()), -1.0, 1.0)));
			TestTrue(FString::Printf(TEXT("%sthe ball goes where the marker pointed (%.1f degrees off)"), *Name, Off), Off < 2.f);
			TestTrue(Name + TEXT("which is not where the aim pointed here"), FVector::DotProduct(Along, Marked) < 0.99f);
			const ASoccerCharacter* Kicker = Mode->SetPiece->GetTaker();
			const float Turned = Kicker ? FMath::Abs(FMath::FindDeltaAngleDegrees(Kicker->GetActorRotation().Yaw, Went.Rotation().Yaw)) : 180.f;
			const FVector ToBall = Kicker ? (USoccerFoulRules::ComputeFreeKickSpot(Spot) - Kicker->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
			TestTrue(FString::Printf(TEXT("%she strikes it the way he faces (%.0f degrees off), from behind the ball"), *Name, Turned), Turned < 15.f && FVector::DotProduct(ToBall, Went) > 0.5f);
			// With the wall and the keeper out of its way it goes straight in: the goal moment takes over from the free kick, and hands the view back.
			int32 Ducks = 0;
			for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
			{
				if (!It->bIsReferee && It->Team == ETeam::Duck) { It->SetActorLocation(FVector(-300.f * ++Ducks, -1500.f, It->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics); }
			}
			const AActor* Behind = PC->GetViewTarget();
			const bool bIn = RunUntil(5.f, [Mode]() { return Mode->IsCelebrating(); });
			TestTrue(FString::Printf(TEXT("%sstraight in: the goal moment starts (ball at %s, with %s)"), *Name, *Ball->GetActorLocation().ToCompactString(), *GetNameSafe(Ball->Dribbler)), bIn);
			TestTrue(Name + TEXT("he is the scorer"), Kicker && Mode->LastScorer.Get() == Kicker);
			Wrapper.TickTestWorld(Dt);
			TestTrue(Name + TEXT("the goal camera is on and the set piece is over"), PC->GetViewTarget() != Behind && !Mode->SetPiece->IsDriving());
			TestTrue(Name + TEXT("the goal moment ends"), RunUntil(20.f, [Mode]() { return !Mode->IsCelebrating(); }));
			Wrapper.TickTestWorld(Dt);
			TestTrue(Name + TEXT("the view is back behind the player"), PC->GetViewTarget() == Behind);
		}
		if (Case.Key == EFreeKickCase::BodyOnCardSpot)
		{
			float Seconds = 0.f;
			RunUntil(15.f, [&]() { Seconds += Dt; return Offender->CardState != ECardType::None; });
			TestTrue(FString::Printf(TEXT("%sthe card is up after %.1f s, long before the run-in times out"), *Name, Seconds), Seconds < 7.f);
		}
		if (bRed)
		{
			// Walking off: he looks where he goes and his feet carry him. The first second is for the turn.
			float Walked = 0.f, Worst = 0.f, Ground = 0.f;
			TArray<float> Slides; // speed of his lower foot over the grass: a planted one stands still
			TMap<FName, FVector> Feet;
			TWeakObjectPtr<ASoccerCharacter> Off = Offender;
			Offender->GetBodyMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // nobody watches a test world
			Offender->GetBodyMesh()->bEnableUpdateRateOptimizations = false; // an unseen AI player poses every fourth frame only, and his feet would seem to glide in between
			TestTrue(Name + TEXT("he has feet to watch"), Offender->GetBodyMesh()->DoesSocketExist(TEXT("ball_l")) && Offender->GetBodyMesh()->DoesSocketExist(TEXT("ball_r")));
			RunUntil(60.f, [&]()
			{
				if (!Off.IsValid()) { return true; }
				if (Off->CardState == ECardType::Red && !Referee->IsCarding() && Mode->Confrontation->IsActive() && Off->GetVelocity().Size2D() > 50.f)
				{
					Walked += Dt;
					if (Walked > 1.f)
					{
						Worst = FMath::Max(Worst, float(FMath::Abs(FMath::FindDeltaAngleDegrees(Off->GetActorRotation().Yaw, Off->GetVelocity().Rotation().Yaw))));
						Ground = Off->GetVelocity().Size2D();
						const FVector Left = Off->GetBodyMesh()->GetBoneLocation(TEXT("ball_l")), Right = Off->GetBodyMesh()->GetBoneLocation(TEXT("ball_r"));
						const FName Lower = Left.Z < Right.Z ? TEXT("ball_l") : TEXT("ball_r");
						if (const FVector* Last = Feet.Find(Lower)) { Slides.Add(FVector::Dist2D(*Last, Left.Z < Right.Z ? Left : Right) / Dt); }
						Feet.Add(TEXT("ball_l"), Left);
						Feet.Add(TEXT("ball_r"), Right);
					}
				}
				return false;
			});
			TestFalse(Name + TEXT("he is sent off"), Off.IsValid());
			const ASoccerCharacter* Mine = Cast<ASoccerCharacter>(PC->GetPawn());
			TestTrue(Name + TEXT("the player has a Cat on the pitch, and not the keeper"), IsValid(Mine) && Mine->Team == ETeam::Cat && !Mine->bIsReferee && Mine->FormationRole != EFormationRole::Keeper);
			TestTrue(FString::Printf(TEXT("%she walks off (%.1f s) facing where he goes (worst %.0f degrees off)"), *Name, Walked, Worst), Walked > 2.f && Worst < 30.f);
			Slides.Sort();
			const float Slide = Slides.Num() ? Slides[Slides.Num() / 2] : Ground;
			TestTrue(FString::Printf(TEXT("%she steps instead of gliding (the lower foot slides at %.0f of %.0f cm/s)"), *Name, Slide, Ground), Slide < 0.4f * Ground);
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
		TestFalse(Name + TEXT("the ball is live"), Ball->IsDead());
		for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
		{
			if (!It->bIsReferee)
			{
				TestTrue(Name + It->GetName() + TEXT(" turns with his run again"), It->GetCharacterMovement()->bOrientRotationToMovement || Case.Key == EFreeKickCase::AILive); // a thinking AI may already be side-stepping
				TestFalse(Name + It->GetName() + TEXT(" is on his feet"), It->IsDowned());
				TestTrue(Name + It->GetName() + TEXT(" can move"), It->GetCharacterMovement()->MovementMode == MOVE_Walking);
			}
		}
		TestFalse(Name + TEXT("the screen is not left black"), Camera && Camera->bEnableFading && Camera->FadeAmount > 0.01f);
	}
	return true;
}

#endif
