#include "Combat/SoccerCombatComponent.h"
#include "Combat/SoccerImpactShake.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraShakeBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "SoccerAnimNotifies.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "Rules/SoccerFoulComponent.h"
#include "SoccerBall.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerCombat, Log, All);

USoccerCombatComponent::USoccerCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	ImpactShake = USoccerImpactShake::StaticClass();
}

ASoccerCharacter* USoccerCombatComponent::Self() const
{
	return Cast<ASoccerCharacter>(GetOwner());
}

bool USoccerCombatComponent::IsStompable(bool bVictimDowned, bool bSameTeam, bool bVictimIsReferee, float Distance2D, float Range)
{
	return bVictimDowned && !bSameTeam && !bVictimIsReferee && Distance2D <= Range;
}

float USoccerCombatComponent::PickDownTime(const FVector2f& Range, float Roll)
{
	return FMath::Lerp(Range.X, FMath::Max(Range.X, Range.Y), FMath::Clamp(Roll, 0.f, 1.f));
}

void USoccerCombatComponent::FaceTowards(const FVector& Location) const
{
	ASoccerCharacter* Me = Self();
	FVector To = Location - Me->GetActorLocation();
	To.Z = 0.f;
	if (!To.IsNearlyZero())
	{
		Me->SetActorRotation(To.Rotation());
	}
}

ASoccerCharacter* USoccerCombatComponent::FindKickVictim() const
{
	const ASoccerCharacter* Me = Self();
	const ASoccerBall* Ball = Me->GetBall();
	ASoccerCharacter* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		const FVector To = It->GetActorLocation() - Me->GetActorLocation();
		const float Dist = To.Size2D();
		if (It->bIsReferee || It->Team == Me->Team || It->IsDowned() || Dist > KickSearchDistance
			|| FVector::DotProduct(Me->GetActorForwardVector(), To.GetSafeNormal2D()) < KickSearchMinDot)
		{
			continue;
		}
		const float Score = Dist - (Ball && Ball->Dribbler == *It ? 1000.f : 0.f); // the carrier wins over a nearer bystander
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = *It;
		}
	}
	return Best;
}

float USoccerCombatComponent::BeginFlyingKick(ASoccerCharacter* Victim)
{
	ASoccerCharacter* Me = Self();
	CancelAttack(); // a stomp still waiting for its hit must not consume this kick's victim
	PendingVictim = Victim;
	UAnimMontage* Clip = Me->FlyingKickMontage;
	const FAnimNotifyEvent* Impact = Clip ? Clip->Notifies.FindByPredicate([](const FAnimNotifyEvent& Event) { return Cast<USoccerImpactNotify>(Event.Notify) != nullptr; }) : nullptr;
	const FVector Leap = Me->GetMontageTravel(Clip) - (Impact ? Me->GetMontageTravel(Clip, Impact->GetTriggerTime()) : FVector::ZeroVector); // until the foot lands
	float Scale = 1.f;
	if (Victim)
	{
		FaceTowards(Victim->GetActorLocation());
		// Land with the two capsules just touching. Not with a Motion Warping target: blocked by the victim, it makes up for the missing way at any speed.
		const float Touching = Me->GetCapsuleComponent()->GetScaledCapsuleRadius() + Victim->GetCapsuleComponent()->GetScaledCapsuleRadius();
		Scale = FMath::Clamp((FVector::Dist2D(Me->GetActorLocation(), Victim->GetActorLocation()) - Touching) / FMath::Max(Leap.Size2D(), 1.f), ASoccerCharacter::HoldStill, 1.5f);
	}
	if (Leap.Size2D() > 30.f)
	{
		Me->AddActorWorldRotation(FRotator(0.f, -Leap.Rotation().Yaw, 0.f)); // the Cat's clip leaps 42 degrees to the side of its first pose
	}
	return Me->PlaySoccerMontage(Clip, 1.f, NAME_None, 0.f, Scale);
}

bool USoccerCombatComponent::TryStomp()
{
	ASoccerCharacter* Me = Self();
	const float Now = GetWorld()->GetTimeSeconds();
	if (Me->IsDowned() || Me->IsKickPending() || Now < NextStompTime)
	{
		return false;
	}
	ASoccerCharacter* Target = nullptr;
	float BestDist = StompRange;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		const float Dist = FVector::Dist2D(It->GetActorLocation(), Me->GetActorLocation());
		if (IsStompable(It->IsDowned(), It->Team == Me->Team, It->bIsReferee, Dist, BestDist))
		{
			Target = *It;
			BestDist = Dist;
		}
	}
	if (!Target)
	{
		return false;
	}
	NextStompTime = Now + StompCooldown;
	FaceTowards(Target->GetActorLocation());
	const bool bHead = FMath::RandBool();
	UAnimMontage* Montage = bHead ? Me->HeadKickMontage.Get() : Me->StompMontage.Get();
	if (!Montage)
	{
		Montage = bHead ? Me->StompMontage.Get() : Me->HeadKickMontage.Get(); // Maya has no Duck stomp or Cat head kick: use the character's other attack
	}
	const float Length = Me->PlaySoccerMontage(Montage, 1.f, NAME_None, 0.f, ASoccerCharacter::HoldStill); // the victim's capsule is in the way
	UE_LOG(LogSoccerCombat, Display, TEXT("Stomp: %s %s %s, montage %s %.2fs"), *Me->GetName(), bHead ? TEXT("head-kicks") : TEXT("stomps"), *Target->GetName(),
		*GetNameSafe(Montage), Length);
	if (ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); Mode && Mode->Fouls)
	{
		Mode->Fouls->ReportTackle(Me, Target, false, false, false, true); // a stomp is always a red (DA_FoulRules)
	}
	if (Length > 0.f)
	{
		// The montage's Impact notify lands the hit on Maya's contact frame; this timer is the cap if it comes late or the montage has none (Impact is safe to call twice).
		PendingVictim = Target;
		bStompPending = true;
		GetWorld()->GetTimerManager().SetTimer(StompTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { Impact(); }),
			FMath::Max(FMath::Min(Length, StompMaxImpactDelay), 0.01f), false); // a rate of 0 would clear the timer instead of firing it
	}
	else
	{
		Impact(Target);
	}
	return true;
}

void USoccerCombatComponent::Impact(ASoccerCharacter* Victim)
{
	ASoccerCharacter* Me = Self();
	const bool bWasStomp = bStompPending;
	GetWorld()->GetTimerManager().ClearTimer(StompTimer);
	bStompPending = false;
	if (bWasStomp && Me->IsDowned())
	{
		PendingVictim.Reset(); // the stomper was knocked down before its foot landed
		return;
	}
	if (!Victim)
	{
		Victim = PendingVictim.Get();
		if (!Victim || FVector::Dist2D(Victim->GetActorLocation(), Me->GetActorLocation()) > ImpactMaxDistance)
		{
			return;
		}
	}
	PendingVictim.Reset();
	if (bWasStomp && !Victim->IsDowned())
	{
		return; // the target got up during the wind-up: a stomp must not floor a standing player
	}
	const bool bStomp = Victim->IsDowned(); // a stomp lands on someone already down: no new fall, just the feel
	UE_LOG(LogSoccerCombat, Display, TEXT("Impact: %s lands on %s (%s)"), *Me->GetName(), *Victim->GetName(), bStomp ? TEXT("already down") : TEXT("falls"));
	if (bStomp)
	{
		Victim->Combat->ReceiveStomp();
	}
	else
	{
		Victim->Combat->ReceiveHit(Me);
	}

	// Hit-stop: both fighters freeze for a blink. World time is untouched, so the timer is in real seconds.
	if (HitStopTime > 0.f)
	{
		ReleaseHitStop();
		Me->CustomTimeDilation = HitStopDilation;
		Victim->CustomTimeDilation = HitStopDilation;
		HitStopOther = Victim;
		GetWorld()->GetTimerManager().SetTimer(HitStopTimer, this, &USoccerCombatComponent::ReleaseHitStop, HitStopTime, false);
	}
	if (ImpactShake)
	{
		UGameplayStatics::PlayWorldCameraShake(GetWorld(), ImpactShake, Victim->GetActorLocation(), 0.f, 3000.f);
	}
	if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
	{
		GS->BroadcastMatchEvent(EMatchEvent::BigHit, Victim->GetActorLocation());
	}
}

void USoccerCombatComponent::ReleaseHitStop()
{
	GetWorld()->GetTimerManager().ClearTimer(HitStopTimer);
	if (ASoccerCharacter* Me = Self())
	{
		Me->CustomTimeDilation = 1.f;
	}
	if (HitStopOther.IsValid())
	{
		HitStopOther->CustomTimeDilation = 1.f;
		HitStopOther.Reset();
	}
}

void USoccerCombatComponent::ReceiveHit(ASoccerCharacter* Attacker)
{
	ASoccerCharacter* Me = Self();
	if (bDowned)
	{
		return;
	}
	GoDown();
	bOnFront = false; // the kicks throw him onto his back

	// The paired Maya fall starts at its contact frame; a character without one falls with the Mixamo clip from the start.
	UAnimMontage* FallMontage = Me->HitFromKickMontage ? Me->HitFromKickMontage.Get() : Me->HitFallMontage.Get();
	float Start = Me->HitFromKickMontage ? Me->HitFromKickStart : 0.f;
	if (FallMontage && Start >= FallMontage->GetPlayLength()) // a start at or past the end would play nothing
	{
		UE_LOG(LogSoccerCombat, Warning, TEXT("%s: HitFromKickStart %.2fs is past the end of %s, using HitFallMontage"), *Me->GetName(), Start, *FallMontage->GetName());
		FallMontage = Me->HitFallMontage.Get();
		Start = 0.f;
	}
	float FallRate = 1.f;
	float Fall = 0.f;
	if (FallMontage)
	{
		ComputeFall(FallMontage->GetPlayLength(), Start, MaxFallTime, FallRate, Fall);
		if (Attacker)
		{
			FaceTowards(Attacker->GetActorLocation());
			// The hit throws the body away from the attacker: turn it so the clip's own travel goes that way (a fall onto the back faces the attacker).
			if (const FVector Travel = Me->GetMontageTravel(FallMontage, Start); Travel.Size2D() > 30.f)
			{
				Me->AddActorWorldRotation(FRotator(0.f, 180.f - Travel.Rotation().Yaw, 0.f));
			}
		}
		Me->PlaySoccerMontage(FallMontage, FallRate, NAME_None, Start);
	}
	LieAfter(Fall, DownTimeRange);
	UE_LOG(LogSoccerCombat, Display, TEXT("Hit: %s is down for %.1fs after a %.2fs fall (%s from %.2fs)"), *Me->GetName(), LieUntil - LieStart, Fall, *GetNameSafe(FallMontage), Start);
}

void USoccerCombatComponent::GoDown()
{
	ASoccerCharacter* Me = Self();
	bDowned = true;
	bGettingUp = false;
	Me->EndTackle(); // his own tackle or stomp is off
	Me->CancelKick();
	Me->GetCharacterMovement()->StopMovementImmediately(); // from here the fall clip's root motion moves the body; input is ignored while downed
	Me->SetSprinting(false);
}

bool USoccerCombatComponent::FallsForward(const FVector& Facing, const FVector& Run, const FVector& Blow)
{
	return FVector::DotProduct(Run - Blow * 0.5f, Facing) >= 0.f;
}

void USoccerCombatComponent::Trip(const FVector& Blow)
{
	ASoccerCharacter* Me = Self();
	if (bDowned)
	{
		return;
	}
	const FVector Run = Me->GetVelocity() * FVector(1.f, 1.f, 0.f);
	const bool bFront = FallsForward(Me->GetActorForwardVector(), Run, Blow);
	UAnimMontage* Fall = bFront ? Me->FallFrontMontage.Get() : Me->FallBackMontage.Get();
	if (!Fall)
	{
		Me->Stagger(Blow * 0.6f, true); // the referee has no such clip
		return;
	}
	GoDown();
	bOnFront = bFront;
	// The clip sets off at its own speed; he goes on with his. The fall onto the back starts on the spot, so there it is the way of the whole clip that grows.
	constexpr float First = 0.2f, BackPace = 200.f;
	const FVector Off = Me->GetBodyMesh()->ConvertLocalRootMotionToWorld(Fall->ExtractRootMotionFromTrackRange(0.f, First, FAnimExtractContext())).GetTranslation();
	const float Scale = bFront ? FMath::Clamp(float(Run.Size2D()) * First / FMath::Max(float(Off.Size2D()), 1.f), 0.4f, 2.f) : FMath::Clamp(float(Run.Size2D()) / BackPace, 1.f, 2.5f);
	Me->PlaySoccerMontage(Fall, 1.f, NAME_None, 0.f, Scale);
	LieAfter(Fall->GetPlayLength(), TripDownTimeRange);
	UE_LOG(LogSoccerCombat, Display, TEXT("Trip: %s goes over onto his %s at %.0f cm/s, down for %.1fs"), *Me->GetName(), bFront ? TEXT("front") : TEXT("back"), Run.Size2D(), LieUntil - LieStart);
}

ERecovery USoccerCombatComponent::GetRecovery() const
{
	const float Now = GetWorld()->GetTimeSeconds();
	return bDowned ? (bGettingUp ? ERecovery::GettingUp : (Now < LieStart ? ERecovery::Falling : ERecovery::Lying)) : (Now < BalanceUntil ? ERecovery::Balancing : ERecovery::None);
}

float USoccerCombatComponent::GetBalance() const
{
	return BalanceTime > 0.f ? FMath::Clamp(1.f - (BalanceUntil - float(GetWorld()->GetTimeSeconds())) / BalanceTime, 0.f, 1.f) : 1.f;
}

void USoccerCombatComponent::LieAfter(float Fall, const FVector2f& Range)
{
	const float Lie = PickDownTime(Range, FMath::FRand());
	LieStart = GetWorld()->GetTimeSeconds() + Fall;
	LieUntil = LieStart + Lie;
	GetWorld()->GetTimerManager().SetTimer(LieTimer, this, &USoccerCombatComponent::StartLying, FMath::Max(Fall, 0.01f), false);
}

void USoccerCombatComponent::ComputeFall(float Length, float Start, float MaxFall, float& OutRate, float& OutDuration)
{
	const float Left = FMath::Max(Length - Start, 0.f);
	OutRate = FMath::Max(1.f, Left / FMath::Max(MaxFall, 0.1f)); // MaxFallTime has ClampMin 0.1, the same floor keeps the rate sane
	OutDuration = Left / OutRate;
}

void USoccerCombatComponent::ReceiveStomp()
{
	ASoccerCharacter* Me = Self();
	const float Now = GetWorld()->GetTimeSeconds();
	UAnimMontage* Reaction = Me->HitFromStompMontage;
	if (!bDowned || !Reaction || Now < LieStart || Now >= LieUntil) // only while lying: not mid-fall, not getting up
	{
		return;
	}
	const float Left = FMath::Max(Reaction->GetPlayLength() - Me->HitFromStompStart, 0.f);
	Me->PlaySoccerMontage(Reaction, 1.f, NAME_None, Me->HitFromStompStart);
	UE_LOG(LogSoccerCombat, Display, TEXT("Stomp reaction: %s plays %s from %.2fs"), *Me->GetName(), *GetNameSafe(Reaction), Me->HitFromStompStart);
	// The reaction replaces the FallenIdle that was playing: lie again once it ends (the get-up time LieUntil stays as it was).
	// Never hold the victim past LieUntil: StartLying goes to the get-up once the time is up.
	GetWorld()->GetTimerManager().SetTimer(LieTimer, this, &USoccerCombatComponent::StartLying, FMath::Clamp(Left, 0.01f, FMath::Max(LieUntil - Now, 0.01f)), false);
}

void USoccerCombatComponent::StartLying()
{
	ASoccerCharacter* Me = Self();
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= LieUntil)
	{
		StartGetUp();
		return;
	}
	// One short clip, on the side he fell on: replay it back to back until the lie time is up.
	UAnimMontage* Lie = bOnFront ? Me->LieFrontMontage.Get() : Me->LieBackMontage.Get();
	const float Length = Me->PlaySoccerMontage(Lie ? Lie : Me->FallenIdleMontage.Get());
	const float Next = FMath::Min(LieUntil - Now, Length > 0.f ? Length : LieUntil - Now);
	GetWorld()->GetTimerManager().SetTimer(LieTimer, this, &USoccerCombatComponent::StartLying, FMath::Max(Next, 0.01f), false);
}

void USoccerCombatComponent::StartGetUp()
{
	ASoccerCharacter* Me = Self();
	bGettingUp = true;
	UAnimMontage* Up = bOnFront ? Me->UpFrontMontage.Get() : Me->UpBackMontage.Get();
	const float Length = Me->PlaySoccerMontage(Up ? Up : Me->GetUpMontage.Get());
	GetWorld()->GetTimerManager().SetTimer(LieTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		FinishGetUp();
		BalanceUntil = GetWorld()->GetTimeSeconds() + BalanceTime; // not after StandUp: a camera cut hides that one
		Self()->FindBalance(BalanceTime);
	}), Length > 0.f ? Length : GetUpFallbackTime, false);
}

void USoccerCombatComponent::FinishGetUp()
{
	ASoccerCharacter* Me = Self();
	bDowned = false;
	bGettingUp = false;
	UE_LOG(LogSoccerCombat, Display, TEXT("Hit: %s is back up"), *Me->GetName());
}

void USoccerCombatComponent::CancelAttack()
{
	GetWorld()->GetTimerManager().ClearTimer(StompTimer);
	bStompPending = false;
	PendingVictim.Reset();
}

void USoccerCombatComponent::StandUp()
{
	if (bDowned)
	{
		GetWorld()->GetTimerManager().ClearTimer(LieTimer);
		FinishGetUp();
	}
}

void USoccerCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		ReleaseHitStop();
		World->GetTimerManager().ClearTimer(LieTimer);
		World->GetTimerManager().ClearTimer(StompTimer);
	}
	Super::EndPlay(Reason);
}
