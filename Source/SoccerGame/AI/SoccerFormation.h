#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SoccerTypes.h"
#include "SoccerFormation.generated.h"

/** Arcade pitch 6200 x 3900 cm centred on the origin (Tools/ue_build_match_art.py). Goal lines at X = +-HalfLength. */
namespace SoccerPitch
{
	constexpr float HalfLength = 3100.f;
	constexpr float HalfWidth = 1950.f;
	constexpr float BallSpinDamping = 0.6f; // 1/s
	/** Goal mouth (7.32 m x 2.44 m, the ASoccerGoal trigger) and the Z the ball rests at on the grass (50 cm arcade ball). */
	constexpr float GoalHalfWidth = 366.f;
	constexpr float GoalHeight = 244.f;
	constexpr float BallRestZ = 25.f;
	/** The painted penalty area: from the goal line, and either side of the middle (Tools/ue_build_match_art.py). */
	constexpr float BoxDepth = 1000.f;
	constexpr float BoxHalfWidth = 1150.f;
	/** The centre spot is the world origin (the pitch is centred on it). */
	inline const FVector CentreSpot = FVector(0.f, 0.f, BallRestZ);
}

/** One spot in a formation, written for a team that defends the -X goal and attacks +X (Ducks are mirrored). */
USTRUCT(BlueprintType)
struct FFormationSlot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	EFormationRole Role = EFormationRole::Forward;

	/** 0 = own goal line, 1 = the opposite goal line. Keep it under 0.5 so kickoff stays in the own half. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer", meta = (ClampMin = "0", ClampMax = "1"))
	float Depth = 0.25f;

	/** -1..1 across the pitch (x pitch half width). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer", meta = (ClampMin = "-1", ClampMax = "1"))
	float Lane = 0.f;
};

/** DA_Formation_2_2: keeper, two defenders, two forwards. The defaults are the 2-2, so an empty asset works too. */
UCLASS(BlueprintType)
class SOCCERGAME_API USoccerFormation : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	USoccerFormation();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer")
	TArray<FFormationSlot> Slots;

	/** World position of a slot. Cats defend -X, Ducks +X and are mirrored in both axes so each team faces its attack. */
	static FVector SlotToWorld(const FFormationSlot& Slot, ETeam Team, float PitchHalfLength, float PitchHalfWidth, float Z);
};
