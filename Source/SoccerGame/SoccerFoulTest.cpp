#include "Referee/SoccerReferee.h"
#include "Rules/SoccerFoulRules.h"
#include "AI/SoccerFormation.h"
#include "SoccerPlayerController.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FFoulVerdict Judge(bool bTouchedFirst, bool bBehind, bool bAggressive, bool bStomp, ECardType Prior = ECardType::None)
	{
		FTackleReport Report;
		Report.bTouchedBallFirst = bTouchedFirst;
		Report.bFromBehind = bBehind;
		Report.bAggressive = bAggressive;
		Report.bStomp = bStomp;
		return GetDefault<USoccerFoulRules>()->Judge(Report, Prior);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFoulJudgeTest, "SoccerGame.Fouls.Judge", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFoulJudgeTest::RunTest(const FString& Parameters)
{
	FFoulVerdict V = Judge(true, false, false, false);
	TestFalse(TEXT("Clean ball win is no foul"), V.bFoul);
	TestEqual(TEXT("Clean ball win has no card"), V.Card, ECardType::None);

	V = Judge(true, true, false, false);
	TestFalse(TEXT("Clean ball win from behind is still no foul"), V.bFoul);

	V = Judge(false, false, false, false);
	TestTrue(TEXT("Ball not touched first is a foul"), V.bFoul);
	TestEqual(TEXT("...with no card"), V.Card, ECardType::None);

	V = Judge(true, false, true, false);
	TestTrue(TEXT("Aggressive is a foul even when it wins the ball"), V.bFoul);
	TestEqual(TEXT("Aggressive is a yellow"), V.Card, ECardType::Yellow);

	V = Judge(false, true, false, false);
	TestEqual(TEXT("Non-aggressive from behind is not carded"), V.Card, ECardType::None);

	V = Judge(true, true, true, false);
	TestEqual(TEXT("Aggressive from behind is a red"), V.Card, ECardType::Red);

	V = Judge(true, false, false, true);
	TestTrue(TEXT("A stomp is a foul"), V.bFoul);
	TestEqual(TEXT("A stomp is a red"), V.Card, ECardType::Red);

	V = Judge(true, false, true, false, ECardType::Yellow);
	TestEqual(TEXT("A second yellow is a red"), V.Card, ECardType::Red);

	V = Judge(false, false, false, false, ECardType::Yellow);
	TestEqual(TEXT("A plain foul after a yellow stays uncarded"), V.Card, ECardType::None);

	// The thresholds come from the asset: tune them without code.
	USoccerFoulRules* Custom = NewObject<USoccerFoulRules>();
	Custom->AggressiveCard = ECardType::Red;
	Custom->bSecondYellowIsRed = false;
	FTackleReport Aggressive;
	Aggressive.bAggressive = true;
	TestEqual(TEXT("Rules asset can make aggressive a red"), Custom->Judge(Aggressive, ECardType::None).Card, ECardType::Red);
	Custom->AggressiveCard = ECardType::Yellow;
	TestEqual(TEXT("Rules asset can turn the second-yellow rule off"), Custom->Judge(Aggressive, ECardType::Yellow).Card, ECardType::Yellow);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFoulGeometryTest, "SoccerGame.Fouls.Geometry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFoulGeometryTest::RunTest(const FString& Parameters)
{
	const USoccerFoulRules* Rules = GetDefault<USoccerFoulRules>();
	const FVector Attacker(0.f, 0.f, 0.f), Victim(200.f, 0.f, 0.f);
	TestTrue(TEXT("Victim facing away (+X) is hit from behind"), Rules->IsFromBehind(Attacker, Victim, FVector(1.f, 0.f, 0.f)));
	TestFalse(TEXT("Victim facing the attacker (-X) is hit from the front"), Rules->IsFromBehind(Attacker, Victim, FVector(-1.f, 0.f, 0.f)));
	TestFalse(TEXT("Victim facing sideways is not from behind"), Rules->IsFromBehind(Attacker, Victim, FVector(0.f, 1.f, 0.f)));

	const float HL = SoccerPitch::HalfLength, HW = SoccerPitch::HalfWidth;
	FVector Spot = USoccerFoulRules::ComputeFreeKickSpot(FVector(500.f, -300.f, 90.f));
	TestTrue(TEXT("A foul on the pitch keeps its X and Y"), FMath::IsNearlyEqual(Spot.X, 500.f) && FMath::IsNearlyEqual(Spot.Y, -300.f));
	TestEqual(TEXT("Free kick is at ball height"), Spot.Z, double(SoccerPitch::BallRestZ));
	Spot = USoccerFoulRules::ComputeFreeKickSpot(FVector(HL + 400.f, HW + 400.f, 90.f));
	TestEqual(TEXT("A foul past the goal line restarts 1 m inside it"), Spot.X, double(HL - 100.f));
	TestEqual(TEXT("A foul past the touchline restarts 1 m inside it"), Spot.Y, double(HW - 100.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerRefereeFollowTest, "SoccerGame.Fouls.RefereeFollow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerRefereeFollowTest::RunTest(const FString& Parameters)
{
	const FVector2f Band(1500.f, 2000.f);
	FVector Target;
	const FVector Ball(0.f, 0.f, 25.f);
	TestFalse(TEXT("Inside the 15-20 m band: stand still"), ASoccerReferee::ComputeFollowTarget(FVector(0.f, -1700.f, 92.f), Ball, Band, Target));
	TestTrue(TEXT("Too close: move out"), ASoccerReferee::ComputeFollowTarget(FVector(0.f, -600.f, 92.f), Ball, Band, Target));
	TestTrue(TEXT("The target is mid-band from the ball"), FMath::IsNearlyEqual(FVector::Dist2D(Target, Ball), 1750.f, 1.f) || FMath::Abs(Target.Y) >= SoccerPitch::HalfWidth - 160.f);
	TestTrue(TEXT("Too far: move in"), ASoccerReferee::ComputeFollowTarget(FVector(2900.f, 0.f, 92.f), Ball, Band, Target));
	TestTrue(TEXT("The target stays on the pitch"), FMath::Abs(Target.X) <= SoccerPitch::HalfLength && FMath::Abs(Target.Y) <= SoccerPitch::HalfWidth);

	// Ball in the corner, referee in the corner too: the target is clamped inside the pitch.
	ASoccerReferee::ComputeFollowTarget(FVector(SoccerPitch::HalfLength - 100.f, SoccerPitch::HalfWidth - 100.f, 92.f),
		FVector(SoccerPitch::HalfLength - 150.f, SoccerPitch::HalfWidth - 150.f, 25.f), Band, Target);
	TestTrue(TEXT("Corner target is inside the lines"), FMath::Abs(Target.X) < SoccerPitch::HalfLength && FMath::Abs(Target.Y) < SoccerPitch::HalfWidth);

	// On top of the ball there is no bearing: it still picks a side instead of a NaN.
	ASoccerReferee::ComputeFollowTarget(Ball, Ball, Band, Target);
	TestFalse(TEXT("No NaN when on the ball"), Target.ContainsNaN());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerRefereeCardShotTest, "SoccerGame.Fouls.CardShot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerRefereeCardShotTest::RunTest(const FString& Parameters)
{
	const FVector Offender(500.f, 200.f, 92.f);
	const FVector Spot = ASoccerReferee::ComputeCardSpot(Offender, 150.f);
	TestTrue(TEXT("The referee stands the asked distance from the offender"), FMath::IsNearlyEqual(FVector::Dist2D(Spot, Offender), 150.f, 1.f));

	// The card camera looks at the offender from CardCutOffset. The referee must be inside that shot, to the side, not behind the lens.
	FVector CamPos, LookAt;
	ASoccerPlayerController::ComputeCut(EMatchEvent::Card, Offender, CamPos, LookAt);
	const FVector Forward = (LookAt - CamPos).GetSafeNormal2D();
	const FVector ToReferee = (Spot - CamPos).GetSafeNormal2D();
	const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Forward, ToReferee)));
	TestTrue(TEXT("The referee is in front of the card camera"), FVector::DotProduct(Forward, Spot - CamPos) > 0.f);
	TestTrue(TEXT("...within 30 degrees of its view axis, so the shot holds both"), AngleDeg < 30.f);
	TestTrue(TEXT("...and clear of the offender (not hidden behind them)"), AngleDeg > 8.f);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward); // UE is left-handed: this is the camera's right
	TestTrue(TEXT("...on the left of the shot, where the card has room"), FVector::DotProduct(Spot - Offender, Right) < 0.f);
	return true;
}

#endif
