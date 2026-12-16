#include "Combat/SoccerCombatComponent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerStompRuleTest, "SoccerGame.Combat.StompRule", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerStompRuleTest::RunTest(const FString& Parameters)
{
	using C = USoccerCombatComponent;
	TestTrue(TEXT("Downed opponent in range can be stomped"), C::IsStompable(true, false, false, 100.f, 150.f));
	TestTrue(TEXT("Exactly at range counts"), C::IsStompable(true, false, false, 150.f, 150.f));
	TestFalse(TEXT("Out of range"), C::IsStompable(true, false, false, 151.f, 150.f));
	TestFalse(TEXT("An upright opponent is not a stomp target (that is the tackle)"), C::IsStompable(false, false, false, 50.f, 150.f));
	TestFalse(TEXT("A downed team-mate is not a target"), C::IsStompable(true, true, false, 50.f, 150.f));
	TestFalse(TEXT("The referee is never a target"), C::IsStompable(true, false, true, 50.f, 150.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerDownTimeTest, "SoccerGame.Combat.DownTime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerDownTimeTest::RunTest(const FString& Parameters)
{
	const FVector2f Range(1.5f, 3.f);
	TestEqual(TEXT("Roll 0 is the shortest lie"), USoccerCombatComponent::PickDownTime(Range, 0.f), 1.5f);
	TestEqual(TEXT("Roll 1 is the longest lie"), USoccerCombatComponent::PickDownTime(Range, 1.f), 3.f);
	TestEqual(TEXT("Roll 0.5 is the middle"), USoccerCombatComponent::PickDownTime(Range, 0.5f), 2.25f);
	TestEqual(TEXT("A roll outside 0..1 is clamped"), USoccerCombatComponent::PickDownTime(Range, 7.f), 3.f);
	TestEqual(TEXT("A reversed range never goes below its minimum"), USoccerCombatComponent::PickDownTime(FVector2f(2.f, 1.f), 1.f), 2.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFallTimingTest, "SoccerGame.Combat.FallTiming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFallTimingTest::RunTest(const FString& Parameters)
{
	float Rate = 0.f, Duration = 0.f;
	USoccerCombatComponent::ComputeFall(4.6f, 0.f, 1.6f, Rate, Duration); // the Mixamo FallBack: played 2.9x faster to fit
	TestEqual(TEXT("Long fall is sped up to MaxFall"), Duration, 1.6f);
	TestTrue(TEXT("...at a rate above 1"), Rate > 1.f);
	USoccerCombatComponent::ComputeFall(2.16f, 1.08f, 1.6f, Rate, Duration); // a Maya fall that starts at its contact frame: 1.08 s left
	TestEqual(TEXT("A fall that fits plays at rate 1"), Rate, 1.f);
	TestEqual(TEXT("...for what is left after the start"), Duration, 1.08f);
	USoccerCombatComponent::ComputeFall(1.f, 3.f, 1.6f, Rate, Duration); // a start past the end
	TestEqual(TEXT("Nothing left is a zero-length fall"), Duration, 0.f);
	return true;
}

#endif
