#pragma once

#include "CoreMinimal.h"

/**
 * SEN-191: planted starts, stops and turns without foot skating on changes of speed or direction.
 * Plain maths only (no world, no clip) so SoccerGame.Movement.Footwork can check it.
 * ASoccerCharacter drives it and moves by it; FSoccerAnimInstanceProxy draws it (feet locked to the grass, hips down).
 * Units: cm, s, deg. All directions are flat unit vectors in the world.
 */
struct SOCCERGAME_API FSoccerFootwork
{
	// ---- Rules ----
	/** How far off his run he can push: that sets the turning circle, because ground friction pulls the velocity to the push. 180 = as he likes. */
	static float TurnLead(float Speed);
	/** The way he can push now, on the way to Wanted. */
	static FVector Steer(const FVector& Velocity, const FVector& Wanted);
	/** Hard off the mark, less and less towards the top speed. */
	static float Acceleration(float Speed, float TopSpeed);
	/** Too fast and too far round to run a curve: he has to plant a foot. Not for a stick that only springs back past its middle. */
	static bool NeedsPlant(const FVector& Velocity, const FVector& Wanted);
	static float StopSeconds(float Speed);
	static float BrakeSeconds(float Speed);

	static constexpr float TurnSeconds = 0.26f;   // round on the planted foot, after the braking
	static constexpr float MinStopSpeed = 260.f;  // slower than this he just stops walking

	// ---- State ----
	enum class EMove : uint8 { Run, Stop, Turn };

	/** One ankle, held at a place in the world while the body moves over it. */
	struct FFoot
	{
		FVector At = FVector::ZeroVector;
		float Yaw = 0.f;    // where the toes point
		float Weight = 0.f; // 1 = held, 0 = the clip has the leg
		float Turned = 0.f; // the same for where the toes and the knee point: that comes with the step, not at once
		bool bHeld = false;
		FVector Take = FVector::ZeroVector, Land = FVector::ZeroVector;
		float TakeAt = 0.f, LandAt = 0.f, TakeYaw = 0.f, LandYaw = 0.f;
	};
	FFoot Left, Right;
	/** 0..1 of the deepest crouch. */
	float Crouch = 0.f;

	/** What the body is like: ankle height when he stands, and hip to ankle. */
	float Ankle = 10.f, Leg = 60.f;

	/** Ground = the point under him. The ankles are where the last pose had them. Facing in deg. */
	void BeginTurn(const FVector& Ground, const FVector& Velocity, const FVector& Wanted, float Facing);
	void BeginStop(const FVector& Ground, const FVector& Velocity, float Facing, bool bLeftAhead);
	/** Lets go of the grass: he runs, kicks, falls. The legs go back to the clip by themselves. */
	void Release();
	/** Velocity: he can be slower than planned, when somebody is in his way. */
	void Tick(float DeltaSeconds, const FVector& Ground, const FVector& Velocity, const FVector& LeftAnkle, const FVector& RightAnkle);

	EMove GetMove() const { return Move; }
	bool IsTurning() const { return Move == EMove::Turn; }
	/** The turn is far enough round to push off. */
	bool MayPush() const { return Move != EMove::Turn || Time > Brake + TurnSeconds * 0.55f; }
	FVector GetFrom() const { return From; }
	FVector GetTo() const { return To; }
	/** The stick moved during the braking. False = he wants to go on after all. A new way counts only until the body starts round. */
	bool Redirect(const FVector& Wanted);
	/** Just begun: the body has not turned, so he can still change his mind. */
	bool MayChange() const { return Move == EMove::Turn && Time < Brake * 0.3f; }
	/** Something else turned him over his planted feet, further than a knee goes. */
	bool IsTwisted(float Yaw) const { return Move == EMove::Stop && FMath::Abs(FMath::FindDeltaAngleDegrees(Facing0, Yaw)) > 30.f; }
	/** Put down somewhere else (a restart): no foot is anywhere. */
	void Reset();
	/** How hard he has to brake (cm/s2) to stand where the feet are planted; 0 when he is not braking. */
	float Braking() const { return Move == EMove::Run ? 0.f : Speed / Brake; }
	/** Where the body faces in a turn. */
	float BodyYaw() const;

private:
	EMove Move = EMove::Run;
	float Time = 0.f, Brake = 0.f, Speed = 0.f, Facing0 = 0.f;
	float Side = 1.f; // +1 turns right
	FVector From = FVector::ForwardVector, To = FVector::ForwardVector, Spot = FVector::ZeroVector; // Spot = where he comes to a stand
	bool bLeftFirst = true;
	int32 Steps = 0;

	/** When the first foot of a stop or turn comes down. */
	float FirstLanding() const;
	static FVector RightOf(const FVector& Way) { return FVector(-Way.Y, Way.X, 0.f); }
	void Step(FFoot& Foot, const FVector& Ankle0, const FVector& Land, float Yaw, float LandAt);
};
