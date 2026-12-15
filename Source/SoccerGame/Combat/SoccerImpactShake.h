#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "SoccerImpactShake.generated.h"

/** A short decaying rotation jolt (no EngineCameras plugin needed). The default for USoccerCombatComponent::ImpactShake. */
UCLASS()
class SOCCERGAME_API USoccerImpactShakePattern : public UCameraShakePattern
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Shake", meta = (ClampMin = "0.01"))
	float Duration = 0.25f;

	/** Peak pitch and yaw swing in degrees. */
	UPROPERTY(EditAnywhere, Category = "Shake")
	float Amplitude = 1.6f;

	UPROPERTY(EditAnywhere, Category = "Shake")
	float Frequency = 38.f;

private:
	virtual void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override;
	virtual void StartShakePatternImpl(const FCameraShakePatternStartParams& Params) override;
	virtual void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult) override;
	virtual bool IsFinishedImpl() const override { return Elapsed >= Duration; }

	float Elapsed = 0.f;
};

UCLASS()
class SOCCERGAME_API USoccerImpactShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	USoccerImpactShake(const FObjectInitializer& Init);
};
