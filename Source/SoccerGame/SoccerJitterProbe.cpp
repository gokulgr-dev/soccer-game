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

		const float Stood = Velocity.Size2D() < StandSpeed ? StandSeconds + DeltaSeconds : 0.f;
		Counts.LongStands += Stood > MaxStandSeconds && StandSeconds <= MaxStandSeconds;
		Counts.LongestStand = FMath::Max(Counts.LongestStand, Stood);
		Counts.StandSeconds += Stood > 0.f ? DeltaSeconds : 0.f;
		StandSeconds = Stood;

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

		Clock += DeltaSeconds;
		Heading += FMath::FindDeltaAngleDegrees(LastYaw, YawDegrees);
		RecentHeadings.RemoveAll([this](const TPair<double, float>& H) { return Clock - H.Key > MaxFlipSeconds; });
		RecentHeadings.Emplace(Clock, Heading);
		if (HasFlipped())
		{
			++Counts.HeadingFlips;
			RecentHeadings.RemoveAt(0, RecentHeadings.Num() - 1); // the next flip needs a new turn out and back
		}
	}
	else
	{
		bJumping = false;
		RecentHeadings.Reset();
		RecentHeadings.Emplace(Clock, Heading);
	}
	bHasLast = true;
	LastLocation = Location;
	LastVelocity = Velocity;
	LastYaw = YawDegrees;
	LastMaxSpeed = MaxSpeed;
}

bool FSoccerJitterProbe::HasFlipped() const
{
	const float Now = RecentHeadings.Last().Value;
	float Min = RecentHeadings[0].Value, Max = Min; // of the headings before H
	for (const TPair<double, float>& H : RecentHeadings)
	{
		if ((H.Value - Min >= MinSwingDegrees && H.Value - Now >= MinSwingDegrees) || (Max - H.Value >= MinSwingDegrees && Now - H.Value >= MinSwingDegrees))
		{
			return true;
		}
		Min = FMath::Min(Min, H.Value);
		Max = FMath::Max(Max, H.Value);
	}
	return false;
}
