#include "SoccerCharacter.h"
#include "Replay/SoccerReplay.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "Animation/AnimMontage.h"
#include "AnimationRuntime.h"
#include "SoccerAnimNotifies.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "SoccerAnimInstance.h"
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
			const bool bLegs = bTackleLegs; // so does a tackler's leg
			const bool bThin = !bControlled && !bKeeper && !bLegs;
			const bool bPlanted = Skel == Body && bFootPlanted; // TickFootwork thins him out again once the foot is free
			Skel->bEnableUpdateRateOptimizations = bThin && !bPlanted;
			if (bPlanted) { bThinAfterPlant = bThin; }
			if (Skel == Body)
			{
				Skel->VisibilityBasedAnimTickOption = bKeeper || bLegs ? EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones : EVisibilityBasedAnimTickOption::AlwaysTickPose;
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
	GetBodyMesh()->AddTickPrerequisiteActor(this); // the pose is made for where Tick has turned him, or a planted foot slips by one frame of the turn
	if (const USkeletalMesh* Asset = GetBodyMesh()->GetSkeletalMeshAsset())
	{
		const FReferenceSkeleton& Bones = Asset->GetRefSkeleton();
		const int32 Foot = Bones.FindBoneIndex(TEXT("foot_l")), Thigh = Bones.FindBoneIndex(TEXT("thigh_l"));
		if (Foot != INDEX_NONE && Thigh != INDEX_NONE)
		{
			const FVector Ankle = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Foot).GetTranslation(), Hip = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Thigh).GetTranslation();
			const float Scale = GetBodyMesh()->GetComponentScale().Z; // the Cat is drawn 2.2 times his size
			Footwork.Ankle = Ankle.Z * Scale;
			Footwork.Leg = FVector::Dist(Ankle, Hip) * Scale;
		}
	}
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
	GetCharacterMovement()->MaxWalkSpeed = (IsSprinting() ? SprintSpeed : RunSpeed) * (GetWorld() && GetWorld()->GetTimeSeconds() < BurstUntil ? SkillBurst : 1.f)
		* (Combat && GetWorld() ? FMath::Lerp(0.35f, 1.f, Combat->GetBalance()) : 1.f); // just up again he walks before he runs
}

void ASoccerCharacter::Stagger(const FVector& Push, bool bHeavy)
{
	SwaySpeed = (SwaySpeed + Push).GetClampedToMaxSize2D(320.f);
	if (bHeavy)
	{
		StumbleUntil = GetWorld()->GetTimeSeconds() + 0.45f;
		GetCharacterMovement()->Velocity *= FVector(0.55f, 0.55f, 1.f); // and he has to build his run up again
	}
}

void ASoccerCharacter::FindBalance(float Seconds)
{
	StumbleUntil = GetWorld()->GetTimeSeconds() + Seconds; // arms out
	TackleReadyTime = FMath::Max(TackleReadyTime, StumbleUntil);
}

void ASoccerCharacter::TickStagger(float DeltaSeconds)
{
	// A soft spring: over in about 0.15 s, back up with one small swing in half a second.
	const float Dt = FMath::Min(DeltaSeconds, 1.f / 30.f);
	SwaySpeed -= (Sway * 60.f + SwaySpeed * 9.f) * Dt;
	Sway += SwaySpeed * Dt;
	if (GetWorld()->GetTimeSeconds() < StumbleUntil && !IsDowned() && !IsTackling())
	{
		PoseArms(FVector(15.f, -42.f, -5.f), FVector(15.f, 42.f, -5.f), 0.f); // out for balance
	}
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
	TickFootwork(DeltaSeconds);
	TickStagger(DeltaSeconds);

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
				if (const float Closing = FVector::DotProduct(It->GetVelocity() - GetVelocity(), Away.GetSafeNormal()); Closing > 150.f && GetWorld()->GetTimeSeconds() >= NextBump)
				{
					// Shoulder to shoulder. Whoever notices first settles it for both: by the other's turn the capsules may have stopped them.
					const FVector Knock = Away.GetSafeNormal() * FMath::Min(Closing * 0.35f, 200.f);
					NextBump = It->NextBump = GetWorld()->GetTimeSeconds() + 0.5f;
					Stagger(Knock, false);
					It->Stagger(-Knock, false);
				}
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
	TickReceive();

	TickTackle(DeltaSeconds);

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
		|| (!Ball->Dribbler && !Ball->IsLockedOut(this) && Ball->IsAtFeetOf(*this) && FVector::Dist2D(Ball->GetActorLocation(), GetActorLocation()) <= BallReach));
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
			KickCurl = 0.f;
			const FVector Launch = Velocity(); // sets the curl too
			Ball->Kick(Launch, this, KickCurl);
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
	if (!bForce && !FMath::IsNearlyZero(ScaleValue) && !WorldDirection.IsNearlyZero())
	{
		MoveFrame = GFrameCounter; // also in a kick or a skill move: he has not let go of the stick
		MoveWish = (WorldDirection * ScaleValue).GetClampedToMaxSize2D(1.f);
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
	else if (const FVector Wanted = WorldDirection * ScaleValue; !bForce && RunsWithWeight() && !Wanted.IsNearlyZero())
	{
		if (Footwork.IsTurning() ? Footwork.Redirect(Wanted) : FSoccerFootwork::NeedsPlant(GetVelocity(), Wanted))
		{
			if (!Footwork.IsTurning())
			{
				Footwork.BeginTurn(GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), GetVelocity(), Wanted, GetActorRotation().Yaw);
				ApplyBraking(); // before he moves this frame: the usual friction would stop him short of his foot
			}
			if (!Footwork.MayPush())
			{
				return; // braking and turning on the planted foot
			}
			WorldDirection = Footwork.GetTo();
		}
		else
		{
			WorldDirection = FSoccerFootwork::Steer(GetVelocity(), Wanted);
		}
		ScaleValue = Wanted.Size();
	}
	// The drive eases, not the top speed: stepping that braked at 2700 cm/s2 going into every kick, a visible jolt.
	Super::AddMovementInput(WorldDirection, ScaleValue * KickPace, bForce);
}

bool ASoccerCharacter::RunsWithWeight() const
{
	// A keeper on his line and the referee face one way and shuffle another.
	// Nor is he free while the leg still swings through a kick: that clip has both legs.
	UAnimInstance* Anim = GetBodyMesh()->GetAnimInstance();
	const FAnimMontageInstance* Swing = Anim ? Anim->GetMontageInstanceForID(KickMontageID) : nullptr;
	return !(Swing && Swing->IsActive()) && !bIsReferee && (FormationRole != EFormationRole::Keeper || IsPlayerControlled()) && !bKickPending && Skill == ESoccerSkill::None
		&& !IsDowned() && !IsTackling() && !IsPlayingRootMotion() && GetCharacterMovement()->IsMovingOnGround();
}

void ASoccerCharacter::TickFootwork(float DeltaSeconds)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	const UCharacterMovementComponent* Usual = GetDefault<ASoccerCharacter>(GetClass())->GetCharacterMovement();
	const bool bWeight = RunsWithWeight();
	const FVector Run = GetVelocity();
	const USkeletalMeshComponent* Body = GetBodyMesh();
	const FVector Left = Body->GetBoneLocation(TEXT("foot_l")), Right = Body->GetBoneLocation(TEXT("foot_r"));
	bool bAsked = GFrameCounter - MoveFrame <= 1;
	const FVector Ground = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (FVector::Dist2D(GetActorLocation(), FootworkAt) > FMath::Max(Run.Size2D(), RunBefore) * DeltaSeconds + 35.f) // further than he can have run
	{
		Footwork.Reset(); // moved to a restart: the turn he was in happened somewhere else
		StandYaw = GetActorRotation().Yaw;
		bAsked = false; // that was before
	}
	FootworkAt = GetActorLocation();
	RunBefore = Run.Size2D();
	bool bBegan = false;
	if ((!bWeight && Footwork.GetMove() != FSoccerFootwork::EMove::Shuffle) || (bAsked && Footwork.GetMove() == FSoccerFootwork::EMove::Stop) || Footwork.IsTwisted(GetActorRotation().Yaw))
	{
		Footwork.Release();
	}
	else if (!bAsked && (Footwork.GetMove() == FSoccerFootwork::EMove::Run || Footwork.MayChange()) && Run.Size2D() > FSoccerFootwork::MinStopSpeed
		&& FVector::DotProduct(Run.GetSafeNormal2D(), GetActorForwardVector()) > 0.7f) // out of side-steps he only gathers his feet (TickStand)
	{
		Footwork.BeginStop(Ground, Run, GetActorRotation().Yaw, FVector::DotProduct(Left - Right, Run) > 0.f);
		bBegan = true;
	}
	USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(Body->GetAnimInstance());
	if (Anim && Run.Size2D() < 5.f && !Anim->IsLegClipPlaying()) { Footwork.SetHome(Anim->ClipLeft, Anim->ClipRight); } // the standing clip, whatever the feet do meanwhile
	const bool bPushed = Footwork.IsTurning() && Footwork.MayPush();
	TickStand(Ground, Left, Right, bWeight, bAsked);
	if (!bBegan) { Footwork.Tick(DeltaSeconds, Ground, Run, Left, Right, GetActorRotation().Yaw); } // he brakes from the next frame on, and so does its clock
	if (Anim && !bPushed && Footwork.IsTurning() && Footwork.MayPush()) { Anim->SetStride(Footwork.StepsLeft() ? 0.9f : 0.4f); } // the inside foot is just down
	// A pose thinned out by distance would carry a planted foot along with the body.
	// Only as it lands and leaves: the goal replay (which stops his movement) and the tests set this switch for themselves.
	const bool bPlanted = Footwork.Left.Weight > 0.f || Footwork.Right.Weight > 0.f;
	if (bPlanted != bFootPlanted && Move->MovementMode != MOVE_None)
	{
		bFootPlanted = bPlanted;
		USkeletalMeshComponent* Skel = GetBodyMesh();
		if (bPlanted) { bThinAfterPlant = Skel->bEnableUpdateRateOptimizations; }
		Skel->bEnableUpdateRateOptimizations = !bPlanted && bThinAfterPlant;
	}
	if (Footwork.IsTurning())
	{
		SetActorRotation(FRotator(0.f, Footwork.BodyYaw(), 0.f));
	}
	ApplyBraking();
	// A push the body does not face yet is a small one: he turns into his run instead of setting off sideways.
	const FVector Push = Move->GetCurrentAcceleration().GetSafeNormal2D();
	const float Facing = Push.IsNearlyZero() || Footwork.IsTurning() ? 1.f : float(FVector::DotProduct(Push, GetActorForwardVector()));
	const float Square = Facing < 0.75f && Run.Size2D() > 250.f ? 0.1f // as fast as a side-step gets
		: FMath::GetMappedRangeValueClamped(FVector2f(0.f, 0.8f), FVector2f(0.35f, 1.f), Facing);
	Move->MaxAcceleration = bWeight ? FSoccerFootwork::Acceleration(Run.Size2D(), Move->MaxWalkSpeed) * Square : Usual->MaxAcceleration;
}

void ASoccerCharacter::TickStand(const FVector& Ground, const FVector& Left, const FVector& Right, bool bWeight, bool bAsked)
{
	using EMove = FSoccerFootwork::EMove;
	const float Speed = GetVelocity().Size2D(), Yaw = GetActorRotation().Yaw;
	USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(GetBodyMesh()->GetAnimInstance());
	bStarted &= bAsked && Speed < 80.f; // somebody in his way: one push-off, not one after the other
	if (bWeight && bAsked && Speed < 80.f && !bStarted && MoveWish.Size2D() > 0.6f && Footwork.GetMove() != EMove::Start && Footwork.GetMove() != EMove::Turn)
	{
		// The run joins in where this first step puts him: its loops begin with the left foot under the hips.
		const bool bLeft = Footwork.BeginStart(Ground, MoveWish, Yaw, Left, Right);
		if (Anim) { Anim->SetStride(bLeft ? 0.7f : 0.2f); }
		bStarted = true;
		return;
	}
	const bool bStands = (Speed < 40.f || !bAsked) && !bKickPending && Skill == ESoccerSkill::None && !IsDowned() && !IsTackling() && GetCharacterMovement()->IsMovingOnGround() && Anim && !Anim->IsLegClipPlaying();
	if (Footwork.GetMove() == EMove::Shuffle || (Footwork.GetMove() == EMove::Stop && Speed < 60.f && Anim && Anim->IsLegClipPlaying()))
	{
		if (!bStands) { Footwork.Release(); }
	}
	else if (bStands && bWeight && Speed > 5.f && Speed < 230.f && Footwork.IsRunning()) // 230: as fast as a side-step gets
	{
		Footwork.BeginShuffle(Ground, Yaw, Left, Right); // too slow or too much aside to brake in one long step: the feet stay down, then he gathers them
		StandYaw = Yaw;
	}
	else if (!bStands || Footwork.GetMove() != EMove::Run || FMath::Max(Footwork.Left.Weight, Footwork.Right.Weight) > 0.f)
	{
		StandYaw = Yaw;
	}
	else if (FMath::Abs(FMath::FindDeltaAngleDegrees(StandYaw, Yaw)) > 3.f)
	{
		Footwork.BeginShuffle(Ground, Yaw, Left, Right);
		StandYaw = Yaw;
	}
}

void ASoccerCharacter::ApplyBraking()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	const UCharacterMovementComponent* Usual = GetDefault<ASoccerCharacter>(GetClass())->GetCharacterMovement();
	const float Braking = Footwork.Braking();
	Move->BrakingDecelerationWalking = Braking > 0.f ? Braking : Usual->BrakingDecelerationWalking;
	Move->BrakingFriction = Braking > 0.f ? 0.f : Usual->BrakingFriction; // steady, so he stands where the feet are planted
}

void ASoccerCharacter::TickReceive()
{
	constexpr float MaxSpeed = 150.f, Lead = 0.3f, After = 0.45f; // cm/s; s of the clip before and after the ball meets the foot
	UAnimInstance* Anim = GetBodyMesh() ? GetBodyMesh()->GetAnimInstance() : nullptr;
	if (!ReceiveMontage || !Anim)
	{
		return;
	}
	const float Contact = GetContactTime(ReceiveMontage), Speed = GetVelocity().Size2D();
	if (Anim->Montage_IsPlaying(ReceiveMontage))
	{
		if (Speed > MaxSpeed || Anim->Montage_GetPosition(ReceiveMontage) > Contact + After)
		{
			Anim->Montage_Stop(0.2f, ReceiveMontage);
		}
		return;
	}
	const ASoccerBall* Ball = GetBall();
	if (!Ball || Speed > MaxSpeed || Ball->GetReceiver() != this || !Ball->IsAtFeetOf(*this) || Ball->IsLockedOut(this) || bKickPending || Skill != ESoccerSkill::None || Anim->IsAnyMontagePlaying()
		|| (Footwork.GetMove() != FSoccerFootwork::EMove::Shuffle && !(Footwork.GetMove() == FSoccerFootwork::EMove::Stop && Speed < 60.f) && (!Footwork.IsRunning() || FMath::Max(Footwork.Left.Weight, Footwork.Right.Weight) > 0.1f))) // his feet are still planted from a stop
	{
		return;
	}
	const FVector ToBall = (Ball->GetActorLocation() - GetActorLocation()) * FVector(1.f, 1.f, 0.f), Way = ToBall.GetSafeNormal(), Flight = Ball->Mesh->GetPhysicsLinearVelocity();
	if (Flight.Z > 100.f || Flight.Size2D() > Ball->PickupMaxBallSpeed)
	{
		return; // it comes at his body, or too hard for a foot
	}
	const float Closing = FVector::DotProduct(GetVelocity() - Flight, Way);
	const float Left = (ToBall.Size() - Ball->FirstTouchReach) / FMath::Max(Closing, 1.f);
	if (Left > 0.f && Left < Lead && FVector::DotProduct(GetActorForwardVector(), Way) > 0.7f)
	{
		PlaySoccerMontage(ReceiveMontage, 1.f, NAME_None, Contact - Left, 0.f);
	}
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
		KickCurl = 0.f;
		const FVector Launch = PendingKickVelocity(); // sets the curl too
		Ball->Kick(Launch, this, KickCurl);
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
	const FVector Run = GetVelocity().Size2D() > 150.f ? GetVelocity() : GetActorForwardVector(); // now: in the swing he turns to the goal
	const float RunShare = GetVelocity().Size2D() / FMath::Max(SprintSpeed, 1.f);
	const float Length = QueueKick([this, GoalLine = Goal->GetGoalTransform().GetLocation(), AimDir, Charge, Run, RunShare]() // the actor itself stands a metre behind the line
	{
		const FVector From = GetBall()->GetActorLocation();
		const float Gravity = -GetWorld()->GetGravityZ();
		FVector Velocity = ComputeShotVelocity(From, GoalLine, AimDir, Charge, ShotCornerOffset, ShotSpeedRange, ShotHeightRange, Gravity);
		KickCurl = ComputeCurl(Run, Velocity, ShotCurl, ASoccerBall::MaxCurl);
		// It starts off beside the corner by as much as it will bend. Measured square to the shot: along the goal line a shot from the wing would be put wide.
		const FVector Aim = Velocity;
		auto Crossing = [&](const FVector& Plane, const FVector& Facing, float Curl)
		{
			return SoccerKeeper::PredictCrossing(From, Velocity, Plane, Facing, GetBall()->Mesh->GetLinearDamping(), Gravity, 3.f, Curl);
		};
		const SoccerKeeper::FCrossing Straight = Crossing(GoalLine, FVector(From.X - GoalLine.X, 0.f, 0.f), 0.f);
		for (int32 i = 0; i < 2 && KickCurl != 0.f; ++i) // the second time for what the first turn changed
		{
			const SoccerKeeper::FCrossing Bent = Straight.bCrosses ? Crossing(Straight.Point, From - Straight.Point, KickCurl) : Straight;
			KickCurl = Bent.bCrosses ? KickCurl : 0.f; // it hardly gets there
			Velocity = Bent.bCrosses ? Velocity.RotateAngleAxis(FMath::FindDeltaAngleDegrees((Bent.Point - From).Rotation().Yaw, (Straight.Point - From).Rotation().Yaw), FVector::UpVector) : Aim;
		}
		float FoeDist = ShotError.PressureRange.Y;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (It->Team != Team && !It->bIsReferee && !It->IsDowned()) { FoeDist = FMath::Min(FoeDist, float(FVector::Dist2D(It->GetActorLocation(), GetActorLocation()))); }
		}
		const float Error = ShotError.Degrees(Charge, RunShare, Run, Velocity, FoeDist);
		FRandomStream Dice(FMath::Rand());
		Velocity = Misdirect(Velocity, Error, Dice);
		const SoccerKeeper::FCrossing End = Crossing(GoalLine, FVector(From.X - GoalLine.X, 0.f, 0.f), KickCurl);
		UE_LOG(LogSoccerPlayer, Display, TEXT("Shot: %s charge %.2f, %.0f cm/s, curl %.2f, %.0f cm out, opponent at %.0f, error %.1f degrees: %s"), *GetName(), Charge, Velocity.Size(), KickCurl,
			FVector::Dist2D(From, GoalLine), FoeDist, Error, !End.bCrosses ? TEXT("never over the line") : FMath::Abs(End.Point.Y) > SoccerPitch::GoalHalfWidth - ASoccerGoal::BallRadius ? TEXT("wide")
			: End.Point.Z > SoccerPitch::GoalHeight - ASoccerGoal::BallRadius ? TEXT("over") : TEXT("on target"));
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
	SkillFrame = FRotator(0.f, IsTurning() ? (GetVelocity().Size2D() > 50.f ? GetVelocity() : Footwork.GetTo()).Rotation().Yaw : GetActorRotation().Yaw, 0.f);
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
				if (const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>()) { Mode->Replay->MarkMoment(EReplayMoment::Dribble, this, *It); }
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

static constexpr float TackleTurnTime = 0.2f; // s into the slide he can still turn

bool ASoccerCharacter::Tackle(bool bAggressive)
{
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < TackleReadyTime || IsDowned() || bKickPending || Now < WrongUntil)
	{
		return false;
	}
	TackleReadyTime = Now + (bAggressive ? AggressiveCooldown : TackleCooldown);
	TackleWindowEnd = Now + (bAggressive ? AggressiveWindow : TackleWindow);
	bActiveAggressive = bAggressive;
	bTackleLegs = true;
	bBallWon = false;
	bHumanTackle = IsPlayerControlled();
	LegOutAt = Now + 0.08f; // before that no leg is out, and the first poses can be some frames old
	ApplyPerformanceTier(IsPlayerControlled());
	TackleYaw = TackleFacing = GetActorRotation().Yaw;
	TackleTurnEnd = bAggressive ? 0.f : Now + TackleTurnTime;
	// The clip's root motion carries the body along the grass; the lunge from code is only for a Blueprint with no clip.
	// Aggressive = the flying kick (falls back to the slide stand-in if the Blueprint has no kick montage); plain = the barge.
	float Length = 0.f;
	if (bAggressive && FlyingKickMontage)
	{
		Length = Combat->BeginFlyingKick(Combat->FindKickVictim());
	}
	else if (!bAggressive && SlideTackleMontage)
	{
		GetCapsuleComponent()->SetCapsuleRadius(SlideRadius); // low on the grass his legs get to the other man's; two upright capsules would stop them short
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

bool ASoccerCharacter::AimTackle(FVector& OutWay, bool* bOutClean, float Elapsed) const
{
	// The slide clip, every SoccerTackle::WayStep s: the share of SlideDistance he has gone, and how far his toe is ahead of him in leg lengths.
	// Measured from AS_Cat_Slide and AS_Duck_Slide. A new clip needs new numbers (test: SoccerGame.Combat.TackleContact).
	constexpr float Gone[] = { 0.f, 0.108f, 0.223f, 0.315f, 0.415f, 0.515f, 0.604f, 0.662f, 0.712f, 0.765f, 0.804f, 0.831f };
	constexpr float Toe[] = { 0.f, 0.f, 0.87f, 0.98f, 1.1f, 1.14f, 1.17f, 1.2f, 1.2f, 1.15f, 1.15f, 1.15f };
	const ASoccerBall* Ball = GetBall();
	if (!Ball) { return false; }
	TArray<float, TInlineAllocator<12>> Ways;
	auto At = [](TConstArrayView<float> Row, float Step) { const int32 i = FMath::Min(int32(Step), Row.Num() - 2); return FMath::Lerp(Row[i], Row[i + 1], FMath::Min(Step - i, 1.f)); };
	const float Begun = Elapsed / SoccerTackle::WayStep;
	for (float Step = Begun; Step <= UE_ARRAY_COUNT(Gone) - 1; Step += 1.f)
	{
		const float Out = At(Toe, Step);
		Ways.Add(Out > 0.8f ? (At(Gone, Step) - At(Gone, Begun)) * SlideDistance + Out * Footwork.Leg : 0.f); // 0 = no leg out yet
	}
	const FVector Flat(1.f, 1.f, 0.f), Runs = Ball->Dribbler ? Ball->Dribbler->GetVelocity() * Flat : FVector::ZeroVector;
	FVector Rolls = Ball->Mesh->GetPhysicsLinearVelocity() * Flat;
	if (Ball->Dribbler) { Rolls = (Rolls + Runs) * 0.5f; } // pushed ahead it is faster than he is, and slows down until he has it again
	float When = 0.f;
	const bool bReached = SoccerTackle::Aim(GetActorLocation(), Ball->GetActorLocation(), Rolls, Ways, OutWay, When);
	if (bOutClean)
	{
		constexpr float InTime = 0.35f; // s: later his leg is on its way back, and three slides in four go past the ball (test: SoccerGame.Combat.TackleSweep)
		*bOutClean = bReached && When <= InTime && (!Ball->Dribbler || SoccerTackle::IsClean(GetActorLocation(), Ball->GetActorLocation() + Rolls * When, Ball->Dribbler->GetActorLocation() + Runs * When, Ball->BodyRadius + SoccerTackle::LegRadius));
	}
	return bReached;
}

void ASoccerCharacter::WinBall(ASoccerCharacter* Victim, const FVector& BallVelocity, const FVector& Push)
{
	ASoccerBall* Ball = GetBall();
	UE_LOG(LogSoccerPlayer, Display, TEXT("Tackle: %s wins the ball from %s, it goes %.0f cm/s"), *GetName(), Victim ? *Victim->GetName() : TEXT("nobody"), BallVelocity.Size2D());
	Ball->Kick(BallVelocity, Victim); // the victim is the one locked out of an instant re-pickup; the tackler can collect it
	Ball->LastToucher = this; // the tackler won it, so an out-of-bounds knock-on gives it to the other team
	bBallWon = true;
	if (bActiveAggressive) { TackleWindowEnd = 0.f; } // a slide goes on, and may still take the man
	if (!Victim) { return; }
	Victim->CancelKick(); // robbed mid-swing: free to run and tackle back at once
	if (!bActiveAggressive) // the aggressive one fires BigHit from Combat->Impact
	{
		Victim->Stagger(Push, true);
		if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
		{
			GS->BroadcastMatchEvent(EMatchEvent::BigHit, Ball->GetActorLocation());
		}
	}
	ReportTackle(Victim, true); // a clean ball win is only a foul if it was the aggressive tackle
	if (const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>()) { Mode->Replay->MarkMoment(EReplayMoment::Tackle, this, Victim); } // ignored after a foul: play has stopped
	if (bActiveAggressive)
	{
		Combat->Impact(Victim);
	}
}

void ASoccerCharacter::HitMan(ASoccerCharacter* Victim, const FVector& Blow, bool bAfterBall)
{
	const FVector Into = Blow - Victim->GetVelocity() * FVector(1.f, 1.f, 0.f);
	UE_LOG(LogSoccerPlayer, Display, TEXT("Tackle: %s hits %s %s the ball at %.0f cm/s, %.0f cm between them"), *GetName(), *Victim->GetName(), bAfterBall ? TEXT("after") : TEXT("without"), Into.Size2D(), FVector::Dist2D(GetActorLocation(), Victim->GetActorLocation()));
	TackleWindowEnd = 0.f;
	if (!bAfterBall && MayFoul())
	{
		ReportTackle(Victim, false);
	}
	if (bActiveAggressive)
	{
		Combat->Impact(Victim);
	}
	else if (const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); Into.Size2D() >= Victim->Combat->TripSpeed
		&& (bAfterBall || MayFoul() || !Mode || !Mode->Fouls)) // nobody is brought down while the referee looks away
	{
		Victim->Combat->Trip(Blow);
	}
	else
	{
		Victim->Stagger(Blow.GetSafeNormal2D() * 220.f, false);
	}
}

void ASoccerCharacter::TickTackle(float DeltaSeconds)
{
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (const float Upright = GetClass()->GetDefaultObject<ASoccerCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleRadius(); !bTackleLegs && Capsule->GetUnscaledCapsuleRadius() < Upright)
	{
		Capsule->SetCapsuleRadius(FMath::FInterpConstantTo(Capsule->GetUnscaledCapsuleRadius(), Upright, DeltaSeconds, 40.f)); // slowly: at once, it would shove whoever lies next to him
	}
	if (!IsTackling())
	{
		if (bTackleLegs && !IsPlayingRootMotion()) // thinned out in the middle of the slide, he would jump
		{
			bTackleLegs = false;
			ApplyPerformanceTier(IsPlayerControlled());
		}
		return;
	}
	if (const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>(); GS && GS->MatchPhase != EMatchPhase::Playing)
	{
		TackleWindowEnd = 0.f; // a goal, a whistle: he slides on, and it counts for nothing
		return;
	}
	ASoccerBall* Ball = GetBall();
	const ASoccerGameMode* Match = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const bool bPlayable = !bBallWon && !(Match && Match->IsWaitingForRestart()) && Ball && !Ball->IsHeld() && !Ball->IsDead() && !(Ball->Dribbler && Ball->Dribbler->Team == Team);
	if (bActiveAggressive)
	{
		// shortcut: the flying kick still goes by distance, not by its leg. Its body is turned away from its man (see BeginFlyingKick), so the way to him counts.
		if (bPlayable && Ball->Dribbler && FVector::Dist2D(Ball->GetActorLocation(), GetActorLocation()) <= BallReach + AggressiveReachBonus)
		{
			const FVector Way = (Ball->Dribbler->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			WinBall(Ball->Dribbler, Way * AggressiveKnockSpeed, Way * 300.f);
		}
		else if (ASoccerCharacter* Hit = FindTackleContact())
		{
			HitMan(Hit, FVector::ZeroVector, false);
		}
		return;
	}
	if (const float Left = TackleTurnEnd - GetWorld()->GetTimeSeconds(); Left > 0.f)
	{
		// He watches the ball until his leg goes out: the dribbler may push it on just as he goes in.
		if (FVector Way; bPlayable && AimTackle(Way, nullptr, FMath::Max(TackleTurnTime - Left, 0.f)))
		{
			TackleYaw = TackleFacing + FMath::Clamp(FMath::FindDeltaAngleDegrees(TackleFacing, float(Way.Rotation().Yaw)), -MaxTackleTurn, MaxTackleTurn);
		}
		SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, TackleYaw, 0.f), DeltaSeconds, MaxTackleTurn / 0.15f)); // the clip travels the way he faces
	}

	// The bones and the ball stand where the last frame left them. Each leg is taken half a frame on, so it neither sinks into the ball nor stops short of it.
	const USkeletalMeshComponent& Body = *GetBodyMesh();
	const float Dt = FMath::Max(DeltaSeconds, UE_KINDA_SMALL_NUMBER) * 0.5f;
	SoccerTackle::FTouch OnBall, OnMan;
	ASoccerCharacter* Man = nullptr;
	for (const bool bRight : { false, true })
	{
		const SoccerTackle::FLeg Leg = SoccerTackle::GetLeg(Body, bRight), Was = LastLegs[bRight];
		LastLegs[bRight] = Leg;
		if (GetWorld()->GetTimeSeconds() < LegOutAt) { continue; }
		const SoccerTackle::FLeg Next = { Leg.Knee + (Leg.Knee - Was.Knee) * 0.5f, Leg.Ankle + (Leg.Ankle - Was.Ankle) * 0.5f, Leg.Toe + (Leg.Toe - Was.Toe) * 0.5f };
		if (bPlayable)
		{
			const FVector At = Ball->GetActorLocation();
			const SoccerTackle::FTouch Touch = SoccerTackle::Meet(Leg, Next, At, At + Ball->Mesh->GetPhysicsLinearVelocity() * Dt, SoccerPitch::BallRestZ + SoccerTackle::LegRadius, Dt);
			if (Touch.bHit && Touch.When < OnBall.When + (OnBall.bHit ? 0.f : 1.f)) { OnBall = Touch; }
		}
		// A man is a post as wide as the ball finds him: his own bones may be unseen and out of date.
		auto Flat = [](const SoccerTackle::FLeg& L) { const FVector F(1.f, 1.f, 0.f); return SoccerTackle::FLeg{ L.Knee * F, L.Ankle * F, L.Toe * F }; };
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (*It == this || It->bIsReferee || It->Team == Team || It->IsDowned()) { continue; }
			const FVector At = It->GetActorLocation() * FVector(1.f, 1.f, 0.f);
			const SoccerTackle::FTouch Touch = SoccerTackle::Meet(Flat(Leg), Flat(Next), At, At + It->GetVelocity() * FVector(1.f, 1.f, 0.f) * Dt, (Ball ? Ball->BodyRadius : 23.f) + SoccerTackle::LegRadius, Dt);
			if (Touch.bHit && Touch.When < OnMan.When + (OnMan.bHit ? 0.f : 1.f)) { OnMan = Touch; Man = *It; }
			else if (!OnMan.bHit && FVector::DotProduct(At - GetActorLocation(), GetActorForwardVector()) > 0.f && FVector::Dist2D(At, GetActorLocation()) < Capsule->GetScaledCapsuleRadius() + It->GetCapsuleComponent()->GetScaledCapsuleRadius() + 2.f)
			{
				OnMan = { true, 1.f, GetActorLocation(), At, GetVelocity().GetClampedToMaxSize(600.f) }; // past the leg, over the rest of him; no slide is faster, but one long frame can say so
				Man = *It;
			}
		}
	}
	if (OnBall.bHit && (!OnMan.bHit || OnBall.When <= OnMan.When)) // the ball first, or both at once: a fair tackle
	{
		const FVector Loose = SoccerTackle::ComeOff(Ball->Mesh->GetPhysicsLinearVelocity(), OnBall.LegVelocity, OnBall.At - OnBall.On);
		WinBall(Ball->Dribbler, Loose, OnBall.LegVelocity.GetSafeNormal2D() * 300.f);
	}
	else if (Man)
	{
		HitMan(Man, OnMan.LegVelocity * FVector(1.f, 1.f, 0.f), bBallWon);
	}
}

bool ASoccerCharacter::MayFoul() const
{
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	// An AI slide that meets only the man is no foul unless the rules say so (then he only stumbles, see HitMan).
	return Mode && Mode->Fouls && (bActiveAggressive || bHumanTackle || Mode->Fouls->GetRules().bAIPlainContactIsFoul);
}

ASoccerCharacter* ASoccerCharacter::FindTackleContact() const
{
	if (!MayFoul())
	{
		return nullptr;
	}
	const float Reach = GetWorld()->GetAuthGameMode<ASoccerGameMode>()->Fouls->GetRules().ContactReach + AggressiveReachBonus;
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

float ASoccerCharacter::ComputeCurl(const FVector& Run, const FVector& Shot, float PerSwing, float Max)
{
	return FMath::Clamp(float(FVector::CrossProduct(Run.GetSafeNormal2D(), Shot.GetSafeNormal2D()).Z) * PerSwing, -Max, Max);
}

float FShotError::Degrees(float Charge, float RunShare, const FVector& RunWay, const FVector& ShotWay, float FoeDist) const
{
	const float Power01 = FMath::Clamp(Charge, 0.f, 1.f);
	const float Across01 = FMath::Clamp(1.f - float(FVector::DotProduct(RunWay.GetSafeNormal2D(), ShotWay.GetSafeNormal2D())), 0.f, 1.f);
	const float Pressure01 = FMath::GetMappedRangeValueClamped(PressureRange, FVector2f(1.f, 0.f), FoeDist);
	return Scale * (Calm + Power * FMath::Square(Power01) + Run * FMath::Clamp(RunShare, 0.f, 1.f) + Across * Across01 + Pressure * Pressure01);
}

FVector ASoccerCharacter::Misdirect(const FVector& Velocity, float Degrees, FRandomStream& Dice)
{
	// Two normal numbers from two even ones (Box-Muller): most shots go near the line, a few well beside it.
	const float Off = Degrees * FMath::Min(FMath::Sqrt(-2.f * FMath::Loge(FMath::Max(1.f - Dice.FRand(), UE_SMALL_NUMBER))), 2.5f);
	const float Which = Dice.FRand() * UE_TWO_PI;
	FRotator Way = Velocity.Rotation();
	Way.Yaw += Off * FMath::Cos(Which);
	Way.Pitch = FMath::Max(Way.Pitch + Off * FMath::Sin(Which), 0.0);
	return Way.Vector() * Velocity.Size();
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
	// Past about 56 degrees off straight (tight angles, point-blank) the ball needs more room beside the post, which is 12 cm deep: bring the target in until
	// a straight shot passes. Curl is not in this sum: a bent one can still touch the post.
	const float End = GoalCentre.X < 0.f ? -1.f : 1.f;
	const float Ahead = FMath::Max((GoalCentre.X - BallLocation.X) * End, ASoccerGoal::BallRadius); // a ball on the line still goes forward
	const float Room = (ASoccerGoal::BallRadius + 12.f) * FMath::Sqrt(1.f + FMath::Square((Target.Y - BallLocation.Y) / Ahead));
	const float Widest = FMath::Clamp(SoccerPitch::GoalHalfWidth - Room, 0.f, CornerOffset);
	Target.X = BallLocation.X + End * Ahead;
	Target.Y = GoalCentre.Y + FMath::Clamp(Target.Y - GoalCentre.Y, -Widest, Widest);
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
