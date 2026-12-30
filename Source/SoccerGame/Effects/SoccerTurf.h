#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerTurf.generated.h"

class ASoccerCharacter;
class UInstancedStaticMeshComponent;

namespace SoccerTurf
{
	/** One blade of grass in the air. Where it is follows from the time alone, so a replay shows the very same ones again. */
	struct FBit
	{
		float Born = -100.f, Life = 0.f, Size = 1.f;
		FVector From = FVector::ZeroVector, Speed = FVector::ZeroVector, Axis = FVector::UpVector;
		float Spin = 0.f; // deg/s
	};

	/** The blade at this time. Not in the air then: scale 0. */
	FTransform GetBit(const FBit& Bit, float Now);
}

/** The grass a slide tackle throws up. Spawned by the game mode; finds the sliding players itself. */
UCLASS(NotPlaceable)
class SOCCERGAME_API ASoccerTurf : public AActor
{
	GENERATED_BODY()

public:
	ASoccerTurf();

	/** Blades per second of a full-speed slide. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Effects", meta = (ClampMin = "0"))
	float Rate = 600.f;

	/** Throws up this many blades here, along with something moving at this speed. */
	void Throw(int32 Count, const FVector& At, const FVector& Speed);

	/** Blades in the air at the time on the screen. */
	int32 CountFlying() const { return Flying; }

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Soccer|Effects")
	TObjectPtr<UInstancedStaticMeshComponent> Blades;

	TArray<SoccerTurf::FBit> Bits; // a ring: the newest takes the place of the oldest
	TArray<FTransform> Placed;
	int32 Next = 0, Flying = 0;
	float Owed = 0.f; // part of a blade left over from the last frame
	FRandomStream Random;
};
