#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerTypes.h"
#include "SoccerCrowdSection.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class ASoccerCrowdManager;

/** One fan seat: world position (cm), the yaw that faces the pitch centre, a team look 0..3 and a variety salt. */
struct FCrowdSeat
{
	FVector Location = FVector::ZeroVector;
	float Yaw = 0.f;
	int32 Team = 0;
	int32 Salt = 0;
};

/*
 * One stand of baked-animation fans (SEN-178). Every fan is an instance of one SM_Fan mesh on one HISM. M_CrowdFan (Tools/ue_crowd_motion.py)
 * poses his bones from per-instance custom data, so the whole stand is one draw and no fan owns an anim instance:
 *   0 seed, 1 when his clip starts, 2 the clip before it, 3 his clip, 4 team 0..3 (Cat red/white, Duck green/brown), 5 look 0..15,
 *   6 when the clip before started. A clip + FromOtherPosture stands up or sits down first.
 * The section follows ASoccerCrowdManager::OnCrowdMood. Fans take up a mood one after the other.
 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FSoccerSectionMood, EStand, ECrowdMood);

UCLASS()
class SOCCERGAME_API ASoccerCrowdSection : public AActor
{
	GENERATED_BODY()

public:
	ASoccerCrowdSection();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowd")
	EStand Stand = EStand::North;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowd")
	TObjectPtr<UStaticMesh> FanMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowd")
	TObjectPtr<UMaterialInterface> FanMaterial;

	/** Yaw (degrees) added so the mesh's front looks along the seat's facing direction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowd")
	float MeshYawOffset = -90.f;

	/** Fans farther than this (cm) from the camera are not drawn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowd", meta = (ClampMin = "500"))
	float CullDistance = 9000.f;

	/** The baked motions, in the order of Tools/crowd_clips.py. Seated first, then standing. */
	enum EClip : int32
	{
		SitWatch, SitLean, SitFolded, SitTalk, SitTalkR, SitClap, SitAngry, SitAngryR, SitDespair,
		CheerJump, CheerArms, CheerVictory, CheerFist, StandClap, StandAngry, ClipCount
	};
	static constexpr int32 FromOtherPosture = 32;
	static constexpr int32 CustomFloats = 7;
	static constexpr float StandUpSeconds = 33.f / 30.f; // SitToStand and StandToSit; ue_crowd_motion.py checks both
	static constexpr float SitDownSeconds = 42.f / 30.f;
	static bool IsStanding(int32 Clip) { return Clip % FromOtherPosture >= CheerJump; }

	/** The clip a fan with this salt plays in a mood. Pure, for the automation test. */
	static int32 ClipFor(ECrowdMood Mood, int32 Salt);

	/** One fan sits down for the match, with custom data of his own. */
	static void Seat(UInstancedStaticMeshComponent& Crowd, int32 Fan, int32 Salt, int32 Team, int32 Look);

	/** One fan starts the clip of a mood, a moment of his own later. Mark the render state dirty after the last one. */
	static void React(UInstancedStaticMeshComponent& Crowd, int32 Fan, int32 Salt, ECrowdMood Mood);

	/** Seats of one stand. Pure, for the automation test. 7 tiers: 34 fans on the touchline stands, 20 on the goal-line stands. */
	static void BuildSeats(EStand Stand, TArray<FCrowdSeat>& Out);

	int32 NumFans() const;

	/** Every fan of this stand starts a clip of the mood. */
	void ApplyMood(ECrowdMood Mood);

	/** Rebuild the instances from the seat plan (also runs on construction). */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Crowd")
	void Rebuild();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:

	void TryBind();
	UFUNCTION()
	void HandleMood(EStand InStand, ECrowdMood Mood);

public:
	/** Fires for every stand when the crowd manager changes its mood; used by the review reel to cut to the stand that reacts. */
	static FSoccerSectionMood OnAnyMood;

protected:

	UPROPERTY(VisibleAnywhere, Category = "Crowd")
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Fans;

	TArray<int32> Salts;
	TWeakObjectPtr<ASoccerCrowdManager> BoundManager;
	FTimerHandle BindTimer;
	ECrowdMood Current = ECrowdMood::Idle;
};
