#include "Combat/SoccerTackle.h"
#include "AI/SoccerFormation.h"
#include "Components/SkeletalMeshComponent.h"

SoccerTackle::FLeg SoccerTackle::GetLeg(const USkeletalMeshComponent& Body, bool bRight)
{
	return { Body.GetBoneLocation(bRight ? TEXT("calf_r") : TEXT("calf_l")), Body.GetBoneLocation(bRight ? TEXT("foot_r") : TEXT("foot_l")), Body.GetBoneLocation(bRight ? TEXT("ball_r") : TEXT("ball_l")) };
}

float SoccerTackle::Distance(const FLeg& Leg, const FVector& Point, FVector* OutOn)
{
	const FVector Shin = FMath::ClosestPointOnSegment(Point, Leg.Knee, Leg.Ankle), Boot = FMath::ClosestPointOnSegment(Point, Leg.Ankle, Leg.Toe);
	const FVector On = FVector::DistSquared(Shin, Point) < FVector::DistSquared(Boot, Point) ? Shin : Boot;
	if (OutOn) { *OutOn = On; }
	return FVector::Dist(On, Point);
}

SoccerTackle::FTouch SoccerTackle::Meet(const FLeg& Was, const FLeg& Is, const FVector& From, const FVector& To, float Reach, float DeltaSeconds)
{
	constexpr int32 Steps = 8; // at 30 fps a leg covers under 3 cm in one
	FTouch Touch;
	for (int32 i = 0; i <= Steps; ++i)
	{
		const float T = float(i) / Steps;
		const FLeg Leg = { FMath::Lerp(Was.Knee, Is.Knee, T), FMath::Lerp(Was.Ankle, Is.Ankle, T), FMath::Lerp(Was.Toe, Is.Toe, T) };
		const FVector At = FMath::Lerp(From, To, T);
		FVector On;
		if (Distance(Leg, At, &On) <= Reach)
		{
			Touch = { true, T, On, At, ((Is.Knee - Was.Knee) + (Is.Ankle - Was.Ankle) + (Is.Toe - Was.Toe)) / (3.f * FMath::Max(DeltaSeconds, UE_KINDA_SMALL_NUMBER)) };
			break;
		}
	}
	return Touch;
}

FVector SoccerTackle::ComeOff(const FVector& BallVelocity, const FVector& LegVelocity, const FVector& Out)
{
	constexpr float Bounce = 0.4f, Grip = 0.3f, MaxSpeed = 1100.f;
	const FVector Ball = BallVelocity * FVector(1.f, 1.f, 0.f), Leg = LegVelocity * FVector(1.f, 1.f, 0.f);
	const FVector Way = Out.GetSafeNormal2D(UE_SMALL_NUMBER, Leg.GetSafeNormal());
	const FVector Into = Leg - Ball;
	const float Closing = FVector::DotProduct(Into, Way);
	// Along the line of contact it bounces off a leg far heavier than itself; along the leg, the boot drags it a little.
	return (Ball + Way * FMath::Max(Closing, 0.f) * (1.f + Bounce) + (Into - Way * Closing) * Grip).GetClampedToMaxSize(MaxSpeed);
}

bool SoccerTackle::Aim(const FVector& Me, const FVector& Ball, const FVector& BallVelocity, TConstArrayView<float> Ways, FVector& OutWay, float& OutTime)
{
	for (int32 i = 0; i < Ways.Num(); ++i)
	{
		const FVector To = (Ball + BallVelocity * (i * WayStep) - Me) * FVector(1.f, 1.f, 0.f);
		if (Ways[i] > 0.f && To.Size() <= Ways[i] + LegRadius + SoccerPitch::BallRestZ)
		{
			OutWay = To.GetSafeNormal();
			OutTime = i * WayStep;
			return true;
		}
	}
	return false;
}

bool SoccerTackle::IsClean(const FVector& Me, const FVector& Ball, const FVector& Man, float Clear)
{
	const FVector Flat(1.f, 1.f, 0.f);
	return FMath::PointDistToSegment(Man * Flat, Me * Flat, Ball * Flat) >= Clear;
}
