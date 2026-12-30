#include "Camera/SoccerCrowdManager.h"
#include "Camera/SoccerCrowdSection.h"
#include "AI/SoccerFormation.h"
#include "SoccerGameState.h"
#include "SoccerLighting.h"
#include "SoccerPlayerController.h"
#include "Components/LightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Sound/SoundWave.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	ECrowdMood Mood(const ECrowdMood (&Moods)[4], EStand Stand) { return Moods[static_cast<int32>(Stand)]; }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdMoodTest, "SoccerGame.Camera.CrowdMood",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdMoodTest::RunTest(const FString& Parameters)
{
	const float HL = SoccerPitch::HalfLength;
	ECrowdMood M[4];

	// First half: Cats attack +X, so a goal at +X is a Cat goal.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Goal, FVector(HL, 0.f, 50.f), false, M);
	TestEqual(TEXT("Cat goal: East (Cat fans) cheers"), Mood(M, EStand::East), ECrowdMood::Cheer);
	TestEqual(TEXT("Cat goal: West (Duck fans) boos"), Mood(M, EStand::West), ECrowdMood::Boo);
	TestEqual(TEXT("Cat goal: touchline stands cheer"), Mood(M, EStand::North), ECrowdMood::Cheer);

	// Second half the ends swap: a goal at +X is now a Duck goal.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Goal, FVector(HL, 0.f, 50.f), true, M);
	TestEqual(TEXT("Duck goal: West cheers"), Mood(M, EStand::West), ECrowdMood::Cheer);
	TestEqual(TEXT("Duck goal: East boos"), Mood(M, EStand::East), ECrowdMood::Boo);

	// A foul boos only the nearest stand.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Foul, FVector(0.f, SoccerPitch::HalfWidth - 50.f, 0.f), false, M);
	TestEqual(TEXT("Foul near +Y: North boos"), Mood(M, EStand::North), ECrowdMood::Boo);
	TestEqual(TEXT("Foul near +Y: South idle"), Mood(M, EStand::South), ECrowdMood::Idle);
	TestEqual(TEXT("Foul near +Y: East idle"), Mood(M, EStand::East), ECrowdMood::Idle);

	// A shove (BigHit) boos only the nearest stand, like a foul.
	ASoccerCrowdManager::ComputeMoods(EMatchEvent::BigHit, FVector(HL - 50.f, 0.f, 0.f), false, M);
	TestEqual(TEXT("BigHit near +X: East boos"), Mood(M, EStand::East), ECrowdMood::Boo);
	TestEqual(TEXT("BigHit near +X: West idle"), Mood(M, EStand::West), ECrowdMood::Idle);
	TestEqual(TEXT("BigHit near +X: North idle"), Mood(M, EStand::North), ECrowdMood::Idle);
	TestEqual(TEXT("BigHit near +X: South idle"), Mood(M, EStand::South), ECrowdMood::Idle);

	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Taunt, FVector(-HL + 100.f, 0.f, 0.f), false, M);
	TestEqual(TEXT("Taunt near -X: West is taunted"), Mood(M, EStand::West), ECrowdMood::Taunted);

	ASoccerCrowdManager::ComputeMoods(EMatchEvent::Whistle, FVector::ZeroVector, false, M);
	for (int32 i = 0; i < 4; ++i)
	{
		TestEqual(TEXT("Whistle: every stand idle"), M[i], ECrowdMood::Idle);
	}

	TestEqual(TEXT("Ball in midfield: a calm crowd"), ASoccerCrowdManager::Excitement(FVector::ZeroVector), 0.f);
	TestEqual(TEXT("Ball in front of the -X goal: a loud one"), ASoccerCrowdManager::Excitement(FVector(-HL + 500.f, 100.f, 0.f)), 1.f);
	TestTrue(TEXT("Ball in the corner: in between"), FMath::IsWithin(ASoccerCrowdManager::Excitement(FVector(HL, SoccerPitch::HalfWidth, 0.f)), 0.05f, 0.5f));
	TestEqual(TEXT("Nearest stand to the +X line"), ASoccerCrowdManager::NearestStand(FVector(HL - 10.f, 0.f, 0.f)), EStand::East);
	TestEqual(TEXT("Nearest stand to the -Y line"), ASoccerCrowdManager::NearestStand(FVector(0.f, -SoccerPitch::HalfWidth + 10.f, 0.f)), EStand::South);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCutCameraTest, "SoccerGame.Camera.Cuts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCutCameraTest::RunTest(const FString& Parameters)
{
	FVector Pos, Look;
	TestFalse(TEXT("A goal has its own shots (SoccerGame.Goal.Cameras), not this cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Goal, FVector(SoccerPitch::HalfLength, 100.f, 50.f), Pos, Look));

	const FVector Player(500.f, 200.f, 0.f);
	for (const float Side : { 1.f, -1.f })
	{
		const FVector Ref(500.f, 300.f, 92.f), Off(690.f, 300.f, 92.f);
		ASoccerPlayerController::ComputeCardShot(Ref, Off, false, Side, 0.f, Pos, Look);
		TestTrue(TEXT("The card shot is behind the offender, lower than the face it looks up at"), Pos.X > Off.X + 100.f && Pos.Z < Look.Z && FMath::Sign(Pos.Y - Ref.Y) == Side);
		ASoccerPlayerController::ComputeCardShot(Ref, Off, true, Side, 1.f, Pos, Look);
		TestTrue(TEXT("The second one looks the other way, from the same side"), Pos.X < Off.X - 100.f && FMath::Sign(Pos.Y - Ref.Y) == Side && FVector::Dist2D(Look, Off) < 1.f);
	}
	TestTrue(TEXT("A card has a cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Card, Player, Pos, Look));
	TestTrue(TEXT("Card camera is within 6 m of the player"), FVector::Dist(Pos, Player) < 600.f);

	TestTrue(TEXT("Auto-switch: a team-mate much closer to the ball takes over"), ASoccerPlayerController::ShouldAutoSwitch(1200.f, 500.f, 0.65f));
	TestFalse(TEXT("Auto-switch: a slightly closer team-mate does not (no flicker)"), ASoccerPlayerController::ShouldAutoSwitch(1200.f, 1000.f, 0.65f));
	TestFalse(TEXT("Auto-switch: both on the ball, no switch"), ASoccerPlayerController::ShouldAutoSwitch(120.f, 20.f, 0.65f));

	TestFalse(TEXT("A whistle has no cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Whistle, FVector::ZeroVector, Pos, Look));
	TestFalse(TEXT("A taunt has no cut"), ASoccerPlayerController::ComputeCut(EMatchEvent::Taunt, FVector::ZeroVector, Pos, Look));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdSeatsTest, "SoccerGame.Camera.CrowdSeats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdSeatsTest::RunTest(const FString& Parameters)
{
	int32 Total = 0;
	for (EStand Stand : TEnumRange<EStand>())
	{
		TArray<FCrowdSeat> Seats;
		ASoccerCrowdSection::BuildSeats(Stand, Seats);
		Total += Seats.Num();
		const bool bLong = Stand == EStand::North || Stand == EStand::South;
		TestEqual(TEXT("Seats per stand"), Seats.Num(), bLong ? 7 * 34 : 7 * 20);
		TSet<FIntVector> Spots;
		for (const FCrowdSeat& Seat : Seats)
		{
			Spots.Add(FIntVector(FMath::RoundToInt(Seat.Location.X), FMath::RoundToInt(Seat.Location.Y), FMath::RoundToInt(Seat.Location.Z)));
			// every fan looks onto the pitch: straight out of the stand, so corner seats are off the centre spot by up to ~56 degrees
			const FVector Face = FRotator(0.f, Seat.Yaw, 0.f).Vector();
			TestTrue(TEXT("Fan faces the pitch"), FVector::DotProduct(Face, -Seat.Location.GetSafeNormal2D()) > 0.4f);
			TestTrue(TEXT("Team in range"), Seat.Team >= 0 && Seat.Team < 4);
			if (Stand == EStand::East) { TestTrue(TEXT("East is Cat red/white"), Seat.Team < 2); }
			if (Stand == EStand::West) { TestTrue(TEXT("West is Duck green/brown"), Seat.Team >= 2); }
		}
		TestEqual(TEXT("No two fans share a seat"), Spots.Num(), Seats.Num());
	}
	TestEqual(TEXT("756 fans in the ground"), Total, 756);

	// Every mood maps to the right kind of clip, and each mood differs from idle.
	for (int32 Salt = 0; Salt < 200; ++Salt)
	{
		const int32 Idle = ASoccerCrowdSection::ClipFor(ECrowdMood::Idle, Salt);
		TestTrue(TEXT("Idle is a seated idle"), Idle >= ASoccerCrowdSection::SitWatch && Idle <= ASoccerCrowdSection::SitTalkR);
		const int32 Boo = ASoccerCrowdSection::ClipFor(ECrowdMood::Boo, Salt);
		TestTrue(TEXT("A boo is anger, despair or a shrug"), Boo == Idle || Boo == ASoccerCrowdSection::StandAngry
			|| (Boo >= ASoccerCrowdSection::SitAngry && Boo <= ASoccerCrowdSection::SitDespair));
		const int32 Cheer = ASoccerCrowdSection::ClipFor(ECrowdMood::Cheer, Salt);
		TestTrue(TEXT("A goal brings everyone to his feet"), ASoccerCrowdSection::IsStanding(Cheer) && Cheer != ASoccerCrowdSection::StandAngry);
		TestTrue(TEXT("Taunted is a stand cheer"), ASoccerCrowdSection::IsStanding(ASoccerCrowdSection::ClipFor(ECrowdMood::Taunted, Salt)));
	}
	return true;
}

// SEN-185: motion blur smeared the players at a sprint. Off by default; a replay camera (SEN-182) can still override it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerMotionBlurTest, "SoccerGame.Camera.NoMotionBlur",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerMotionBlurTest::RunTest(const FString& Parameters)
{
	const IConsoleVariable* Blur = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DefaultFeature.MotionBlur"));
	return TestNotNull(TEXT("Motion blur default exists"), Blur) && TestEqual(TEXT("Motion blur is off by default"), Blur->GetInt(), 0);
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBehindCameraTest, "SoccerGame.Camera.Behind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBehindCameraTest::RunTest(const FString& Parameters)
{
	// Every spot on the pitch, every way round, looking down, level and up.
	for (float X = -SoccerPitch::HalfLength; X <= SoccerPitch::HalfLength; X += 620.f)
	{
		for (float Y = -SoccerPitch::HalfWidth; Y <= SoccerPitch::HalfWidth; Y += 390.f)
		{
			for (float Yaw = -180.f; Yaw < 180.f; Yaw += 30.f)
			{
				for (const float Pitch : { -40.f, -12.f, 5.f })
				{
					const FVector Pivot(X, Y, 150.f);
					const FRotator View(Pitch, Yaw, 0.f);
					const FVector Camera = ASoccerPlayerController::ComputeBehindPosition(Pivot, View, 560.f);
					const FString At = FString::Printf(TEXT("(%.0f, %.0f) yaw %.0f pitch %.0f"), X, Y, Yaw, Pitch);
					// The real stands: 8 rows, 80 cm deep, each 40 cm above the last, the first 50 cm high.
					const float Row = FMath::Max(FMath::Abs(Camera.X) - 3600.f, FMath::Abs(Camera.Y) - 2210.f) / 80.f;
					TestTrue(*(TEXT("above the stands ") + At), Row < 0.f || Camera.Z > 50.f + 40.f * FMath::FloorToFloat(Row) + 20.f);
					TestTrue(*(TEXT("not in the player's back ") + At), FVector::Dist(Camera, Pivot) > 250.f);
					TestTrue(*(TEXT("above the grass ") + At), Camera.Z >= 35.f);
					TestTrue(*(TEXT("the player is ahead ") + At), FVector::DotProduct((Pivot - Camera).GetSafeNormal(), View.Vector()) > 0.95f);
				}
			}
		}
	}
	const FVector Open = ASoccerPlayerController::ComputeBehindPosition(FVector(0.f, 0.f, 150.f), FRotator(-12.f, 0.f, 0.f), 560.f);
	TestTrue(TEXT("In the open it keeps its distance"), FMath::IsNearlyEqual(FVector::Dist(Open, FVector(0.f, 0.f, 150.f)), 560.f, 1.f));
	return true;
}

// The map puts a second fan 18 cm beside every seated one, and corner rows 25 cm apart.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdOnePerSeatTest, "SoccerGame.Camera.CrowdOnePerSeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdOnePerSeatTest::RunTest(const FString& Parameters)
{
	const TArray<FVector> Seats = { { 0.f, 0.f, 50.f }, { 18.f, 0.f, 50.f }, { 200.f, 0.f, 50.f }, { 218.f, 0.f, 50.f }, { 0.f, 80.f, 90.f } };
	TestEqual(TEXT("The first man keeps the seat"), ASoccerCrowdManager::OnePerSeat(Seats, 60.f), TArray<int32>{ 0, 2, 4 });
	const TArray<FTransform> Full = ASoccerCrowdManager::CloseGaps({ FTransform(FVector(0.f, 0.f, 50.f)), FTransform(FVector(200.f, 0.f, 50.f)), FTransform(FVector(900.f, 0.f, 50.f)), FTransform(FVector(0.f, 80.f, 90.f)) }, 67.f);
	TestEqual(TEXT("Two more people between two seats, nobody across the aisle or on another step"), Full.Num(), 6);
	for (const FTransform& A : Full) { for (const FTransform& B : Full)
	{
		if (&A != &B) { TestTrue(TEXT("Everyone has room"), FVector::Dist(A.GetLocation(), B.GetLocation()) > 60.f); }
	} }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerCrowdSwitchTest, "SoccerGame.Camera.CrowdSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerCrowdSwitchTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("Soccer.Crowd"));
	if (!TestNotNull(TEXT("Soccer.Crowd exists"), Switch)) { return false; }
	const int32 Before = Switch->GetInt();
	for (const int32 On : { 0, 1 })
	{
		Switch->SetWithCurrentPriority(On);
		FTestWorldWrapper World;
		if (!TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld())) { break; }
		const ASoccerCrowdSection* Stand = World.GetTestWorld()->SpawnActor<ASoccerCrowdSection>();
		TestEqual(TEXT("The stand is hidden exactly when the crowd is off"), Stand->IsHidden(), On == 0);

		// The bowl of L_Match_Art: a plain actor with one instanced mesh, a fan behind the +X goal and one behind the -X goal.
		AActor* Holder = World.GetTestWorld()->SpawnActor<AStaticMeshActor>();
		UHierarchicalInstancedStaticMeshComponent* Bowl = NewObject<UHierarchicalInstancedStaticMeshComponent>(Holder);
		Bowl->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Crowd/Dude/SM_DudeFan.SM_DudeFan")));
		Bowl->SetNumCustomDataFloats(6);
		Bowl->RegisterComponent();
		Holder->AddInstanceComponent(Bowl);
		Bowl->AddInstance(FTransform(FVector(SoccerPitch::HalfLength + 600.f, 0.f, 90.f)), true);
		Bowl->AddInstance(FTransform(FVector(SoccerPitch::HalfLength + 600.f, 18.f, 90.f)), true); // the second fan on the first one's seat
		Bowl->AddInstance(FTransform(FVector(-SoccerPitch::HalfLength - 600.f, 0.f, 90.f)), true);
		Bowl->AddInstance(FTransform(FVector(SoccerPitch::HalfLength + 600.f, 80.f, 90.f)), true); // his neighbour
		for (int32 Fan = 0; Fan < 3; ++Fan) { Bowl->SetCustomDataValue(Fan, 4, float(Fan + 1), false); }
		AActor* Row = World.GetTestWorld()->SpawnActor<AStaticMeshActor>();
		UHierarchicalInstancedStaticMeshComponent* Chairs = NewObject<UHierarchicalInstancedStaticMeshComponent>(Row);
		Chairs->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Environments/Stadium/SM_StadiumSeat.SM_StadiumSeat")));
		Chairs->RegisterComponent();
		Row->AddInstanceComponent(Chairs);
		for (const FVector& At : { FVector(600.f, 0.f, 82.f), FVector(600.f, 18.f, 82.f) }) { Chairs->AddInstance(FTransform(At + FVector(SoccerPitch::HalfLength, 0.f, 0.f)), true); }
		const int32 Sat = ASoccerCrowdSection::ClipFor(ECrowdMood::Idle, 0);
		Bowl->SetCustomDataValue(0, 3, float(Sat == 0), false); // the map saved another idle
		ASoccerCrowdManager* Manager = World.GetTestWorld()->SpawnActorDeferred<ASoccerCrowdManager>(ASoccerCrowdManager::StaticClass(), FTransform::Identity);
		Manager->EmptySeats = 0.f;
		Manager->FinishSpawning(FTransform::Identity);
		TestEqual(TEXT("One fan on each seat"), Manager->NumFans(), 3);
		TestTrue(TEXT("The map's own fans and chairs are put away"), !Bowl->IsVisible() && !Chairs->IsVisible());
		// the man behind the +X goal, and the one behind the -X goal
		UHierarchicalInstancedStaticMeshComponent* Folk[2] = {};
		int32 At[2] = {}, Salt[2] = {};
		for (int32 Person = 0; Person < Manager->GetPeople().Num(); ++Person)
		{
			for (int32 Fan = 0; Fan < Manager->GetPeople()[Person]->GetInstanceCount(); ++Fan)
			{
				FTransform Seat;
				Manager->GetPeople()[Person]->GetInstanceTransform(Fan, Seat, true);
				const int32 End = Seat.GetLocation().X > 0.f ? 0 : 1;
				Folk[End] = Manager->GetPeople()[Person];
				At[End] = Fan;
				Salt[End] = ASoccerCrowdManager::SaltOf(Person, Fan);
			}
		}
		if (!TestTrue(TEXT("Both ends have a fan"), Folk[0] && Folk[1])) { break; }
		for (const UHierarchicalInstancedStaticMeshComponent* Person : Manager->GetPeople())
		{
			int32 Here = 0;
			for (int32 Fan = 0; Fan < Person->GetInstanceCount(); ++Fan)
			{
				FTransform Seat;
				Person->GetInstanceTransform(Fan, Seat, true);
				Here += Seat.GetLocation().X > 0.f;
			}
			TestTrue(TEXT("Nobody sits next to his double"), Here <= 1);
		}
		const auto Value = [&](int32 End, int32 Channel) { return Folk[End]->PerInstanceSMCustomData[At[End] * ASoccerCrowdSection::CustomFloats + Channel]; };
		const auto Data = [&](int32 Channel, int32 End = 0) { return int32(Value(End, Channel)); };
		TestTrue(TEXT("A Cat fan sits behind the +X goal"), Data(4) <= 1);
		TestTrue(TEXT("A Duck fan sits behind the -X goal"), Data(4, 1) >= 2);
		TestEqual(TEXT("He opens in the idle the code picks, not the one saved in the map"), Data(3), ASoccerCrowdSection::ClipFor(ECrowdMood::Idle, Salt[0]));
		TestEqual(TEXT("So is the bowl"), Folk[0]->bHiddenInGame != 0, On == 0);
		ASoccerGameState* GS = World.GetTestWorld()->GetGameState<ASoccerGameState>();
		if (!TestNotNull(TEXT("a match state"), GS)) { break; }
		GS->OnMatchEvent.Broadcast(EMatchEvent::Goal, FVector(SoccerPitch::HalfLength, 0.f, 50.f));
		TestEqual(TEXT("Cat goal: the Cat end stands up and cheers"), Data(3), ASoccerCrowdSection::ClipFor(ECrowdMood::Cheer, Salt[0]) + ASoccerCrowdSection::FromOtherPosture);
		TestEqual(TEXT("they come out of the clip they were in"), Data(2), ASoccerCrowdSection::ClipFor(ECrowdMood::Idle, Salt[0]));
		TestTrue(TEXT("within a second"), FMath::IsWithin(Value(0, 1), World.GetTestWorld()->GetTimeSeconds(), World.GetTestWorld()->GetTimeSeconds() + 1.f));
		TestEqual(TEXT("Cat goal: the Duck end boos"), Data(3, 1) % ASoccerCrowdSection::FromOtherPosture, ASoccerCrowdSection::ClipFor(ECrowdMood::Boo, Salt[1]));
		// The whistle comes while he waits to jump up: he never left his seat, so he does not sit down either.
		ASoccerCrowdSection::React(*Folk[0], At[0], Salt[0], ECrowdMood::Idle);
		TestEqual(TEXT("A cheer called off in time leaves him seated"), Data(3), ASoccerCrowdSection::ClipFor(ECrowdMood::Idle, Salt[0]));
		ASoccerCrowdSection::React(*Folk[0], At[0], Salt[0], ECrowdMood::Cheer);
		const float Up = Value(0, 1);
		while (World.GetTestWorld()->GetTimeSeconds() < Up + 0.1f) { World.TickTestWorld(0.1f); }
		ASoccerCrowdSection::React(*Folk[0], At[0], Salt[0], ECrowdMood::Idle);
		TestTrue(TEXT("Called off half way up, he stands up before he sits down"), Value(0, 1) >= Up + ASoccerCrowdSection::StandUpSeconds - 0.001f);
		ASoccerCrowdSection::React(*Folk[0], At[0], Salt[0], ECrowdMood::Cheer);
		for (float Time = 0.f; Time < Manager->GoalHoldSeconds + 0.3f; Time += 0.1f) { World.TickTestWorld(0.1f); }
		TestFalse(TEXT("and later they sit again"), ASoccerCrowdSection::IsStanding(Data(3)));
	}
	TestEqual(TEXT("The game is played with a crowd"), Before, 1);
	for (const TCHAR* Name : { TEXT("SW_CrowdCalm"), TEXT("SW_CrowdAttack") })
	{
		const USoundWave* Wave = LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Audio/Waves/%s.%s"), Name, Name));
		TestTrue(FString::Printf(TEXT("%s goes on for ever, in stereo"), Name), Wave && Wave->bLooping && Wave->NumChannels == 2);
	}
	Switch->SetWithCurrentPriority(Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSunTest, "SoccerGame.Camera.Sun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The map has a moon for night matches as well: it must never be taken for the sun.
bool FSoccerSunTest::RunTest(const FString& Parameters)
{
	for (const bool bMoonFirst : { true, false })
	{
		FTestWorldWrapper World;
		if (!TestTrue(TEXT("world"), World.CreateTestWorld(EWorldType::Game))) { return false; }
		ADirectionalLight* Lights[2] = { World.GetTestWorld()->SpawnActor<ADirectionalLight>(), World.GetTestWorld()->SpawnActor<ADirectionalLight>() };
		ADirectionalLight* Moon = Lights[bMoonFirst ? 0 : 1];
		ADirectionalLight* Sun = Lights[bMoonFirst ? 1 : 0];
		for (ADirectionalLight* Light : Lights) { Light->SetMobility(EComponentMobility::Movable); }
		Moon->GetLightComponent()->SetIntensity(0.f);
		Sun->GetLightComponent()->SetIntensity(3.f);
		for (int32 Match = 0; Match < 2; ++Match) // a rematch applies the light again
		{
			TestTrue(TEXT("the level has a sun"), FSoccerLook().Apply(World.GetTestWorld()));
			TestTrue(TEXT("it is the sun"), FSoccerLook::FindSun(World.GetTestWorld()) == Sun);
			TestEqual(TEXT("it got the light"), Sun->GetLightComponent()->Intensity, FSoccerLook().Sun);
			TestEqual(TEXT("the moon stays dark"), Moon->GetLightComponent()->Intensity, 0.f);
		}
	}
	return true;
}
#endif
