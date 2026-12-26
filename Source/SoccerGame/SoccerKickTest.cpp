#include "SoccerAnimNotifies.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	enum class EKickCase : uint8 { Plain, Shot, Tackle, Cancelled, HitStop, StaleContact, Hitch, Interrupted };
}

// SEN-187: the ball leaves on the anim update that carries the foot through the contact frame, whatever happens to the clock,
// and never because of another montage.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerKickContactTest, "SoccerGame.Anim.KickContact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerKickContactTest::RunTest(const FString& Parameters)
{
	const TPair<EKickCase, const TCHAR*> Cases[] = {
		{ EKickCase::Plain, TEXT("plain") }, { EKickCase::Shot, TEXT("shot montage") },
		{ EKickCase::Tackle, TEXT("tackle mid-swing") }, { EKickCase::Cancelled, TEXT("cancelled") }, { EKickCase::HitStop, TEXT("hit-stop") }, { EKickCase::StaleContact, TEXT("stale contact") },
		{ EKickCase::Hitch, TEXT("hitch") }, { EKickCase::Interrupted, TEXT("interrupted") } };
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		UClass* Class = LoadClass<ASoccerCharacter>(nullptr, *FString::Printf(TEXT("/Game/Characters/Player/BP_%s_Player.BP_%s_Player_C"), Side, Side));
		if (!TestNotNull(Side, Class))
		{
			continue;
		}
		for (const TPair<EKickCase, const TCHAR*>& Case : Cases)
		{
			const FString Name = FString::Printf(TEXT("%s %s: "), Side, Case.Value);
			FTestWorldWrapper World;
			if (!TestTrue(*(Name + TEXT("world starts")), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
			{
				World.ForwardErrorMessages(this);
				continue;
			}
			ASoccerCharacter* Kicker = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 100.f)));
			ASoccerBall* Ball = World.GetTestWorld()->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(80.f, 0.f, 30.f)));
			UAnimInstance* Anim = Kicker ? Kicker->GetBodyMesh()->GetAnimInstance() : nullptr;
			if (Kicker && Case.Key == EKickCase::Shot) { Kicker->PassMontage = Kicker->ShotMontage; Kicker->PassContactDelay = Kicker->ShotContactDelay; }
			UAnimMontage* Montage = Kicker ? Kicker->PassMontage.Get() : nullptr;
			const FAnimNotifyEvent* Contact = Montage ? Montage->Notifies.FindByPredicate(
				[](const FAnimNotifyEvent& Event) { return Cast<USoccerKickContactNotify>(Event.Notify) != nullptr; }) : nullptr;
			if (!TestTrue(*(Name + TEXT("kicker, ball and contact notify exist")), Ball && Anim && Contact))
			{
				continue;
			}
			Ball->AttachToDribbler(Kicker);
			World.TickTestWorld(1.f / 60.f);
			TestTrue(*(Name + TEXT("pass starts")), Kicker->Pass(FVector::ForwardVector));
			World.TickTestWorld(1.f / 60.f);
			// The share of the player's drive that gets through: under 1 in the swing, all of it afterwards. How smoothly: SoccerGame.Anim.KickPace.
			auto Drive = [&]()
			{
				Kicker->ConsumeMovementInputVector();
				Kicker->AddMovementInput(FVector::ForwardVector, 1.f);
				return float(Kicker->ConsumeMovementInputVector().Size());
			};
			TestTrue(*(Name + TEXT("is in the swing")), Kicker->IsKickPending());
			TestTrue(*(Name + TEXT("slows down for the swing")), Drive() < 1.f);

			const float ContactTime = Contact->GetTriggerTime();
			float Before = 0.f, After = 0.f;
			int32 Frame = 1; // one is ticked above
			for (; Frame < 120 && Kicker->HasBall(); ++Frame)
			{
				if (Case.Key == EKickCase::HitStop) { Kicker->CustomTimeDilation = Frame < 15 ? 0.1f : 1.f; }
				if (Case.Key == EKickCase::StaleContact && Frame == 2)
				{
					// A contact that does not come from this kick's montage instance.
					Contact->Notify->Notify(Kicker->GetBodyMesh(), Montage, FAnimNotifyEventReference());
				}
				if (Case.Key == EKickCase::Tackle && Frame == 5)
				{
					TestFalse(*(Name + TEXT("a tackle waits for the swing")), Kicker->Tackle());
				}
				if (Case.Key == EKickCase::Cancelled && Frame == 5) { Kicker->CancelKick(); }
				if (Case.Key == EKickCase::Interrupted && Frame == 5) { Kicker->PlaySoccerMontage(Kicker->BargeMontage); }
				World.TickTestWorld(Case.Key == EKickCase::Hitch && Frame == 2 ? 0.4f : 1.f / 60.f);
				Before = After;
				const FAnimMontageInstance* Swing = Anim->GetActiveInstanceForMontage(Montage);
				After = Swing ? Swing->GetPosition() : Montage->GetPlayLength(); // a hitch can swallow the whole swing
			}
			if (Case.Key != EKickCase::Interrupted && Case.Key != EKickCase::Cancelled)
			{
				TestFalse(*(Name + TEXT("a second press right after the kick does not swing again")), Kicker->Pass(FVector::ForwardVector));
			}
			World.TickTestWorld(1.f / 60.f);
			TestFalse(*(Name + TEXT("the swing is over")), Kicker->IsKickPending());
			const bool bKept = Kicker->HasBall(), bCanKick = Kicker->CanKick(Ball); // before the wait below moves the ball
			for (float Wait = 0.f; Wait < Kicker->KickMoveEase + 0.1f; Wait += 1.f / 60.f) { World.TickTestWorld(1.f / 60.f); }
			TestEqual(*(Name + TEXT("full speed again")), Drive(), 1.f);
			if (Case.Key == EKickCase::Interrupted || Case.Key == EKickCase::Cancelled)
			{
				TestTrue(*(Name + TEXT("a swing that never reached the ball does not kick it")), bKept);
				TestTrue(*(Name + TEXT("the player can kick again")), bCanKick);
			}
			else
			{
				TestFalse(*(Name + TEXT("the ball leaves")), bKept);
				if (Case.Key == EKickCase::Plain || Case.Key == EKickCase::Shot)
				{
					TestTrue(FString::Printf(TEXT("%scontact %.2f s after the press, wanted %.2f"), *Name, Frame / 60.f, Kicker->PassContactDelay),
						FMath::Abs(Frame / 60.f - Kicker->PassContactDelay) <= 0.06f);
				}
				TestTrue(FString::Printf(TEXT("%sreleased as the swing passes contact %.3f s (went %.3f -> %.3f, frame %d)"), *Name, ContactTime, Before, After, Frame),
					Before < ContactTime && After >= ContactTime - KINDA_SMALL_NUMBER);
			}
		}
	}
	return true;
}

// The swing is never rushed: a long wind-up is trimmed at the front, a short one plays whole.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerKickTimingTest, "SoccerGame.Anim.KickTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerKickTimingTest::RunTest(const FString& Parameters)
{
	float Rate = 0.f, Start = 0.f;
	ASoccerCharacter::ComputeKickTiming(1.f, 0.5f, 1.25f, Rate, Start);
	TestEqual(TEXT("Long wind-up: rate is capped"), Rate, 1.25f);
	TestEqual(TEXT("Long wind-up: contact still lands on the delay"), (1.f - Start) / Rate, 0.5f);
	ASoccerCharacter::ComputeKickTiming(0.55f, 0.5f, 1.25f, Rate, Start);
	TestEqual(TEXT("Slightly long: the rate alone is enough"), Start, 0.f);
	TestEqual(TEXT("Slightly long: contact on the delay"), 0.55f / Rate, 0.5f);
	ASoccerCharacter::ComputeKickTiming(0.3f, 0.5f, 1.25f, Rate, Start);
	TestEqual(TEXT("Short wind-up: normal speed"), Rate, 1.f);
	TestEqual(TEXT("Short wind-up: played whole"), Start, 0.f);
	return true;
}

#endif

