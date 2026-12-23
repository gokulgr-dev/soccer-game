#pragma once

#include "CoreMinimal.h"

/** Movement-shake counts for one player or a whole match (SEN-207). Each is an event, not a frame. */
struct FSoccerJitterCounts
{
	int32 HeadingFlips = 0;    // the body turned one way, then back, inside MaxFlipSeconds
	int32 SprintToggles = 0;   // max walk speed changed
	int32 PositionJumps = 0;   // moved in a way the velocity does not explain
	int32 DirectionJerks = 0;  // the travel direction snapped between two frames
	double Seconds = 0.0;

	FSoccerJitterCounts& operator+=(const FSoccerJitterCounts& O)
	{
		HeadingFlips += O.HeadingFlips; SprintToggles += O.SprintToggles;
		PositionJumps += O.PositionJumps; DirectionJerks += O.DirectionJerks; Seconds += O.Seconds;
		return *this;
	}
};

/** Watches one player frame by frame. No world needed, so SoccerGame.Movement.JitterProbe can feed it made-up motion. */
struct SOCCERGAME_API FSoccerJitterProbe
{
	static constexpr float MinSwingDegrees = 10.f;    // each half of a flip turns at least this far
	static constexpr float MaxFlipSeconds = 0.3f;
	static constexpr float JumpSpeed = 25.f;          // unexplained movement faster than this (cm/s) is a jump
	static constexpr float JerkDegrees = 45.f;        // between two frames
	static constexpr float JerkMinSpeed = 200.f;      // below this (cm/s) a sharp turn is not visible as a jerk

	FSoccerJitterCounts Counts;

	void Sample(const FVector& Location, const FVector& Velocity, float YawDegrees, float MaxSpeed, float DeltaSeconds);

	/** Forgets the last frame but keeps the counts: call it across teleports (kickoff, half time). */
	void Break() { bHasLast = false; }

private:
	bool bHasLast = false;
	bool bJumping = false;
	bool bFlipCounted = false;
	FVector LastLocation = FVector::ZeroVector;
	FVector LastVelocity = FVector::ZeroVector;
	float LastYaw = 0.f;
	float LastMaxSpeed = 0.f;
	float SwingSign = 0.f;
	float SwingDegrees = 0.f;
	float PreviousSwingDegrees = 0.f;
	float SwingSeconds = 0.f;
};
