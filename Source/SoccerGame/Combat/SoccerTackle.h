#pragma once

#include "CoreMinimal.h"

class USkeletalMeshComponent;

/** A tackler's leg against the ball and the man, as geometry without a world, so the tests can check it. cm, s, world space. */
namespace SoccerTackle
{
	struct FLeg
	{
		FVector Knee = FVector::ZeroVector, Ankle = FVector::ZeroVector, Toe = FVector::ZeroVector;
	};
	constexpr float LegRadius = 7.f; // shin and boot, from the bone out

	FLeg GetLeg(const USkeletalMeshComponent& Body, bool bRight);
	/** From the nearest bone of the leg to a point; OutOn is where on it. */
	float Distance(const FLeg& Leg, const FVector& Point, FVector* OutOn = nullptr);

	struct FTouch
	{
		bool bHit = false;
		float When = 1.f;                         // 0..1 through the frame
		FVector On = FVector::ZeroVector;         // where on the leg
		FVector At = FVector::ZeroVector;         // where the other one was then
		FVector LegVelocity = FVector::ZeroVector;
	};
	/** The first moment in this frame in which the leg (Was to Is) comes within Reach of something that goes From..To. */
	FTouch Meet(const FLeg& Was, const FLeg& Is, const FVector& From, const FVector& To, float Reach, float DeltaSeconds);

	/** The ball after a leg has met it: pushed away along Out (from the leg to the ball), and it keeps most of its way past the leg. Flat. */
	FVector ComeOff(const FVector& BallVelocity, const FVector& LegVelocity, const FVector& Out);

	/** Ways[i] = how far in front of him the toe gets after i * WayStep s of the slide. */
	constexpr float WayStep = 0.05f;
	/** Where to slide so that the foot meets a ball that goes on as it does. False = he would not get there. */
	bool Aim(const FVector& Me, const FVector& Ball, const FVector& BallVelocity, TConstArrayView<float> Ways, FVector& OutWay, float& OutTime);
	/** The legs go from Me to the ball: is this man out of their way by Clear cm? Everybody where he is when they get there. */
	bool IsClean(const FVector& Me, const FVector& Ball, const FVector& Man, float Clear);
}
