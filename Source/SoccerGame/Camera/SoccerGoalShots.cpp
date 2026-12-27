#include "Camera/SoccerGoalShots.h"
#include "AI/SoccerFormation.h"
#include "Engine/DirectionalLight.h"
#include "EngineUtils.h"
#include "SoccerLighting.h"
#include "SoccerGoal.h"

namespace
{
	constexpr float HeadUp = 65.f, WaistUp = 5.f; // above the middle of a player (the capsule is 180 cm)
	const FBox GoalBox(FVector(SoccerPitch::HalfLength - 5.f, -SoccerPitch::GoalHalfWidth - 20.f, -10.f),
		FVector(SoccerPitch::HalfLength + ASoccerGoal::NetDepth + 40.f, SoccerPitch::GoalHalfWidth + 20.f, SoccerPitch::GoalHeight + 20.f));
}

EGoalShot SoccerGoalShots::ShotAt(float Time, float NetSeconds, float ScorerSeconds)
{
	return Time < NetSeconds ? EGoalShot::Net : (Time < NetSeconds + ScorerSeconds ? EGoalShot::Scorer : EGoalShot::Group);
}

FVector SoccerGoalShots::FindSun(const UWorld* World)
{
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (!It->ActorHasTag(FSoccerLook::Tag)) // not the fill light
		{
			return (-It->GetActorForwardVector()).GetSafeNormal2D(UE_SMALL_NUMBER, -FVector::ForwardVector);
		}
	}
	return -FVector::ForwardVector;
}

bool SoccerGoalShots::IsInsideGround(const FVector& Camera)
{
	// The first row of seats starts 5 m behind the goal line and 2.6 m behind the touchline (Tools/ue_build_match_art.py).
	return FMath::Abs(Camera.X) <= SoccerPitch::HalfLength + 460.f && FMath::Abs(Camera.Y) <= SoccerPitch::HalfWidth + 220.f && Camera.Z >= 30.f;
}

bool SoccerGoalShots::CrossesGoal(const FVector& A, const FVector& B)
{
	for (const float Sign : { 1.f, -1.f })
	{
		const FVector P(A.X * Sign, A.Y, A.Z), Q(B.X * Sign, B.Y, B.Z);
		if (GoalBox.IsInside(P) || GoalBox.IsInside(Q) || FMath::LineBoxIntersection(GoalBox, P, Q, Q - P))
		{
			return true;
		}
	}
	return false;
}

bool SoccerGoalShots::IsBlockedByPlayer(const FVector& Camera, const FVector& Target, TConstArrayView<FVector> Others, float Radius)
{
	for (const FVector& Other : Others)
	{
		if (FVector::Dist2D(Other, Camera) < Radius + 40.f)
		{
			return true;
		}
		// Where the line passes closest to him, seen from above: does it go through his body or over his head?
		const FVector2D From(Camera), Along = FVector2D(Target) - From;
		const float T = FMath::Clamp(FVector2D::DotProduct(FVector2D(Other) - From, Along) / FMath::Max(Along.SizeSquared(), 1.0), 0.0, 1.0);
		if (FVector2D::Distance(From + Along * T, FVector2D(Other)) < Radius && FMath::Lerp(Camera.Z, Target.Z, T) < Other.Z + 105.f)
		{
			return true;
		}
	}
	return false;
}

bool SoccerGoalShots::SeesPlayer(const FVector& Camera, const FVector& Subject, TConstArrayView<FVector> Others)
{
	for (const float Z : { HeadUp, WaistUp })
	{
		const FVector Target = Subject + FVector(0.f, 0.f, Z);
		if (CrossesGoal(Camera, Target) || IsBlockedByPlayer(Camera, Target, Others))
		{
			return false;
		}
	}
	return true;
}

bool SoccerGoalShots::IsLensCrowded(const FVector& Camera, const FVector& Subject, TConstArrayView<FVector> Others)
{
	const FVector2D Along = FVector2D(Subject - Camera);
	const float Length = FMath::Max(Along.Size(), 1.0);
	for (const FVector& Other : Others)
	{
		const FVector2D To = FVector2D(Other - Camera);
		const float Ahead = FVector2D::DotProduct(To, Along) / Length, Aside = FMath::Abs(FVector2D::CrossProduct(To, Along)) / Length;
		if (Ahead > -30.f && Ahead < 0.6f * Length && Aside < 0.42f * FMath::Max(Ahead, 0.f) + 45.f)
		{
			return true;
		}
	}
	return false;
}

void SoccerGoalShots::PlaceNetCamera(const FVector& Ball, const FVector& ToSun, TConstArrayView<FVector> Others, FVector& OutPosition, FVector& OutLookAt)
{
	const float End = Ball.X >= 0.f ? 1.f : -1.f;
	const float Sunny = ToSun.Y >= 0.f ? 1.f : -1.f;
	OutLookAt = FVector(End * (SoccerPitch::HalfLength + 90.f), Ball.Y * 0.8f, 105.f);
	const FVector InNet(End * (SoccerPitch::HalfLength + ASoccerGoal::NetDepth), FMath::Clamp(Ball.Y, -330.f, 330.f), FMath::Clamp(Ball.Z, 25.f, 200.f));
	bool bFound = false;
	// Wide and low first; then closer in, higher and over the heads. The sunny side if a post is not in the way from there.
	for (const float Side : { Sunny, -Sunny })
	{
		for (const FVector& Try : { FVector(520.f, 640.f, 150.f), FVector(420.f, 420.f, 150.f), FVector(720.f, 560.f, 150.f), FVector(620.f, 800.f, 240.f), FVector(560.f, 300.f, 230.f), FVector(760.f, 520.f, 330.f), FVector(900.f, 760.f, 420.f) })
		{
			const FVector Camera(End * (SoccerPitch::HalfLength - Try.X), Side * Try.Y, Try.Z);
			const float AtLine = FMath::Lerp(Camera.Y, InNet.Y, Try.X / (Try.X + ASoccerGoal::NetDepth));
			if (FMath::Abs(AtLine) > SoccerPitch::GoalHalfWidth - 40.f || FMath::Abs((InNet - Camera).GetSafeNormal2D().Y) < 0.32f)
			{
				continue;
			}
			const bool bClear = !IsBlockedByPlayer(Camera, InNet, Others, 60.f) && !IsBlockedByPlayer(Camera, FMath::Lerp(Ball, InNet, 0.4f), Others, 60.f);
			if (bClear || !bFound)
			{
				OutPosition = Camera;
				bFound = true;
			}
			if (bClear)
			{
				return;
			}
		}
	}
}

FVector SoccerGoalShots::PickRunDirection(const FVector& Scorer, const FVector& ToSun, float Length, TConstArrayView<FVector> Others, float& OutLength)
{
	const FVector Sun = ToSun.GetSafeNormal2D(UE_SMALL_NUMBER, -FVector::ForwardVector);
	const bool bInGoal = CrossesGoal(Scorer, Scorer);
	const float End = Scorer.X >= 0.f ? 1.f : -1.f;
	FVector Best = (-Scorer).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	float BestScore = -TNumericLimits<float>::Max();
	OutLength = 0.f;
	for (int32 i = 0; i < 24; ++i)
	{
		const FVector Dir = FRotator(0.f, i * 15.f, 0.f).Vector();
		// As far as he can go that way: he stops on the pitch, with room for the widest camera in front of him.
		float Reach = Length;
		for (; Reach > 0.f; Reach -= 50.f)
		{
			const FVector At = Scorer + Dir * Reach;
			if (FMath::Abs(At.X) < SoccerPitch::HalfLength - 250.f && FMath::Abs(At.Y) < SoccerPitch::HalfWidth - 200.f && IsInsideGround(FVector(At.X, At.Y, 100.f) + Dir * 660.f))
			{
				break;
			}
		}
		const FVector Stop = Scorer + Dir * Reach, Camera = Stop + Dir * 660.f;
		// Into the sun, and a real run if there is room for one.
		float Score = FVector::DotProduct(Dir, Sun) - 0.9f * (1.f - Reach / Length) - (Reach < 350.f ? 3.f : 0.f);
		// A scorer who followed the ball in comes out through the mouth, not through the net.
		Score -= bInGoal ? (End * Dir.X > -0.7f ? 10.f : 0.f) : (CrossesGoal(Scorer, Camera) ? 10.f : 0.f);
		for (const FVector& Other : Others)
		{
			// Nobody on his way, or between him and the camera in front of him.
			const float Gap = FMath::PointDistToSegment(FVector(Other.X, Other.Y, 0.f), FVector(Scorer.X, Scorer.Y, 0.f), FVector(Camera.X, Camera.Y, 0.f));
			Score -= 0.8f * FMath::Clamp(1.f - (Gap - 60.f) / 160.f, 0.f, 1.f);
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Dir;
			OutLength = Reach;
		}
	}
	return Best;
}

FVector SoccerGoalShots::PlaceSubjectCamera(const FVector& Subject, const FVector& Forward, float Distance, float Height, float Turn)
{
	const FVector Out = Forward.GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector).RotateAngleAxis(Turn, FVector::UpVector);
	return FVector(Subject.X + Out.X * Distance, Subject.Y + Out.Y * Distance, Height);
}

bool SoccerGoalShots::PickTurn(const FVector& Subject, const FVector& Forward, float Distance, float Height, TConstArrayView<FVector> Others, const FVector& ToSun, float Preferred, float& OutTurn)
{
	const float Sunny = FVector::CrossProduct(Forward, ToSun).Z >= 0.f ? 1.f : -1.f;
	for (int32 Give = 0; Give < 3; ++Give) // on his lit side with nobody big in the foreground; then lit; then at least a clear view
	{
		for (const float Step : { 0.f, 20.f, -20.f, 40.f, -40.f, 60.f, -60.f, 80.f, -80.f, 100.f, -100.f })
		{
			const FVector Camera = PlaceSubjectCamera(Subject, Forward, Distance, Height, Sunny * (Preferred + Step));
			const bool bLit = FVector::DotProduct((Camera - Subject).GetSafeNormal2D(), ToSun) > 0.15f;
			if (IsInsideGround(Camera) && SeesPlayer(Camera, Subject, Others) && (bLit || Give > 1) && (Give > 0 || !IsLensCrowded(Camera, Subject, Others)))
			{
				OutTurn = Sunny * (Preferred + Step);
				return true;
			}
		}
	}
	OutTurn = Sunny * Preferred;
	return false;
}
