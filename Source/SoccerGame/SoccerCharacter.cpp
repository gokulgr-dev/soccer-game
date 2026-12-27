#include "SoccerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "Animation/AnimMontage.h"
#include "SoccerAnimNotifies.h"
#include "SoccerBall.h"
#include "SoccerGoal.h"
#include "SoccerGameState.h"
#include "SoccerGameMode.h"
#include "Rules/SoccerFoulComponent.h"
#include "Combat/SoccerCombatComponent.h"
#include "MotionWarpingComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerPlayer, Log, All);

ASoccerCharacter::ASoccerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Same capsule and speeds for both teams; only the look differs (SEN-98 audit).
	GetCapsuleComponent()->InitCapsuleSize(34.f, 90.f);
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -90.f), FRotator(0.f, -90.f, 0.f));

	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 720.f, 0.f);
	Move->MaxWalkSpeed = RunSpeed;
	Move->MaxAcceleration = 2000.f;
	// A sprint stops in about 0.3 s, not at once: ground friction alone also braked at 16 times the speed, which killed every step dead.
	Move->bUseSeparateBrakingFriction = true;
	Move->BrakingFriction = 1.f;
	Move->BrakingDecelerationWalking = 1500.f;

	Combat = CreateDefaultSubobject<USoccerCombatComponent>(TEXT("Combat"));
	MotionWarping = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarping"));

	// Decals project along their X axis: pitch -90 points it down at the grass under the capsule.
	SelectionRing = CreateDefaultSubobject<UDecalComponent>(TEXT("SelectionRing"));
	SelectionRing->SetupAttachment(GetCapsuleComponent());
	SelectionRing->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -90.f), FRotator(-90.f, 0.f, 0.f));
	SelectionRing->DecalSize = FVector(40.f, 75.f, 75.f);
	SelectionRing->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Ring(TEXT("/Game/Gameplay/M_PlayerRing.M_PlayerRing"));
	if (Ring.Succeeded())
	{
		SelectionRing->SetDecalMaterial(Ring.Object);
	}
}

void ASoccerCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	USkeletalMeshComponent* Body = GetBodyMesh();
	// MetaHuman parts default to OnlyTickPoseWhenRendered. The body drives gameplay (root-motion montages must
	// finish off-screen), so it always ticks its pose; bones still refresh only when rendered.
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;
	TArray<USkeletalMeshComponent*> Parts;
	GetComponents(Parts);
	for (USkeletalMeshComponent* Part : Parts)
	{
		Part->SetReceivesDecals(false); // the selection ring belongs on the grass, not on the player's shins
		if (Part != Body && Part->GetAnimClass() && Part->GetAttachParent() == Body)
		{
			// The Face copies Body's pose in its own ABP. With its own bounds it can go stale off-screen and then never
			// count as rendered again (a faceless player once it runs back into view); Body's bounds keep it in step.
			Part->bUseAttachParentBound = true;
		}
		// Only parts skinned to Body's skeleton hang directly off Body; the Cat's face fur hangs off HeadAnchor instead.
		if (Part == Body || Part->GetAttachParent() != Body || Part->LeaderPoseComponent.IsValid()
			|| Part->GetAnimClass() || Part->ComponentHasTag(TEXT("NoLeaderPose")))
		{
			continue;
		}
		Part->SetLeaderPoseComponent(Body);
	}
}

void ASoccerCharacter::PostInitializeComponents()
{
	// CharacterMovement, root motion and Motion Warping all read ACharacter::Mesh, which is private and is the empty CharacterMesh0.
	// Point it at the animated Body, so a montage's root motion moves the capsule (with collision) and the two never part.
	if (USkeletalMeshComponent* Body = GetBodyMesh(); Body != GetMesh())
	{
		static const FObjectProperty* MeshProperty = FindFProperty<FObjectProperty>(ACharacter::StaticClass(), TEXT("Mesh"));
		check(MeshProperty);
		MeshProperty->SetObjectPropertyValue_InContainer(this, Body);
	}
	Super::PostInitializeComponents();
}

USkeletalMeshComponent* ASoccerCharacter::GetBodyMesh() const
{
	TInlineComponentArray<USkeletalMeshComponent*> Parts(this); // asked many times a frame
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part->GetFName() == TEXT("Body"))
		{
			return Part;
		}
	}
	return GetMesh();
}

void ASoccerCharacter::ApplyPerformanceTier(bool bControlled)
{
	USkeletalMeshComponent* Body = GetBodyMesh();
	TArray<USceneComponent*> Parts;
	GetComponents(Parts);
	for (USceneComponent* Part : Parts)
	{
		if (USkeletalMeshComponent* Skel = Cast<USkeletalMeshComponent>(Part))
		{
			Skel->SetForcedLOD(bControlled ? 1 : AIForcedLOD + 1); // SetForcedLOD is 1-based, 0 = automatic
			// URO thins the anim update by distance. Body still ticks its pose off screen (AlwaysTickPose, set in OnConstruction)
			// because root-motion montages must finish there; every other part only ticks while rendered.
			// A keeper's hands decide his saves, so his bones must be right in every frame, seen or not.
			const bool bKeeper = FormationRole == EFormationRole::Keeper;
			Skel->bEnableUpdateRateOptimizations = !bControlled && !bKeeper;
			if (Skel == Body && bKeeper)
			{
				Skel->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			}
			if (Skel != Body)
			{
				Skel->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			}
		}
		else if (bHideGroomOnAI && Part->GetClass()->GetName().Contains(TEXT("Groom")))
		{
			Part->SetVisibility(bControlled);
		}
	}
}

void ASoccerCharacter::BeginPlay()
{
	Super::BeginPlay();
	Stamina = MaxStamina;
	UpdateMaxWalkSpeed();
	ApplyPerformanceTier(IsPlayerControlled());
}

void ASoccerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	const bool bPlayer = NewController && NewController->IsPlayerController();
	SelectionRing->SetVisibility(bPlayer);
	ApplyPerformanceTier(bPlayer);
}

void ASoccerCharacter::UnPossessed()
{
	Super::UnPossessed();
	ApplyPerformanceTier(false);
	SelectionRing->SetVisibility(false);
	SetSprinting(false); // a released Shift must not leave the old player sprinting forever
}

void ASoccerCharacter::SetSprinting(bool bSprint)
{
	bWantsSprint = bSprint;
	UpdateMaxWalkSpeed();
}

void ASoccerCharacter::UpdateMaxWalkSpeed()
{
	GetCharacterMovement()->MaxWalkSpeed = (IsSprinting() ? SprintSpeed : RunSpeed) * (GetWorld() && GetWorld()->GetTimeSeconds() < BurstUntil ? SkillBurst : 1.f);
}

void ASoccerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const bool bMoving = GetVelocity().Size2D() > 50.f;
	if (bDebugRun)
	{
		Stamina = MaxStamina; // the SEN-100 locomotion check must always reach a real sprint
	}
	Stamina = IsSprinting() && bMoving
		? FMath::Max(0.f, Stamina - SprintStaminaDrain * DeltaSeconds)
		: FMath::Min(MaxStamina, Stamina + StaminaRegen * DeltaSeconds);
	// Hysteresis: empty stamina stops the sprint until it has recovered a bit, instead of flickering at 0.
	if (Stamina <= 0.f)
	{
		bExhausted = true;
	}
	else if (bExhausted && Stamina >= SprintRecoverFraction * MaxStamina)
	{
		bExhausted = false;
	}
	UpdateMaxWalkSpeed();
	KickPace = FMath::FInterpConstantTo(KickPace, bKickPending ? KickMoveScale : 1.f, DeltaSeconds, (1.f - KickMoveScale) / KickMoveEase);

	// Soft separation: two players never stand inside each other (the pinned pair that froze at the ball, clipped meshes).
	// Not while a tackle is on: the lunge has to reach its man.
	if (SeparationRadius > 0.f && !bIsReferee && !IsDowned() && !IsTackling())
	{
		FVector Push = FVector::ZeroVector;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (*It == this || It->bIsReferee || It->IsDowned() || It->IsTackling())
			{
				continue;
			}
			FVector Away = GetActorLocation() - It->GetActorLocation();
			Away.Z = 0.f;
			const float Dist = Away.Size();
			if (Dist < SeparationRadius)
			{
				// Dead-centre overlap has no direction: split on a stable side (by name) so the two don't both pick the same one.
				Push += (Dist > 1.f ? Away / Dist : FVector(0.f, GetName() < It->GetName() ? 1.f : -1.f, 0.f)) * (1.f - Dist / SeparationRadius);
			}
		}
		if (!Push.IsNearlyZero())
		{
			// SEN-184: as a force, so CharacterMovement and the animation see it. Moving the actor itself looked like a shake.
			UCharacterMovementComponent* Move = GetCharacterMovement();
			const FVector Dir = Push.GetSafeNormal();
			const float Overlap = FMath::Min(Push.Size(), 1.f);
			const float Short = SeparationSpeed * Overlap - FVector::DotProduct(Move->Velocity, Dir);
			Move->AddForce(Dir * FMath::Clamp(Short / FMath::Max(DeltaSeconds, UE_KINDA_SMALL_NUMBER), 0.f, SeparationAcceleration * Overlap) * Move->Mass);
		}
	}

	UpdatePendingKick();
	TickSkill();

	// Standing tackle: the first frame inside the window that an opponent's ball is within reach knocks it loose.
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < TackleWindowEnd)
	{
		ASoccerBall* Ball = GetBall();
		if (Ball && Ball->Dribbler && !Ball->IsHeld() && Ball->Dribbler->Team != Team
			&& FVector::Dist2D(Ball->GetActorLocation(), GetActorLocation()) <= BallReach + ActiveReachBonus)
		{
			ASoccerCharacter* Victim = Ball->Dribbler;
			UE_LOG(LogSoccerPlayer, Display, TEXT("Tackle: %s wins the ball from %s"), *GetName(), *Victim->GetName());
			// The victim is the one locked out of an instant re-pickup; the lunging tackler can collect it.
			// The flying kick's body is turned away from its man (see BeginFlyingKick), so there the way to him counts.
			const FVector Way = bActiveAggressive ? (Victim->GetActorLocation() - GetActorLocation()).GetSafeNormal2D() : GetActorForwardVector();
			Ball->Kick(Way * ActiveKnockSpeed, Victim);
			Victim->CancelKick(); // robbed mid-swing: free to run and tackle back at once
			Ball->LastToucher = this; // the tackler won it, so an out-of-bounds knock-on gives it to the other team
			TackleWindowEnd = 0.f;
			if (!bActiveAggressive) // the aggressive one fires BigHit from Combat->Impact
			{
				if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
				{
					GS->BroadcastMatchEvent(EMatchEvent::BigHit, Ball->GetActorLocation());
				}
			}
			ReportTackle(Victim, true); // a clean ball win is only a foul if it was the aggressive tackle
			if (bActiveAggressive)
			{
				Combat->Impact(Victim);
			}
		}
		else if (ASoccerCharacter* Hit = FindTackleContact())
		{
			UE_LOG(LogSoccerPlayer, Display, TEXT("Tackle: %s hits %s without the ball"), *GetName(), *Hit->GetName());
			TackleWindowEnd = 0.f;
			ReportTackle(Hit, false);
			if (bActiveAggressive)
			{
				Combat->Impact(Hit);
			}
		}
	}

	if (!bDebugRun)
	{
		return;
	}
	const float Before = FMath::Fmod(DebugRunTime, 16.f);
	DebugRunTime += DeltaSeconds;
	const float Phase = FMath::Fmod(DebugRunTime, 16.f);
	if (bDebugMontages && Phase >= 8.f)
	{
		// Stand still for the montages: barge at 8 s, celebration at 11 s.
		if (Before < 8.f) { PlaySoccerMontage(BargeMontage); }
		if (Before < 11.f && Phase >= 11.f) { PlaySoccerMontage(CelebrationMontage); }
		return;
	}
	// Tight circles at 90 deg/s (radius ~1 m jogging, ~2.6 m sprinting) so a fixed camera keeps them in frame; 4 s jog, then 4 s sprint.
	const float Yaw = FMath::DegreesToRadians(90.f + DebugRunTime * 90.f);
	const bool bSprintPhase = FMath::Fmod(DebugRunTime, 8.f) >= 4.f;
	SetSprinting(bSprintPhase);
	const float Scale = bSprintPhase ? 1.f : 178.f / FMath::Max(RunSpeed, 1.f); // 178 = Duck jog clip speed
	AddMovementInput(FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f), Scale);
}

float ASoccerCharacter::PlaySoccerMontage(UAnimMontage* Montage, float PlayRate, FName Section, float StartPosition, float TravelScale)
{
	// shortcut: no queueing or priority; a new montage interrupts the current one. Upgrade when combat (SEN-112) needs layering.
	USkeletalMeshComponent* Body = GetBodyMesh();
	UAnimInstance* Anim = Body ? Body->GetAnimInstance() : nullptr;
	if (!Montage || !Anim)
	{
		return 0.f;
	}
	const float Length = Anim->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, StartPosition);
	if (Length > 0.f && Section != NAME_None)
	{
		Anim->Montage_JumpToSection(Section, Montage);
	}
	if (Length > 0.f)
	{
		SetAnimRootMotionTranslationScale(TravelScale > 0.f ? TravelScale : 1.f);
		if (FAnimMontageInstance* Instance = TravelScale > 0.f ? nullptr : Anim->GetActiveInstanceForMontage(Montage))
		{
			Instance->PushDisableRootMotion();
		}
	}
	return Length;
}

FVector ASoccerCharacter::GetMontageTravel(const UAnimMontage* Montage, float StartPosition) const
{
	if (!Montage || !Montage->HasRootMotion())
	{
		return FVector::ZeroVector;
	}
	const FTransform Travel = Montage->ExtractRootMotionFromTrackRange(StartPosition, Montage->GetPlayLength(), FAnimExtractContext());
	return GetActorTransform().InverseTransformVectorNoScale(GetBodyMesh()->ConvertLocalRootMotionToWorld(Travel).GetTranslation());
}

ASoccerBall* ASoccerCharacter::GetBall() const
{
	if (!CachedBall.IsValid())
	{
		TActorIterator<ASoccerBall> It(GetWorld());
		CachedBall = It ? *It : nullptr;
	}
	return CachedBall.Get();
}

bool ASoccerCharacter::HasBall() const
{
	const ASoccerBall* Ball = GetBall();
	return Ball && Ball->Dribbler == this;
}

bool ASoccerCharacter::CanKick(const ASoccerBall* Ball) const
{
	// A swing already queued means no second kick: the AI asked every frame and restarted the montage, so the ball never left.
	// An opponent's ball can only be won by a tackle (with its cooldown), not by passing it away from them.
	return Ball && !IsDowned() && !bKickPending && (Skill == ESoccerSkill::None || IsPlayerControlled()) && (Ball->Dribbler == this
		|| (!Ball->Dribbler && !Ball->IsLockedOut(this) && FVector::Dist2D(Ball->GetActorLocation(), GetActorLocation()) <= BallReach));
}

void ASoccerCharacter::SetDebugRun(bool bEnable, bool bWithMontages)
{
	bDebugRun = bEnable;
	bDebugMontages = bWithMontages;
	DebugRunTime = 0.f;
	if (!bEnable)
	{
		SetSprinting(false); // stopping mid-sprint must not leave the player sprinting without Shift
	}
}

ASoccerGoal* ASoccerCharacter::GetAttackedGoal() const
{
	for (TActorIterator<ASoccerGoal> It(GetWorld()); It; ++It)
	{
		if (It->ScoringTeam == Team)
		{
			return *It;
		}
	}
	return nullptr;
}

void ASoccerCharacter::ComputeKickTiming(float ContactTime, float Delay, float MaxRate, float& OutRate, float& OutStart)
{
	OutRate = FMath::Clamp(ContactTime / FMath::Max(Delay, 0.01f), 1.f, FMath::Max(MaxRate, 1.f));
	OutStart = FMath::Max(ContactTime - Delay * OutRate, 0.f);
}

float ASoccerCharacter::GetContactTime(const UAnimMontage* Montage)
{
	for (int32 i = 0; Montage && i < Montage->Notifies.Num(); ++i)
	{
		if (Cast<USoccerKickContactNotify>(Montage->Notifies[i].Notify))
		{
			return Montage->Notifies[i].GetTriggerTime();
		}
	}
	return -1.f;
}

void ASoccerCharacter::ReachFor(const FVector& Point, float Weight, float Lift)
{
	ReachPoint = Point;
	ReachWeight = FMath::Clamp(Weight, 0.f, 1.f);
	ReachLift = Lift;
	ReachFrame = GFrameCounter;
}

void ASoccerCharacter::PoseArms(const FVector& Left, const FVector& Right, float Hop)
{
	ArmLeft = Left;
	ArmRight = Right;
	ArmHop = Hop;
	ArmFrame = GFrameCounter;
}

bool ASoccerCharacter::GetArms(FVector& OutLeft, FVector& OutRight, float& OutHop) const
{
	const bool bNow = GFrameCounter - ArmFrame <= 1;
	OutLeft = ArmLeft;
	OutRight = ArmRight;
	OutHop = bNow ? ArmHop : 0.f;
	return bNow;
}

float ASoccerCharacter::GetReach(FVector& OutPoint, float& OutLift) const
{
	const bool bNow = GFrameCounter - ReachFrame <= 1;
	OutPoint = ReachPoint;
	OutLift = bNow ? ReachLift : 0.f;
	return bNow ? ReachWeight : 0.f;
}

FVector ASoccerCharacter::ComputeHoldPoint(const FVector& Hips, const FVector& LeftShoulder, const FVector& RightShoulder, float Size)
{
	const FVector Chest = (LeftShoulder + RightShoulder) * 0.5f;
	const FVector Up = (Chest - Hips).GetSafeNormal(), Right = (RightShoulder - LeftShoulder).GetSafeNormal();
	return Chest + (FVector::CrossProduct(Right, Up).GetSafeNormal() * 40.f - Up * 20.f) * Size; // the ball's radius and his own depth
}

FVector ASoccerCharacter::GetHoldPoint() const
{
	const USkeletalMeshComponent* Body = GetBodyMesh();
	FVector At = ComputeHoldPoint(Body->GetBoneLocation(TEXT("pelvis")), Body->GetBoneLocation(TEXT("upperarm_l")), Body->GetBoneLocation(TEXT("upperarm_r")), 1.f);
	if (bKickPending)
	{
		// Along the forearm, past the wrist: in the palm.
		const FVector Wrist = Body->GetBoneLocation(TEXT("hand_r"));
		const FVector Palm = Wrist + (Wrist - Body->GetBoneLocation(TEXT("lowerarm_r"))).GetSafeNormal() * 28.f;
		At = FMath::Lerp(At, Palm, FMath::SmoothStep(0.f, 0.25f, float(GetWorld()->GetTimeSeconds()) - KickPressTime));
	}
	At.Z = FMath::Max(At.Z, GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 25.f); // lying on it: not into the grass
	return At;
}

float ASoccerCharacter::QueueKick(TFunction<FVector()> Velocity, UAnimMontage* Montage, float ContactDelay, const FVector& Facing)
{
	if (Skill != ESoccerSkill::None)
	{
		Skill = ESoccerSkill::None; // a pressed shot or pass goes at once, also out of a step-over
		SkillReady = GetWorld()->GetTimeSeconds() + 0.3f;
	}
	const float ContactTime = GetContactTime(Montage);
	float Rate = 1.f, Start = 0.f;
	if (ContactTime > 0.f)
	{
		ComputeKickTiming(ContactTime, ContactDelay, MaxKickPlayRate, Rate, Start);
	}
	const float Length = PlaySoccerMontage(Montage, Rate, NAME_None, Start, 0.f); // the player keeps running (and turns to the target) under the swing
	if (Length <= 0.f)
	{
		// No montage to wait for: the ball goes now.
		if (ASoccerBall* Ball = GetBall())
		{
			Ball->Kick(Velocity(), this);
			Ball->PassTarget = KickTarget;
		}
		return 0.f;
	}
	// The ball stays on the foot (dribble-attached) until the montage's KickContact notify, so the swing and the ball agree.
	// A first-time kick traps a loose ball: left rolling, it would be gone before the foot arrives.
	// Not at a free kick: that ball lies still until the foot meets it.
	if (ASoccerBall* Ball = GetBall(); Ball && !Ball->Dribbler && !Ball->IsDead())
	{
		Ball->AttachToDribbler(this);
	}
	KickFacing = Facing.GetSafeNormal2D();
	bKickPending = true;
	bKickOverdue = false;
	const FAnimMontageInstance* Swing = GetBodyMesh()->GetAnimInstance()->GetActiveInstanceForMontage(Montage);
	KickMontageID = Swing ? Swing->GetInstanceID() : INDEX_NONE;
	KickContactTime = ContactTime;
	PendingKickVelocity = MoveTemp(Velocity);
	KickPressTime = GetWorld()->GetTimeSeconds();
	return Length;
}

void ASoccerCharacter::AddMovementInput(FVector WorldDirection, float ScaleValue, bool bForce)
{
	if (IsDowned())
	{
		return; // on the ground: only the fall and get-up clips move the body
	}
	if (bKickPending)
	{
		ScaleValue = WorldDirection.Size2D() * FMath::Abs(ScaleValue);
		WorldDirection = KickFacing;
	}
	else if (Skill != ESoccerSkill::None && !bForce)
	{
		return; // the move drives his legs (TickSkill)
	}
	// The drive eases, not the top speed: stepping that braked at 2700 cm/s2 going into every kick, a visible jolt.
	Super::AddMovementInput(WorldDirection, ScaleValue * KickPace, bForce);
}

void ASoccerCharacter::OnKickContact(int32 MontageInstanceID)
{
	// An older swing still blending out must not release this one.
	if (bKickPending && MontageInstanceID == KickMontageID)
	{
		ReleaseKick();
	}
}

void ASoccerCharacter::UpdatePendingKick()
{
	if (!bKickPending)
	{
		return;
	}
	UAnimInstance* Anim = GetBodyMesh()->GetAnimInstance();
	const FAnimMontageInstance* Swing = Anim ? Anim->GetMontageInstanceForID(KickMontageID) : nullptr;
	const bool bSwinging = Swing && Swing->IsActive();
	if (bSwinging && Swing->GetPosition() < KickContactTime)
	{
		if (FVector::DotProduct(GetActorForwardVector(), KickFacing) < 0.97f)
		{
			AddMovementInput(KickFacing, 0.2f); // a small step turns a standing player into the kick
		}
		return;
	}
	if (!bKickOverdue)
	{
		bKickOverdue = true; // the anim can move before this tick and dispatch its notifies after it: give them this frame
		return;
	}
	if (!bSwinging)
	{
		bKickPending = false; // knocked down, stopped or replaced by another move: the foot never met the ball
		UE_LOG(LogSoccerPlayer, Display, TEXT("KickContact: %s's swing was interrupted, no kick"), *GetName());
	}
	else
	{
		UE_LOG(LogSoccerPlayer, Warning, TEXT("KickContact: %s released by the timer (the notify did not fire)"), *GetName());
		ReleaseKick();
	}
}

void ASoccerCharacter::ReleaseKick()
{
	bKickPending = false;
	// A tackle that took the ball during the swing wins: only kick what is still ours or still at our feet.
	ASoccerBall* Ball = GetBall();
	if (Ball && CanKick(Ball))
	{
		Ball->Kick(PendingKickVelocity(), this);
		Ball->PassTarget = KickTarget;
		UE_LOG(LogSoccerPlayer, Display, TEXT("KickContact: %s released the ball %.2fs after the press"), *GetName(), GetWorld()->GetTimeSeconds() - KickPressTime);
	}
}

bool ASoccerCharacter::Pass(FVector AimDir)
{
	ASoccerBall* Ball = GetBall();
	if (!CanKick(Ball))
	{
		return false;
	}
	AimDir = AimDir.GetSafeNormal2D();
	if (AimDir.IsNearlyZero())
	{
		AimDir = GetActorForwardVector();
	}

	TArray<ASoccerCharacter*> Mates;
	TArray<FVector> MateLocations;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->Team == Team && !It->bIsReferee)
		{
			Mates.Add(*It);
			MateLocations.Add(It->GetActorLocation());
		}
	}
	const bool bThrow = Ball->IsHeld() && ThrowMontage;
	const FVector PressFrom = Ball->GetActorLocation();
	const int32 Pick = ChoosePassTarget(PressFrom, AimDir, MateLocations, PassAssistMinDot);
	const TWeakObjectPtr<ASoccerCharacter> Mate = Mates.IsValidIndex(Pick) ? Mates[Pick] : nullptr;
	KickTarget = Mate;
	const float Length = QueueKick([this, Mate, AimDir]()
	{
		const FVector From = GetBall()->GetActorLocation();
		FVector Target = From + AimDir * BlindPassDistance;
		if (Mate.IsValid())
		{
			// Lead a running teammate by roughly the ball's travel time.
			const FVector MateLocation = Mate->GetActorLocation();
			const float Gap = FVector::Dist2D(From, MateLocation);
			Target = MateLocation + Mate->GetVelocity() * (Gap / ComputePassSpeed(Gap, PassBaseSpeed, PassSpeedPerCm, PassSpeedRange));
		}
		const float Distance = FVector::Dist2D(From, Target);
		const FVector Velocity = (Target - From).GetSafeNormal2D() * ComputePassSpeed(Distance, PassBaseSpeed, PassSpeedPerCm, PassSpeedRange);
		UE_LOG(LogSoccerPlayer, Display, TEXT("Pass: %s -> %s, %.0f cm/s over %.0f cm"), *GetName(), Mate.IsValid() ? *Mate->GetName() : TEXT("space"), Velocity.Size(), Distance);
		return Velocity;
	}, bThrow ? ThrowMontage : PassMontage, bThrow ? ThrowContactDelay : PassContactDelay, Mate.IsValid() ? Mate->GetActorLocation() - GetActorLocation() : AimDir);
	UE_LOG(LogSoccerPlayer, Display, TEXT("Pass: %s winds up, montage %.2fs"), *GetName(), Length);
	return true;
}

bool ASoccerCharacter::Shoot(float Charge, FVector AimDir)
{
	ASoccerBall* Ball = GetBall();
	const ASoccerGoal* Goal = GetAttackedGoal();
	if (!Goal || !CanKick(Ball))
	{
		return false;
	}
	if (AimDir.IsNearlyZero())
	{
		AimDir = GetActorForwardVector();
	}
	KickTarget = nullptr;
	const float Length = QueueKick([this, GoalLocation = Goal->GetActorLocation(), AimDir, Charge]()
	{
		const FVector Velocity = ComputeShotVelocity(GetBall()->GetActorLocation(), GoalLocation, AimDir, Charge,
			ShotCornerOffset, ShotSpeedRange, ShotHeightRange, -GetWorld()->GetGravityZ());
		UE_LOG(LogSoccerPlayer, Display, TEXT("Shot: %s charge %.2f, %.0f cm/s"), *GetName(), Charge, Velocity.Size());
		return Velocity;
	}, ShotMontage, ShotContactDelay, Goal->GetActorLocation() - GetActorLocation());
	UE_LOG(LogSoccerPlayer, Display, TEXT("Shot: %s winds up, montage %.2fs"), *GetName(), Length);
	return true;
}

bool ASoccerCharacter::IsTackling() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < TackleWindowEnd;
}

void ASoccerCharacter::EndTackle()
{
	TackleWindowEnd = 0.f;
	Combat->CancelAttack();
}

bool ASoccerCharacter::TrySkill(ESoccerSkill NewSkill, float Side)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const ASoccerBall* Ball = GetBall();
	if (NewSkill == ESoccerSkill::None || Skill != ESoccerSkill::None || Now < SkillReady || !HasBall() || !Ball || Ball->IsHeld() || IsDowned() || bKickPending || IsPlayingRootMotion())
	{
		return false;
	}
	Skill = NewSkill;
	SkillSide = Side;
	SkillStart = Now;
	SkillFrame = FRotator(0.f, GetActorRotation().Yaw, 0.f);
	bSkillFooled = false;
	UE_LOG(LogSoccerPlayer, Display, TEXT("Skill: %s does %s to the %s"), *GetName(),
		Skill == ESoccerSkill::StepOver ? TEXT("a step-over") : (Skill == ESoccerSkill::DragBack ? TEXT("a drag-back") : TEXT("a ball roll")), Side > 0.f ? TEXT("right") : TEXT("left"));
	return true;
}

ESoccerSkill ASoccerCharacter::GetSkill(float& OutT, FRotator& OutFrame) const
{
	OutT = Skill == ESoccerSkill::None ? 0.f : FMath::Clamp((float(GetWorld()->GetTimeSeconds()) - SkillStart) / SoccerSkill::Duration(Skill), 0.f, 1.f);
	OutFrame = SkillFrame;
	return Skill;
}

void ASoccerCharacter::WrongFoot(const FVector& Way, float Seconds)
{
	WrongWay = Way.GetSafeNormal2D();
	WrongUntil = GetWorld()->GetTimeSeconds() + Seconds;
}

FVector ASoccerCharacter::GetWrongWay() const
{
	return GetWorld()->GetTimeSeconds() < WrongUntil ? WrongWay : FVector::ZeroVector;
}

void ASoccerCharacter::TickSkill()
{
	if (Skill == ESoccerSkill::None)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const float T = (Now - SkillStart) / SoccerSkill::Duration(Skill);
	if (!HasBall() || IsDowned())
	{
		Skill = ESoccerSkill::None; // robbed in the middle of it
		SkillReady = Now + 0.3f;
		return;
	}
	if (T > 0.45f && !bSkillFooled)
	{
		// The feint is made: whoever stood in front goes the way it pointed.
		bSkillFooled = true;
		const FVector Sold = Skill == ESoccerSkill::DragBack ? FVector(SkillFrame.Vector()) : SkillFrame.RotateVector(FVector(0.f, -SkillSide, 0.f));
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (!It->bIsReferee && It->Team != Team && !It->IsPlayerControlled() && It->FormationRole != EFormationRole::Keeper && SoccerSkill::Fools(GetActorLocation(), SkillFrame.Vector(), It->GetActorLocation()))
			{
				It->WrongFoot(Sold, 0.55f);
				UE_LOG(LogSoccerPlayer, Display, TEXT("Skill: %s falls for it"), *It->GetName());
			}
		}
	}
	if (T >= 1.f)
	{
		const FVector Out = SkillFrame.RotateVector(SoccerSkill::Exit(Skill, SkillSide));
		Skill = ESoccerSkill::None;
		SkillReady = Now + 0.25f;
		BurstUntil = Now + SkillBurstSeconds;
		AddMovementInput(Out, 1.f);
		return;
	}
	const FVector Drive = SkillFrame.RotateVector(SoccerSkill::Drive(Skill, T, SkillSide));
	if (!Drive.IsNearlyZero())
	{
		AddMovementInput(Drive.GetSafeNormal(), Drive.Size(), true);
	}
}

bool ASoccerCharacter::Tackle(bool bAggressive)
{
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < TackleReadyTime || IsDowned() || bKickPending || Now < WrongUntil)
	{
		return false;
	}
	TackleReadyTime = Now + (bAggressive ? AggressiveCooldown : TackleCooldown);
	TackleWindowEnd = Now + (bAggressive ? AggressiveWindow : TackleWindow);
	ActiveKnockSpeed = bAggressive ? AggressiveKnockSpeed : TackleKnockSpeed;
	ActiveReachBonus = bAggressive ? AggressiveReachBonus : 0.f;
	bActiveAggressive = bAggressive;
	// The clip's root motion carries the body along the grass; the lunge from code is only for a Blueprint with no clip.
	// Aggressive = the flying kick (falls back to the slide stand-in if the Blueprint has no kick montage); plain = the barge.
	float Length = 0.f;
	if (bAggressive && FlyingKickMontage)
	{
		Length = Combat->BeginFlyingKick(Combat->FindKickVictim());
	}
	else if (!bAggressive && SlideTackleMontage)
	{
		// Squeeze the slide clip into about a second so the lunge, the window and the clip line up.
		const float Rate = FMath::Max(1.f, SlideTackleMontage->GetPlayLength());
		Length = PlaySoccerMontage(SlideTackleMontage, Rate, NAME_None, 0.f, SlideDistance / FMath::Max(GetMontageTravel(SlideTackleMontage).Size2D(), 1.f)) / Rate;
	}
	else
	{
		Length = PlaySoccerMontage(BargeMontage, bAggressive ? 0.8f : 1.f);
	}
	if (Length <= 0.f)
	{
		LaunchCharacter(GetActorForwardVector() * (bAggressive ? AggressiveLungeSpeed : TackleLungeSpeed), true, false);
	}
	UE_LOG(LogSoccerPlayer, Display, TEXT("Tackle: %s %s, montage %.2fs"), *GetName(), bAggressive ? TEXT("slides") : TEXT("lunges"), Length);
	return true;
}

ASoccerCharacter* ASoccerCharacter::FindTackleContact() const
{
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (!Mode || !Mode->Fouls)
	{
		return nullptr;
	}
	const USoccerFoulRules& Rules = Mode->Fouls->GetRules();
	if (!bActiveAggressive && !IsPlayerControlled() && !Rules.bAIPlainContactIsFoul)
	{
		return nullptr; // an AI plain tackle that only bumps someone is a missed tackle, not a foul
	}
	const float Reach = Rules.ContactReach + ActiveReachBonus;
	ASoccerCharacter* Best = nullptr;
	float BestDist = Reach;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		const float Dist = FVector::Dist2D(It->GetActorLocation(), GetActorLocation());
		if (!It->bIsReferee && It->Team != Team && Dist <= BestDist)
		{
			Best = *It;
			BestDist = Dist;
		}
	}
	return Best;
}

void ASoccerCharacter::ReportTackle(ASoccerCharacter* Victim, bool bTouchedBallFirst)
{
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (!Mode || !Mode->Fouls || !Victim)
	{
		return; // test maps with the default game mode have no referee to tell
	}
	const bool bFromBehind = Mode->Fouls->GetRules().IsFromBehind(GetActorLocation(), Victim->GetActorLocation(), Victim->GetActorForwardVector());
	Mode->Fouls->ReportTackle(this, Victim, bTouchedBallFirst, bFromBehind, bActiveAggressive);
}

int32 ASoccerCharacter::ChoosePassTarget(const FVector& From, const FVector& AimDir, const TArray<FVector>& Candidates, float MinDot)
{
	const FVector Aim = AimDir.GetSafeNormal2D();
	int32 Best = INDEX_NONE;
	float BestDot = MinDot;
	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		const float Dot = FVector::DotProduct(Aim, (Candidates[i] - From).GetSafeNormal2D());
		if (Dot > BestDot)
		{
			BestDot = Dot;
			Best = i;
		}
	}
	return Best;
}

float ASoccerCharacter::ComputePassSpeed(float Distance, float Base, float PerCm, const FVector2f& Range)
{
	return FMath::Clamp(Base + PerCm * Distance, Range.X, Range.Y);
}

FVector ASoccerCharacter::ComputeShotVelocity(const FVector& BallLocation, const FVector& GoalCentre, const FVector& AimDir, float Charge,
	float CornerOffset, const FVector2f& SpeedRange, const FVector2f& HeightRange, float Gravity)
{
	Charge = FMath::Clamp(Charge, 0.f, 1.f);
	const FVector Aim = AimDir.GetSafeNormal2D();
	// Goals sit on the X axis, so their posts are either side in Y: pick the corner the aim points closest to.
	const FVector Left = GoalCentre + FVector(0.f, -CornerOffset, 0.f);
	const FVector Right = GoalCentre + FVector(0.f, CornerOffset, 0.f);
	const float DotLeft = FVector::DotProduct(Aim, (Left - BallLocation).GetSafeNormal2D());
	const float DotRight = FVector::DotProduct(Aim, (Right - BallLocation).GetSafeNormal2D());
	FVector Target = DotRight > DotLeft ? Right : Left;
	Target.Z = FMath::Lerp(HeightRange.X, HeightRange.Y, Charge);

	const float Speed = FMath::Lerp(SpeedRange.X, SpeedRange.Y, Charge);
	const FVector Flat = (Target - BallLocation) * FVector(1.f, 1.f, 0.f);
	const float Time = FMath::Max(Flat.Size() / FMath::Max(Speed, 1.f), 0.05f);
	// Ballistic: reach Target.Z after Time seconds under gravity. Capped so a weak shot from far out lands short and
	// rolls on, instead of turning into a lob.
	const float Vz = FMath::Clamp((Target.Z - BallLocation.Z) / Time + 0.5f * Gravity * Time, 0.f, 0.35f * Speed);
	return Flat.GetSafeNormal() * Speed + FVector(0.f, 0.f, Vz);
}

bool ASoccerCharacter::IsDowned() const
{
	return Combat && Combat->IsDowned();
}
