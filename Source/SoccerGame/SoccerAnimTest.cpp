#include "SoccerAnimInstance.h"
#include "SoccerAnimNotifies.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAnimSpeedMappingTest, "SoccerGame.Anim.SpeedMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAnimSpeedMappingTest::RunTest(const FString& Parameters)
{
	float AnimSpeed = 0.f, PlayRate = 0.f;

	// Duck: gameplay speeds are its natural clip speeds.
	USoccerAnimInstance::MapLocomotionSpeed(178.f, 1.f, AnimSpeed, PlayRate);
	TestEqual(TEXT("Duck jog maps to its clip jog"), AnimSpeed, 178.f);
	TestEqual(TEXT("Duck plays at 1x"), PlayRate, 1.f);

	// Cat (scale 1.5): gameplay jog 178 lands on its clip jog (~119) and the clip plays 1.5x, so stride x rate = capsule speed.
	USoccerAnimInstance::MapLocomotionSpeed(178.f, 1.5f, AnimSpeed, PlayRate);
	TestNearlyEqual(TEXT("Cat jog maps near its clip jog"), AnimSpeed, 118.67f, 0.1f);
	TestNearlyEqual(TEXT("Cat feet cover capsule speed"), AnimSpeed * PlayRate, 178.f, 0.01f);

	// Guard: a zero scale must not divide by zero.
	USoccerAnimInstance::MapLocomotionSpeed(0.f, 1.5f, AnimSpeed, PlayRate);
	TestEqual(TEXT("Standing Cat idles at 1x"), PlayRate, 1.f);

	USoccerAnimInstance::MapLocomotionSpeed(100.f, 0.f, AnimSpeed, PlayRate);
	TestTrue(TEXT("Zero scale stays finite"), FMath::IsFinite(AnimSpeed) && PlayRate > 0.f);
	return true;
}

// SEN-208: the inertialized blend-out removes a montage as soon as it triggers, so a kick or fall montage that blends out
// early never reaches its notifies (no contact frame, no sound). These must play to the end and carry their sound.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAnimAudioNotifyTest, "SoccerGame.Anim.AudioNotifies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAnimAudioNotifyTest::RunTest(const FString& Parameters)
{
	const TPair<const TCHAR*, const TCHAR*> Cases[] = {
		{ TEXT("Shot"), TEXT("Kick") }, { TEXT("Pass"), TEXT("Pass") },
		{ TEXT("HitFall"), TEXT("Fall") }, { TEXT("HitFromKickMaya"), TEXT("Fall") } };
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		for (const TPair<const TCHAR*, const TCHAR*>& Case : Cases)
		{
			const FString Name = FString::Printf(TEXT("AM_%s_%s"), Side, Case.Key);
			const UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr,
				*FString::Printf(TEXT("/Game/Characters/Montages/%s.%s"), *Name, *Name));
			if (!TestNotNull(*Name, Montage))
			{
				continue;
			}
			TestEqual(*(Name + TEXT(" blends out only at its end")), Montage->BlendOutTriggerTime, 0.f);
			const FString Sound = FString::Printf(TEXT("AN_MS_%s_C"), Case.Value);
			const FAnimNotifyEvent* Audio = Montage->Notifies.FindByPredicate(
				[&Sound](const FAnimNotifyEvent& Event) { return Event.Notify && Event.Notify->GetClass()->GetName() == Sound; });
			TestNotNull(*(Name + TEXT(" has ") + Sound), Audio);
			// On a kick, the sound and the ball must leave together.
			const FAnimNotifyEvent* Contact = Montage->Notifies.FindByPredicate(
				[](const FAnimNotifyEvent& Event) { return Cast<USoccerKickContactNotify>(Event.Notify) != nullptr; });
			if (Audio && Contact)
			{
				TestEqual(*(Name + TEXT(" sound is on the contact frame")), Audio->GetTriggerTime(), Contact->GetTriggerTime(), 0.01f);
			}
		}
	}
	return true;
}

#endif
