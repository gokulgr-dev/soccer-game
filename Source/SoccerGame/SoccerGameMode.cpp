#include "SoccerGameMode.h"
#include "SoccerLighting.h"
#include "Replay/SoccerReplay.h"
#include "SoccerGameState.h"
#include "SoccerCharacter.h"
#include "SoccerBall.h"
#include "SoccerPlayerController.h"
#include "SoccerHUD.h"
#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "SoccerGoal.h"
#include "Camera/SoccerCrowdManager.h"
#include "Combat/SoccerCombatComponent.h"
#include "Referee/SoccerReferee.h"
#include "Rules/SoccerFoulComponent.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/World.h"
#include "RenderTimer.h"
#include "DynamicRHI.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "SoccerGameInstance.h"
#include "SoccerSaveGame.h"
#include "AI/SoccerAIController.h"
#include "GameFramework/PlayerState.h"

ASoccerGameMode::ASoccerGameMode()
{
	PrimaryActorTick.bCanEverTick = true; // out-of-bounds check
	GameStateClass = ASoccerGameState::StaticClass();
	PlayerControllerClass = ASoccerPlayerController::StaticClass();
	HUDClass = ASoccerHUD::StaticClass();

	static ConstructorHelpers::FClassFinder<ASoccerCharacter> Cat(TEXT("/Game/Characters/Player/BP_Cat_Player"));
	static ConstructorHelpers::FClassFinder<ASoccerCharacter> Duck(TEXT("/Game/Characters/Player/BP_Duck_Player"));
	static ConstructorHelpers::FObjectFinder<USoccerFormation> Slots(TEXT("/Game/Gameplay/AI/DA_Formation_2_2"));
	Formation = Slots.Object;
	CatClass = Cat.Class;
	DuckClass = Duck.Class;

	static ConstructorHelpers::FClassFinder<ASoccerReferee> Ref(TEXT("/Game/Characters/Referee/BP_Referee"));
	RefereeClass = Ref.Class;
	Fouls = CreateDefaultSubobject<USoccerFoulComponent>(TEXT("Fouls"));
	Confrontation = CreateDefaultSubobject<USoccerConfrontationComponent>(TEXT("Confrontation"));
	Replay = CreateDefaultSubobject<USoccerReplayComponent>(TEXT("Replay"));
	SetPiece = CreateDefaultSubobject<USoccerSetPieceComponent>(TEXT("SetPiece"));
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
	if (RefereeClass)
	{
		// On the -Y touchline to start with; from then on it trails the ball. No controller: the referee moves itself.
		const FTransform At(FRotator(0.f, 90.f, 0.f), FVector(0.f, -(SoccerPitch::HalfWidth - 300.f), 92.f));
		if (ASoccerReferee* Referee = World->SpawnActorDeferred<ASoccerReferee>(RefereeClass, At, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn))
		{
			Referee->AutoPossessAI = EAutoPossessAI::Disabled;
			Referee->FinishSpawning(At);
		}
	}
}

ASoccerReferee* ASoccerGameMode::FindReferee() const
{
	TActorIterator<ASoccerReferee> It(GetWorld());
	return It ? *It : nullptr;
}

void ASoccerGameMode::BeginFoulStoppage(const FFoulCall& Call)
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		return;
	}
	ActiveFoul = Call;
	GS->SetMatchPhase(EMatchPhase::Stoppage); // the clock, the AI and the controls all key off Playing
	SetPiece->Begin(Call, FindReferee(), FSimpleDelegate::CreateUObject(this, &ASoccerGameMode::EndFoulStoppage)); // the players walk to their places from here on
	// Whistle first: the crowd goes Idle on it, then boos the foul. The reverse order would cancel the boo.
	GS->BroadcastMatchEvent(EMatchEvent::Whistle, Call.Spot);
	GS->BroadcastMatchEvent(EMatchEvent::Foul, Call.Spot);
	UE_LOG(LogTemp, Display, TEXT("SoccerGameMode: foul by %s, card %d, free kick to the %s"), Call.Offender.IsValid() ? *Call.Offender->GetName() : TEXT("?"),
		static_cast<int32>(Call.Card), Call.FouledTeam == ETeam::Cat ? TEXT("Cats") : TEXT("Ducks"));

	const USoccerFoulRules& Rules = Fouls->GetRules();
	FTimerManager& Timers = GetWorldTimerManager();
	Timers.SetTimer(FoulTimer, this, &ASoccerGameMode::ResumeAfterFoul, Rules.MaxStoppageSeconds, false); // failsafe: the stoppage always ends
	if (Call.Card == ECardType::None)
	{
		ResumeAfterFoul();
		return;
	}
	if (ASoccerReferee* Referee = FindReferee(); Referee && Call.Offender.IsValid())
	{
		Referee->StartCardSequence(Call.Offender.Get(), Call.Card, FSimpleDelegate::CreateUObject(this, &ASoccerGameMode::AfterCardSequence));
		return;
	}
	Timers.SetTimer(FoulTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (ASoccerGameState* State = GetSoccerState())
		{
			State->ShowCard(ActiveFoul.Offender.Get(), ActiveFoul.Card);
		}
		GetWorldTimerManager().SetTimer(FoulTimer, this, &ASoccerGameMode::AfterCardSequence, FMath::Max(NoRefereeCardHold, 0.01f), false);
	}), FMath::Max(NoRefereeCardDelay, 0.01f), false);
}

void ASoccerGameMode::AfterCardSequence()
{
	const ASoccerGameState* GS = GetSoccerState();
	ASoccerCharacter* Offender = ActiveFoul.Offender.Get();
	if (GS && GS->MatchPhase == EMatchPhase::Stoppage && ActiveFoul.Card == ECardType::Red && Offender && Confrontation)
	{
		// The stoppage stays on until the player is off: the failsafe is re-armed to cover the window, the reaction and the walk.
		GetWorldTimerManager().SetTimer(FoulTimer, this, &ASoccerGameMode::ResumeAfterFoul, FMath::Max(Confrontation->MaxDuration(), Fouls->GetRules().MaxStoppageSeconds), false);
		Confrontation->Begin(Offender, FindReferee(), FSimpleDelegate::CreateUObject(this, &ASoccerGameMode::ResumeAfterFoul));
		return;
	}
	ResumeAfterFoul();
}

void ASoccerGameMode::ResumeAfterFoul()
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Stoppage)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(FoulTimer);
	if (Confrontation)
	{
		Confrontation->Abort(); // the failsafe fired mid-confrontation: send the player off now. A no-op when it is the one that called us
	}
	if (ASoccerReferee* Referee = FindReferee())
	{
		Referee->AbortCardSequence(); // a no-op when the referee is the one that called us
	}
	SetPiece->Ready();
	GetWorldTimerManager().SetTimer(FoulTimer, this, &ASoccerGameMode::EndFoulStoppage, SetPiece->MaxSeconds(), false); // every step has its own limit; this is for the unforeseen
}

void ASoccerGameMode::EndFoulStoppage()
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Stoppage)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(FoulTimer);
	if (SetPiece->IsDriving())
	{
		UE_LOG(LogTemp, Warning, TEXT("SoccerGameMode: the free kick hung, play goes on without it"));
		SetPiece->Stop();
	}
	Replay->Reset(); // everybody has been put in place for it: a replay must not run across that
	FoulGraceUntil = GetWorld()->GetTimeSeconds() + Fouls->GetRules().RestartGraceSeconds;
	GS->SetMatchPhase(EMatchPhase::Playing);
	int32 Cats = 0, Ducks = 0; // after a send-off a side is a player short
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->bIsReferee) { (It->Team == ETeam::Cat ? Cats : Ducks)++; }
	}
	UE_LOG(LogTemp, Display, TEXT("SoccerGameMode: play resumes with a free kick at (%.0f, %.0f), %d Cats v %d Ducks"), ActiveFoul.Spot.X, ActiveFoul.Spot.Y, Cats, Ducks);
}

void ASoccerGameMode::SoccerDebugConfront(const FString& Choice)
{
	TArray<FString> Parts; // "argue 8": the choice, then an optional delay in seconds (the match must be in play by then)
	Choice.ParseIntoArray(Parts, TEXT(" "), true);
	const FString Kind = Parts.Num() ? Parts[0].ToLower() : TEXT("argue");
	const FString Delay = Parts.Num() > 1 ? Parts[1] : TEXT("0");
	const FString Who = Parts.Num() > 2 ? Parts[2] : TEXT("");
	if (Kind == TEXT("argue"))      { Confrontation->SetDebugChoice(EConfrontationChoice::Argue); }
	else if (Kind == TEXT("shove")) { Confrontation->SetDebugChoice(EConfrontationChoice::Shove); }
	else if (Kind == TEXT("none"))  { Confrontation->SetDebugChoice(EConfrontationChoice::None); }
	else                            { Confrontation->ClearDebugChoice(); }
	SoccerDebugFoul(FString::Printf(TEXT("red %s %s"), *Delay, *Who));
}

void ASoccerGameMode::SoccerDebugFoul(const FString& Args)
{
	TArray<FString> Parts;
	Args.ParseIntoArray(Parts, TEXT(" "), true);
	const FString Kind = Parts.Num() ? Parts[0].ToLower() : TEXT("yellow");
	const float Delay = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 0.f;
	const bool bHuman = Parts.Num() > 2 && Parts[2].ToLower() == TEXT("human"); // the fouler is the player-controlled Cat, for the red-card window
	const ETeam By = Parts.Num() > 2 && Parts[2].ToLower() == TEXT("duck") ? ETeam::Duck : ETeam::Cat;
	const bool bAt = Parts.Num() > 4;
	const FVector At = bAt ? FVector(FCString::Atof(*Parts[3]), FCString::Atof(*Parts[4]), 0.f) : FVector::ZeroVector;
	auto Foul = [this, Kind, bHuman, By, bAt, At]()
	{
		const ASoccerBall* Ball = GetBall();
		ASoccerCharacter *Attacker = nullptr, *Victim = nullptr;
		float BestA = TNumericLimits<float>::Max();
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); Ball && It; ++It)
		{
			const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Ball->GetActorLocation());
			if (!It->bIsReferee && It->Team == By && (bHuman ? It->IsPlayerControlled() : Dist < BestA))
			{
				BestA = Dist;
				Attacker = *It;
			}
		}
		float BestV = TNumericLimits<float>::Max();
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); Attacker && It; ++It)
		{
			const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Attacker->GetActorLocation());
			if (!It->bIsReferee && It->Team != By && It->FormationRole != EFormationRole::Keeper && Dist < BestV)
			{
				BestV = Dist;
				Victim = *It;
			}
		}
		if (!Attacker || !Victim)
		{
			UE_LOG(LogTemp, Warning, TEXT("SoccerDebugFoul: needs a ball, a fouler and an outfield opponent"));
			return;
		}
		if (bAt) // before the whistle, so the free-kick probe does not count it
		{
			Victim->SetActorLocation(FVector(At.X, At.Y, Victim->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			Attacker->SetActorLocation(Victim->GetActorLocation() + FVector(0.f, 130.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		}
		const bool bPlain = Kind == TEXT("plain");
		const FFoulVerdict Verdict = Fouls->ReportTackle(Attacker, Victim, !bPlain, Kind == TEXT("red"), Kind == TEXT("yellow") || Kind == TEXT("red"), Kind == TEXT("stomp"));
		UE_LOG(LogTemp, Display, TEXT("SoccerDebugFoul %s: foul=%d card=%d"), *Kind, Verdict.bFoul, static_cast<int32>(Verdict.Card));
	};
	const ASoccerGameState* GS = GetSoccerState();
	if (Delay <= 0.f && GS && GS->MatchPhase == EMatchPhase::Playing)
	{
		Foul();
		return;
	}
	if (GS && GS->MatchPhase == EMatchPhase::FullTime)
	{
		return; // nobody left to foul
	}
	// Later, and if play is stopped by then (a goal, half time) as soon as it is on again.
	FTimerHandle Handle;
	const FString Rest = FString::JoinBy(TArrayView<FString>(Parts).RightChop(FMath::Min(2, Parts.Num())), TEXT(" "), [](const FString& Part) { return Part; });
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Kind, Rest]() { SoccerDebugFoul(Kind + TEXT(" 0 ") + Rest); }), FMath::Max(Delay, 1.f), false);
}

void ASoccerGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	SpawnTeams();
	TActorIterator<ASoccerBall> Ball(GetWorld());
	ASoccerCharacter* Pick = nullptr;
	if (Ball && NewPlayer)
	{
		ETeam Human = ETeam::Cat;
		if (const USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
		{
			if (const USoccerSaveGame* Save = GI->GetSoccerSave())
			{
				Human = Save->HumanTeam;
			}
		}
		float Best = TNumericLimits<float>::Max();
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Ball->GetActorLocation());
			if (It->Team == Human && !It->bIsReferee && Dist < Best)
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
	FSoccerLook().Apply(GetWorld());
	Super::StartPlay();
	GetWorld()->SpawnActor<ASoccerCrowdManager>(); // before StartMatch so it hears the first Kickoff event
	if (USoccerGameInstance::ShouldSkipMenus())
	{
		BeginMatchFromMenu();
	}
	else
	{
		bWaitingForMenu = true;
		SetCharactersFrozen(true);
		if (ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
		{
			PC->EnsureMenuFlow();
		}
	}
}

void ASoccerGameMode::ApplyMatchSettings()
{
	const USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>();
	const USoccerSaveGame* Save = GI ? GI->GetSoccerSave() : nullptr;
	if (!Save)
	{
		return;
	}
	HalfLengthSeconds = Save->bPracticeMode ? 3600.f : Save->HalfLengthSeconds;
	ApplyDifficulty(Save->Difficulty);
	if (IConsoleVariable* Cam = IConsoleManager::Get().FindConsoleVariable(TEXT("Soccer.Camera")))
	{
		Cam->Set(Save->DefaultCamera);
	}
}

void ASoccerGameMode::ApplyDifficulty(int32 Level)
{
	const float SkillMul = Level == 0 ? 0.55f : Level == 2 ? 1.4f : 1.f;
	const float ReactMul = Level == 0 ? 1.35f : Level == 2 ? 0.72f : 1.f;
	for (TActorIterator<ASoccerAIController> It(GetWorld()); It; ++It)
	{
		It->SkillChance = FMath::Clamp(It->SkillChance * SkillMul, 0.05f, 0.95f);
		It->ReactionTime = FMath::Max(0.05f, It->ReactionTime * ReactMul);
	}
}

void ASoccerGameMode::SpawnLocalTwoPlayer()
{
	const USoccerSaveGame* Save = GetGameInstance<USoccerGameInstance>() ? GetGameInstance<USoccerGameInstance>()->GetSoccerSave() : nullptr;
	if (!Save || !Save->bLocalTwoPlayer || GetWorld()->GetNumPlayerControllers() > 1)
	{
		return;
	}
	if (APlayerController* PC = UGameplayStatics::CreatePlayer(const_cast<ASoccerGameMode*>(this), 1, true))
	{
		const ETeam Side = OtherTeam(Save->HumanTeam);
		ASoccerCharacter* Pick = nullptr;
		float Best = TNumericLimits<float>::Max();
		if (const ASoccerBall* Ball = GetBall())
		{
			for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
			{
				const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Ball->GetActorLocation());
				if (It->Team == Side && !It->bIsReferee && Dist < Best)
				{
					Best = Dist;
					Pick = *It;
				}
			}
		}
		if (Pick)
		{
			PC->Possess(Pick);
		}
	}
}

void ASoccerGameMode::BeginMatchFromMenu()
{
	if (bMatchBegun)
	{
		return;
	}
	bMatchBegun = true;
	bWaitingForMenu = false;
	ApplyMatchSettings();
	SpawnLocalTwoPlayer();
	StartMatch();
}

ASoccerBall* ASoccerGameMode::GetBall()
{
	if (!CachedBall.IsValid())
	{
		TActorIterator<ASoccerBall> It(GetWorld());
		CachedBall = It ? *It : nullptr;
	}
	return CachedBall.Get();
}

void ASoccerGameMode::StartMatch()
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	Replay->Stop();
	EndGoalMoment();
	SetSidesSwapped(false);
	GS->CatsScore = 0;
	GS->DucksScore = 0;
	GS->OnScoreChanged.Broadcast(0, 0);
	GS->SetMatchTime(HalfLengthSeconds);
	ETeam Kick = ETeam::Cat;
	if (const USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (const USoccerSaveGame* Save = GI->GetSoccerSave())
		{
			Kick = Save->HumanTeam;
		}
	}
	StartKickoff(Kick);
	GetWorldTimerManager().SetTimer(ClockTimer, this, &ASoccerGameMode::TickMatchClock, 1.f, true);
}

void ASoccerGameMode::StartKickoff(ETeam KickingTeam)
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS)
	{
		return;
	}
	GS->SetMatchPhase(EMatchPhase::Kickoff); // the AI and the player's controls treat every phase but Playing as frozen
	SetCharactersFrozen(true);
	ResetPositions();
	if (ASoccerBall* Ball = GetBall())
	{
		const FVector Attack(GS->GetAttackSign(KickingTeam), 0.f, 0.f);
		PlaceKickoffPair(KickingTeam, Attack);
		if (!GiveBall(KickingTeam, SoccerPitch::CentreSpot, Attack))
		{
			Ball->SetActorLocation(SoccerPitch::CentreSpot, false, nullptr, ETeleportType::TeleportPhysics); // ResetPositions already put it there
		}
		KickoffTaker = Ball->Dribbler.Get();
	}
	GS->BroadcastMatchEvent(EMatchEvent::Kickoff, SoccerPitch::CentreSpot);
	PendingKickoffTeam = KickingTeam;
	GetWorldTimerManager().SetTimer(PhaseTimer, this, &ASoccerGameMode::BeginPlaying, FMath::Max(KickoffDelaySeconds, 0.01f), false);
}

void ASoccerGameMode::BeginPlaying()
{
	if (ASoccerGameState* GS = GetSoccerState())
	{
		SetCharactersFrozen(false);
		LastKickoffTime = GetWorld()->GetTimeSeconds();
		bBuildUp = true;
		GS->BroadcastMatchEvent(EMatchEvent::Whistle, SoccerPitch::CentreSpot);
		GS->SetMatchPhase(EMatchPhase::Playing);
	}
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
		EndHalf();
	}
}

void ASoccerGameMode::EndHalf()
{
	ASoccerGameState* GS = GetSoccerState();
	GS->BroadcastMatchEvent(EMatchEvent::Whistle, SoccerPitch::CentreSpot);
	SetCharactersFrozen(true);
	if (!GS->bSidesSwapped)
	{
		GS->SetMatchPhase(EMatchPhase::HalfTime);
		GetWorldTimerManager().SetTimer(PhaseTimer, this, &ASoccerGameMode::StartSecondHalf, FMath::Max(HalfTimeSeconds, 0.01f), false);
		return;
	}
	GetWorldTimerManager().ClearTimer(ClockTimer);
	GS->SetMatchPhase(EMatchPhase::FullTime); // stays frozen; the UI shows the result and RestartMatch reloads the level
}

void ASoccerGameMode::StartSecondHalf()
{
	if (ASoccerGameState* GS = GetSoccerState())
	{
		SetSidesSwapped(true);
		GS->SetMatchTime(HalfLengthSeconds);
		StartKickoff(ETeam::Duck); // the Cats kicked off the first half
	}
}

void ASoccerGameMode::OnGoalScored(ETeam Team, FVector Location)
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing || OutUntil >= 0.f)
	{
		return; // ignore the ball rolling around in the net after a goal, during a restart, after the whistle or once it is out
	}
	GS->AddGoal(Team);
	Replay->MarkGoal();
	GS->BroadcastMatchEvent(EMatchEvent::Goal, Location);
	GS->SetMatchPhase(EMatchPhase::Kickoff); // no play until the kickoff after the celebration

	// The scorer is whoever last touched the ball, or shot it when it came in off an opponent. An own goal goes to the nearest player of the scoring team.
	ASoccerCharacter* Scorer = nullptr;
	if (const ASoccerBall* Ball = GetBall())
	{
		Scorer = Ball->LastToucher.Get();
		if (Scorer && Scorer->Team != Team)
		{
			Scorer = Ball->GetLastKicker();
		}
	}
	if (!Scorer || Scorer->Team != Team)
	{
		Scorer = nullptr;
		float Best = TNumericLimits<float>::Max();
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Location);
			if (It->Team == Team && !It->bIsReferee && Dist < Best)
			{
				Best = Dist;
				Scorer = *It;
			}
		}
	}
	LastScorer = Scorer;
	if (ASoccerBall* Ball = GetBall())
	{
		Ball->Release(); // walked in: the net takes it, not the dribble
	}
	GoalRealTime = GetWorld()->GetRealTimeSeconds();
	if (Scorer && Confrontation)
	{
		Confrontation->StartCelebration(Scorer); // from here it moves everyone, scorer and losers alike
	}
	else
	{
		SetCharactersFrozen(true);
	}
	PendingKickoffTeam = OtherTeam(Team); // the team that conceded kicks off
	GetWorldTimerManager().SetTimer(PhaseTimer, this, &ASoccerGameMode::KickoffAfterGoal, FMath::Max(CelebrationSeconds, 0.01f), false);
}

void ASoccerGameMode::KickoffAfterGoal()
{
	// The celebration is over (watched or skipped): the replay, which comes back here when it is over itself.
	if (Replay->Start(LastScorer.Get()))
	{
		return;
	}
	Replay->Stop();
	EndGoalMoment();
	StartKickoff(PendingKickoffTeam);
}

void ASoccerGameMode::EndGoalMoment()
{
	if (Confrontation->IsCelebrating())
	{
		Confrontation->EndCelebration();
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}
}

bool ASoccerGameMode::IsCelebrating() const
{
	return (Confrontation && Confrontation->IsCelebrating()) || (Replay && Replay->IsPlaying());
}

bool ASoccerGameMode::CanSkipGoalMoment() const
{
	return Replay->IsShowing() || (Confrontation->IsCelebrating() && !Replay->IsPlaying() && GetWorld()->GetRealTimeSeconds() - GoalRealTime >= GoalSkipAfterSeconds);
}

bool ASoccerGameMode::SkipGoalMoment()
{
	if (!CanSkipGoalMoment())
	{
		return false;
	}
	if (Replay->IsPlaying())
	{
		Replay->Finish();
		return true;
	}
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	KickoffAfterGoal();
	return true;
}

float ASoccerGameMode::GetKickoffCountdown() const
{
	const ASoccerGameState* GS = GetSoccerState();
	return GS && GS->MatchPhase == EMatchPhase::Kickoff && !IsCelebrating() ? FMath::Max(GetWorldTimerManager().GetTimerRemaining(PhaseTimer), 0.f) : 0.f;
}

float ASoccerGameMode::ComputeSlowMotion(float Time, float Hold, float Rate)
{
	return FMath::GetMappedRangeValueClamped(FVector2f(Hold, 2.f * Hold), FVector2f(Rate, 1.f), Time);
}

void ASoccerGameMode::SetCharactersFrozen(bool bFrozen)
{
	if (!GetBall())
	{
		return; // test maps keep their hand-placed characters free
	}
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee)
		{
			continue; // the referee keeps moving through a foul stoppage: it is the one running to the card spot
		}
		UCharacterMovementComponent* Move = It->GetCharacterMovement();
		Move->StopMovementImmediately();
		if (bFrozen)
		{
			Move->SetMovementMode(MOVE_None);
		}
		else
		{
			Move->SetDefaultMovementMode(); // walking, or falling if released in the air
		}
		if (bFrozen)
		{
			It->SetSprinting(false);
			It->CancelKick(); // no kick after the whistle
		}
	}
}

void ASoccerGameMode::ResetPositions()
{
	ASoccerBall* Ball = GetBall();
	if (!Ball)
	{
		return; // test maps keep their hand-placed characters
	}
	const ASoccerGameState* GS = GetSoccerState();
	Replay->Reset();
	Ball->Release();
	Ball->SetActorLocation(SoccerPitch::CentreSpot, false, nullptr, ETeleportType::TeleportPhysics);
	Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Ball->Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee)
		{
			continue; // no formation slot: it stays where it is
		}
		if (UAnimInstance* Anim = It->GetBodyMesh() ? It->GetBodyMesh()->GetAnimInstance() : nullptr)
		{
			Anim->Montage_Stop(0.1f); // the scorer's celebration
		}
		const float Yaw = (SoccerPitch::CentreSpot - It->HomeLocation).Rotation().Yaw;
		It->SetActorLocationAndRotation(It->HomeLocation, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		It->GetCharacterMovement()->StopMovementImmediately();
	}
}

void ASoccerGameMode::PlaceKickoffPair(ETeam KickingTeam, const FVector& Attack)
{
	TArray<ASoccerCharacter*> Men;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->bIsReferee && It->Team == KickingTeam && It->FormationRole != EFormationRole::Keeper)
		{
			Men.Add(*It);
		}
	}
	Men.StableSort([](const ASoccerCharacter& A, const ASoccerCharacter& B) { return A.HomeLocation.SizeSquared2D() < B.HomeLocation.SizeSquared2D(); });
	ASoccerPlayerController* Player = Cast<ASoccerPlayerController>(GetWorld()->GetFirstPlayerController());
	ASoccerCharacter* Mine = Player ? Cast<ASoccerCharacter>(Player->GetPawn()) : nullptr;
	if (Men.Num() > 1 && Men[1] == Mine)
	{
		Men.Swap(0, 1); // the player already has a forward: he keeps him
	}
	for (int32 i = 0; i < FMath::Min(Men.Num(), 2); ++i)
	{
		// The taker stands on the ball (GiveBall sets his feet), his partner a short pass to the side and a step back, on the partner's own side.
		const FVector Spot = i == 0 ? -Attack * 60.f : -Attack * 160.f + FVector(0.f, Men[1]->HomeLocation.Y >= 0.f ? 520.f : -520.f, 0.f);
		Men[i]->SetActorLocationAndRotation(FVector(Spot.X, Spot.Y, Men[i]->HomeLocation.Z), FRotator(0.f, (-Spot).Rotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (Men.Num() && Mine && Mine->Team == KickingTeam)
	{
		Player->SwitchTo(Men[0]); // a no-op when he already is the taker
	}
}

void ASoccerGameMode::SetSidesSwapped(bool bSwapped)
{
	ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->bSidesSwapped == bSwapped)
	{
		return;
	}
	GS->bSidesSwapped = bSwapped;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee)
		{
			continue;
		}
		It->HomeLocation = FVector(-It->HomeLocation.X, -It->HomeLocation.Y, It->HomeLocation.Z); // formation slots are point-symmetric
	}
	for (TActorIterator<ASoccerGoal> It(GetWorld()); It; ++It)
	{
		It->ScoringTeam = OtherTeam(It->ScoringTeam);
	}
}

bool ASoccerGameMode::GiveBall(ETeam Team, const FVector& BallSpot, const FVector& Facing)
{
	ASoccerBall* Ball = GetBall();
	ASoccerCharacter* Taker = nullptr;
	float Best = TNumericLimits<float>::Max();
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		// A keeper only takes it when the team has nobody else; the penalty added makes any outfielder win.
		const float Dist = FVector::DistSquared2D(It->GetActorLocation(), BallSpot) + (It->FormationRole == EFormationRole::Keeper ? 1e12f : 0.f);
		if (It->Team == Team && !It->bIsReferee && Dist < Best)
		{
			Best = Dist;
			Taker = *It;
		}
	}
	if (!Ball || !Taker)
	{
		return false;
	}
	const FVector Dir = Facing.GetSafeNormal2D();
	// A slide or a fall ends here: its clip would carry him on, with the ball at his feet.
	Taker->Combat->StandUp();
	Taker->EndTackle();
	if (UAnimInstance* Anim = Taker->GetBodyMesh()->GetAnimInstance()) { Anim->Montage_Stop(0.f); }
	Ball->Release();
	Ball->SetActorLocation(BallSpot, false, nullptr, ETeleportType::TeleportPhysics);
	Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Ball->Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	const FVector ToBall = Dir.RotateAngleAxis(Ball->DribbleAngle, FVector::UpVector) * Ball->DribbleLead; // where a dribbler carries it, so it stays on the spot
	const FVector Feet(BallSpot.X - ToBall.X, BallSpot.Y - ToBall.Y, Taker->GetActorLocation().Z);
	Taker->SetActorLocationAndRotation(Feet, Dir.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
	if (FSoccerJitterProbe* Probe = JitterProbes.Find(Taker)) { Probe->Break(); } // a ball-out restart stays in Playing
	Taker->GetCharacterMovement()->StopMovementImmediately();
	Taker->CancelKick(); // a swing from before the restart must not kick this ball
	Ball->AttachToDribbler(Taker);
	return true;
}

bool ASoccerGameMode::ComputeOutOfBounds(const FVector& Ball, FVector& OutSpot, FVector& OutInward)
{
	constexpr float Inset = 100.f; // restart this far inside the line, so the taker is not on it
	const bool bPastTouchline = FMath::Abs(Ball.Y) > SoccerPitch::HalfWidth;
	// A ball over the goal line inside the mouth and under the bar is the goal's call (ASoccerGoal::CountsAsGoal), not out of bounds.
	// Above the bar it is out, also when it lies on the roof of the net, and so is one that rests behind the net: nobody could ever reach it.
	const bool bInGoalMouth = FMath::Abs(Ball.Y) <= SoccerPitch::GoalHalfWidth && Ball.Z <= SoccerPitch::GoalHeight
		&& FMath::Abs(Ball.X) <= SoccerPitch::HalfLength + 150.f;
	const bool bPastGoalLine = FMath::Abs(Ball.X) > SoccerPitch::HalfLength && !bInGoalMouth;
	if (!bPastTouchline && !bPastGoalLine)
	{
		return false;
	}
	OutSpot = FVector(FMath::Clamp(Ball.X, -(SoccerPitch::HalfLength - Inset), SoccerPitch::HalfLength - Inset),
		FMath::Clamp(Ball.Y, -(SoccerPitch::HalfWidth - Inset), SoccerPitch::HalfWidth - Inset), SoccerPitch::BallRestZ);
	OutInward = FVector(bPastGoalLine ? -FMath::Sign(Ball.X) : 0.f, bPastTouchline ? -FMath::Sign(Ball.Y) : 0.f, 0.f).GetSafeNormal();
	return true;
}

void ASoccerGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const ASoccerGameState* GS = GetSoccerState();
	if (bDebugShots)
	{
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SEN108_%04d"), DebugFrameIndex++), true, false);
		if (GS && GS->MatchPhase == EMatchPhase::FullTime)
		{
			// Keep filming 2 s of the frozen full-time pose, then stop.
			DebugShotsEndTime = DebugShotsEndTime < 0.f ? GetWorld()->GetTimeSeconds() + 2.f : DebugShotsEndTime;
			bDebugShots = GetWorld()->GetTimeSeconds() < DebugShotsEndTime;
		}
	}
	if (Confrontation->IsCelebrating())
	{
		UGameplayStatics::SetGlobalTimeDilation(this, ComputeSlowMotion(Confrontation->GetCelebrationTime(), GoalSlowMotionSeconds, GoalSlowMotion));
	}
	ASoccerBall* Ball = GS && GS->MatchPhase == EMatchPhase::Playing ? GetBall() : nullptr;
	if (Ball && Ball->LastToucher.IsValid() && Ball->LastToucher->Team != PendingKickoffTeam) // StartKickoff set it to the team kicking off
	{
		bBuildUp = false;
	}
	if (!Ball)
	{
		OutUntil = -1.f;
		return;
	}
	if (OutUntil >= 0.f)
	{
		if (GetWorld()->GetTimeSeconds() >= OutUntil)
		{
			OutUntil = -1.f;
			GiveBall(OutReceiver, OutSpot, OutInward);
		}
		return;
	}
	FVector Spot, Inward;
	if (!ComputeOutOfBounds(Ball->GetActorLocation(), Spot, Inward))
	{
		return;
	}
	// Simple rule, no throw-in animation: the team that did not touch it last gets it back on the nearest spot inside the line.
	const ASoccerCharacter* Last = Ball->LastToucher.Get();
	const ETeam Receiver = Last ? OtherTeam(Last->Team) : ETeam::Cat;
	UE_LOG(LogTemp, Display, TEXT("SoccerGameMode: ball out at (%.0f, %.0f), %s get it"), Ball->GetActorLocation().X, Ball->GetActorLocation().Y,
		Receiver == ETeam::Cat ? TEXT("Cats") : TEXT("Ducks"));
	if (!Ball->Dribbler && FMath::Abs(Ball->GetActorLocation().X) > SoccerPitch::HalfLength && FMath::Abs(Ball->GetActorLocation().Y) < SoccerPitch::GoalHalfWidth + 200.f)
	{
		// A shot just over or wide of the goal: let it hit the net first. The decision above stands whatever it does there.
		OutUntil = GetWorld()->GetTimeSeconds() + OutAtNetSeconds;
		OutReceiver = Receiver;
		OutSpot = Spot;
		OutInward = Inward;
		return;
	}
	GiveBall(Receiver, Spot, Inward);
}

void ASoccerGameMode::RestartMatch()
{
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

void ASoccerGameMode::SoccerRestart(const FString& DelaySeconds)
{
	const float Delay = FCString::Atof(*DelaySeconds);
	if (Delay <= 0.f)
	{
		RestartMatch();
		return;
	}
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, this, &ASoccerGameMode::RestartMatch, Delay, false);
}

void ASoccerGameMode::SoccerDebugShots()
{
	bDebugShots = true;
	DebugFrameIndex = 0;
	DebugShotsEndTime = -1.f;
}

void ASoccerGameMode::SoccerDebugBall(const FString& Args)
{
	TArray<FString> Parts;
	Args.ParseIntoArrayWS(Parts);
	auto Num = [&Parts](int32 Index) { return Parts.IsValidIndex(Index) ? FCString::Atof(*Parts[Index]) : 0.f; };
	const FVector Where(Num(0), Num(1), Parts.Num() > 2 ? Num(2) : SoccerPitch::BallRestZ);
	const FVector Velocity(Num(3), Num(4), 0.f);
	// Weak lambda: dropped with the GameMode on a map change. Fire-and-forget timer, as many as the script queues.
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Where, Velocity]()
	{
		if (ASoccerBall* Ball = GetBall())
		{
			Ball->Release();
			Ball->SetActorLocation(Where, false, nullptr, ETeleportType::TeleportPhysics);
			Ball->Mesh->SetPhysicsLinearVelocity(Velocity);
			UE_LOG(LogTemp, Display, TEXT("SoccerDebugBall: ball to (%.0f, %.0f, %.0f) velocity (%.0f, %.0f)"), Where.X, Where.Y, Where.Z, Velocity.X, Velocity.Y);
		}
	}), FMath::Max(Num(5), 0.01f), false);
}

void ASoccerGameMode::SoccerDebugMatch(const FString& HalfSeconds)
{
	HalfLengthSeconds = FMath::Max(1.f, FCString::Atof(*HalfSeconds));
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugMatch: halves of %.0f s, restarting from kickoff"), HalfLengthSeconds);
	StartMatch();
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
		if (!It->bIsReferee && !Cast<ASoccerAIController>(It->GetController()))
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
	GS->OnMatchPhaseChanged.RemoveDynamic(this, &ASoccerGameMode::OnAIPhase);
	GS->OnMatchPhaseChanged.AddDynamic(this, &ASoccerGameMode::OnAIPhase);
	GS->OnScoreChanged.RemoveDynamic(this, &ASoccerGameMode::OnAIScore);
	GS->OnScoreChanged.AddDynamic(this, &ASoccerGameMode::OnAIScore);
	GS->OnMatchTimeChanged.RemoveDynamic(this, &ASoccerGameMode::OnAITime);
	GS->OnMatchTimeChanged.AddDynamic(this, &ASoccerGameMode::OnAITime);
	AITimeTicks = 0;
	GetWorldTimerManager().SetTimer(AIMatchTimer, this, &ASoccerGameMode::ReportAIMatch, 5.f, true);
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugAIMatch: started, all characters on AI"));
}

void ASoccerGameMode::SoccerDebugPerf(const FString& Seconds)
{
	const float Duration = FMath::Max(1.f, FCString::Atof(*Seconds));
	constexpr float WarmUp = 8.f; // shaders, streaming and the first kickoff settle before sampling
	FCoreDelegates::OnEndFrame.Remove(PerfFrameHandle); // a second call must not leave the first sampler registered
	PerfFrameMs.Reset(); PerfGameMs.Reset(); PerfRenderMs.Reset(); PerfGpuMs.Reset();
	JitterProbes.Reset();
	PlayStats = FPlayStats();
	// One GPU pass breakdown into the log, taken before sampling starts so its hitch stays out of the numbers.
	FTimerHandle ProfileTimer;
	GetWorldTimerManager().SetTimer(ProfileTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); }), WarmUp - 3.f, false);
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf: warming up %.0f s, then sampling %.0f s"), WarmUp, Duration);
	GetWorldTimerManager().SetTimer(PerfTimer, FTimerDelegate::CreateWeakLambda(this, [this, Duration]()
	{
		PerfFrameHandle = FCoreDelegates::OnEndFrame.AddUObject(this, &ASoccerGameMode::SamplePerfFrame);
		GetWorldTimerManager().SetTimer(PerfTimer, this, &ASoccerGameMode::FinishPerf, Duration, false);
	}), WarmUp, false);
}

void ASoccerGameMode::SoccerDebugClip(const FString& Seconds)
{
	ClipFrames = FMath::RoundToInt(FCString::Atof(*Seconds) * 20.f); // matches -fps=20
	ClipFrame = 0;
	FCoreDelegates::OnEndFrame.Remove(ClipHandle);
	ClipHandle = FCoreDelegates::OnEndFrame.AddWeakLambda(this, [this]()
	{
		if (ClipFrame >= ClipFrames)
		{
			FCoreDelegates::OnEndFrame.Remove(ClipHandle);
			FPlatformMisc::RequestExit(false);
			return;
		}
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("PERFCLIP_%04d"), ClipFrame++), false, false);
	});
}

void ASoccerGameMode::SamplePerfFrame()
{
	PerfFrameMs.Add(FApp::GetDeltaTime() * 1000.0);
	PerfGameMs.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
	PerfRenderMs.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
	PerfGpuMs.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));

	const ASoccerGameState* GS = GetSoccerState();
	const bool bPlaying = GS && GS->MatchPhase == EMatchPhase::Playing;
	if (bPlaying) { SamplePlay(); }
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee) { continue; }
		FSoccerJitterProbe& Probe = JitterProbes.FindOrAdd(*It);
		if (!bPlaying)
		{
			Probe.Break(); // kickoffs and restarts teleport the players
			continue;
		}
		const int32 Stands = Probe.Counts.LongStands;
		Probe.Sample(It->GetActorLocation(), It->GetVelocity(), It->GetActorRotation().Yaw, It->GetCharacterMovement()->MaxWalkSpeed,
			GetWorld()->GetDeltaSeconds() * It->CustomTimeDilation); // hit-stop slows the player, not the world
		if (Probe.Counts.LongStands > Stands)
		{
			const ASoccerAIController* AI = Cast<ASoccerAIController>(It->GetController());
			UE_LOG(LogTemp, Display, TEXT("AIMatch: %s has stood still for %.0f s at (%.0f, %.0f), state %s%s"), *It->GetName(), FSoccerJitterProbe::MaxStandSeconds,
				It->GetActorLocation().X, It->GetActorLocation().Y, AI ? *UEnum::GetValueAsString(AI->State) : TEXT("human"), It->IsDowned() ? TEXT(", knocked down") : TEXT(""));
		}
	}
}

void ASoccerGameMode::SamplePlay()
{
	const double Dt = GetWorld()->GetDeltaSeconds();
	const ASoccerBall* Ball = GetBall();
	if (Ball && Ball->LastToucher.IsValid() && Ball->LastToucher != LoggedToucher)
	{
		LoggedToucher = Ball->LastToucher; // after a Shot line this tells a save from a block
		UE_LOG(LogTemp, Display, TEXT("AIMatch: touch %s%s"), *LoggedToucher->GetName(), LoggedToucher->FormationRole == EFormationRole::Keeper ? TEXT(" (keeper)") : TEXT(""));
	}
	const ASoccerCharacter* Carrier = Ball && Ball->Dribbler && Ball->Dribbler->FormationRole != EFormationRole::Keeper ? Ball->Dribbler.Get() : nullptr;
	TArray<FVector> Mates, Foes;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || It->IsDowned() || It->FormationRole == EFormationRole::Keeper)
		{
			continue;
		}
		if (Carrier && *It != Carrier)
		{
			(It->Team == Carrier->Team ? Mates : Foes).Add(It->GetActorLocation());
		}
		const FVector Run = It->GetVelocity();
		PlayStats.Played += Dt;
		PlayStats.Sprinting += It->IsSprinting() ? Dt : 0.0;
		if (Run.Size2D() > 300.f)
		{
			PlayStats.Running += Dt;
			PlayStats.Sideways += FVector::DotProduct(Run.GetSafeNormal2D(), It->GetActorForwardVector()) < UE_INV_SQRT_2 ? Dt : 0.0; // more than 45 degrees off
		}
	}
	PlayStats.Carrying += Carrier ? Dt : 0.0;
	for (const FVector& Mate : Mates)
	{
		PlayStats.OpenPasses += ASoccerAIController::IsOpen(Carrier->GetActorLocation(), Mate, Foes) ? Dt : 0.0;
	}
}

void ASoccerGameMode::FinishPerf()
{
	FCoreDelegates::OnEndFrame.Remove(PerfFrameHandle);
	auto Report = [](const TCHAR* Name, TArray<float>& Ms)
	{
		if (Ms.IsEmpty())
		{
			return;
		}
		Ms.Sort();
		double Sum = 0;
		for (float V : Ms) { Sum += V; }
		const float P99 = Ms[FMath::Min(Ms.Num() - 1, FMath::FloorToInt(Ms.Num() * 0.99f))];
		UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf %-7s avg %6.2f ms  p99 %6.2f ms  worst %6.2f ms"), Name, Sum / Ms.Num(), P99, Ms.Last());
	};
	FIntPoint View = FIntPoint::ZeroValue;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		View = GEngine->GameViewport->Viewport->GetSizeXY();
	}
	const IConsoleVariable* SP = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
	const float Scale = SP && SP->GetFloat() > 0.f ? SP->GetFloat() / 100.f : 1.f; // 0 means unset
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf viewport %dx%d at %.0f%% = %.2f Mpx rendered (1080p = 2.07)"),
		View.X, View.Y, Scale * 100.f, View.X * View.Y * Scale * Scale / 1e6);
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf RESULT %d frames"), PerfFrameMs.Num());
	Report(TEXT("frame"), PerfFrameMs);
	Report(TEXT("game"), PerfGameMs);
	Report(TEXT("render"), PerfRenderMs);
	Report(TEXT("gpu"), PerfGpuMs);
	if (!PerfFrameMs.IsEmpty())
	{
		double Sum = 0;
		for (float V : PerfFrameMs) { Sum += V; }
		UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf avg fps %.1f"), 1000.0 * PerfFrameMs.Num() / Sum);
	}
	FSoccerJitterCounts Jitter, Outfield;
	for (const auto& Pair : JitterProbes)
	{
		Jitter += Pair.Value.Counts;
		if (Pair.Key.IsValid() && Pair.Key->FormationRole != EFormationRole::Keeper) { Outfield += Pair.Value.Counts; }
	}
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf jitter over %.0f player-seconds: flips %d  toggles %d  jumps %d  jerks %d"),
		Jitter.Seconds, Jitter.HeadingFlips, Jitter.SprintToggles, Jitter.PositionJumps, Jitter.DirectionJerks);
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf standing (outfield): %d stands over %.0f s, longest %.1f s, %.0f%% of the time"),
		Outfield.LongStands, FSoccerJitterProbe::MaxStandSeconds, Outfield.LongestStand, 100.0 * Outfield.StandSeconds / FMath::Max(Outfield.Seconds, 1.0));
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugPerf play: %.2f open passes for the man on the ball, sprinting %.0f%% of the time, %.1f%% of the running is sideways"),
		PlayStats.OpenPasses / FMath::Max(PlayStats.Carrying, 1.0), 100.0 * PlayStats.Sprinting / FMath::Max(PlayStats.Played, 1.0), 100.0 * PlayStats.Sideways / FMath::Max(PlayStats.Running, 1.0));
	FPlatformMisc::RequestExit(false);
}

void ASoccerGameMode::OnAIMatchEvent(EMatchEvent Event, FVector Location)
{
	const float Now = GetWorld()->GetTimeSeconds() - AIMatchStart;
	UE_LOG(LogTemp, Display, TEXT("AIMatch: event %s at %.1fs (%.0f, %.0f)"), *UEnum::GetValueAsString(Event), Now, Location.X, Location.Y);
	if (Event == EMatchEvent::Goal && FirstGoalTime < 0.f)
	{
		FirstGoalTime = Now;
	}
}

void ASoccerGameMode::OnAIPhase(EMatchPhase Phase)
{
	const ASoccerGameState* GS = GetSoccerState();
	UE_LOG(LogTemp, Display, TEXT("AIMatch: phase %s at %.1fs, clock %.0f, swapped=%d, time events so far %d"), *UEnum::GetValueAsString(Phase),
		GetWorld()->GetTimeSeconds() - AIMatchStart, GS ? GS->MatchTime : 0.f, GS ? GS->bSidesSwapped : 0, AITimeTicks);
}

void ASoccerGameMode::OnAIScore(int32 Cats, int32 Ducks)
{
	UE_LOG(LogTemp, Display, TEXT("AIMatch: score %d-%d at %.1fs"), Cats, Ducks, GetWorld()->GetTimeSeconds() - AIMatchStart);
}

void ASoccerGameMode::OnAITime(float SecondsLeft)
{
	++AITimeTicks;
}

void ASoccerGameMode::ReportAIMatch()
{
	const ASoccerGameState* GS = GetSoccerState();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		return; // everyone is frozen: a sample that says nothing, so it neither adds to a clump nor ends one
	}
	TArray<FVector> Spots;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->bIsReferee)
		{
			Spots.Add(It->GetActorLocation());
		}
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
	// Shape: team-mate pairs (keepers excluded) closer than 4 m. A held formation keeps this near zero.
	int32 Pairs = 0, Near = 0;
	TArray<const ASoccerCharacter*> Field;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->bIsReferee && It->FormationRole != EFormationRole::Keeper)
		{
			Field.Add(*It);
		}
	}
	for (int32 i = 0; i < Field.Num(); ++i)
	{
		for (int32 j = i + 1; j < Field.Num(); ++j)
		{
			if (Field[i]->Team == Field[j]->Team)
			{
				++Pairs;
				Near += FVector::Dist2D(Field[i]->GetActorLocation(), Field[j]->GetActorLocation()) < 400.f;
			}
		}
	}
	UE_LOG(LogTemp, Display, TEXT("AIMatch shape: %d of %d team-mate pairs within 4 m"), Near, Pairs);
	const TActorIterator<ASoccerBall> Ball(GetWorld());
	const float BallX = Ball ? Ball->GetActorLocation().X : 0.f;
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
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		UAnimMontage* Montage = It->CelebrationMontage;
		if (Which.Equals(TEXT("Barge"), ESearchCase::IgnoreCase)) Montage = It->BargeMontage;
		else if (Which.Equals(TEXT("Pass"), ESearchCase::IgnoreCase)) Montage = It->PassMontage;
		else if (Which.Equals(TEXT("Shot"), ESearchCase::IgnoreCase)) Montage = It->ShotMontage;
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
