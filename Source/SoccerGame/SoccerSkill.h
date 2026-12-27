#pragma once

#include "CoreMinimal.h"

/** The moves a player can do with the ball at his feet. */
enum class ESoccerSkill : uint8
{
	None,
	StepOver, // a foot goes round the front of the ball, the body sells that side, and he leaves on the other one
	DragBack, // sole on the ball, back past the standing foot, and away the way he came from
	BallRoll  // the sole rolls it across his body, and he follows
};

/**
 * Skill moves as plain functions of time, so that the foot, the ball and the body always agree and no clip is needed: the feet go on the ball by
 * leg IK over the running clip (FSoccerAnimInstanceProxy). All points are in the player's frame when the move began: X forward, Y right,
 * Z up from the grass, cm. T = 0..1 through the move; Side = +1 leaves to his right, -1 to his left.
 */
namespace SoccerSkill
{
	struct FPose
	{
		FVector Ball = FVector::ZeroVector;
		FVector Foot = FVector::ZeroVector;    // the ankle of the working foot
		float FootWeight = 0.f;                // 0..1, how much of that the leg follows
		bool bRightFoot = true;
		FVector2f Lean = FVector2f::ZeroVector; // deg: right, forward
	};

	/** Seconds. */
	SOCCERGAME_API float Duration(ESoccerSkill Skill);
	SOCCERGAME_API FPose Pose(ESoccerSkill Skill, float T, float Side);
	/** Where his legs carry him meanwhile: direction in the same frame, length = share of his running pace. */
	SOCCERGAME_API FVector Drive(ESoccerSkill Skill, float T, float Side);
	/** Which way he goes when it is over. Unit. */
	SOCCERGAME_API FVector Exit(ESoccerSkill Skill, float Side);
	/** The move for what the stick asks (world directions, zero = nothing held). OutSide is what to pass on as Side. */
	SOCCERGAME_API ESoccerSkill Choose(const FVector& Stick, const FVector& Facing, bool bSecondButton, float LastSide, float& OutSide);
	/** True if an opponent there falls for it: in front of him and near, but not already at the ball. */
	SOCCERGAME_API bool Fools(const FVector& Player, const FVector& Facing, const FVector& Opponent);
}
