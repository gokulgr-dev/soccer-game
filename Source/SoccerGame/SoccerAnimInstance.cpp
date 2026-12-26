#include "SoccerAnimInstance.h"
#include "SoccerCharacter.h"
#include "KismetAnimationLibrary.h"
#include "GameFramework/CharacterMovementComponent.h"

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

void FSoccerAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	Lean = CastChecked<USoccerAnimInstance>(InAnimInstance)->Lean;
}

bool FSoccerAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	EvaluateAnimationNode(Output);
	if (Lean.IsNearlyZero(0.1f))
	{
		return true;
	}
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
	return true;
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

	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		// Only running leans: a full-body clip (slide, dive, fall) carries its own.
		const FVector Acceleration = OwnerCharacter->GetActorTransform().InverseTransformVectorNoScale(Velocity - LastVelocity) / DeltaSeconds;
		const bool bRunning = !bIsInAir && !OwnerCharacter->IsPlayingRootMotion() && !OwnerCharacter->IsDowned();
		const FVector2f Wanted = bRunning ? ComputeLean(FVector2f(Acceleration.X, Acceleration.Y), FullLeanAcceleration, MaxBank, MaxTip) : FVector2f::ZeroVector;
		Lean = FVector2f(FMath::Vector2DInterpTo(FVector2D(Lean), FVector2D(Wanted), DeltaSeconds, LeanSpeed));
		LastVelocity = Velocity;
	}
}
