#pragma once

#include "CoreMinimal.h"

/** What a keeper does about a ball, as pure rules without a world, so the tests can check them. The moves themselves are in ASoccerAIController::ActKeeper. */
namespace SoccerKeeper
{
	/** Where the ball passes a keeper. */
	struct FCrossing
	{
		/** False: it never gets there, or not in time. */
		bool bCrosses = false;
		float Time = 0.f; // s from now
		FVector Point = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
	};

	enum class ESave : uint8 { None, Scoop, Catch, HighCatch, DiveLeft, DiveRight };

	/** Follows a free ball (air drag Damping 1/s, gravity, bounces, curl Turn rad/s) until it passes the plane through Plane that faces Facing (2D, towards the ball). */
	FCrossing PredictCrossing(const FVector& Ball, const FVector& Velocity, const FVector& Plane, const FVector& Facing, float Damping, float Gravity, float MaxTime, float Turn = 0.f);

	/** Is this free ball on its way into the goal at GoalX = +-HalfLength, posts and bar included? */
	bool IsShotOnGoal(const FVector& Ball, const FVector& Velocity, float GoalX, float Damping, float Gravity, float Turn = 0.f);

	/** Where to stand for a ball there: on the line from the ball to the middle of the goal, further out the further away the ball is, close in for a near one. */
	FVector Spot(const FVector& Ball, float GoalX);

	/** The penalty area as painted on the pitch: in there he may use his hands. */
	bool IsInBox(const FVector& At, float GoalX);

	/** The save for a ball that passes Lateral cm to his right (negative = left) at Height cm above the grass. */
	ESave ChooseSave(float Lateral, float Height);

	struct FDive
	{
		float Yaw = 0.f;   // how far he turns into it, degrees clockwise
		float Scale = 1.f; // what the clip's travel is multiplied by
	};

	/** How far in front of him a dive this far (cm) to the side meets the ball. */
	float DiveAhead(float Sideways);
	/** ClipTravel (X forward, Y right) is what the clip moves him until his hands meet the ball. Turns and stretches it so it takes him Sideways cm to its own side, and DiveAhead forward. */
	FDive AimDive(const FVector& ClipTravel, float Sideways, float MaxScale);

	/** A ball this fast (cm/s) is held when it comes near enough to the middle of the body; a wide or hard one is only pushed away. */
	bool CanHold(float Speed, float Lateral);

	/** A ball he cannot hold: away from the goal and out to the side it was going, never back across the mouth. */
	FVector ParryVelocity(const FVector& Velocity, const FVector& Ball, float GoalX);

	/** Closest distance of a point to the way the ball has gone this frame. */
	float DistanceToPath(const FVector& Point, const FVector& From, const FVector& To);
}
