#include "AI/SoccerKeeper.h"
#include "AI/SoccerFormation.h"

namespace SoccerKeeper
{
	FCrossing PredictCrossing(const FVector& Ball, const FVector& Velocity, const FVector& Plane, const FVector& Facing, float Damping, float Gravity, float MaxTime, float Turn)
	{
		constexpr float Step = 1.f / 120.f;
		constexpr float Bounce = 0.5f; // about what the ball keeps of its fall on the grass
		const FVector Out = Facing.GetSafeNormal2D();
		FCrossing Result;
		FVector P = Ball, V = Velocity;
		float Ahead = FVector::DotProduct(P - Plane, Out);
		if (Ahead <= 0.f)
		{
			return Result; // already past him
		}
		for (float Time = Step; Time <= MaxTime; Time += Step)
		{
			V.Z -= Gravity * Step;
			V *= FMath::Max(1.f - Damping * Step, 0.f);
			V += FVector(-V.Y, V.X, 0.f) * (Turn * Step);
			Turn *= 1.f - SoccerPitch::BallSpinDamping * Step;
			const FVector Next = P + V * Step;
			const float NextAhead = FVector::DotProduct(Next - Plane, Out);
			if (NextAhead <= 0.f)
			{
				const float Part = Ahead / FMath::Max(Ahead - NextAhead, UE_KINDA_SMALL_NUMBER);
				Result.bCrosses = true;
				Result.Time = Time - Step * (1.f - Part);
				Result.Point = FMath::Lerp(P, Next, Part);
				Result.Point.Z = FMath::Max(Result.Point.Z, double(SoccerPitch::BallRestZ));
				Result.Velocity = V;
				return Result;
			}
			P = Next;
			Ahead = NextAhead;
			if (P.Z < SoccerPitch::BallRestZ && V.Z < 0.f)
			{
				P.Z = SoccerPitch::BallRestZ;
				V.Z = V.Z < -80.f ? -V.Z * Bounce : 0.f;
			}
		}
		return Result;
	}

	bool IsShotOnGoal(const FVector& Ball, const FVector& Velocity, float GoalX, float Damping, float Gravity, float Turn)
	{
		const float Side = GoalX >= 0.f ? 1.f : -1.f;
		if (Velocity.X * Side < 300.f)
		{
			return false;
		}
		const FCrossing AtLine = PredictCrossing(Ball, Velocity, FVector(GoalX, 0.f, 0.f), FVector(-Side, 0.f, 0.f), Damping, Gravity, 2.5f, Turn);
		return AtLine.bCrosses && FMath::Abs(AtLine.Point.Y) < SoccerPitch::GoalHalfWidth + 40.f && AtLine.Point.Z < SoccerPitch::GoalHeight + 40.f;
	}

	FVector Spot(const FVector& Ball, float GoalX)
	{
		const float Side = GoalX >= 0.f ? 1.f : -1.f;
		const FVector Goal(GoalX, 0.f, 0.f);
		const FVector To = (Ball - Goal) * FVector(1.f, 1.f, 0.f);
		const float Dist = To.Size();
		// Near: on his line. In shooting range: a few steps out, which hides part of the goal. Far away: well out, ready to sweep up behind his defenders.
		const float Out = Dist < 1500.f ? FMath::GetMappedRangeValueClamped(FVector2f(400.f, 1500.f), FVector2f(130.f, 320.f), Dist)
			: FMath::GetMappedRangeValueClamped(FVector2f(1500.f, 4500.f), FVector2f(320.f, 850.f), Dist);
		FVector At = Goal + To.GetSafeNormal(UE_SMALL_NUMBER, FVector(-Side, 0.f, 0.f)) * Out;
		// Never behind his line, nor out past a post: a ball by the corner flag leaves him at the near one.
		At.X = Side * FMath::Min(At.X * Side, SoccerPitch::HalfLength - 90.f);
		At.Y = FMath::Clamp(At.Y, -SoccerPitch::GoalHalfWidth + 60.f, SoccerPitch::GoalHalfWidth - 60.f);
		return At;
	}

	bool IsInBox(const FVector& At, float GoalX)
	{
		const float Side = GoalX >= 0.f ? 1.f : -1.f;
		const float FromLine = SoccerPitch::HalfLength - At.X * Side;
		return FromLine > 0.f && FromLine < SoccerPitch::BoxDepth && FMath::Abs(At.Y) < SoccerPitch::BoxHalfWidth;
	}

	ESave ChooseSave(float Lateral, float Height)
	{
		if (FMath::Abs(Lateral) > 85.f)
		{
			return Lateral > 0.f ? ESave::DiveRight : ESave::DiveLeft;
		}
		return Height < 70.f ? ESave::Scoop : (Height < 125.f ? ESave::Catch : ESave::HighCatch); // up to his chest he stands for it, above that he jumps
	}

	constexpr float DiveAngle = 75.f; // degrees off straight ahead: across the goal and a little towards the ball

	float DiveAhead(float Sideways)
	{
		return Sideways / FMath::Tan(FMath::DegreesToRadians(DiveAngle));
	}

	FDive AimDive(const FVector& ClipTravel, float Sideways, float MaxScale)
	{
		const float Side = ClipTravel.Y >= 0.f ? 1.f : -1.f;
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(ClipTravel.Y), ClipTravel.X));
		FDive Dive;
		Dive.Yaw = Side * FMath::Clamp(DiveAngle - Angle, -45.f, 45.f);
		Dive.Scale = FMath::Clamp(Sideways / FMath::Sin(FMath::DegreesToRadians(DiveAngle)) / FMath::Max(ClipTravel.Size2D(), 1.f), 0.2f, MaxScale);
		return Dive;
	}

	bool CanHold(float Speed, float Lateral)
	{
		// Straight at him he holds nearly anything; at full stretch only a gentle one.
		return Speed < FMath::GetMappedRangeValueClamped(FVector2f(60.f, 300.f), FVector2f(2600.f, 1300.f), FMath::Abs(Lateral));
	}

	FVector ParryVelocity(const FVector& Velocity, const FVector& Ball, float GoalX)
	{
		const float Side = GoalX >= 0.f ? 1.f : -1.f;
		// Out to the nearer post; from dead centre, the way it was drifting.
		const float Wide = FMath::Abs(Ball.Y) > 20.f ? FMath::Sign(Ball.Y) : (Velocity.Y >= 0.f ? 1.f : -1.f);
		const float Speed = FMath::Clamp(Velocity.Size() * 0.45f, 500.f, 1100.f);
		return FVector(-Side * 0.5f, Wide, 0.f).GetSafeNormal() * Speed + FVector(0.f, 0.f, 140.f);
	}

	float DistanceToPath(const FVector& Point, const FVector& From, const FVector& To)
	{
		return FMath::PointDistToSegment(Point, From, To);
	}
}
