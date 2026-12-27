#include "SoccerSkill.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSkillRulesTest, "SoccerGame.Skills.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSkillRulesTest::RunTest(const FString& Parameters)
{
	using namespace SoccerSkill;
	for (const ESoccerSkill Skill : { ESoccerSkill::StepOver, ESoccerSkill::DragBack, ESoccerSkill::BallRoll })
	{
		for (const float Side : { 1.f, -1.f })
		{
			const FString Name = FString::Printf(TEXT("skill %d side %.0f: "), int32(Skill), Side);
			const float Seconds = Duration(Skill);
			TestTrue(Name + TEXT("quick"), Seconds > 0.3f && Seconds < 0.8f);
			TestTrue(Name + TEXT("the leg starts and ends in the running clip"), Pose(Skill, 0.f, Side).FootWeight < 0.01f && Pose(Skill, 1.f, Side).FootWeight < 0.01f);
			constexpr int32 Steps = 60;
			float Fastest = 0.f, Reach = 0.f;
			for (int32 i = 1; i <= Steps; ++i)
			{
				const FPose Was = Pose(Skill, float(i - 1) / Steps, Side), Now = Pose(Skill, float(i) / Steps, Side);
				Fastest = FMath::Max(Fastest, float(FVector::Dist(Was.Ball, Now.Ball)) * Steps / Seconds);
				if (Now.FootWeight > 0.5f) { Reach = FMath::Max(Reach, float(FVector(Now.Foot.X, Now.Foot.Y, 0.f).Size())); }
				TestTrue(Name + TEXT("the ball stays on the grass"), FMath::IsNearlyEqual(Now.Ball.Z, 25.0, 0.1));
				TestTrue(Name + TEXT("the foot does not go through the ball"), Now.FootWeight < 0.5f || FVector::Dist(Now.Foot, Now.Ball) > 30.f);
			}
			TestTrue(Name + FString::Printf(TEXT("no teleporting ball (%.0f cm/s)"), Fastest), Fastest < 750.f);
			TestTrue(Name + FString::Printf(TEXT("a leg reaches that far (%.0f cm)"), Reach), Reach < 125.f);
			const FPose R = Pose(Skill, 0.4f, 1.f), L = Pose(Skill, 0.4f, -1.f);
			TestTrue(Name + TEXT("left mirrors right"), R.bRightFoot != L.bRightFoot && R.Foot.Equals(FVector(L.Foot.X, -L.Foot.Y, L.Foot.Z), 0.1f));
		}
	}
	TestTrue(TEXT("a step-over goes round the front of the ball"), Pose(ESoccerSkill::StepOver, 0.4f, 1.f).Foot.X > Pose(ESoccerSkill::StepOver, 0.4f, 1.f).Ball.X + 25.f);
	TestTrue(TEXT("it leaves on the other side than the lean"), Exit(ESoccerSkill::StepOver, 1.f).Y > 0.5f && Pose(ESoccerSkill::StepOver, 0.5f, 1.f).Lean.X < -5.f);
	TestTrue(TEXT("a drag-back ends behind him and goes back"), Pose(ESoccerSkill::DragBack, 1.f, 1.f).Ball.X < -60.f && Exit(ESoccerSkill::DragBack, 1.f).X < -0.99f);

	float Side = 0.f;
	const FVector Ahead = FVector::ForwardVector;
	TestTrue(TEXT("stick back: drag-back"), Choose(-Ahead, Ahead, false, 1.f, Side) == ESoccerSkill::DragBack);
	TestTrue(TEXT("stick right: leaves to the right"), Choose(FVector(0.3f, 1.f, 0.f), Ahead, false, 1.f, Side) == ESoccerSkill::StepOver && Side == 1.f);
	TestTrue(TEXT("stick left, other button: roll to the left"), Choose(FVector(0.3f, -1.f, 0.f), Ahead, true, -1.f, Side) == ESoccerSkill::BallRoll && Side == -1.f);
	TestTrue(TEXT("no stick: the other side than last time"), Choose(FVector::ZeroVector, Ahead, false, 1.f, Side) == ESoccerSkill::StepOver && Side == -1.f);
	TestTrue(TEXT("a man in front falls for it"), Fools(FVector::ZeroVector, Ahead, FVector(220.f, 40.f, 0.f)));
	TestFalse(TEXT("not one at the ball already"), Fools(FVector::ZeroVector, Ahead, FVector(90.f, 0.f, 0.f)));
	TestFalse(TEXT("nor one behind"), Fools(FVector::ZeroVector, Ahead, FVector(-200.f, 0.f, 0.f)));
	return true;
}

#endif
