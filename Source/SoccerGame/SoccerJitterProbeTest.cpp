#include "SoccerJitterProbe.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerJitterProbeTest, "SoccerGame.Movement.JitterProbe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerJitterProbeTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 1.f / 60.f;
	// Runs 60 frames at 400 cm/s along +X; Frame can bend the yaw, velocity, location or max speed.
	struct FFrame { FVector Location; FVector Velocity; float Yaw; float MaxSpeed; };
	auto Run = [](TFunctionRef<void(int32, FFrame&)> Bend)
	{
		FSoccerJitterProbe Probe;
		for (int32 i = 0; i < 60; ++i)
		{
			FFrame F{ FVector(400.f * Dt * i, 0.f, 0.f), FVector(400.f, 0.f, 0.f), 0.f, 450.f };
			Bend(i, F);
			Probe.Sample(F.Location, F.Velocity, F.Yaw, F.MaxSpeed, Dt);
		}
		return Probe.Counts;
	};

	const FSoccerJitterCounts Clean = Run([](int32, FFrame&) {});
	TestEqual(TEXT("A straight run is clean"), Clean.HeadingFlips + Clean.SprintToggles + Clean.PositionJumps + Clean.DirectionJerks, 0);
	TestNearlyEqual(TEXT("59 frames are measured"), (float)Clean.Seconds, 59.f * Dt, 0.001f);

	TestEqual(TEXT("A smooth full turn is not a flip"), Run([](int32 i, FFrame& F) { F.Yaw = i * 6.f; }).HeadingFlips, 0);
	TestEqual(TEXT("Out 20 degrees and straight back is one flip"),
		Run([](int32 i, FFrame& F) { F.Yaw = (i >= 10 && i < 14) ? 20.f : 0.f; }).HeadingFlips, 1);
	TestEqual(TEXT("Across the 180 degree seam counts the same"),
		Run([](int32 i, FFrame& F) { F.Yaw = (i >= 10 && i < 14) ? -170.f : 170.f; }).HeadingFlips, 1);
	TestEqual(TEXT("Turning left, running straight, then turning right is not a flip"),
		Run([](int32 i, FFrame& F) { F.Yaw = i < 15 ? i * 6.f : (i < 40 ? 84.f : FMath::Max(84.f - (i - 39) * 3.f, 72.f)); }).HeadingFlips, 0);
	TestEqual(TEXT("A smooth S-curve is not a flip"), Run([](int32 i, FFrame& F) { F.Yaw = (i < 30 ? i : 60 - i) * 1.f; }).HeadingFlips, 0);
	TestEqual(TEXT("A 4 degree wobble is not a flip"), Run([](int32 i, FFrame& F) { F.Yaw = i % 2 ? 4.f : 0.f; }).HeadingFlips, 0);

	TestEqual(TEXT("Sprint on and off is two toggles"),
		Run([](int32 i, FFrame& F) { F.MaxSpeed = (i >= 20 && i < 30) ? 650.f : 450.f; }).SprintToggles, 2);

	TestEqual(TEXT("A push over several frames is one jump"),
		Run([](int32 i, FFrame& F) { F.Location.Y = 1.f * FMath::Clamp(i - 20, 0, 5); }).PositionJumps, 1);

	TestEqual(TEXT("Hard braking is not a jump"), Run([Dt](int32 i, FFrame& F)
		{
			const float T = i * Dt; // 400 cm/s down to 0 over the second
			F.Velocity.X = 400.f - 400.f * T;
			F.Location.X = 400.f * T - 200.f * T * T;
		}).PositionJumps, 0);

	TestEqual(TEXT("A 90 degree snap is one jerk"),
		Run([](int32 i, FFrame& F) { if (i >= 30) { F.Velocity = FVector(0.f, 400.f, 0.f); } }).DirectionJerks, 1);

	FSoccerJitterProbe Stand;
	auto Hold = [&Stand, Dt](float Seconds, float Speed)
	{
		for (float T = 0.f; T < Seconds; T += Dt) { Stand.Sample(FVector::ZeroVector, FVector(Speed, 0.f, 0.f), 0.f, 450.f, Dt); }
	};
	Hold(3.5f, 0.f);
	Hold(0.2f, 100.f);
	Hold(3.5f, 10.f);
	TestEqual(TEXT("A step in between: nobody stood for 4 s"), Stand.Counts.LongStands, 0);
	Hold(5.f, 0.f);
	TestEqual(TEXT("One long stand counts once"), Stand.Counts.LongStands, 1);
	TestTrue(TEXT("The longest stand is kept"), Stand.Counts.LongestStand > 8.f);

	FSoccerJitterProbe Teleport;
	Teleport.Sample(FVector::ZeroVector, FVector::ZeroVector, 0.f, 450.f, Dt);
	Teleport.Break();
	Teleport.Sample(FVector(3000.f, 0.f, 0.f), FVector::ZeroVector, 180.f, 450.f, Dt);
	TestEqual(TEXT("A teleport across a break is not a jump"), Teleport.Counts.PositionJumps, 0);
	return true;
}

#endif
