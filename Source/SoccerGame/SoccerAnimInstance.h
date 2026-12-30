#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "SoccerAnimInstance.generated.h"

class ASoccerCharacter;
class UBlendSpace;

/** Leans the finished pose on the animation thread: the body banks into turns, tips into a start and back in a stop. The head stays level. */
USTRUCT()
struct FSoccerAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FSoccerAnimInstanceProxy() = default;
	explicit FSoccerAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	/** deg: X = to the character's right, Y = forward. */
	FVector2f Lean = FVector2f::ZeroVector;

	/** The hands go this far (0..1) from where the clip has them to the ball. */
	float Hands = 0.f;
	bool bHolding = false; // the ball is against the chest; else HandPoint is where to reach
	FVector HandPoint = FVector::ZeroVector; // component space
	float Lift = 0.f; // cm the body is up in the air
	float Arms = 0.f; // 0..1: the hands go this far from their shoulders (cm; the player's axes)
	FVector ArmLeft = FVector::ZeroVector, ArmRight = FVector::ZeroVector;
	float Foot = 0.f; // 0..1: the working foot of a skill move goes to FootPoint
	bool bRightFoot = true;
	FVector FootPoint = FVector::ZeroVector; // component space
	float UnitsPerCm = 1.f; // the Cat's mesh is drawn 2.2 times its size
	float Crouch = 0.f; // cm the hips come down, over feet that stay where they are
	/** A foot planted by ASoccerCharacter's footwork: its ankle (component space), where the toes point (deg off the body) and how much of that the leg follows. */
	struct FPlant { FVector At = FVector::ZeroVector; float Yaw = 0.f, Weight = 0.f, Turned = 0.f; };
	FPlant PlantLeft, PlantRight;
	float Stance = 0.f; // 0..1: hands off the hips, ready for the ball
	FVector2f Look = FVector2f::ZeroVector; // deg: how far the head turns to its right, and up
	float Lead = 0.f; // deg: how far the shoulders are round before the hips
	TArray<FTransform> ReplayPose; // USoccerAnimInstance::ReplayPose

	/** Where the clip alone has the ankles (cm, the player's axes, from the point under him). */
	FVector ClipLeft = FVector::ZeroVector, ClipRight = FVector::ZeroVector;

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	/** A foot the clip has on the grass stays where it came down, however fast he goes: starts, changes of pace and curves do not drag it along. */
	struct FGrip { FVector At = FVector::ZeroVector, Off = FVector::ZeroVector, Last = FVector::ZeroVector; bool bOn = false; };
	FGrip GripLeft, GripRight;
	FTransform Place; // the mesh in the world
	FVector Run = FVector::ZeroVector; // which way he goes, mesh space; zero when he hardly moves
	bool bGrips = false; // he is on his feet and no other clip has the legs
	float Seconds = 0.f; // since the last pose
	float Leg = 60.f;
	/** Moves Ankle (mesh space, with the footwork's plant in it) back to where the toe is held. */
	void Grip(const FPoseContext& Output, FGrip& Is, FName Toe, const FVector& Clip, const FPlant& Plant, FVector& Ankle);
	void ApplyLean(FPoseContext& Output) const;
	void ApplyFeet(FPoseContext& Output, const FVector& Left, const FVector& Right) const;
	void ApplyLook(FPoseContext& Output) const;
};

/** Bends the tail joint by joint on the animation thread. */
USTRUCT()
struct FSoccerTailAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FSoccerTailAnimInstanceProxy() = default;
	explicit FSoccerTailAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	float Phase = 0.f, Lift = 0.f, Drag = 0.f, Sway = 0.f;
	FQuat Frame = FQuat::Identity; // the player's axes, seen from the tail part, which rides turned on the hips

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;
};

/**
 * The Cat's tail, without a graph: a wave runs down it, faster when the Cat runs; it streams back with speed and drags behind in a turn.
 * Set as the anim class of the tail part, which hangs off the pelvis (Tools/ue_cat_tail.py).
 */
UCLASS()
class SOCCERGAME_API USoccerTailAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Sway, deg per joint: the wave grows from the root to the tip (twelve joints). */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0"))
	float Sway = 1.5f;

	float Phase = 0.f, Lift = 0.f, Drag = 0.f;

	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FSoccerTailAnimInstanceProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }

private:
	float LastYaw = 0.f;
};

/**
 * Parent of ABP_SoccerPlayer. One ABP serves both teams: the blend space and play rate come from the
 * owning ASoccerCharacter, so the Cat and the Duck each run on their own clips.
 * Graph: BlendSpacePlayer(LocomotionBlendSpace; X Direction, Y AnimSpeed, PlayRate LocomotionPlayRate)
 *        -> Slot DefaultSlot -> Layered Blend per Bone(spine_01, Slot UpperBody) -> Slot FullBody -> Inertialization -> Output.
 */
UCLASS()
class SOCCERGAME_API USoccerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Capsule speed on the ground, cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	float GroundSpeed = 0.f;

	/** Blend space speed input, in this character's clip-native cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	float AnimSpeed = 0.f;

	/** Movement direction relative to facing, -180..180. */
	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	float Direction = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	float LocomotionPlayRate = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	bool bIsInAir = false;

	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UBlendSpace> LocomotionBlendSpace;

	/** Body lean, deg: X = to the character's right, Y = forward. Applied by the proxy, not by the graph. */
	UPROPERTY(BlueprintReadOnly, Category = "Soccer")
	FVector2f Lean = FVector2f::ZeroVector;

	/** The arms' share of a reach or a hold (ASoccerCharacter::ReachFor, ASoccerBall::HoldBy), eased, and the lift with it (cm). Applied by the proxy. */
	float Hands = 0.f, Lift = 0.f;
	FVector HandPoint = FVector::ZeroVector; // world
	bool bHolding = false;
	/** ASoccerCharacter::PoseArms, eased. */
	float Arms = 0.f;
	FVector ArmLeft = FVector::ZeroVector, ArmRight = FVector::ZeroVector;
	/** A skill move's working foot (SoccerSkill). */
	float Foot = 0.f;
	bool bRightFoot = true;
	FVector FootPoint = FVector::ZeroVector; // world

	/** Footwork, stance and look (see the proxy). Crouch in cm. */
	float Crouch = 0.f, Stance = 0.f;
	FVector2f Look = FVector2f::ZeroVector;

	/** deg: the shoulders turn before the hips do, to the way he wants to go. */
	float Lead = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0"))
	float MaxLead = 24.f;

	/** See the proxy: the feet of the clip, one frame old. */
	FVector ClipLeft = FVector::ZeroVector, ClipRight = FVector::ZeroVector;

	/** Another clip than the run has the legs. Not one for the arms alone, and not the keeper's ready stance, in which he still turns with the ball. */
	bool IsLegClipPlaying() const;

	/** Puts the run at this point of its two steps (0 = left foot under the hips, 0.5 = the right one). */
	void SetStride(float Phase);

	/** Furthest the head turns to the ball (deg): aside, and up or down. */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0"))
	FVector2f MaxLook = FVector2f(60.f, 25.f);

	/** Deepest crouch in a planted turn, as a share of the leg. */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0", ClampMax = "0.5"))
	float MaxCrouch = 0.22f;

	/** To = from the head to the ball, in the player's axes. How far the head turns (deg, right and up): it gives up smoothly on a ball behind him. */
	static FVector2f ComputeLook(const FVector& To, const FVector2f& Max);

	/** A replay shows this pose (local, by mesh bone) and nothing else. Empty = play on. */
	TArray<FTransform> ReplayPose;

	/** Most the body banks into a turn, deg. */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0"))
	float MaxBank = 22.f;

	/** Most the body tips forward in a start and back in a stop, deg. */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0"))
	float MaxTip = 12.f;

	/** Acceleration (cm/s2) that gives the full lean. */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "1"))
	float FullLeanAcceleration = 1800.f;

	/** How fast the lean follows (1/s). */
	UPROPERTY(EditDefaultsOnly, Category = "Soccer", meta = (ClampMin = "0"))
	float LeanSpeed = 9.f;

	/** Acceleration in the character's frame (X forward, Y right) -> lean in deg (X = right, Y = forward), each clamped to its limit. */
	static FVector2f ComputeLean(const FVector2f& LocalAcceleration, float FullAcceleration, float InMaxBank, float InMaxTip);

	/** Gameplay speed -> blend space input and play rate, so the feet don't slide at any shared gameplay speed. */
	static void MapLocomotionSpeed(float InGroundSpeed, float AnimSpeedScale, float& OutAnimSpeed, float& OutPlayRate);

	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FSoccerAnimInstanceProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }

private:
	FVector LastVelocity = FVector::ZeroVector;
	float StandRate = 1.f;
	FVector2f RunLean = FVector2f::ZeroVector; // Lean without the sway of a bump

	UPROPERTY(Transient)
	TObjectPtr<ASoccerCharacter> OwnerCharacter;
};
