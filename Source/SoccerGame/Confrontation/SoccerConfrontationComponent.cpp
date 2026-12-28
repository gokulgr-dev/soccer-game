#include "Confrontation/SoccerConfrontationComponent.h"
#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/SoccerGoalShots.h"
#include "Combat/SoccerCombatComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Referee/SoccerReferee.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameState.h"
#include "SoccerPlayerController.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerConfront, Log, All);

namespace
{
	const FName HeadDownSlot(TEXT("UpperBody"));

	void Face(ASoccerCharacter* Who, const FVector& Target)
	{
		const FVector To = Target - Who->GetActorLocation();
		if (!To.IsNearlyZero())
		{
			Who->SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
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
		const float OffenderLength = O->PlaySoccerMontage(O->ArgueMontage, 1.f, NAME_None, 0.f, 0.f); // both in place: they already stand face to face
		const float RefereeLength = R ? R->PlaySoccerMontage(R->ArgueMontage, 1.f, NAME_None, 0.f, 0.f) : 0.f;
		UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: argue montages %s %.2fs, referee %s %.2fs"), *GetNameSafe(O->ArgueMontage), OffenderLength,
			R ? *GetNameSafe(R->ArgueMontage) : TEXT("none"), RefereeLength);
	}
	else
	{
		const float ShoveLength = O->PlaySoccerMontage(O->ShoveMontage, 1.f, NAME_None, 0.f, 0.f);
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
	UAnimInstance* Anim = Who.GetBodyMesh() ? Who.GetBodyMesh()->GetAnimInstance() : nullptr;
	const UAnimMontage* Montage = Who.WalkOffMontage;
	if (Anim && Montage && Montage->SlotAnimTracks.Num() && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() && !Anim->IsSlotActive(HeadDownSlot))
	{
		Anim->PlaySlotAnimationAsDynamicMontage(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference(), HeadDownSlot, 0.25f, 0.25f, 1.f, 20);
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
		ASoccerCharacter* Next = PC->PickSwitchTarget(O, true);
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); !Next && It; ++It)
		{
			Next = *It != O && It->Team == O->Team && !It->bIsReferee ? *It : nullptr; // everyone else is on the ground: still somebody
		}
		if (PC->SwitchTo(Next)) // O takes over the AI controller, which goes with him below
		{
			UE_LOG(LogSoccerConfront, Display, TEXT("Confrontation: control passes to %s"), *Next->GetName());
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
				if (R->GetMontageTravel(R->ShovedBackMontage).Size2D() < 30.f) // else the clip's own stumble moves it
				{
					R->LaunchCharacter(Away * ShoveKnockback, true, false);
				}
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
	Player->PlaySoccerMontage(Player->TauntMontage, 1.f, NAME_None, 0.f, ASoccerCharacter::HoldStill); // he may stand at the line
	GS->BroadcastMatchEvent(EMatchEvent::Taunt, Player->GetActorLocation());
	return true;
}

// ---- Goal celebration ----

int32 USoccerConfrontationComponent::PickIndexExcept(int32 Count, float Roll, int32 Except)
{
	if (Count < 2 || Except < 0 || Except >= Count)
	{
		return PickIndex(Count, Roll);
	}
	const int32 Index = PickIndex(Count - 1, Roll);
	return Index < Except ? Index : Index + 1;
}

void USoccerConfrontationComponent::PlayCelebration(ASoccerCharacter* Who)
{
	TArray<UAnimMontage*> Clips;
	for (UAnimMontage* Clip : Who->CelebrationMontages) { if (Clip) { Clips.AddUnique(Clip); } }
	if (Clips.IsEmpty() && Who->CelebrationMontage) { Clips.Add(Who->CelebrationMontage); }
	int32& Last = LastCelebration[Who->Team == ETeam::Cat ? 0 : 1];
	int32 Index = PickIndexExcept(Clips.Num(), FMath::FRand(), Last);
	if (const int32* Own = LastOwn.Find(Who); Own && *Own == Index && Clips.Num() > 2)
	{
		do { Index = (Index + 1) % Clips.Num(); } while (Index == *Own || Index == Last); // nor the one he has just done himself
	}
	if (Clips.IsValidIndex(Index))
	{
		Last = Index;
		LastOwn.Add(Who, Index);
		const float Rate = FMath::FRandRange(0.88f, 1.1f);
		const float Length = Who->PlaySoccerMontage(Clips[Index], Rate, NAME_None, 0.f, 0.f) / Rate; // in place, and two of them never move as one
		UE_LOG(LogSoccerConfront, Display, TEXT("Celebration: %s plays %s, %.1fs"), *Who->GetName(), *Clips[Index]->GetName(), Length);
	}
}

void USoccerConfrontationComponent::StartCelebration(ASoccerCharacter* Scorer)
{
	EndCelebration();
	if (!Scorer)
	{
		return;
	}
	bCelebrating = true;
	CelebScorer = Scorer;
	CelebFacing = Scorer->GetActorForwardVector();
	Scorer->ApplyPerformanceTier(true); // the camera is about to be a few metres from his face
	TArray<ASoccerCharacter*> Mates;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee)
		{
			continue;
		}
		if (AController* AI = It->GetController(); AI && !AI->IsPlayerController() && AI->IsActorTickEnabled())
		{
			if (ASoccerAIController* Keeper = Cast<ASoccerAIController>(AI)) { Keeper->DropGuard(); }
			AI->SetActorTickEnabled(false); // it would walk them to their formation spots
			ParkedAI.Add(AI);
		}
		It->SetSprinting(false);
		It->CancelKick(); // no kick after the goal
		It->SelectionRing->SetVisibility(false);
		It->GetCharacterMovement()->bOrientRotationToMovement = true; // off on an AI that was jockeying
		if (It->GetCharacterMovement()->MovementMode == MOVE_None && !It->IsDowned())
		{
			It->GetCharacterMovement()->SetDefaultMovementMode();
		}
		if (It->Team != Scorer->Team)
		{
			CelebLosers.Add(*It);
		}
		else if (*It != Scorer && It->FormationRole != EFormationRole::Keeper)
		{
			Mates.Add(*It);
		}
	}
	const FVector At = Scorer->GetActorLocation();
	Mates.Sort([At](const ASoccerCharacter& A, const ASoccerCharacter& B)
	{
		return FVector::DistSquared2D(A.GetActorLocation(), At) < FVector::DistSquared2D(B.GetActorLocation(), At);
	});
	for (int32 i = 0; i < FMath::Min(MatesJoining, Mates.Num()); ++i)
	{
		CelebMates.Add({ Mates[i] });
	}
	UE_LOG(LogSoccerConfront, Display, TEXT("Celebration: %s scores at %s, %d run in"), *Scorer->GetName(), *At.ToCompactString(), CelebMates.Num());
}

void USoccerConfrontationComponent::GetArrivedMates(TArray<const ASoccerCharacter*>& Out) const
{
	for (const FMate& Mate : CelebMates)
	{
		if (Mate.bArrived && Mate.Who.IsValid()) { Out.Add(Mate.Who.Get()); }
	}
}

void USoccerConfrontationComponent::TickCelebration(float DeltaTime)
{
	if (!bCelebrating)
	{
		return;
	}
	CelebTime += DeltaTime;
	for (int32 i = 0; i < CelebLosers.Num(); ++i)
	{
		TickLoser(i, CelebScorer.Get());
	}
	ASoccerCharacter* Scorer = CelebScorer.Get();
	if (!Scorer)
	{
		return;
	}
	for (int32 i = 0; i < CelebMates.Num(); ++i)
	{
		TickMate(i, *Scorer);
	}
	if (CelebHugFrom < 0.f && HasRunOff() && CelebTime >= CelebRunEnd + SoloSeconds && CelebMates.ContainsByPredicate([](const FMate& M) { return M.bArrived; }))
	{
		CelebHugFrom = CelebTime;
	}
	if (CelebTime < RunOffDelay || Scorer->IsDowned())
	{
		return;
	}
	UAnimInstance* Anim = Scorer->GetBodyMesh()->GetAnimInstance();
	if (!bRunStarted)
	{
		bRunStarted = true;
		TArray<FVector> InTheWay;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (*It != Scorer && (It->bIsReferee || It->Team != Scorer->Team)) { InTheWay.Add(It->GetActorLocation()); }
		}
		CelebRunFrom = Scorer->GetActorLocation();
		CelebFacing = SoccerGoalShots::PickRunDirection(CelebRunFrom, SoccerGoalShots::FindSun(GetWorld()), RunOffSeconds * Scorer->RunSpeed, InTheWay, CelebRunLength);
		if (Anim) { Anim->Montage_Stop(0.25f); } // the end of the shot
	}
	if (!HasRunOff())
	{
		// He stops when the time or the room is up, or as soon as something holds him.
		const float Running = CelebTime - RunOffDelay;
		UAnimMontage* RunClip = Scorer->CelebrationRunMontage;
		const ERunStyle Style = StyleOf(Scorer->GetName());
		const bool bWantsClip = !bRunClipTried && RunClip && (Style == ERunStyle::PointUp || Style == ERunStyle::FistPump);
		if (bWantsClip && Running > 0.35f && FVector::DotProduct(Scorer->GetActorForwardVector(), CelebFacing) > 0.94f)
		{
			// He faces his way and is running: the captured run takes over in mid-stride.
			bRunClipTried = true;
			const float Room = CelebRunLength - FVector::Dist2D(Scorer->GetActorLocation(), CelebRunFrom);
			const float From = PickRunClipStart(Room, [&](float Start) { return float(Scorer->GetMontageTravel(RunClip, Start).Size2D()); });
			bRunClip = From >= 0.f && Scorer->PlaySoccerMontage(RunClip, RunClipRate, NAME_None, From) > 0.f;
			CelebAt = Scorer->GetActorLocation() - CelebFacing * 100.f;
			CelebStuck = 0.f;
		}
		if (bRunClip)
		{
			// His speed still reads as the clip's when somebody stands in his way, so measure the ground he makes.
			const FVector At = Scorer->GetActorLocation();
			CelebStuck = FVector::Dist2D(At, CelebAt) < 20.f * DeltaTime ? CelebStuck + DeltaTime : 0.f;
			CelebAt = At;
			const FAnimMontageInstance* Playing = Anim ? Anim->GetActiveInstanceForMontage(RunClip) : nullptr;
			Scorer->SetActorRotation(FMath::RInterpTo(Scorer->GetActorRotation(), CelebFacing.Rotation(), DeltaTime, 6.f));
			if (Playing && Playing->GetPosition() < RunClipStands && CelebStuck < 0.3f) { return; }
			CelebRunEnd = CelebTime;
			if (CelebStuck >= 0.3f) { PlayCelebration(Scorer); } // else he stands with his arms wide, and the clip goes on
			return;
		}
		if (Running < RunOffSeconds && FVector::Dist2D(Scorer->GetActorLocation(), CelebRunFrom) < CelebRunLength && (Running < 0.8f || Scorer->GetVelocity().Size2D() > 60.f))
		{
			// No faster than the clip that takes over, or he would brake as it does.
			const float ClipSpeed = bWantsClip ? RunClipRate * 2.f * float((Scorer->GetMontageTravel(RunClip, RunClipFrom) - Scorer->GetMontageTravel(RunClip, RunClipFrom + 0.5f)).Size2D()) : Scorer->RunSpeed;
			Scorer->AddMovementInput(CelebFacing, FMath::Clamp(ClipSpeed / Scorer->RunSpeed, 0.3f, 1.f));
			if (Running > 0.35f)
			{
				FVector LeftArm, RightArm;
				ArmsOf(Style, Running, LeftArm, RightArm);
				Scorer->PoseArms(LeftArm, RightArm);
			}
			return;
		}
		CelebRunEnd = CelebTime;
		Face(Scorer, Scorer->GetActorLocation() + CelebFacing);
		PlayCelebration(Scorer);
	}
	else if (IsHuddling())
	{
		// Seen from behind them the first mate is on his right, the second on his left (TickMate's spots).
		auto Mate = [this](int32 i) { return CelebMates.IsValidIndex(i) && CelebMates[i].bArrived ? CelebMates[i].Who.Get() : nullptr; };
		Huddle(*Scorer, Mate(1), Mate(0));
	}
	else if (Anim && !Anim->IsAnyMontagePlaying())
	{
		PlayCelebration(Scorer); // the clips are 2 to 4 s: go on with another one
	}
}

float USoccerConfrontationComponent::PickRunClipStart(float Room, TFunctionRef<float(float)> Travel)
{
	constexpr int32 Steps = 9;
	for (int32 i = 0; i <= Steps; ++i)
	{
		if (const float Start = FMath::Lerp(RunClipFrom, RunClipLatest, float(i) / Steps); Travel(Start) <= Room) { return Start; }
	}
	return INDEX_NONE;
}

void USoccerConfrontationComponent::ArmsOf(ERunStyle Style, float Time, FVector& OutLeft, FVector& OutRight)
{
	const float Beat = FMath::Sin(Time * 2.f * PI * 0.8f);
	switch (Style)
	{
	case ERunStyle::Aeroplane: // wings, tilting one way and the other
		OutLeft = FVector(5.f, -90.f, 8.f + 32.f * Beat);
		OutRight = FVector(5.f, 90.f, 8.f - 32.f * Beat);
		break;
	case ERunStyle::ArmsWide:
		OutLeft = FVector(25.f, -80.f, 45.f);
		OutRight = FVector(25.f, 80.f, 45.f);
		break;
	case ERunStyle::PointUp: // one finger to the sky, the other arm out for balance
		OutLeft = FVector(10.f, -55.f, -35.f);
		OutRight = FVector(15.f, 12.f + 6.f * Beat, 95.f);
		break;
	default: // the fist, punched
		OutLeft = FVector(15.f, -30.f, -30.f);
		OutRight = FVector(30.f, 14.f, 30.f + 30.f * FMath::Abs(FMath::Sin(Time * 2.f * PI * 1.1f)));
		break;
	}
}

float USoccerConfrontationComponent::HuddleHop() const
{
	return 20.f * FMath::Square(FMath::Sin(CelebTime * PI * 1.9f));
}

void USoccerConfrontationComponent::Huddle(ASoccerCharacter& Me, const ASoccerCharacter* Left, const ASoccerCharacter* Right)
{
	const USkeletalMeshComponent* Body = Me.GetBodyMesh();
	if (UAnimInstance* Anim = Body->GetAnimInstance(); Anim && Anim->IsAnyMontagePlaying())
	{
		Anim->Montage_Stop(0.3f); // his own celebration is over
	}
	const FVector Elbow = Body->GetBoneLocation(TEXT("lowerarm_l"));
	const float Bent = 0.85f * (FVector::Dist(Body->GetBoneLocation(TEXT("upperarm_l")), Elbow) + FVector::Dist(Elbow, Body->GetBoneLocation(TEXT("hand_l")))); // never a straight arm
	auto Arm = [&](const ASoccerCharacter* Other, FName Shoulder, float Side)
	{
		if (!Other)
		{
			return FVector(20.f, 25.f * Side, 90.f).GetClampedToMaxSize(Bent); // nobody there: up in the air
		}
		// Round the back of the one beside him, as far as the arm goes. Of the two arms that cross, the right one goes over.
		const FVector To = Other->GetBodyMesh()->GetBoneLocation(TEXT("neck_01")) - Other->GetActorForwardVector() * 16.f + FVector(0.f, 0.f, Side > 0.f ? 4.f : -16.f);
		return FVector(Me.GetActorTransform().InverseTransformVectorNoScale(To - Body->GetBoneLocation(Shoulder))).GetClampedToMaxSize(Bent);
	};
	Me.PoseArms(Arm(Left, TEXT("upperarm_l"), -1.f), Arm(Right, TEXT("upperarm_r"), 1.f), FMath::Max(HuddleHop(), 0.1f));
}

void USoccerConfrontationComponent::TickMate(int32 Index, ASoccerCharacter& Scorer)
{
	FMate& Mate = CelebMates[Index];
	ASoccerCharacter* Me = Mate.Who.Get();
	if (!Me || Me->IsDowned() || CelebTime < RunOffDelay + 0.2f * (Index + 1))
	{
		return;
	}
	UAnimInstance* Anim = Me->GetBodyMesh()->GetAnimInstance();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, CelebFacing);
	const FVector From = Me->GetActorLocation() - Scorer.GetActorLocation();
	// Shoulder to shoulder with him and just behind, so nobody is between him and the camera in front. The third stands wider.
	static constexpr float Spots[3][2] = { { 1.f, -0.25f }, { -1.f, -0.25f }, { 1.95f, -0.5f } };
	const FVector2D Spot(Spots[Index % 3][0] * HugDistance, Spots[Index % 3][1] * HugDistance);
	if (Mate.bArrived && IsHuddling() && Index < 3)
	{
		// First on his right, second on his left, the third outside the first.
		auto Other = [this](int32 i) { return CelebMates.IsValidIndex(i) && CelebMates[i].bArrived ? CelebMates[i].Who.Get() : nullptr; };
		const ASoccerCharacter* Left = Index == 0 ? &Scorer : (Index == 2 ? Other(0) : nullptr);
		const ASoccerCharacter* RightMan = Index == 1 ? &Scorer : (Index == 0 ? Other(2) : nullptr);
		Me->SetActorRotation(FMath::RInterpTo(Me->GetActorRotation(), CelebFacing.Rotation(), GetWorld()->GetDeltaSeconds(), 8.f)); // shoulder to shoulder, all to the camera
		Huddle(*Me, Left, RightMan);
		if (HuddleHop() > 3.f) // the last bit while he is off the ground, so his feet never slide
		{
			const FVector Step = (Scorer.GetActorLocation() + Right * Spot.X + CelebFacing * Spot.Y - Me->GetActorLocation()) * FVector(1.f, 1.f, 0.f);
			Me->AddActorWorldOffset(Step.GetClampedToMaxSize(150.f * GetWorld()->GetDeltaSeconds()), true);
		}
		return;
	}
	if (Mate.bArrived)
	{
		if (Anim && !Anim->IsAnyMontagePlaying()) { PlayCelebration(Me); }
		return;
	}
	const float Ahead = FVector::DotProduct(From, CelebFacing), Side = FVector::DotProduct(From, Right);
	FVector Target = Scorer.GetActorLocation() + Right * Spot.X + CelebFacing * Spot.Y;
	if (Ahead > 0.f)
	{
		Target = Scorer.GetActorLocation() + Right * (Side >= 0.f ? 330.f : -330.f) - CelebFacing * 60.f; // round him and past him, not through the shot
	}
	else if (Side * Spot.X < 0.f)
	{
		Target = Scorer.GetActorLocation() + Right * Spot.X - CelebFacing * 160.f; // his place is on the other side: behind the scorer's back
	}
	const FVector To = (Target - Me->GetActorLocation()) * FVector(1.f, 1.f, 0.f);
	if (HasRunOff() && To.Size() < 25.f)
	{
		Mate.bArrived = true;
		Me->SetSprinting(false);
		Face(Me, Me->GetActorLocation() + CelebFacing * 2.f - Right * FMath::Sign(Spot.X)); // half to the camera, half to him
		PlayCelebration(Me);
		return;
	}
	Me->SetSprinting(To.Size() > 600.f);
	Me->AddMovementInput(To.GetSafeNormal(), FMath::Clamp(To.Size() / 150.f, HasRunOff() ? 0.35f : 0.f, 1.f)); // while he still runs they fall in beside him, and must not overshoot
}

void USoccerConfrontationComponent::TickLoser(int32 Index, const ASoccerCharacter* Scorer)
{
	ASoccerCharacter* Me = CelebLosers[Index].Get();
	UAnimInstance* Anim = Me ? Me->GetBodyMesh()->GetAnimInstance() : nullptr;
	if (!Me || !Anim || Me->IsDowned() || CelebTime < 0.9f + 0.3f * Index)
	{
		return;
	}
	const UAnimMontage* Active = Anim->GetCurrentActiveMontage(); // not IsSlotActive: that lags for a body that poses every few frames, and he would stop dead meanwhile
	const bool bHeadDown = Active && Active->IsValidSlot(HeadDownSlot);
	if (Active && !bHeadDown)
	{
		return; // a dive or a tackle to finish first
	}
	const FVector To = (Me->HomeLocation - Me->GetActorLocation()) * FVector(1.f, 1.f, 0.f);
	if (To.Size() < 120.f)
	{
		if (bHeadDown) { Anim->StopSlotAnimation(0.3f, HeadDownSlot); }
		return;
	}
	FVector Dir = To.GetSafeNormal();
	if (Scorer)
	{
		// Give the celebration and its camera a wide berth: out of that strip if he is in it, then round the edge of it.
		const FVector From = Scorer->GetActorLocation() * FVector(1.f, 1.f, 0.f), At = Me->GetActorLocation() * FVector(1.f, 1.f, 0.f);
		const FVector Away = At - FMath::ClosestPointOnSegment(At, From, From + CelebFacing * 750.f);
		const FVector Out = Away.GetSafeNormal(UE_SMALL_NUMBER, FVector::CrossProduct(FVector::UpVector, CelebFacing));
		if (Away.Size() < 430.f)
		{
			Dir = Out;
		}
		else if (const float In = FVector::DotProduct(Dir, Out); Away.Size() < 600.f && In < 0.f)
		{
			Dir -= Out * In;
			if (Dir.Size() < 0.25f)
			{
				if (bHeadDown) { Anim->StopSlotAnimation(0.3f, HeadDownSlot); }
				return; // his place is on the far side of it: he waits
			}
			Dir = Dir.GetSafeNormal();
		}
	}
	Me->AddMovementInput(Dir, WalkOffSpeed / FMath::Max(Me->RunSpeed, 1.f));
	if (!bHeadDown && Me->GetVelocity().Size2D() > 60.f && FVector::DotProduct(Me->GetActorForwardVector(), Dir) > 0.85f)
	{
		PlayHeadDown(*Me); // turned for home: heads go down
	}
}

void USoccerConfrontationComponent::EndCelebration()
{
	if (bCelebrating)
	{
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (It->bIsReferee)
			{
				continue;
			}
			It->Combat->StandUp(); // the kickoff follows, behind a cut
			It->SetSprinting(false);
			It->Stamina = It->MaxStamina; // everyone has had a breather; a skipped celebration must not differ
			It->SelectionRing->SetVisibility(It->IsPlayerControlled());
		}
		if (ASoccerCharacter* Scorer = CelebScorer.Get())
		{
			Scorer->ApplyPerformanceTier(Scorer->IsPlayerControlled());
		}
		for (const TWeakObjectPtr<AController>& AI : ParkedAI)
		{
			if (AI.IsValid()) { AI->SetActorTickEnabled(true); }
		}
	}
	CelebScorer.Reset();
	CelebMates.Reset();
	CelebLosers.Reset();
	LastOwn.Reset();
	ParkedAI.Reset();
	bCelebrating = bRunStarted = bRunClip = bRunClipTried = false;
	CelebTime = 0.f;
	CelebRunEnd = CelebHugFrom = -1.f;
}
