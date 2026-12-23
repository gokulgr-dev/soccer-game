#include "SoccerAnimNotifies.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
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
			if (Kicker && Case.Key == EKickCase::Shot) { Kicker->PassMontage = Kicker->ShotMontage; }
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

			const float ContactTime = Contact->GetTriggerTime();
			float Before = 0.f, After = 0.f;
			int32 Frame = 0;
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
			if (Case.Key == EKickCase::Interrupted || Case.Key == EKickCase::Cancelled)
			{
				TestTrue(*(Name + TEXT("a swing that never reached the ball does not kick it")), Kicker->HasBall());
				TestTrue(*(Name + TEXT("the player can kick again")), Kicker->CanKick(Ball));
			}
			else
			{
				TestFalse(*(Name + TEXT("the ball leaves")), Kicker->HasBall());
				TestTrue(FString::Printf(TEXT("%sreleased as the swing passes contact %.3f s (went %.3f -> %.3f, frame %d)"), *Name, ContactTime, Before, After, Frame),
					Before < ContactTime && After >= ContactTime - KINDA_SMALL_NUMBER);
			}
		}
	}
	return true;
}

#endif
