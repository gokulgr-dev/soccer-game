#include "Confrontation/SoccerConfrontationComponent.h"
#include "AI/SoccerFormation.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Referee/SoccerReferee.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameState.h"
#include "SoccerPlayerController.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerConfront, Log, All);

namespace
{
	void Face(ASoccerCharacter* Who, const FVector& Target)
	{
		const FVector To = Target - Who->GetActorLocation();
		if (!To.IsNearlyZero())
		{
			Who->SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
	}

	UAnimMontage* PickCelebration(const ASoccerCharacter* Who)
	{
		const int32 Index = USoccerConfrontationComponent::PickIndex(Who->CelebrationMontages.Num(), FMath::FRand());
		return Index == INDEX_NONE ? Who->CelebrationMontage.Get() : Who->CelebrationMontages[Index].Get();
	}
}

USoccerConfrontationComponent::USoccerConfrontationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

bool USoccerConfrontationComponent::IsWindowOpen(float ElapsedSeconds, float Window, EConfrontationChoice Chosen)
{
	return Chosen == EConfrontationChoice::None && ElapsedSeconds >= 0.f && ElapsedSeconds < Window;
}

int32 USoccerConfrontationComponent::PickIndex(int32 Count, float Roll)
{
	return Count <= 0 ? INDEX_NONE : FMath::Min(FMath::FloorToInt(FMath::Clamp(Roll, 0.f, 1.f) * Count), Count - 1);
}

bool USoccerConfrontationComponent::CanSendOff(int32 TeamSize, int32 MinPlayers)
{
	return TeamSize > MinPlayers;
}

bool USoccerConfrontationComponent::HasLeftPitch(const FVector& Location, float Margin)
{
	return FMath::Abs(Location.Y) > SoccerPitch::HalfWidth + Margin;
}

bool USoccerConfrontationComponent::IsNearTouchline(const FVector& Location, float Band)
{
	const float FromLine = SoccerPitch::HalfWidth - FMath::Abs(Location.Y);
	return FMath::Abs(FromLine) <= Band && FMath::Abs(Location.X) <= SoccerPitch::HalfLength;
}

EConfrontationChoice USoccerConfrontationComponent::RollAIChoice(float Roll, float ArgueChance, float ShoveChance)
{
	if (Roll < ArgueChance)
	{
		return EConfrontationChoice::Argue;
	}
	return Roll < ArgueChance + ShoveChance ? EConfrontationChoice::Shove : EConfrontationChoice::None;
}

// ---- Red card ----

void USoccerConfrontationComponent::Begin(ASoccerCharacter* InOffender, ASoccerReferee* InReferee, FSimpleDelegate OnDone)
{
	if (State != EState::Idle || !InOffender)
	{
		OnDone.ExecuteIfBound(); // nothing to do: hand play back rather than hang the stoppage
		return;
	}
	int32 TeamSize = 0;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		TeamSize += (It->Team == InOffender->Team && !It->bIsReferee) ? 1 : 0;
	}
	if (InOffender->FormationRole == EFormationRole::Keeper || !CanSendOff(TeamSize, MinPlayersPerTeam)) // an empty goal would stay empty: keepers are never sent off
	{
		UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: %s keeps playing, the team is down to %d"), *InOffender->GetName(), TeamSize);
		OnDone.ExecuteIfBound(); // the card stands, but nobody else leaves the pitch
		return;
	}
	Offender = InOffender;
	Referee = InReferee;
	Done = OnDone;
	Chosen = EConfrontationChoice::None;
	Elapsed = 0.f;
	const bool bHuman = InOffender->GetController() && InOffender->GetController()->IsPlayerController();
	if (AController* AI = InOffender->GetController(); AI && !bHuman)
	{
		AI->SetActorTickEnabled(false); // otherwise it steers back to its formation spot and fights the walk-off; it is destroyed at the send-off
	}
	UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: %s got a red card (%s)"), *InOffender->GetName(), bHuman ? TEXT("human, window open") : TEXT("AI"));
	const bool bForced = bHasDebugChoice;
	bHasDebugChoice = false; // "the next red card" only
	if (bForced)
	{
		StartReaction(DebugChoice);
	}
	else if (bHuman)
	{
		State = EState::Window;
	}
	else
	{
		StartReaction(RollAIChoice(FMath::FRand(), AIArgueShoveChance.X, AIArgueShoveChance.Y));
	}
}

bool USoccerConfrontationComponent::IsWindowOpenFor(const ASoccerCharacter* Player) const
{
	return State == EState::Window && Player && Player == Offender.Get() && IsWindowOpen(Elapsed, WindowSeconds, Chosen);
}

bool USoccerConfrontationComponent::Choose(const ASoccerCharacter* Player, EConfrontationChoice Choice)
{
	if (!IsWindowOpenFor(Player) || Choice == EConfrontationChoice::None)
	{
		return false;
	}
	StartReaction(Choice);
	return true;
}

void USoccerConfrontationComponent::StartReaction(EConfrontationChoice Choice)
{
	ASoccerCharacter* O = Offender.Get();
	ASoccerReferee* R = Referee.Get();
	Chosen = Choice;
	if (!O || Choice == EConfrontationChoice::None)
	{
		StartWalkOff(); // no reaction: straight off
		return;
	}
	State = EState::Reacting;
	Elapsed = 0.f;
	ShoveImpactAt = Choice == EConfrontationChoice::Shove ? ShoveImpactDelay : -1.f;
	if (R)
	{
		Face(O, R->GetActorLocation());
		Face(R, O->GetActorLocation());
	}
	O->GetCharacterMovement()->StopMovementImmediately();
	if (Choice == EConfrontationChoice::Argue)
	{
		const float OffenderLength = O->PlaySoccerMontage(O->ArgueMontage);
		const float RefereeLength = R ? R->PlaySoccerMontage(R->ArgueMontage) : 0.f;
		UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: argue montages %s %.2fs, referee %s %.2fs"), *GetNameSafe(O->ArgueMontage), OffenderLength,
			R ? *GetNameSafe(R->ArgueMontage) : TEXT("none"), RefereeLength);
	}
	else
	{
		const float ShoveLength = O->PlaySoccerMontage(O->ShoveMontage);
		UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: shove montage %s %.2fs, lands after %.2fs"), *GetNameSafe(O->ShoveMontage), ShoveLength, ShoveImpactDelay);
	}
	UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: %s"), Choice == EConfrontationChoice::Argue ? TEXT("argue") : TEXT("shove the referee"));
}

void USoccerConfrontationComponent::StartWalkOff()
{
	State = EState::WalkOff;
	Elapsed = 0.f;
	if (ASoccerCharacter* O = Offender.Get())
	{
		O->RunSpeed = WalkOffSpeed; // it is destroyed at the tunnel, so the change never has to be undone
		O->SetSprinting(false);
		O->GetCharacterMovement()->SetDefaultMovementMode();
		O->GetCharacterMovement()->bOrientRotationToMovement = true; // off since he turned to face the referee for the card
		if (UAnimInstance* Anim = (!O->IsDowned() && O->GetBodyMesh()) ? O->GetBodyMesh()->GetAnimInstance() : nullptr) // leave a get-up playing
		{
			Anim->Montage_Stop(0.2f);
		}
	}
}

void USoccerConfrontationComponent::PlayHeadDown(ASoccerCharacter& Who)
{
	static const FName Slot(TEXT("UpperBody"));
	UAnimInstance* Anim = Who.GetBodyMesh() ? Who.GetBodyMesh()->GetAnimInstance() : nullptr;
	const UAnimMontage* Montage = Who.WalkOffMontage;
	if (Anim && Montage && Montage->SlotAnimTracks.Num() && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() && !Anim->IsSlotActive(Slot))
	{
		Anim->PlaySlotAnimationAsDynamicMontage(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference(), Slot, 0.25f, 0.25f, 1.f, 20);
	}
}

void USoccerConfrontationComponent::SendOff()
{
	ASoccerCharacter* O = Offender.Get();
	State = EState::Idle;
	if (!O)
	{
		return;
	}
	AController* Controller = O->GetController();
	if (ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(Controller))
	{
		TArray<ASoccerCharacter*> Mates;
		TArray<FVector> Locations;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (*It != O && It->Team == O->Team && !It->bIsReferee)
			{
				Mates.Add(*It);
				Locations.Add(It->GetActorLocation());
			}
		}
		const ASoccerBall* Ball = O->GetBall();
		const int32 Pick = ASoccerPlayerController::ChooseNearest(Ball ? Ball->GetActorLocation() : O->GetActorLocation(), Locations, INDEX_NONE);
		if (Mates.IsValidIndex(Pick))
		{
			UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: control passes to %s"), *Mates[Pick]->GetName());
			AController* Freed = Mates[Pick]->GetController(); // its AI controller: unpossessed by Possess, then not needed
			PC->Possess(Mates[Pick]);
			if (Freed)
			{
				Freed->Destroy();
			}
		}
		else
		{
			PC->UnPossess();
		}
	}
	else if (Controller)
	{
		Controller->Destroy();
	}
	UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: %s sent off at (%.0f, %.0f)"), *O->GetName(), O->GetActorLocation().X, O->GetActorLocation().Y);
	O->Destroy();
	Offender.Reset();
}

void USoccerConfrontationComponent::FinishAndNotify()
{
	SendOff();
	FSimpleDelegate Callback = MoveTemp(Done);
	Done.Unbind();
	Callback.ExecuteIfBound(); // State is Idle by now, so the callback may start the next stoppage
}

void USoccerConfrontationComponent::Abort()
{
	if (State == EState::Idle)
	{
		return;
	}
	Done.Unbind();
	SendOff();
}

void USoccerConfrontationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TickCelebration(DeltaTime);
	if (State == EState::Idle)
	{
		return;
	}
	ASoccerCharacter* O = Offender.Get();
	if (!O)
	{
		State = EState::Idle; // destroyed by someone else: nothing left to send off
		FSimpleDelegate Callback = MoveTemp(Done);
		Done.Unbind();
		Callback.ExecuteIfBound();
		return;
	}
	if (GetWorld()->GetGameState<ASoccerGameState>() && GetWorld()->GetGameState<ASoccerGameState>()->MatchPhase != EMatchPhase::Stoppage)
	{
		Abort(); // the stoppage ended without us (a restart, half time): don't walk on into live play
		return;
	}
	Elapsed += DeltaTime;
	switch (State)
	{
	case EState::Window:
		if (!IsWindowOpen(Elapsed, WindowSeconds, Chosen))
		{
			StartWalkOff(); // timed out with no choice
		}
		break;
	case EState::Reacting:
		if (ShoveImpactAt >= 0.f && Elapsed >= ShoveImpactAt)
		{
			ShoveImpactAt = -1.f;
			if (ASoccerReferee* R = Referee.Get())
			{
				const FVector Away = (R->GetActorLocation() - O->GetActorLocation()).GetSafeNormal2D();
				const float ShovedLength = R->PlaySoccerMontage(R->ShovedBackMontage);
				UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: referee shoved back, montage %s %.2fs"), *GetNameSafe(R->ShovedBackMontage), ShovedLength);
				R->LaunchCharacter(Away * ShoveKnockback, true, false);
				if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
				{
					GS->BroadcastMatchEvent(EMatchEvent::BigHit, R->GetActorLocation()); // the crowd boos
				}
			}
		}
		if (Elapsed >= ReactionSeconds)
		{
			StartWalkOff();
		}
		break;
	case EState::WalkOff:
	{
		FVector Target = TunnelLocation; // mirrored to the nearer touchline
		Target.Y = FMath::Abs(Target.Y) * (O->GetActorLocation().Y < 0.f ? -1.f : 1.f);
		Target.Z = O->GetActorLocation().Z;
		if (HasLeftPitch(O->GetActorLocation(), 150.f) || FVector::Dist2D(O->GetActorLocation(), Target) < 80.f || Elapsed >= WalkOffTimeout)
		{
			if (Elapsed >= WalkOffTimeout)
			{
				UE_LOG(LogSoccerConfront, Warning, TEXT("Confrontation: the walk-off timed out at (%.0f, %.0f)"), O->GetActorLocation().X, O->GetActorLocation().Y);
			}
			FinishAndNotify();
			break;
		}
		if (O->IsDowned())
		{
			break; // wait for the get-up; the timeout still covers it
		}
		O->AddMovementInput((Target - O->GetActorLocation()).GetSafeNormal2D(), 1.f);
		PlayHeadDown(*O);
		break;
	}
	default:
		break;
	}
}

void USoccerConfrontationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Done.Unbind();
	Super::EndPlay(Reason);
}

// ---- Taunt ----

bool USoccerConfrontationComponent::TryTaunt(ASoccerCharacter* Player)
{
	ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Player || Player->bIsReferee || Player->IsDowned() || Player->IsKickPending() || !GS || GS->MatchPhase != EMatchPhase::Playing || Now < NextTauntTime
		|| !IsNearTouchline(Player->GetActorLocation(), TauntBand))
	{
		return false;
	}
	NextTauntTime = Now + TauntCooldown;
	Player->PlaySoccerMontage(Player->TauntMontage);
	GS->BroadcastMatchEvent(EMatchEvent::Taunt, Player->GetActorLocation());
	return true;
}

// ---- Goal celebration ----

void USoccerConfrontationComponent::StartCelebration(ASoccerCharacter* Scorer)
{
	EndCelebration();
	if (!Scorer)
	{
		return;
	}
	Scorer->PlaySoccerMontage(PickCelebration(Scorer));
	CelebScorer = Scorer;
	bHugged = false;
	ASoccerCharacter* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Scorer->GetActorLocation());
		if (*It != Scorer && It->Team == Scorer->Team && !It->bIsReferee && !It->IsDowned() && Dist < BestDist)
		{
			BestDist = Dist;
			Best = *It;
		}
	}
	CelebHugger = Best;
	UE_LOG(LogSoccerConfront, Display, TEXT("Celebration: %s scores, %s runs in"), *Scorer->GetName(), Best ? *Best->GetName() : TEXT("nobody"));
	if (Best)
	{
		Best->GetCharacterMovement()->SetDefaultMovementMode(); // the goal froze everyone; this one runs in
		Best->SetSprinting(true);
	}
}

void USoccerConfrontationComponent::TickCelebration(float DeltaTime)
{
	ASoccerCharacter* Scorer = CelebScorer.Get();
	ASoccerCharacter* Hugger = CelebHugger.Get();
	if (!Scorer || !Hugger || bHugged)
	{
		return;
	}
	if (FVector::Dist2D(Hugger->GetActorLocation(), Scorer->GetActorLocation()) > HugDistance)
	{
		Hugger->AddMovementInput((Scorer->GetActorLocation() - Hugger->GetActorLocation()).GetSafeNormal2D(), 1.f);
		return;
	}
	bHugged = true;
	Hugger->SetSprinting(false);
	Hugger->GetCharacterMovement()->StopMovementImmediately();
	Face(Hugger, Scorer->GetActorLocation());
	Hugger->PlaySoccerMontage(PickCelebration(Hugger)); // shortcut: no paired hug clip yet, so both just celebrate side by side
}

void USoccerConfrontationComponent::EndCelebration()
{
	if (ASoccerCharacter* Hugger = CelebHugger.Get())
	{
		Hugger->SetSprinting(false);
	}
	CelebScorer.Reset();
	CelebHugger.Reset();
	bHugged = false;
}
