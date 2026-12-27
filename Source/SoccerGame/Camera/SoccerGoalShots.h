#pragma once

#include "CoreMinimal.h"

/** The shots of a goal, in order. A replay (SEN-182) goes between Group and the kickoff: see ASoccerGameMode::KickoffAfterGoal. */
enum class EGoalShot : uint8
{
	None,
	Net,    // the ball going in, from in front of the goal
	Scorer, // waist up, running in front of him as he runs off and celebrates
	Group   // wider: team-mates round the scorer
};

/** Where the cameras of the goal moment go. Pure maths, so the tests can check both ends without a world. World space, cm. */
namespace SoccerGoalShots
{
	/** Which shot is on Time seconds after the goal. */
	EGoalShot ShotAt(float Time, float NetSeconds, float ScorerSeconds);

	/** Direction from the pitch to the level's sun (its first directional light), flat and unit: a face turned this way is lit. */
	FVector FindSun(const UWorld* World);

	/** Inside the ground: on the grass or the track, below the first row of seats and not under the turf. */
	bool IsInsideGround(const FVector& Camera);

	/** True if the goal frame or its net (either end) is between A and B, or either point is inside it. */
	bool CrossesGoal(const FVector& A, const FVector& B);

	/** True if somebody in Others (actor locations) stands within Radius of the line from Camera to Target, or the camera is in his face. */
	bool IsBlockedByPlayer(const FVector& Camera, const FVector& Target, TConstArrayView<FVector> Others, float Radius = 45.f);

	/** True if someone stands in the near part of the picture, where he would fill it: beside the line to Subject, not on it. */
	bool IsLensCrowded(const FVector& Camera, const FVector& Subject, TConstArrayView<FVector> Others);

	/** Head and waist both in plain view from Camera: nobody and no goal in between. Subject = actor location. */
	bool SeesPlayer(const FVector& Camera, const FVector& Subject, TConstArrayView<FVector> Others);

	/**
	 * Camera for the ball hitting the net: in front of the goal line, on the sunny side if it can, so the line of sight goes in through
	 * the open mouth (never through a post or the side net) and the bulge is seen side-on. Ball = where it crosses the line.
	 * ToSun picks the side when the ball is central. Others: people to keep out of the way.
	 */
	void PlaceNetCamera(const FVector& Ball, const FVector& ToSun, TConstArrayView<FVector> Others, FVector& OutPosition, FVector& OutLookAt);

	/**
	 * Which way the scorer runs off: up to Length cm of clear grass (OutLength) that ends well inside the lines, with room for a camera in front of him,
	 * and his face toward the sun as far as that allows. Unit, on the ground.
	 */
	FVector PickRunDirection(const FVector& Scorer, const FVector& ToSun, float Length, TConstArrayView<FVector> Others, float& OutLength);

	/**
	 * Angle (degrees, 0 = straight in front of a player facing Forward) for a camera Distance away at Height that sees all of Subject.
	 * Tries Preferred degrees off to the sunny side first, then other angles in steps, sunny side before shady.
	 * False if every angle is blocked; OutTurn is then the first one.
	 */
	bool PickTurn(const FVector& Subject, const FVector& Forward, float Distance, float Height, TConstArrayView<FVector> Others, const FVector& ToSun, float Preferred, float& OutTurn);

	/** Camera position for that angle. */
	FVector PlaceSubjectCamera(const FVector& Subject, const FVector& Forward, float Distance, float Height, float Turn);
}
