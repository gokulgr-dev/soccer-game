#include "SoccerBall.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"

ASoccerBall::ASoccerBall()
{
	PrimaryActorTick.bCanEverTick = true;
	// After physics, so the ball steers from this frame's simulated position (and after the dribbler moved).
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		Mesh->SetStaticMesh(Sphere.Object);
	}
	Mesh->SetWorldScale3D(FVector(0.5f)); // engine sphere is 100 cm; arcade ball is 50 cm so it reads at broadcast distance
	// Panel-line ball material from Tools/ue_build_match_art.py; the engine sphere has none and renders black in shade.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BallMat(TEXT("/Game/Props/Ball/MI_Ball.MI_Ball"));
	if (BallMat.Succeeded())
	{
		Mesh->SetMaterial(0, BallMat.Object);
	}
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	// Players don't block the ball: the dribble steers it, and a capsule shove would fight that. Tackles use reach checks.
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Mesh->SetSimulatePhysics(true);
	Mesh->BodyInstance.SetMassOverride(0.43f); // field only; SetMassOverrideInKg needs GEngine, which the CDO doesn't have
	Mesh->SetLinearDamping(0.4f);
	Mesh->SetAngularDamping(0.6f);
	Mesh->BodyInstance.bOverrideMaxAngularVelocity = true;
	Mesh->BodyInstance.MaxAngularVelocity = 7200.f; // deg/s: rolls along up to 3100 cm/s; the engine's 3600 made a faster ball slide
	Mesh->SetNotifyRigidBodyCollision(true);
}

void ASoccerBall::AttachToDribbler(ASoccerCharacter* Character)
{
	EndHold();
	bDead = false;
	Dribbler = Character;
	LastToucher = Character;
	PassTarget = nullptr;
}

void ASoccerBall::HoldBy(ASoccerCharacter* Keeper)
{
	AttachToDribbler(Keeper);
	bHeld = true;
	HeldSince = GetWorld()->GetTimeSeconds();
	HeldFrom = GetActorLocation();
	Mesh->SetSimulatePhysics(false);
}

void ASoccerBall::EndHold()
{
	if (bHeld)
	{
		bHeld = false;
		Mesh->SetSimulatePhysics(true);
		Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
}

float ASoccerBall::TickTouches()
{
	const float Now = GetWorld()->GetTimeSeconds();
	const USkeletalMeshComponent* Body = Dribbler->GetBodyMesh();
	// How far the right foot is ahead of the hips; the touch is where its swing forward ends.
	const float Foot = Body ? FVector::DotProduct(Body->GetBoneLocation(TEXT("foot_r")) - Body->GetBoneLocation(TEXT("pelvis")), Dribbler->GetActorForwardVector()) : 0.f;
	const bool bSwung = LastFoot < 18.f && Foot >= 18.f;
	LastFoot = Foot;
	const float Since = Now - LastTouch;
	if ((bSwung && Since > 0.22f) || Since > MaxTouchGap)
	{
		TouchGap = FMath::Clamp(Since, 0.25f, MaxTouchGap); // the next stride takes as long as this one
		LastTouch = Now;
		return 0.f;
	}
	return TouchCurve(Since, TouchGap);
}

void ASoccerBall::Push(const FVector& Velocity)
{
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->SetPhysicsAngularVelocityInRadians(FVector::CrossProduct(FVector::UpVector, Velocity) / SoccerPitch::BallRestZ);
}

bool ASoccerBall::IsAtFeetOf(const ASoccerCharacter& Player) const
{
	return GetActorLocation().Z - (Player.GetActorLocation().Z - Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) < PickupMaxHeight;
}

ASoccerCharacter* ASoccerBall::GetReceiver() const
{
	ASoccerCharacter* To = PassTarget.Get();
	const FVector Velocity = Mesh->GetPhysicsLinearVelocity();
	return To && !To->IsDowned() && Velocity.Size2D() > 200.f
		&& FVector::DotProduct(Velocity.GetSafeNormal2D(), (To->GetActorLocation() - GetActorLocation()).GetSafeNormal2D()) > 0.3f ? To : nullptr;
}

void ASoccerBall::Release()
{
	EndHold();
	bDead = false;
	Dribbler = nullptr;
	PassTarget = nullptr;
	if (ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>())
	{
		Mode->KickoffTaker = nullptr; // the ball has left him, whoever he was and however it went
	}
}

void ASoccerBall::SetDead(ASoccerCharacter* Taker)
{
	Release();
	bDead = true;
	DeadBallTaker = Taker;
}

void ASoccerBall::Kick(FVector Velocity, ASoccerCharacter* Kicker)
{
	Release();
	LastToucher = Kicker;
	IgnoredKicker = Kicker;
	IgnoreKickerUntil = GetWorld()->GetTimeSeconds() + KickerIgnoreTime;
	// It keeps the roll it had in the direction it now goes. Roll in any other direction would bend a square pass out of a sprint.
	const FVector Way = Velocity.GetSafeNormal2D();
	Push(Way * FMath::Max(FVector::DotProduct(Mesh->GetPhysicsLinearVelocity(), Way), 0.f));
	Mesh->SetPhysicsLinearVelocity(Velocity);
}

bool ASoccerBall::IsLockedOut(const ASoccerCharacter* Player) const
{
	if (bDead)
	{
		return !MayPlayDead(Player, DeadBallTaker.Get());
	}
	if (const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); GM && GM->IsWaitingForRestart())
	{
		return true;
	}
	return Player == IgnoredKicker.Get() && GetWorld()->GetTimeSeconds() < IgnoreKickerUntil;
}

FVector ASoccerBall::ComputeDribbleVelocity(const FVector& BallLocation, const FVector& DribblerLocation, const FVector& DribblerForward,
	const FVector& DribblerVelocity, float Lead, float Stiffness)
{
	const FVector Target = DribblerLocation + DribblerForward.GetSafeNormal2D() * Lead;
	const FVector Error = (Target - BallLocation) * FVector(1.f, 1.f, 0.f);
	return DribblerVelocity * FVector(1.f, 1.f, 0.f) + Error * Stiffness;
}

#if !UE_BUILD_SHIPPING
/** QA: a free ball whose middle goes through the middle of a player. Nothing stops it there: only a pick-up, a tackle or a save does. */
void ASoccerBall::LogBodyPass(const FVector& Now)
{
	const FVector From = PassFrom;
	PassFrom = Now;
	const float Speed = Mesh->GetPhysicsLinearVelocity().Size();
	if (Dribbler || Speed < 300.f || FVector::Dist(From, Now) > 300.f)
	{
		return;
	}
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		const float Feet = It->GetActorLocation().Z - It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (It->IsDowned() || IsLockedOut(*It) || Now.Z - Feet > 170.f || (*It == LastPassed.Get() && GetWorld()->GetTimeSeconds() - LastPassTime < 0.5f)
			|| FMath::PointDistToSegment(It->GetActorLocation() * FVector(1.f, 1.f, 0.f), From * FVector(1.f, 1.f, 0.f), Now * FVector(1.f, 1.f, 0.f)) > 25.f)
		{
			continue;
		}
		LastPassed = *It;
		LastPassTime = GetWorld()->GetTimeSeconds();
		const UAnimInstance* Anim = It->GetBodyMesh()->GetAnimInstance();
		UE_LOG(LogTemp, Display, TEXT("BodyPass: %.2f %s%s, %.0f cm/s, %.0f above his feet, clip %s"), LastPassTime, *It->GetName(),
			It->bIsReferee ? TEXT(" (referee)") : (It->FormationRole == EFormationRole::Keeper ? TEXT(" (keeper)") : TEXT("")), Speed, Now.Z - Feet, *GetNameSafe(Anim ? Anim->GetCurrentActiveMontage() : nullptr));
	}
}
#endif

void ASoccerBall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const FVector BallLocation = GetActorLocation();
#if !UE_BUILD_SHIPPING
	LogBodyPass(BallLocation);
#endif
	if (Dribbler && !IsValid(Dribbler))
	{
		Release(); // destroyed (red card, respawn) but not yet garbage collected
	}
	if (Dribbler && bHeld)
	{
		if (Dribbler->IsDowned())
		{
			Release(); // knocked over with it
			return;
		}
		// Hands are for his own box, and not for ever: after that it is a ball at his feet, which can be won.
		if (!SoccerKeeper::IsInBox(Dribbler->GetActorLocation(), Dribbler->HomeLocation.X)
			|| (Dribbler->IsPlayerControlled() && !Dribbler->IsKickPending() && GetWorld()->GetTimeSeconds() - HeldSince > MaxHumanHold))
		{
			AttachToDribbler(Dribbler);
			return;
		}
		// From where he met it into his arms, in a moment and not in one frame.
		const float In = FMath::SmoothStep(0.f, 0.25f, float(GetWorld()->GetTimeSeconds()) - HeldSince);
		SetActorLocation(FMath::Lerp(HeldFrom, Dribbler->GetHoldPoint(), In), false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}
	if (Dribbler)
	{
		if (FVector::Dist2D(BallLocation, Dribbler->GetActorLocation()) > DribbleBreakDistance)
		{
			Release(); // ran away from it, bounced off something, or the dribbler was launched
			return;
		}
		float SkillT = 0.f;
		FRotator SkillFrame;
		if (const ESoccerSkill Skill = Dribbler->GetSkill(SkillT, SkillFrame); Skill != ESoccerSkill::None)
		{
			// His foot leads it: straight to where the move has it, but never faster than a ball can be pushed.
			const FVector Want = Dribbler->GetActorLocation() + SkillFrame.RotateVector(SoccerSkill::Pose(Skill, SkillT, Dribbler->GetSkillSide()).Ball);
			FVector Velocity = ((Want - BallLocation) * FVector(1.f, 1.f, 0.f) * FMath::Min(18.f, 1.f / FMath::Max(DeltaSeconds, UE_KINDA_SMALL_NUMBER)) + Dribbler->GetVelocity() * FVector(1.f, 1.f, 0.f)).GetClampedToMaxSize(1100.f);
			Velocity.Z = Mesh->GetPhysicsLinearVelocity().Z;
			Push(Velocity);
			LastTouch = GetWorld()->GetTimeSeconds();
			return;
		}
		// Nearest right after the foot has caught up with it, then it rolls ahead: the touches, instead of a ball on a stick.
		const float Pace = FMath::Clamp(Dribbler->GetVelocity().Size2D() / 400.f, 0.f, 1.f);
		const float Lead = (Dribbler->IsSprinting() ? SprintDribbleLead : DribbleLead) + TouchRoll * Pace * (TickTouches() - 0.6f);
		FVector Velocity = ComputeDribbleVelocity(BallLocation, Dribbler->GetActorLocation(),
			Dribbler->GetActorForwardVector().RotateAngleAxis(DribbleAngle, FVector::UpVector),
			Dribbler->GetVelocity(), Lead, DribbleStiffness);
		Velocity.Z = Mesh->GetPhysicsLinearVelocity().Z; // gravity and bounces stay physical
		Push(Velocity);
		return;
	}

	if (bDead)
	{
		return; // it lies still until the free kick is struck; not even the taker dribbles it
	}

	// After a goal the ball lies in the net: nobody walking past picks it up.
	if (const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>(); GS && GS->MatchPhase == EMatchPhase::Kickoff)
	{
		return;
	}
	// Free ball: the nearest running player within reach takes it, unless it's travelling too fast to control.
	if (Mesh->GetPhysicsLinearVelocity().Size2D() > PickupMaxBallSpeed)
	{
		return;
	}
	ASoccerCharacter* Best = nullptr;
	float BestDist = PickupRadius;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || IsLockedOut(*It) || It->IsDowned())
		{
			continue;
		}
		if (It->FormationRole == EFormationRole::Keeper && !It->IsPlayerControlled() && SoccerKeeper::IsInBox(BallLocation, It->HomeLocation.X >= 0.f ? SoccerPitch::HalfLength : -SoccerPitch::HalfLength))
		{
			continue; // in his box he picks it up with his hands (ASoccerAIController::ActKeeper)
		}
		const float Dist = FVector::Dist2D(BallLocation, It->GetActorLocation());
		if (It->GetVelocity().Size2D() < PickupMinSpeed && Dist > StandingPickupRadius)
		{
			continue;
		}
		// Only at the feet: a shot or lofted pass flying past at head height is not controlled.
		if (Dist <= BestDist && IsAtFeetOf(**It))
		{
			BestDist = Dist;
			Best = *It;
		}
	}
	if (Best)
	{
		AttachToDribbler(Best);
	}
}
