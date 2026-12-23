#include "SoccerJitterProbe.h"

void FSoccerJitterProbe::Sample(const FVector& Location, const FVector& Velocity, float YawDegrees, float MaxSpeed, float DeltaSeconds)
{
	if (DeltaSeconds <= UE_SMALL_NUMBER)
	{
		return;
	}
	if (bHasLast)
	{
		Counts.Seconds += DeltaSeconds;
		Counts.SprintToggles += !FMath::IsNearlyEqual(MaxSpeed, LastMaxSpeed, 1.f);

		// The velocity can change during the frame, so anything between its start and end values explains the move.
		auto Flat = [](const FVector& V) { return FVector(V.X, V.Y, 0.0); };
		const FVector Moved = Flat(Location - LastLocation) / DeltaSeconds;
		const float Unexplained = FMath::PointDistToSegment(Moved, Flat(LastVelocity), Flat(Velocity));
		const bool bJump = Unexplained > JumpSpeed;
		Counts.PositionJumps += bJump && !bJumping;
		bJumping = bJump;

		if (Velocity.Size2D() > JerkMinSpeed && LastVelocity.Size2D() > JerkMinSpeed)
		{
			const double Cos = FVector::DotProduct(Velocity.GetSafeNormal2D(), LastVelocity.GetSafeNormal2D());
			Counts.DirectionJerks += Cos < FMath::Cos(FMath::DegreesToRadians(JerkDegrees));
		}

		const float Turn = FMath::FindDeltaAngleDegrees(LastYaw, YawDegrees);
		SwingSeconds += DeltaSeconds;
		if (FMath::Abs(Turn) > 0.5f) // smaller is noise
		{
			if (FMath::Sign(Turn) != SwingSign)
			{
				PreviousSwingDegrees = SwingDegrees;
				SwingSign = FMath::Sign(Turn);
				SwingDegrees = 0.f;
				SwingSeconds = DeltaSeconds;
				bFlipCounted = false;
			}
			SwingDegrees += FMath::Abs(Turn);
			if (!bFlipCounted && SwingDegrees >= MinSwingDegrees && PreviousSwingDegrees >= MinSwingDegrees && SwingSeconds <= MaxFlipSeconds)
			{
				++Counts.HeadingFlips;
				bFlipCounted = true;
			}
		}
	}
	else
	{
		bJumping = bFlipCounted = false;
		SwingSign = SwingDegrees = PreviousSwingDegrees = SwingSeconds = 0.f;
	}
	bHasLast = true;
	LastLocation = Location;
	LastVelocity = Velocity;
	LastYaw = YawDegrees;
	LastMaxSpeed = MaxSpeed;
}
