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
#include "MotionWarpingComponent.h"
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
	PendingVictim = Victim;
	if (Victim)
	{
		FaceTowards(Victim->GetActorLocation());
		if (UMotionWarpingComponent* Warp = Me->FindComponentByClass<UMotionWarpingComponent>())
		{
			Warp->AddOrUpdateWarpTargetFromLocationAndRotation(TEXT("AttackTarget"), Victim->GetActorLocation(), (-Me->GetActorForwardVector()).Rotation());
		}
	}
	return Me->PlaySoccerMontage(Me->FlyingKickMontage);
}

bool USoccerCombatComponent::TryStomp()
{
	ASoccerCharacter* Me = Self();
	const float Now = GetWorld()->GetTimeSeconds();
	if (Me->IsDowned() || Now < NextStompTime)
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
	const float Length = Me->PlaySoccerMontage(Montage ? Montage : Me->StompMontage.Get());
	UE_LOG(LogSoccerCombat, Display, TEXT("Stomp: %s %s %s, montage %.2fs"), *Me->GetName(), bHead ? TEXT("head-kicks") : TEXT("stomps"), *Target->GetName(), Length);
	if (ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); Mode && Mode->Fouls)
	{
		Mode->Fouls->ReportTackle(Me, Target, false, false, false, true); // a stomp is always a red (DA_FoulRules)
	}
	Impact(Target);
	return true;
}

void USoccerCombatComponent::Impact(ASoccerCharacter* Victim)
{
	ASoccerCharacter* Me = Self();
	if (!Victim)
	{
		Victim = PendingVictim.Get();
		if (!Victim || FVector::Dist2D(Victim->GetActorLocation(), Me->GetActorLocation()) > ImpactMaxDistance)
		{
			return;
		}
	}
	PendingVictim.Reset();
	const bool bStomp = Victim->IsDowned(); // a stomp lands on someone already down: no new fall, just the feel
	if (!bStomp)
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
	bDowned = true;
	if (Attacker)
	{
		FaceTowards(Attacker->GetActorLocation()); // the fall clip is a fall onto the back
	}
	UCharacterMovementComponent* Move = Me->GetCharacterMovement();
	Move->StopMovementImmediately();
	Move->DisableMovement();
	Me->SetSprinting(false);

	const float NaturalFall = Me->HitFallMontage ? Me->HitFallMontage->GetPlayLength() : 0.f;
	const float FallRate = FMath::Max(1.f, NaturalFall / MaxFallTime);
	const float Fall = Me->PlaySoccerMontage(Me->HitFallMontage, FallRate) / FallRate; // the returned length is at rate 1
	const float Lie = PickDownTime(DownTimeRange, FMath::FRand());
	LieUntil = GetWorld()->GetTimeSeconds() + Fall + Lie;
	UE_LOG(LogSoccerCombat, Display, TEXT("Hit: %s is down for %.1fs after a %.2fs fall"), *Me->GetName(), Lie, Fall);
	GetWorld()->GetTimerManager().SetTimer(LieTimer, this, &USoccerCombatComponent::StartLying, FMath::Max(Fall, 0.01f), false);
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
	// FallenIdle is one short clip: replay it back to back until the lie time is up.
	const float Length = Me->PlaySoccerMontage(Me->FallenIdleMontage);
	const float Next = FMath::Min(LieUntil - Now, Length > 0.f ? Length : LieUntil - Now);
	GetWorld()->GetTimerManager().SetTimer(LieTimer, this, &USoccerCombatComponent::StartLying, FMath::Max(Next, 0.01f), false);
}

void USoccerCombatComponent::StartGetUp()
{
	ASoccerCharacter* Me = Self();
	const float Length = Me->PlaySoccerMontage(Me->GetUpMontage);
	GetWorld()->GetTimerManager().SetTimer(LieTimer, this, &USoccerCombatComponent::FinishGetUp, Length > 0.f ? Length : GetUpFallbackTime, false);
}

void USoccerCombatComponent::FinishGetUp()
{
	ASoccerCharacter* Me = Self();
	bDowned = false;
	Me->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	UE_LOG(LogSoccerCombat, Display, TEXT("Hit: %s is back up"), *Me->GetName());
}

void USoccerCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		ReleaseHitStop();
		World->GetTimerManager().ClearTimer(LieTimer);
	}
	Super::EndPlay(Reason);
}
