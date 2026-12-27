#include "SoccerAnimInstance.h"
#include "SoccerCharacter.h"
#include "KismetAnimationLibrary.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SoccerBall.h"
#include "TwoBoneIK.h"

void USoccerAnimInstance::MapLocomotionSpeed(float InGroundSpeed, float AnimSpeedScale, float& OutAnimSpeed, float& OutPlayRate)
{
	const float Scale = FMath::Max(AnimSpeedScale, 0.1f);
	OutAnimSpeed = InGroundSpeed / Scale;
	// Full rate from a walk up; standing still stays at 1x so an idle Cat doesn't fidget 1.5x fast.
	OutPlayRate = FMath::GetMappedRangeValueClamped(FVector2f(0.f, 50.f), FVector2f(1.f, Scale), OutAnimSpeed);
}

FVector2f USoccerAnimInstance::ComputeLean(const FVector2f& LocalAcceleration, float FullAcceleration, float InMaxBank, float InMaxTip)
{
	const FVector2f Part = LocalAcceleration / FMath::Max(FullAcceleration, 1.f);
	return FVector2f(FMath::Clamp(Part.Y, -1.f, 1.f) * InMaxBank, FMath::Clamp(Part.X, -1.f, 1.f) * InMaxTip);
}

/** INDEX_NONE when the bone is stripped at this LOD. */
static FCompactPoseBoneIndex FindPoseBone(const FPoseContext& Output, FName Name)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 Index = Bones.GetPoseBoneIndexForBoneName(Name);
	return Index == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
}

/** Rotation of a bone's parent in the mesh's space. */
static FQuat ParentRotation(const FPoseContext& Output, FCompactPoseBoneIndex Bone)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	FQuat Parent = FQuat::Identity;
	for (FCompactPoseBoneIndex Up = Bones.GetParentBoneIndex(Bone); Up.GetInt() != INDEX_NONE; Up = Bones.GetParentBoneIndex(Up))
	{
		Parent = Output.Pose[Up].GetRotation() * Parent;
	}
	return Parent;
}

/** Turns a bone, with everything on it, about axes of the mesh. bAboutRoot also swings its position about the root. */
static void TurnBone(FPoseContext& Output, FName Name, const FQuat& Turn, bool bAboutRoot)
{
	const FCompactPoseBoneIndex Bone = FindPoseBone(Output, Name);
	if (Bone.GetInt() == INDEX_NONE)
	{
		return;
	}
	const FQuat Parent = ParentRotation(Output, Bone);
	const FQuat Local = Parent.Inverse() * Turn * Parent;
	FTransform& Pose = Output.Pose[Bone];
	Pose.SetRotation((Local * Pose.GetRotation()).GetNormalized());
	if (bAboutRoot)
	{
		Pose.SetTranslation(Local.RotateVector(Pose.GetTranslation()));
	}
}

/** Where a bone is, in the mesh's space. */
static FVector BonePosition(const FPoseContext& Output, FName Name)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	FCompactPoseBoneIndex Bone = FindPoseBone(Output, Name);
	if (Bone.GetInt() == INDEX_NONE)
	{
		return FVector::ZeroVector;
	}
	FTransform At = Output.Pose[Bone];
	for (Bone = Bones.GetParentBoneIndex(Bone); Bone.GetInt() != INDEX_NONE; Bone = Bones.GetParentBoneIndex(Bone))
	{
		At *= Output.Pose[Bone];
	}
	return At.GetTranslation();
}

/** Bends one limb so that its end comes Weight (0..1) of the way to Goal (mesh space), as far as it reaches. */
static void ReachLimb(FPoseContext& Output, FName Root, FName Joint, FName End, const FVector& Goal, const FVector& BendTowards, float Weight)
{
	const FVector A = BonePosition(Output, Root), B = BonePosition(Output, Joint), C = BonePosition(Output, End);
	if (A.IsZero() || B.IsZero() || C.IsZero())
	{
		return;
	}
	FVector NewJoint, NewEnd;
	AnimationCore::SolveTwoBoneIK(A, B, C, B + BendTowards, FMath::Lerp(C, Goal, Weight), NewJoint, NewEnd, false, 1.0, 1.0);
	TurnBone(Output, Root, FQuat::FindBetweenVectors(B - A, NewJoint - A), false);
	const FVector Elbow = BonePosition(Output, Joint), Hand = BonePosition(Output, End);
	TurnBone(Output, Joint, FQuat::FindBetweenVectors(Hand - Elbow, NewEnd - Elbow), false);
}

void FSoccerAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	const USoccerAnimInstance* Anim = CastChecked<USoccerAnimInstance>(InAnimInstance);
	Lean = Anim->Lean;
	Hands = Anim->Hands;
	Lift = Anim->Lift;
	bHolding = Anim->bHolding;
	Arms = Anim->Arms;
	ArmLeft = Anim->ArmLeft;
	ArmRight = Anim->ArmRight;
	Foot = Anim->Foot;
	bRightFoot = Anim->bRightFoot;
	ReplayPose = Anim->ReplayPose;
	if (const USkeletalMeshComponent* Body = Anim->GetSkelMeshComponent())
	{
		HandPoint = Body->GetComponentTransform().InverseTransformPosition(Anim->HandPoint);
		FootPoint = Body->GetComponentTransform().InverseTransformPosition(Anim->FootPoint);
		UnitsPerCm = 1.f / FMath::Max(Body->GetComponentScale().Z, 0.01);
	}
}

bool FSoccerAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	EvaluateAnimationNode(Output);
	if (ReplayPose.Num())
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
		{
			const int32 Index = Bones.MakeMeshPoseIndex(Bone).GetInt();
			if (ReplayPose.IsValidIndex(Index)) { Output.Pose[Bone] = ReplayPose[Index]; }
		}
		return true;
	}
	if (Lift > 0.5f)
	{
		if (const FCompactPoseBoneIndex Hips = FindPoseBone(Output, TEXT("pelvis")); Hips.GetInt() != INDEX_NONE)
		{
			Output.Pose[Hips].AddToTranslation(ParentRotation(Output, Hips).UnrotateVector(FVector(0.f, 0.f, Lift * UnitsPerCm)));
		}
	}
	if (!Lean.IsNearlyZero(0.1f))
	{
		ApplyLean(Output);
	}
	if (Foot > 0.01f)
	{
		// Knee forward: the mesh faces +Y.
		ReachLimb(Output, bRightFoot ? TEXT("thigh_r") : TEXT("thigh_l"), bRightFoot ? TEXT("calf_r") : TEXT("calf_l"), bRightFoot ? TEXT("foot_r") : TEXT("foot_l"),
			FootPoint, FVector::YAxisVector * 40.f * UnitsPerCm, Foot);
	}
	if (Arms > 0.01f)
	{
		// The mesh faces +Y and its right is -X. Elbows hang a little, so a straight arm is not a stick.
		auto Hold = [this, &Output](FName Shoulder, FName Elbow, FName Hand, const FVector& Offset)
		{
			const FVector Goal = BonePosition(Output, Shoulder) + FVector(-Offset.Y, Offset.X, Offset.Z) * UnitsPerCm;
			ReachLimb(Output, Shoulder, Elbow, Hand, Goal, FVector(0.f, -10.f, -30.f) * UnitsPerCm, Arms);
		};
		Hold(TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), ArmLeft);
		Hold(TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), ArmRight);
	}
	if (Hands > 0.01f)
	{
		const FVector Hips = BonePosition(Output, TEXT("pelvis")), Left = BonePosition(Output, TEXT("upperarm_l")), RightArm = BonePosition(Output, TEXT("upperarm_r"));
		const FVector Chest = (Left + RightArm) * 0.5f, Right = (RightArm - Left).GetSafeNormal(), Down = (Hips - Chest).GetSafeNormal();
		const FVector Centre = bHolding ? ASoccerCharacter::ComputeHoldPoint(Hips, Left, RightArm, UnitsPerCm) : HandPoint;
		// One wrist each side of the ball, on the keeper's side of it, so the palms close on it.
		const FVector Back = (Chest - Centre).GetSafeNormal() * (bHolding ? 4.f : 20.f) * UnitsPerCm, Apart = Right * (bHolding ? 23.f : 13.f) * UnitsPerCm;
		ReachLimb(Output, TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), Centre + Back - Apart, (Down - Right) * 30.f * UnitsPerCm, Hands);
		ReachLimb(Output, TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), Centre + Back + Apart, (Down + Right) * 30.f * UnitsPerCm, Hands);
	}
	return true;
}

void FSoccerAnimInstanceProxy::ApplyLean(FPoseContext& Output) const
{
	// The mesh faces +Y and its right is -X.
	auto Turn = [&Output](const TCHAR* Bone, const FVector2f& Degrees, bool bAboutGround)
	{
		TurnBone(Output, Bone, FQuat(FVector::YAxisVector, FMath::DegreesToRadians(-Degrees.X)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-Degrees.Y)), bAboutGround);
	};
	// The whole body banks about the ground, so the feet hardly move. Most of the tip is in the back: tipping the legs would push a foot into the grass.
	const FVector2f Body(Lean.X * 0.8f, Lean.Y * 0.35f), Back(Lean.X * 0.4f, Lean.Y * 0.65f);
	Turn(TEXT("pelvis"), Body, true);
	Turn(TEXT("spine_02"), Back, false);
	Turn(TEXT("head"), (Body + Back) * -0.6f, false);
}

void USoccerTailAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const ASoccerCharacter* Owner = Cast<ASoccerCharacter>(GetOwningActor());
	if (!Owner || DeltaSeconds <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	const float Run = FMath::Clamp(Owner->GetVelocity().Size2D() / 600.f, 0.f, 1.f);
	Phase = FMath::Fmod(Phase + DeltaSeconds * FMath::Lerp(2.f, 11.f, Run), UE_TWO_PI);
	// In a slide or on the ground it trails level too, so it never points into the grass.
	Lift = FMath::FInterpTo(Lift, Owner->IsDowned() || Owner->IsPlayingRootMotion() ? 1.f : FMath::Min(Run * 1.5f, 1.f), DeltaSeconds, 5.f);
	const float Yaw = Owner->GetActorRotation().Yaw;
	Drag = FMath::FInterpTo(Drag, FMath::Clamp(FMath::FindDeltaAngleDegrees(LastYaw, Yaw) / DeltaSeconds / 360.f, -1.f, 1.f), DeltaSeconds, 6.f);
	LastYaw = Yaw;
}

void FSoccerTailAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	const USoccerTailAnimInstance* Tail = CastChecked<USoccerTailAnimInstance>(InAnimInstance);
	Phase = Tail->Phase;
	Lift = Tail->Lift;
	Drag = Tail->Drag;
	Sway = Tail->Sway;
	if (const AActor* Owner = Tail->GetOwningActor())
	{
		Frame = Tail->GetSkelMeshComponent()->GetComponentQuat().Inverse() * Owner->GetActorQuat();
	}
}

bool FSoccerTailAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();
	static const FName Joints[] = { TEXT("Taol_Joint1"), TEXT("Taol_Joint2"), TEXT("Taol_Joint3"), TEXT("Taol_Joint4"), TEXT("Taol_Joint5"), TEXT("Taol_Joint6"),
		TEXT("Taol_Joint7"), TEXT("Taol_Joint8"), TEXT("Taol_Joint9"), TEXT("Taol_Joint10"), TEXT("Taol_Joint11"), TEXT("Taol_Joint12") }; // spelled so in the client's rig
	// The tip has no child to aim at and follows its parent.
	for (int32 i = 1; i < UE_ARRAY_COUNT(Joints); ++i)
	{
		const FCompactPoseBoneIndex Bone = FindPoseBone(Output, Joints[i - 1]), Next = FindPoseBone(Output, Joints[i]);
		if (Bone.GetInt() == INDEX_NONE || Next.GetInt() == INDEX_NONE)
		{
			break;
		}
		// Angle up from hanging straight down: standing, the tail hangs and its tip curls; running, it streams behind the hips, dips a little and curls up at the tip.
		const float Hang = 25.f + 6.f * FMath::Max(0, i - 5);
		const float Up = FMath::Lerp(Hang, 68.f + 5.f * i, Lift) + 1.2f * i * FMath::Sin(Phase * 2.f - i * 0.5f);
		const float Side = i * (Sway * FMath::Sin(Phase - i * 0.55f) - 4.f * Drag);
		const FVector Wanted = Frame.RotateVector(FRotator(0.f, Side, 0.f).RotateVector(
			FVector(-FMath::Sin(FMath::DegreesToRadians(Up)), 0.f, -FMath::Cos(FMath::DegreesToRadians(Up)))));
		const FVector Now = (ParentRotation(Output, Bone) * Output.Pose[Bone].GetRotation()).RotateVector(Output.Pose[Next].GetTranslation()).GetSafeNormal();
		TurnBone(Output, Joints[i - 1], FQuat::FindBetweenNormals(Now, Wanted), false);
	}
	return true;
}

void USoccerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	OwnerCharacter = Cast<ASoccerCharacter>(TryGetPawnOwner());
	if (OwnerCharacter)
	{
		LocomotionBlendSpace = OwnerCharacter->LocomotionBlendSpace;
		StandRate = FMath::FRandRange(0.6f, 0.9f);
	}
}

void USoccerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (!OwnerCharacter)
	{
		return; // animation preview, or a mesh not on a SoccerCharacter
	}

	const FVector Velocity = OwnerCharacter->GetVelocity();
	GroundSpeed = Velocity.Size2D();
	Direction = UKismetAnimationLibrary::CalculateDirection(Velocity, OwnerCharacter->GetActorRotation());
	bIsInAir = OwnerCharacter->GetCharacterMovement()->IsFalling();
	MapLocomotionSpeed(GroundSpeed, OwnerCharacter->AnimSpeedScale, AnimSpeed, LocomotionPlayRate);
	if (GroundSpeed < 10.f)
	{
		LocomotionPlayRate *= StandRate; // ten players standing must not breathe in step
	}

	// Arms: round the ball while he holds it (a throw needs them for itself), else wherever he is reaching.
	const ASoccerBall* Ball = OwnerCharacter->FormationRole == EFormationRole::Keeper ? OwnerCharacter->GetBall() : nullptr;
	FVector Point;
	float WantedLift = 0.f;
	const float Reach = OwnerCharacter->GetReach(Point, WantedLift);
	bHolding = Ball && Ball->IsHeld() && Ball->Dribbler == OwnerCharacter && !OwnerCharacter->IsKickPending();
	if (Reach > 0.f)
	{
		HandPoint = Point;
	}
	Hands = bHolding || Reach > Hands ? FMath::FInterpConstantTo(Hands, bHolding ? 1.f : Reach, DeltaSeconds, 12.f) : FMath::FInterpConstantTo(Hands, Reach, DeltaSeconds, 4.f);
	FVector WantLeft, WantRight;
	float Hop = 0.f;
	const bool bArms = OwnerCharacter->GetArms(WantLeft, WantRight, Hop);
	const float Ease = Arms < 0.05f ? 1.f : 1.f - FMath::Exp(-9.f * DeltaSeconds); // from one pose into the next; the first one fades in with Arms
	ArmLeft = FMath::Lerp(ArmLeft, WantLeft, Ease);
	ArmRight = FMath::Lerp(ArmRight, WantRight, Ease);
	Arms = FMath::FInterpConstantTo(Arms, bArms ? 1.f : 0.f, DeltaSeconds, 4.f);
	Lift = Hop > 0.f ? Hop : FMath::FInterpTo(Lift, WantedLift, DeltaSeconds, WantedLift > Lift ? 16.f : 7.f);

	float SkillT = 0.f;
	FRotator SkillFrame;
	const ESoccerSkill Skill = OwnerCharacter->GetSkill(SkillT, SkillFrame);
	const SoccerSkill::FPose Move = SoccerSkill::Pose(Skill, SkillT, OwnerCharacter->GetSkillSide());
	Foot = Move.FootWeight;
	if (Skill != ESoccerSkill::None)
	{
		bRightFoot = Move.bRightFoot;
		const FVector Grass = OwnerCharacter->GetActorLocation() - FVector(0.f, 0.f, OwnerCharacter->GetSimpleCollisionHalfHeight());
		FootPoint = Grass + SkillFrame.RotateVector(Move.Foot);
	}

	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		// Only running leans: a full-body clip (slide, dive, fall) carries its own.
		const FVector Acceleration = OwnerCharacter->GetActorTransform().InverseTransformVectorNoScale(Velocity - LastVelocity) / DeltaSeconds;
		const bool bRunning = !bIsInAir && !OwnerCharacter->IsPlayingRootMotion() && !OwnerCharacter->IsDowned();
		const FVector2f Wanted = bRunning ? ComputeLean(FVector2f(Acceleration.X, Acceleration.Y), FullLeanAcceleration, MaxBank, MaxTip) + Move.Lean : FVector2f::ZeroVector;
		Lean = FVector2f(FMath::Vector2DInterpTo(FVector2D(Lean), FVector2D(Wanted), DeltaSeconds, LeanSpeed));
		LastVelocity = Velocity;
	}
}
