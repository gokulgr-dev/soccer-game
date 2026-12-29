#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SoccerPitchMarks.generated.h"

class UDecalComponent;
class UMaterialInterface;
class ASoccerCharacter;

/** Fading footprints on the grass while players run (SEN-202). Wear and stripes stay on M_Pitch. */
UCLASS(ClassGroup = (Soccer), meta = (BlueprintSpawnableComponent))
class SOCCERGAME_API USoccerPitchMarksComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoccerPitchMarksComponent();

	UPROPERTY(EditDefaultsOnly, Category = "Soccer|Pitch")
	TObjectPtr<UMaterialInterface> FootprintMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "Soccer|Pitch", meta = (ClampMin = "10"))
	int32 MaxFootprints = 96;

	UPROPERTY(EditDefaultsOnly, Category = "Soccer|Pitch", meta = (ClampMin = "20"))
	float StepSpacing = 55.f;

	UPROPERTY(EditDefaultsOnly, Category = "Soccer|Pitch", meta = (ClampMin = "0.1"))
	float MinSpeed = 180.f;

	UPROPERTY(EditDefaultsOnly, Category = "Soccer|Pitch", meta = (ClampMin = "1"))
	float FadeSeconds = 45.f;

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void Track(ASoccerCharacter* Player, float DeltaTime);
	void PlaceFootprint(const FVector& At, float Yaw, float Scale);

	TArray<TObjectPtr<UDecalComponent>> Pool;
	TArray<float> FootprintAge;
	TMap<TWeakObjectPtr<ASoccerCharacter>, float> SinceStep;
};