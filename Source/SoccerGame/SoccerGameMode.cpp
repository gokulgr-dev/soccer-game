#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerCharacter.h"
#include "SoccerBall.h"
#include "SoccerPlayerController.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "TimerManager.h"
#include "Engine/World.h"

ASoccerGameMode::ASoccerGameMode()
{
	GameStateClass = ASoccerGameState::StaticClass();
	PlayerControllerClass = ASoccerPlayerController::StaticClass();
}

void ASoccerGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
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
