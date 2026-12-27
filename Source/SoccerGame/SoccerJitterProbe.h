#pragma once

#include "CoreMinimal.h"

/** Movement-shake counts for one player or a whole match (SEN-207). Each is an event, not a frame. */
struct FSoccerJitterCounts
{
	int32 HeadingFlips = 0;    // the body turned one way and back again, all inside MaxFlipSeconds
	int32 SprintToggles = 0;   // max walk speed changed
	int32 PositionJumps = 0;   // moved in a way the velocity does not explain
	int32 DirectionJerks = 0;  // the travel direction snapped between two frames
	int32 LongStands = 0;      // stood still for longer than MaxStandSeconds
	float LongestStand = 0.f;  // s
	double StandSeconds = 0.0; // all the time spent standing still
	double Seconds = 0.0;

	FSoccerJitterCounts& operator+=(const FSoccerJitterCounts& O)
	{
		HeadingFlips += O.HeadingFlips; SprintToggles += O.SprintToggles;
		PositionJumps += O.PositionJumps; DirectionJerks += O.DirectionJerks;
		LongStands += O.LongStands; LongestStand = FMath::Max(LongestStand, O.LongestStand); StandSeconds += O.StandSeconds; Seconds += O.Seconds;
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

	static constexpr float StandSpeed = 30.f;         // slower than this (cm/s) is standing still
	static constexpr float MaxStandSeconds = 4.f;

	FSoccerJitterCounts Counts;

	void Sample(const FVector& Location, const FVector& Velocity, float YawDegrees, float MaxSpeed, float DeltaSeconds);

	/** Forgets the last frame but keeps the counts: call it across teleports (kickoff, half time). */
	void Break() { bHasLast = false; StandSeconds = 0.f; }

private:
	bool HasFlipped() const;
	bool bHasLast = false;
	bool bJumping = false;
	FVector LastLocation = FVector::ZeroVector;
	FVector LastVelocity = FVector::ZeroVector;
	float LastYaw = 0.f;
	float Heading = 0.f;                              // unwrapped, so 179 to -179 is a 2 degree turn
	float StandSeconds = 0.f;                         // how long it has been standing now
	double Clock = 0.0;
	TArray<TPair<double, float>> RecentHeadings;      // the last MaxFlipSeconds, oldest first
	float LastMaxSpeed = 0.f;
};
