#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SoccerTypes.h"
#include "SoccerCharacter.generated.h"

class UAnimMontage;
class UBlendSpace;

/*
 * Base for BP_Cat_Player and BP_Duck_Player (SEN-100), which are BP_Cat_MH1 / BP_Duck_MH reparented here
 * so their MetaHuman component tree (sockets, HeadAnchor, the Cat's x2.2 Root) stays exactly as built.
 * The animated mesh is therefore the "Body" component, not CharacterMesh0: use GetBodyMesh().
 * Body runs ABP_SoccerPlayer. Skeletal parts attached directly to Body follow it by Leader Pose
 * (OnConstruction; the BP construction script runs after and may re-set it), unless the template already has a leader, the part runs its own AnimClass
 * (the Face copies Body's pose in ABP_Face), or it is tagged "NoLeaderPose".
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

	// shortcut: Mixamo stand-ins until the SEN-101 Maya clips land (barge = SlideTackle, celebration = Victory).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> BargeMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> CelebrationMontage;

	/** The MetaHuman "Body" component if the Blueprint has one, else CharacterMesh0. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	USkeletalMeshComponent* GetBodyMesh() const;

	/** Plays a montage on the body mesh; the other parts follow through Leader Pose. Returns the length, 0 on failure. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	float PlaySoccerMontage(UAnimMontage* Montage, float PlayRate = 1.f, FName Section = NAME_None);

	/**
	 * Debug only, so locomotion can be checked before SEN-106 input exists. SoccerDebugRun: runs in a circle,
	 * 4 s jog then 4 s sprint. SoccerDebugDemo: 8 s of that, then barge, then celebration, repeating every 16 s.
	 */
	void SetDebugRun(bool bEnable, bool bWithMontages = false) { bDebugRun = bEnable; bDebugMontages = bWithMontages; DebugRunTime = 0.f; }
	bool IsDebugRunning() const { return bDebugRun; }

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	bool bDebugRun = false;
	bool bDebugMontages = false;
	float DebugRunTime = 0.f;
};
