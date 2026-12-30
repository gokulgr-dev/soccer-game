#include "SoccerAnimInstance.h"
#include "SoccerCharacter.h"
#include "KismetAnimationLibrary.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SoccerBall.h"
#include "SoccerGameState.h"
#include "TwoBoneIK.h"
#include "Animation/AnimNode_AssetPlayerBase.h"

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

FVector2f USoccerAnimInstance::ComputeLook(const FVector& To, const FVector2f& Max)
{
	const float Aside = FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)), Up = FMath::RadiansToDegrees(FMath::Atan2(To.Z, To.Size2D()));
	const float Care = FMath::GetMappedRangeValueClamped(FVector2f(110.f, 160.f), FVector2f(1.f, 0.f), FMath::Abs(Aside)); // behind him: he looks where he goes
	return FVector2f(FMath::Clamp(Aside, -Max.X, Max.X), FMath::Clamp(Up, -Max.Y, Max.Y)) * Care;
}

/** Rotation of a bone in the mesh's rest pose, in the mesh's space: a foot flat on the grass. */
static FQuat RestRotation(const FPoseContext& Output, FCompactPoseBoneIndex Bone)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	FQuat At = FQuat::Identity;
	for (; Bone.GetInt() != INDEX_NONE; Bone = Bones.GetParentBoneIndex(Bone))
	{
		At = Bones.GetRefPoseTransform(Bone).GetRotation() * At;
	}
	return At;
}

void FSoccerAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	USoccerAnimInstance* Anim = CastChecked<USoccerAnimInstance>(InAnimInstance);
	Anim->ClipLeft = ClipLeft; // of the last pose
	Anim->ClipRight = ClipRight;
	Seconds += DeltaSeconds;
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
		if (const ASoccerCharacter* Me = Cast<ASoccerCharacter>(Body->GetOwner()))
		{
			auto Plant = [&](const FSoccerFootwork::FFoot& Foot)
			{
				return FPlant{ Body->GetComponentTransform().InverseTransformPosition(Foot.At), float(FMath::FindDeltaAngleDegrees(Me->GetActorRotation().Yaw, Foot.Yaw)), Foot.Weight, Foot.Turned };
			};
			Place = Body->GetComponentTransform();
			Leg = Me->GetFootwork().Leg;
			Run = Me->GetVelocity().Size2D() > 20.f ? Place.InverseTransformVectorNoScale(Me->GetVelocity()).GetSafeNormal2D() : FVector::ZeroVector;
			bGrips = !Anim->IsLegClipPlaying() && !Me->IsDowned() && !Anim->bIsInAir && !Me->bIsReferee;
			PlantLeft = Plant(Me->GetFootwork().Left);
			PlantRight = Plant(Me->GetFootwork().Right);
		}
	}
	Crouch = Anim->Crouch;
	Stance = Anim->Stance;
	Look = Anim->Look;
	Lead = Anim->Lead;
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
	FVector LeftAt = BonePosition(Output, TEXT("foot_l")), RightAt = BonePosition(Output, TEXT("foot_r"));
	ClipLeft = FVector(LeftAt.Y, -LeftAt.X, LeftAt.Z) / UnitsPerCm; // the mesh faces +Y
	ClipRight = FVector(RightAt.Y, -RightAt.X, RightAt.Z) / UnitsPerCm;
	Grip(Output, GripLeft, TEXT("ball_l"), LeftAt, PlantLeft, LeftAt);
	Grip(Output, GripRight, TEXT("ball_r"), RightAt, PlantRight, RightAt);
	Seconds = 0.f;
	const float Far = 0.3f * UnitsPerCm;
	const bool bFeet = Crouch > 0.1f || PlantLeft.Weight > 0.01f || PlantRight.Weight > 0.01f || GripLeft.Off.Size() > Far || GripRight.Off.Size() > Far
		|| (bGrips && !Lean.IsNearlyZero(0.1f)); // leaning, his feet stay on the grass, all the way through a curve
	if (!Lean.IsNearlyZero(0.1f))
	{
		ApplyLean(Output);
	}
	if (FMath::Abs(Lead) > 0.5f)
	{
		const FQuat Turn(FVector::ZAxisVector, FMath::DegreesToRadians(Lead * 0.5f));
		TurnBone(Output, TEXT("spine_02"), Turn, false);
		TurnBone(Output, TEXT("spine_04"), Turn, false);
	}
	if (bFeet)
	{
		ApplyFeet(Output, LeftAt, RightAt);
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
	else if (Stance > 0.01f)
	{
		// Elbows bent and the hands off the hips. Measured in arm lengths, so it fits both bodies; the clip still sways underneath.
		auto Ready = [this, &Output](FName Shoulder, FName Elbow, FName Hand, float Side)
		{
			const FVector At = BonePosition(Output, Shoulder), Bend = BonePosition(Output, Elbow);
			const float Arm = FVector::Dist(At, Bend) + FVector::Dist(Bend, BonePosition(Output, Hand));
			ReachLimb(Output, Shoulder, Elbow, Hand, At + FVector(Side * 0.42f, 0.34f, -0.62f) * Arm, FVector(Side * 0.3f, -0.5f, -0.2f) * Arm, Stance * 0.75f);
		};
		Ready(TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), 1.f);
		Ready(TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), -1.f);
	}
	if (!Look.IsNearlyZero(0.5f))
	{
		ApplyLook(Output);
	}
	if (Hands > 0.01f)
	{
		const FVector Hips = BonePosition(Output, TEXT("pelvis")), Left = BonePosition(Output, TEXT("upperarm_l")), RightArm = BonePosition(Output, TEXT("upperarm_r"));
		const FVector Chest = (Left + RightArm) * 0.5f, Right = (RightArm - Left).GetSafeNormal(), Down = (Hips - Chest).GetSafeNormal();
		FVector Centre = bHolding ? ASoccerCharacter::ComputeHoldPoint(Hips, Left, RightArm, UnitsPerCm) : HandPoint;
		if (bHolding)
		{
			Centre.Z = FMath::Max(Centre.Z, 25.0 * UnitsPerCm); // lying on it: the ball stays above the grass (GetHoldPoint), so the hands do too
		}
		// One wrist each side of the ball, on the keeper's side of it, so the palms close on it.
		const FVector Back = (Chest - Centre).GetSafeNormal() * (bHolding ? 4.f : 20.f) * UnitsPerCm, Apart = Right * (bHolding ? 23.f : 13.f) * UnitsPerCm;
		ReachLimb(Output, TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), Centre + Back - Apart, (Down - Right) * 30.f * UnitsPerCm, Hands);
		ReachLimb(Output, TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), Centre + Back + Apart, (Down + Right) * 30.f * UnitsPerCm, Hands);
	}
	return true;
}

void FSoccerAnimInstanceProxy::Grip(const FPoseContext& Output, FGrip& Is, FName Toe, const FVector& Clip, const FPlant& Plant, FVector& Ankle)
{
	const FCompactPoseBoneIndex Bone = FindPoseBone(Output, Toe);
	if (Bone.GetInt() == INDEX_NONE || Plant.Weight > 0.99f)
	{
		Is = FGrip(); // the footwork has this foot
		return;
	}
	if (!bGrips)
	{
		Is.bOn = false; // another clip has the legs: let go, but not in one frame
		Is.Last = FVector::ZeroVector;
		Is.Off *= FMath::Exp(-18.f * Seconds);
		Ankle += Is.Off / (1.f - Plant.Weight);
		return;
	}
	const FVector Now = BonePosition(Output, Toe) + (Plant.At - Clip) * Plant.Weight; // as ApplyFeet will have it
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	FTransform Rest = FTransform::Identity;
	for (FCompactPoseBoneIndex Up = Bone; Up.GetInt() != INDEX_NONE; Up = Bones.GetParentBoneIndex(Up)) { Rest *= Bones.GetRefPoseTransform(Up); }
	const float High = (Now.Z - Rest.GetTranslation().Z) / UnitsPerCm;
	// A foot that comes forward under him is on its way to the next step, however low it goes.
	const bool bSwings = !Is.Last.IsZero() && FVector::DotProduct(Now - Is.Last, Run) > 30.f * Seconds * UnitsPerCm;
	Is.Last = Now;
	const float Most = 0.45f * Leg * UnitsPerCm;
	if (!Is.bOn && High < 1.5f && !bSwings && Is.Off.Size() < 0.3f * Most) // let go because the leg was at its end: not again before it is back
	{
		Is.bOn = true;
		Is.At = Place.TransformPosition(Now + Is.Off); // from where it is seen, also when it was still on its way back
	}
	if (Is.bOn)
	{
		Is.Off = (Place.InverseTransformPosition(Is.At) - Now) * FVector(1.f, 1.f, 0.f);
		if (Is.Off.Size() > 2.f * Most)
		{
			Is = FGrip(); // he was put down somewhere else
			return;
		}
		Is.bOn = High < 2.5f && !bSwings && Is.Off.Size() < Most; // lifted, or as far as the leg goes
	}
	else
	{
		Is.Off *= FMath::Exp(-18.f * Seconds);
	}
	Ankle += Is.Off / (1.f - Plant.Weight); // ApplyFeet takes that share of it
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

void FSoccerAnimInstanceProxy::ApplyFeet(FPoseContext& Output, const FVector& Left, const FVector& Right) const
{
	if (const FCompactPoseBoneIndex Hips = FindPoseBone(Output, TEXT("pelvis")); Hips.GetInt() != INDEX_NONE)
	{
		Output.Pose[Hips].AddToTranslation(ParentRotation(Output, Hips).UnrotateVector(FVector(0.f, 0.f, -Crouch * UnitsPerCm)));
	}
	auto Stand = [this, &Output](FName Thigh, FName Calf, FName Foot, const FVector& Clip, const FPlant& Plant)
	{
		const FCompactPoseBoneIndex Bone = FindPoseBone(Output, Foot);
		if (Bone.GetInt() == INDEX_NONE)
		{
			return;
		}
		const FQuat Was = ParentRotation(Output, Bone) * Output.Pose[Bone].GetRotation();
		const FQuat Flat = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Plant.Yaw)) * RestRotation(Output, Bone);
		const FVector Toes = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Plant.Yaw * Plant.Turned)).RotateVector(FVector::YAxisVector);
		ReachLimb(Output, Thigh, Calf, Foot, FMath::Lerp(Clip, Plant.At, Plant.Weight), Toes * 40.f * UnitsPerCm, 1.f); // the knee goes over the toes
		Output.Pose[Bone].SetRotation((ParentRotation(Output, Bone).Inverse() * FQuat::Slerp(Was, Flat, Plant.Turned)).GetNormalized());
	};
	Stand(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), Left, PlantLeft);
	Stand(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), Right, PlantRight);
}

void FSoccerAnimInstanceProxy::ApplyLook(FPoseContext& Output) const
{
	// The mesh faces +Y and its right is -X. Aside about Z, then up about the axis that now points across his face.
	auto Turn = [&](FName Bone, float Share)
	{
		const FVector Across = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Look.X)).RotateVector(FVector::XAxisVector);
		TurnBone(Output, Bone, FQuat(Across, FMath::DegreesToRadians(Look.Y * Share)) * FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Look.X * Share)), false);
	};
	Turn(TEXT("spine_05"), 0.15f);
	Turn(TEXT("neck_01"), 0.3f);
	Turn(TEXT("head"), 0.55f);
}

void USoccerTailAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const ASoccerCharacter* Owner = Cast<ASoccerCharacter>(GetOwningActor());
	if (Owner && DeltaSeconds < 1e-4f)
	{
		DeltaSeconds = 0.4f * GetWorld()->DeltaRealTimeSeconds; // a key moment shown over a stopped match: the tail goes on, in slow motion
	}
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

bool USoccerAnimInstance::IsLegClipPlaying() const
{
	for (const FAnimMontageInstance* Is : MontageInstances)
	{
		if (!Is || !Is->IsActive() || !Is->Montage) { continue; }
		for (const FSlotAnimationTrack& Track : Is->Montage->SlotAnimTracks)
		{
			const bool bReady = OwnerCharacter && OwnerCharacter->KeeperReadyAnim && Track.AnimTrack.AnimSegments.Num() && Track.AnimTrack.AnimSegments[0].GetAnimReference() == OwnerCharacter->KeeperReadyAnim;
			if (Track.SlotName != TEXT("UpperBody") && !bReady) { return true; }
		}
	}
	return false;
}

void USoccerAnimInstance::SetStride(float Phase)
{
	RequestSlotGroupInertialization(FAnimSlotGroup::DefaultGroupName, 0.15f); // chest and arms get there without a jump
	for (FAnimNode_AssetPlayerBase* Node : GetMutableInstanceAssetPlayers(TEXT("AnimGraph")))
	{
		if (Node->GetAnimAsset() == LocomotionBlendSpace) { Node->SetAccumulatedTime(Phase); } // a blend space counts from 0 to 1
	}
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

	// Football stance: knees bent and arms ready while the ball is his or near, in open play. A full-body clip carries its own pose.
	const ASoccerBall* Near = OwnerCharacter->GetBall();
	const FVector Eyes = OwnerCharacter->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	const FVector ToBall = Near ? OwnerCharacter->GetActorTransform().InverseTransformVectorNoScale(Near->GetActorLocation() - Eyes) : FVector::ZeroVector;
	const bool bOwnPose = IsAnyMontagePlaying() || OwnerCharacter->IsDowned() || bArms || !Near || OwnerCharacter->bIsReferee;
	const ASoccerGameState* GS = OwnerCharacter->GetWorld()->GetGameState<ASoccerGameState>();
	const bool bReady = !bOwnPose && (!GS || GS->MatchPhase == EMatchPhase::Playing) && ToBall.Size2D() < 900.f;
	Stance = FMath::FInterpTo(Stance, bReady ? FMath::GetMappedRangeValueClamped(FVector2f(60.f, 260.f), FVector2f(1.f, 0.f), GroundSpeed) : 0.f, DeltaSeconds, 6.f);
	const FSoccerFootwork& Feet = OwnerCharacter->GetFootwork();
	Crouch = Feet.Leg * FMath::Max(MaxCrouch * Feet.Crouch, 0.1f * Stance);
	const FVector2f WantLook = bOwnPose || ToBall.Size2D() > 3500.f ? FVector2f::ZeroVector : ComputeLook(ToBall, OwnerCharacter->HasBall() ? MaxLook * FVector2f(0.4f, 0.6f) : MaxLook); // on the ball he glances down but looks up the pitch
	const FVector Wish = OwnerCharacter->IsTurning() ? Feet.GetTo() : OwnerCharacter->GetMoveWish();
	const float Ahead = bOwnPose || Wish.IsNearlyZero() || (GroundSpeed < 200.f && !OwnerCharacter->IsTurning()) ? 0.f : float(FMath::FindDeltaAngleDegrees(OwnerCharacter->GetActorRotation().Yaw, Wish.Rotation().Yaw));
	Lead = FMath::FInterpTo(Lead, FMath::Abs(Ahead) > 170.f ? 0.f : FMath::Clamp(Ahead * 0.5f, -MaxLead, MaxLead), DeltaSeconds, 10.f);
	Look = FVector2f(FMath::Vector2DInterpTo(FVector2D(Look), FVector2D(WantLook.IsZero() ? WantLook : WantLook - FVector2f(Lead, 0.f)), DeltaSeconds, 7.f));

	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		// Only running leans: a full-body clip (slide, dive, fall) carries its own.
		const FVector Acceleration = OwnerCharacter->GetActorTransform().InverseTransformVectorNoScale(Velocity - LastVelocity) / DeltaSeconds;
		const bool bRunning = !bIsInAir && !OwnerCharacter->IsPlayingRootMotion() && !OwnerCharacter->IsDowned();
		const FVector2f Wanted = bRunning ? ComputeLean(FVector2f(Acceleration.X, Acceleration.Y), FullLeanAcceleration, MaxBank, MaxTip) + Move.Lean : FVector2f::ZeroVector;
		RunLean = FVector2f(FMath::Vector2DInterpTo(FVector2D(RunLean), FVector2D(Wanted), DeltaSeconds, LeanSpeed));
		const FVector Sway = OwnerCharacter->GetActorTransform().InverseTransformVectorNoScale(OwnerCharacter->GetSway()); // has its own spring
		Lean = RunLean + (OwnerCharacter->IsDowned() ? FVector2f::ZeroVector : FVector2f(Sway.Y, Sway.X));
		LastVelocity = Velocity;
	}
}
