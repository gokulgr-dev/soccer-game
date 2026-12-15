#include "Combat/SoccerImpactShake.h"

void USoccerImpactShakePattern::GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const
{
	OutInfo.Duration = FCameraShakeDuration(Duration);
}

void USoccerImpactShakePattern::StartShakePatternImpl(const FCameraShakePatternStartParams&)
{
	Elapsed = 0.f;
}

void USoccerImpactShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult)
{
	Elapsed += Params.DeltaTime;
	const float Fade = FMath::Clamp(1.f - Elapsed / Duration, 0.f, 1.f);
	const float Phase = Elapsed * Frequency;
	OutResult.Rotation = FRotator(FMath::Sin(Phase) * Amplitude * Fade, FMath::Cos(Phase * 0.8f) * Amplitude * 0.6f * Fade, 0.f);
}

USoccerImpactShake::USoccerImpactShake(const FObjectInitializer& Init) : Super(Init)
{
	SetRootShakePattern(CreateDefaultSubobject<USoccerImpactShakePattern>(TEXT("Pattern")));
}
