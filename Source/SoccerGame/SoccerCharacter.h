#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SoccerTypes.h"
#include "SoccerCharacter.generated.h"

class UAnimMontage;
class UBlendSpace;

/*
 * Base for BP_Cat_Player and BP_Duck_Player (SEN-100).
 * Mesh (CharacterMesh0) is the MetaHuman Body and runs ABP_SoccerPlayer. Every other skeletal part
 * (clothes, fur, tail) follows it by Leader Pose, set up in OnConstruction. Parts are skipped when they
 * run their own AnimClass (the Face uses ABP_Face, which copies the pose from Body) or carry the tag
 * "NoLeaderPose" (parts rigged to a different skeleton, like the Cat's face fur).
 */
UCLASS()
class SOCCERGAME_API ASoccerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASoccerCharacter();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	ETeam Team = ETeam::Cat;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	ECardType CardState = ECardType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer", meta = (ClampMin = "0"))
	float MaxStamina = 100.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	float Stamina = 100.f;

	/** This character's own locomotion blend space (BS_Cat_ / BS_Duck_Locomotion). Its speed axis is in the clips' natural cm/s. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UBlendSpace> LocomotionBlendSpace;

	/**
	 * Gameplay speed / clip speed. Both teams move at the same gameplay speeds (the Duck's natural ones),
	 * so the Duck is 1.0 and the shorter-legged Cat plays its locomotion about 1.5x faster to keep its feet planted.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation", meta = (ClampMin = "0.1"))
	float AnimSpeedScale = 1.f;

	// shortcut: stand-ins until Asmita's SEN-101 Maya clips land (barge = SH04, celebration = Mixamo Victory).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> BargeMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> CelebrationMontage;

	/** Plays a montage on the body mesh; the other parts follow through Leader Pose. Returns the length, 0 on failure. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	float PlaySoccerMontage(UAnimMontage* Montage, float PlayRate = 1.f, FName Section = NAME_None);

	/** Debug only (SoccerDebugRun): runs in a circle, alternating jog and sprint, so locomotion can be checked before SEN-106 input exists. */
	void SetDebugRun(bool bEnable) { bDebugRun = bEnable; DebugRunTime = 0.f; }
	bool IsDebugRunning() const { return bDebugRun; }

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	bool bDebugRun = false;
	float DebugRunTime = 0.f;
};
