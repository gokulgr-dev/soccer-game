#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerCharacter.h"
#include "SoccerBall.h"
#include "SoccerPlayerController.h"
#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/World.h"

ASoccerGameMode::ASoccerGameMode()
{
	GameStateClass = ASoccerGameState::StaticClass();
	PlayerControllerClass = ASoccerPlayerController::StaticClass();

	static ConstructorHelpers::FClassFinder<ASoccerCharacter> Cat(TEXT("/Game/Characters/Player/BP_Cat_Player"));
	static ConstructorHelpers::FClassFinder<ASoccerCharacter> Duck(TEXT("/Game/Characters/Player/BP_Duck_Player"));
	static ConstructorHelpers::FObjectFinder<USoccerFormation> Slots(TEXT("/Game/Gameplay/AI/DA_Formation_2_2"));
	Formation = Slots.Object;
	CatClass = Cat.Class;
	DuckClass = Duck.Class;
}

void ASoccerGameMode::SpawnTeams()
{
	if (bTeamsSpawned)
	{
		return;
	}
	bTeamsSpawned = true;
	UWorld* World = GetWorld();
	TActorIterator<ASoccerBall> Ball(World);
	if (!World || !Ball)
	{
		return; // test maps with no ball keep their hand-placed characters (same rule as the player pick)
	}
	const USoccerFormation* Slots = Formation && Formation->Slots.Num() ? Formation.Get() : GetDefault<USoccerFormation>();
	for (const ETeam Team : { ETeam::Cat, ETeam::Duck })
	{
		const TSubclassOf<ASoccerCharacter> Class = Team == ETeam::Cat ? CatClass : DuckClass;
		if (!Class)
		{
			UE_LOG(LogTemp, Warning, TEXT("SoccerGameMode: no character class for team %d, not spawning it"), static_cast<int32>(Team));
			continue;
		}
		for (const FFormationSlot& Slot : Slots->Slots)
		{
			const FVector Home = USoccerFormation::SlotToWorld(Slot, Team, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 92.f); // capsule half height + 2 cm
			const FTransform At(FRotator(0.f, Team == ETeam::Cat ? 0.f : 180.f, 0.f), Home);
			ASoccerCharacter* Character = World->SpawnActorDeferred<ASoccerCharacter>(Class, At, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (!Character)
			{
				continue;
			}
			Character->Team = Team;
			Character->FormationRole = Slot.Role;
			Character->HomeLocation = Home;
			Character->AIControllerClass = ASoccerAIController::StaticClass();
			Character->AutoPossessAI = EAutoPossessAI::Disabled;
			Character->FinishSpawning(At);
			Character->SpawnDefaultController();
		}
	}
}

void ASoccerGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	SpawnTeams();
	TActorIterator<ASoccerBall> Ball(GetWorld());
	ASoccerCharacter* Pick = nullptr;
	if (Ball && NewPlayer)
	{
		// shortcut: single player, always the Cats. Team choice comes with the menu flow.
		float Best = TNumericLimits<float>::Max();
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Ball->GetActorLocation());
			if (It->Team == ETeam::Cat && Dist < Best)
			{
				Best = Dist;
				Pick = *It;
			}
		}
	}
	if (!Pick)
	{
		Super::HandleStartingNewPlayer_Implementation(NewPlayer);
		return;
	}
	NewPlayer->Possess(Pick);
	UE_LOG(LogTemp, Display, TEXT("SoccerGameMode: player controls %s"), *Pick->GetName());
}

ASoccerGameState* ASoccerGameMode::GetSoccerState() const
{
	return GetGameState<ASoccerGameState>();
}

void ASoccerGameMode::StartPlay()
{
	SpawnTeams(); // no-op when the first player already triggered it
	Super::StartPlay();

	ASoccerGameState* GS = GetSoccerState();
	if (!GS)
	{
		return;
	}
	// shortcut: one half, straight from Kickoff to Playing to FullTime. Halves, resets and the kickoff wait are SEN-108.
	GS->SetMatchPhase(EMatchPhase::Kickoff);
	GS->OnScoreChanged.Broadcast(GS->CatsScore, GS->DucksScore);
	GS->BroadcastMatchEvent(EMatchEvent::Kickoff, FVector::ZeroVector);
	GS->SetMatchTime(HalfLengthSeconds);
	GS->SetMatchPhase(EMatchPhase::Playing);
	GetWorldTimerManager().SetTimer(ClockTimer, this, &ASoccerGameMode::TickMatchClock, 1.f, true);
}

void ASoccerGameMode::TickMatchClock()
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		return;
	}
	GS->SetMatchTime(GS->MatchTime - 1.f);
	if (GS->MatchTime <= 0.f)
	{
		GetWorldTimerManager().ClearTimer(ClockTimer);
		GS->BroadcastMatchEvent(EMatchEvent::Whistle, FVector::ZeroVector);
		GS->SetMatchPhase(EMatchPhase::FullTime);
	}
}

void ASoccerGameMode::OnGoalScored(ETeam Team, FVector Location)
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		return; // ignore the ball rolling around in the net after a goal or after the whistle
	}
	GS->AddGoal(Team);
	GS->BroadcastMatchEvent(EMatchEvent::Goal, Location);
	GS->SetMatchPhase(EMatchPhase::Kickoff); // SEN-108 resets the ball and returns to Playing
}

void ASoccerGameMode::SoccerDebugAIMatch()
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS)
	{
		return;
	}
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (!Cast<ASoccerAIController>(It->GetController()))
		{
			if (AController* Old = It->GetController())
			{
				Old->UnPossess();
			}
			It->SpawnDefaultController();
		}
	}
	AIMatchStart = GetWorld()->GetTimeSeconds();
	FirstGoalTime = -1.f;
	ClumpedSamples = 0;
	GS->OnMatchEvent.RemoveDynamic(this, &ASoccerGameMode::OnAIMatchEvent);
	GS->OnMatchEvent.AddDynamic(this, &ASoccerGameMode::OnAIMatchEvent);
	GetWorldTimerManager().SetTimer(AIMatchTimer, this, &ASoccerGameMode::ReportAIMatch, 5.f, true);
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugAIMatch: started, all characters on AI"));
}

void ASoccerGameMode::OnAIMatchEvent(EMatchEvent Event, FVector Location)
{
	if (Event != EMatchEvent::Goal)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds() - AIMatchStart;
	if (FirstGoalTime < 0.f)
	{
		FirstGoalTime = Now;
	}
	UE_LOG(LogTemp, Display, TEXT("AIMatch: GOAL at %.1fs"), Now);
	FTimerHandle Reset;
	GetWorldTimerManager().SetTimer(Reset, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		for (TActorIterator<ASoccerBall> It(GetWorld()); It; ++It)
		{
			It->Release();
			It->SetActorLocation(FVector(0.f, 0.f, 11.f), false, nullptr, ETeleportType::TeleportPhysics);
			It->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
			It->Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		}
		if (ASoccerGameState* GS = GetSoccerState())
		{
			GS->SetMatchPhase(EMatchPhase::Playing);
		}
	}), 2.f, false);
}

void ASoccerGameMode::ReportAIMatch()
{
	TArray<FVector> Spots;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		Spots.Add(It->GetActorLocation());
	}
	// A clump = someone with two or more others inside 1.5 m. Two samples in a row (10 s) is "stuck".
	bool bClumped = false;
	for (const FVector& A : Spots)
	{
		int32 Near = 0;
		for (const FVector& B : Spots)
		{
			Near += FVector::Dist2D(A, B) < 150.f;
		}
		bClumped |= Near >= 3; // includes itself
	}
	ClumpedSamples = bClumped ? ClumpedSamples + 1 : 0;
	const TActorIterator<ASoccerBall> Ball(GetWorld());
	const float BallX = Ball ? Ball->GetActorLocation().X : 0.f;
	const ASoccerGameState* GS = GetSoccerState();
	UE_LOG(LogTemp, Display, TEXT("AIMatch t=%.0fs score %d-%d firstGoal=%.1fs ballX=%.0f carrier=%s clumped=%d%s"),
		GetWorld()->GetTimeSeconds() - AIMatchStart, GS ? GS->CatsScore : 0, GS ? GS->DucksScore : 0, FirstGoalTime, BallX, Ball && Ball->Dribbler ? *Ball->Dribbler->GetName() : TEXT("-"),
		ClumpedSamples, ClumpedSamples >= 2 ? TEXT(" STUCK CLUMP") : TEXT(""));
}

void ASoccerGameMode::SoccerDebugEvents()
{
	if (ASoccerGameState* GS = GetSoccerState())
	{
		GS->FireDebugEvents();
	}
}

void ASoccerGameMode::SoccerDebugMontage(const FString& Which)
{
	const bool bBarge = Which.Equals(TEXT("Barge"), ESearchCase::IgnoreCase);
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		UAnimMontage* Montage = bBarge ? It->BargeMontage : It->CelebrationMontage;
		const float Length = It->PlaySoccerMontage(Montage);
		UE_LOG(LogTemp, Display, TEXT("SoccerDebugMontage %s on %s: %s"), *Which, *It->GetName(),
			Length > 0.f ? *FString::Printf(TEXT("%.2fs"), Length) : TEXT("FAILED (no montage set or wrong slot)"));
	}
}

void ASoccerGameMode::SoccerDebugRun()
{
	// One target for everyone (from the first character), so mixed states all switch the same way.
	TActorIterator<ASoccerCharacter> First(GetWorld());
	const bool bOn = !(First && First->IsDebugRunning());
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetDebugRun(bOn);
		UE_LOG(LogTemp, Display, TEXT("SoccerDebugRun %s: %s"), *It->GetName(), bOn ? TEXT("on") : TEXT("off"));
	}
}

void ASoccerGameMode::SoccerDebugDemo(const FString& Option)
{
	bDebugDemoOn = !bDebugDemoOn; // one target for everyone, so switching from F7's run turns the demo on for all
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetDebugRun(bDebugDemoOn, true);
		UE_LOG(LogTemp, Display, TEXT("SoccerDebugDemo %s: %s"), *It->GetName(), bDebugDemoOn ? TEXT("on") : TEXT("off"));
	}
	GetWorldTimerManager().ClearTimer(DebugShotTimer);
	if (bDebugDemoOn && Option.Equals(TEXT("shots"), ESearchCase::IgnoreCase))
	{
		DebugShotIndex = 0;
		// Weak lambda: dropped with the GameMode on a map change instead of calling into a freed object.
		GetWorldTimerManager().SetTimer(DebugShotTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SEN100_%02d"), DebugShotIndex++), false, false);
			if (DebugShotIndex >= 34) // two 16 s demo loops
			{
				GetWorldTimerManager().ClearTimer(DebugShotTimer);
			}
		}), 1.f, true, 0.5f);
	}
}
