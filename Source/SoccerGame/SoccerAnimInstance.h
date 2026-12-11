#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SoccerAnimInstance.generated.h"

class ASoccerCharacter;
class UBlendSpace;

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

	/** Gameplay speed -> blend space input and play rate, so the feet don't slide at any shared gameplay speed. */
	static void MapLocomotionSpeed(float InGroundSpeed, float AnimSpeedScale, float& OutAnimSpeed, float& OutPlayRate);

	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<ASoccerCharacter> OwnerCharacter;
};
