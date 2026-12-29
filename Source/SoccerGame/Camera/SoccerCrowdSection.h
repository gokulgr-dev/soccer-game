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
 * One stand of baked-animation fans (SEN-178). Every fan is an instance of SM_DudeFan on one HISM. M_CrowdFan_VAT reads its
 * clip from per-instance custom data, so the whole stand is one draw and no fan owns an anim instance:
 *   0 phase seconds, 1 mood change time, 2 previous clip, 3 current clip, 4 team 0..3 (Cat red/white, Duck green/brown), 5 look 0..15
 * The section follows ASoccerCrowdManager::OnCrowdMood. Fans start the new clip a random 0..0.6 s apart and blend from the old one.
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

	/** Clip numbers in the VAT texture (Tools/blender_build_fan.py). */
	enum EClip : int32 { IdleA, IdleB, Clap, Boo, CheerA, CheerB, ClipCount };

	/** The clip a fan with this salt plays in a mood. Pure, for the automation test. */
	static int32 ClipFor(ECrowdMood Mood, int32 Salt);

	/** One fan (an instance with the custom data above) starts the clip of a mood. Mark the render state dirty after the last one. */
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
