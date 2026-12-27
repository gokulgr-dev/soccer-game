#include "Rules/SoccerFoulRules.h"
#include "AI/SoccerFormation.h"

FFoulVerdict USoccerFoulRules::Judge(const FTackleReport& Report, ECardType PriorCard) const
{
	FFoulVerdict Verdict;
	Verdict.bFoul = !Report.bTouchedBallFirst || Report.bAggressive || Report.bStomp;
	if (!Verdict.bFoul)
	{
		return Verdict;
	}
	// ECardType is ordered None < Yellow < Red, so the worst applicable card wins.
	auto Worse = [](ECardType A, ECardType B) { return static_cast<uint8>(A) >= static_cast<uint8>(B) ? A : B; };
	if (Report.bAggressive)
	{
		Verdict.Card = Worse(Verdict.Card, AggressiveCard);
		if (Report.bFromBehind)
		{
			Verdict.Card = Worse(Verdict.Card, AggressiveFromBehindCard);
		}
	}
	if (Report.bStomp)
	{
		Verdict.Card = Worse(Verdict.Card, StompCard);
	}
	if (bSecondYellowIsRed && Verdict.Card == ECardType::Yellow && PriorCard == ECardType::Yellow)
	{
		Verdict.Card = ECardType::Red;
	}
	return Verdict;
}

bool USoccerFoulRules::IsFromBehind(const FVector& AttackerLocation, const FVector& VictimLocation, const FVector& VictimForward) const
{
	const FVector Approach = (VictimLocation - AttackerLocation).GetSafeNormal2D();
	return FVector::DotProduct(VictimForward.GetSafeNormal2D(), Approach) > FromBehindMinDot;
}

FVector USoccerFoulRules::ComputeFreeKickSpot(const FVector& Location)
{
	constexpr float Inset = 100.f;
	// In front of goal it needs more: the wall and the keeper have to fit between the ball and the goal line.
	const float LimitX = SoccerPitch::HalfLength - (FMath::Abs(Location.Y) < 700.f ? 500.f : Inset);
	return FVector(FMath::Clamp(Location.X, -LimitX, LimitX),
		FMath::Clamp(Location.Y, -(SoccerPitch::HalfWidth - Inset), SoccerPitch::HalfWidth - Inset), SoccerPitch::BallRestZ);
}
