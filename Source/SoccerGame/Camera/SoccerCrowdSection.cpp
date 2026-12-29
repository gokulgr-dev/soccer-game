#include "Camera/SoccerCrowdSection.h"
#include "Camera/SoccerCrowdManager.h"
#include "AI/SoccerFormation.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "Containers/Ticker.h"
#include "Math/UnrealMathUtility.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerCrowdSection, Log, All);

FSoccerSectionMood ASoccerCrowdSection::OnAnyMood;

namespace
{
	constexpr int32 CustomFloats = 6;
	constexpr int32 Tiers = 7;
	constexpr float StepRise = 40.f;
	constexpr float FirstStepTop = 50.f;     // top of tier 0 above the pitch (Tools/ue_build_match_art.py)
	constexpr float ReactSpread = 0.6f;      // fans start a new clip up to this many seconds apart

	/** Deterministic 0..1 from a seat's salt, so the crowd looks the same on every run. */
	float Hash01(int32 Value, int32 Channel)
	{
		uint32 H = static_cast<uint32>(Value) * 2654435761u + static_cast<uint32>(Channel) * 40503u + 0x9E3779B9u;
		H ^= H >> 15; H *= 2246822519u; H ^= H >> 13;
		return (H & 0xFFFFu) / 65535.f;
	}

	float Now(const UWorld* World) { return World ? World->GetTimeSeconds() : 0.f; }
}

ASoccerCrowdSection::ASoccerCrowdSection()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Fans = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("Fans"));
	Fans->SetupAttachment(Root);
	Fans->SetMobility(EComponentMobility::Movable); // custom data changes with the crowd mood
	Fans->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Fans->SetCastShadow(false);
	Fans->NumCustomDataFloats = CustomFloats;
	Fans->bDisableCollision = true;
}

int32 ASoccerCrowdSection::ClipFor(ECrowdMood Mood, int32 Salt)
{
	const float R = Hash01(Salt, 7);
	switch (Mood)
	{
	case ECrowdMood::Cheer:   return R < 0.6f ? Clap : (R < 0.8f ? CheerA : CheerB);
	case ECrowdMood::Boo:     return Boo;
	case ECrowdMood::Taunted: return R < 0.5f ? CheerA : CheerB;
	default:                  return R < 0.55f ? IdleA : IdleB;
	}
}

void ASoccerCrowdSection::BuildSeats(EStand InStand, TArray<FCrowdSeat>& Out)
{
	Out.Reset();
	const bool bLong = InStand == EStand::North || InStand == EStand::South;   // along the touchline
	const int32 PerTier = bLong ? 34 : 20;
	for (int32 Tier = 0; Tier < Tiers; ++Tier)
	{
		const float Z = FirstStepTop + Tier * StepRise;
		for (int32 I = 0; I < PerTier; ++I)
		{
			FCrowdSeat Seat;
			Seat.Salt = I + Tier * 101 + static_cast<int32>(InStand) * 1009;
			FVector Facing;
			if (bLong)
			{
				const float Y = SoccerPitch::HalfWidth + 300.f + Tier * 80.f - 15.f;
				const float Sign = InStand == EStand::North ? 1.f : -1.f;
				Seat.Location = FVector(-3300.f + I * 200.f, Sign * Y, Z);
				Facing = FVector(0.f, -Sign, 0.f);
				Seat.Team = (I + Tier) % 4;
			}
			else
			{
				const float X = SoccerPitch::HalfLength + 540.f + Tier * 80.f - 15.f;
				const float Sign = InStand == EStand::East ? 1.f : -1.f;
				Seat.Location = FVector(Sign * X, -1900.f + I * 200.f, Z);
				Facing = FVector(-Sign, 0.f, 0.f);
				// East is the Cats' end (red/white), West the Ducks' (green/brown)
				Seat.Team = (InStand == EStand::East ? 0 : 2) + ((I + Tier) % 2);
			}
			Seat.Yaw = Facing.Rotation().Yaw;
			Out.Add(Seat);
		}
	}
}

int32 ASoccerCrowdSection::NumFans() const
{
	return Fans ? Fans->GetInstanceCount() : 0;
}

void ASoccerCrowdSection::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Rebuild();
}

void ASoccerCrowdSection::Rebuild()
{
	if (!Fans)
	{
		return;
	}
	Fans->ClearInstances();
	Salts.Reset();
	if (!FanMesh)
	{
		UE_LOG(LogSoccerCrowdSection, Warning, TEXT("%s has no FanMesh, so the stand is empty"), *GetName());
		return;
	}
	Fans->SetStaticMesh(FanMesh);
	if (FanMaterial)
	{
		Fans->SetMaterial(0, FanMaterial);
	}
	Fans->SetCullDistances(0, static_cast<int32>(CullDistance));
	TArray<FCrowdSeat> Seats;
	BuildSeats(Stand, Seats);
	TArray<FTransform> Transforms;
	for (const FCrowdSeat& Seat : Seats)
	{
		const float Jitter = (Hash01(Seat.Salt, 1) - 0.5f) * 8.f;
		const FVector Offset((Hash01(Seat.Salt, 2) - 0.5f) * 14.f, (Hash01(Seat.Salt, 3) - 0.5f) * 14.f, 0.f);
		const float Scale = 0.94f + Hash01(Seat.Salt, 4) * 0.12f;
		Transforms.Add(FTransform(FRotator(0.f, Seat.Yaw + MeshYawOffset + Jitter, 0.f), Seat.Location + Offset, FVector(Scale)));
	}
	Fans->AddInstances(Transforms, false, true);
	for (int32 I = 0; I < Seats.Num(); ++I)
	{
		const FCrowdSeat& Seat = Seats[I];
		const int32 Clip = ClipFor(ECrowdMood::Idle, Seat.Salt);
		const int32 Look = FMath::FloorToInt(Hash01(Seat.Salt, 5) * 16.f) % 16;
		const float Data[CustomFloats] = { Hash01(Seat.Salt, 6) * 3.f, -100.f, static_cast<float>(Clip), static_cast<float>(Clip),
			static_cast<float>(Seat.Team), static_cast<float>(Look) };
		Fans->SetCustomData(I, MakeArrayView(Data, CustomFloats), false);
		Salts.Add(Seat.Salt);
	}
	Fans->MarkRenderStateDirty();
	Current = ECrowdMood::Idle;
}

void ASoccerCrowdSection::React(UInstancedStaticMeshComponent& Crowd, int32 Fan, int32 Salt, ECrowdMood Mood)
{
	const float Before = Crowd.PerInstanceSMCustomData[Fan * CustomFloats + 3];
	Crowd.SetCustomDataValue(Fan, 1, Now(Crowd.GetWorld()) + Hash01(Salt, 8) * ReactSpread, false);
	Crowd.SetCustomDataValue(Fan, 2, Before, false);
	Crowd.SetCustomDataValue(Fan, 3, static_cast<float>(ClipFor(Mood, Salt)), false);
}

void ASoccerCrowdSection::ApplyMood(ECrowdMood Mood)
{
	if (!Fans || Fans->GetInstanceCount() != Salts.Num())
	{
		return;
	}
	Current = Mood;
	for (int32 I = 0; I < Salts.Num(); ++I)
	{
		React(*Fans, I, Salts[I], Mood);
	}
	Fans->MarkRenderStateDirty();
}

void ASoccerCrowdSection::HandleMood(EStand InStand, ECrowdMood Mood)
{
	if (InStand == Stand)
	{
		UE_LOG(LogSoccerCrowdSection, Display, TEXT("%s follows the crowd manager: %s"), *GetName(), *UEnum::GetValueAsString(Mood));
		ApplyMood(Mood);
	}
}

void ASoccerCrowdSection::BeginPlay()
{
	Super::BeginPlay();
	if (!ASoccerCrowdManager::IsCrowdEnabled())
	{
		SetActorHiddenInGame(true);
		return;
	}
	if (Salts.Num() == 0)
	{
		Rebuild();
	}
	TryBind();
}

void ASoccerCrowdSection::TryBind()
{
	UWorld* World = GetWorld();
	for (TActorIterator<ASoccerCrowdManager> It(World); It; ++It)
	{
		BoundManager = *It;
		It->OnCrowdMood.AddDynamic(this, &ASoccerCrowdSection::HandleMood);
		ApplyMood(It->GetMood(Stand));
		return;
	}
	// The GameMode spawns the manager, so it may not exist yet.
	World->GetTimerManager().SetTimer(BindTimer, this, &ASoccerCrowdSection::TryBind, 0.25f, false);
}

void ASoccerCrowdSection::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ASoccerCrowdManager* Manager = BoundManager.Get())
	{
		Manager->OnCrowdMood.RemoveDynamic(this, &ASoccerCrowdSection::HandleMood);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindTimer);
	}
	Super::EndPlay(Reason);
}

// The manager sets the bowl's fans and tells every section.
static void SetMood(UWorld* World, EStand Stand, ECrowdMood Mood)
{
	for (TActorIterator<ASoccerCrowdManager> It(World); It; ++It) { It->SetMood(Stand, Mood); }
}

// Soccer.CrowdMood <North|South|East|West|All> <Idle|Cheer|Boo|Taunted>: sets the mood of a stand (debug and screenshots).
static FAutoConsoleCommandWithWorldAndArgs GCrowdMoodCommand(
	TEXT("Soccer.CrowdMood"), TEXT("Soccer.CrowdMood <North|South|East|West|All> <Idle|Cheer|Boo|Taunted>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 2 || !World) { return; }
		const UEnum* StandEnum = StaticEnum<EStand>();
		const UEnum* MoodEnum = StaticEnum<ECrowdMood>();
		const int64 MoodValue = MoodEnum->GetValueByNameString(Args[1]);
		if (MoodValue == INDEX_NONE) { return; }
		const bool bAll = Args[0].Equals(TEXT("All"), ESearchCase::IgnoreCase);
		const int64 StandValue = bAll ? 0 : StandEnum->GetValueByNameString(Args[0]);
		if (!bAll && StandValue == INDEX_NONE) { return; }
		for (EStand Stand : TEnumRange<EStand>())
		{
			if (bAll || static_cast<int64>(Stand) == StandValue)
			{
				SetMood(World, Stand, static_cast<ECrowdMood>(MoodValue));
			}
		}
	}));

// Soccer.CrowdShots: a scripted tour for review without a person. Cameras close to and far from each stand, with idle, cheer, boo and
// taunted moods, one screenshot each in Saved/Screenshots (CROWD_*). Run with -game -ExecCmds="Soccer.CrowdShots".
static FAutoConsoleCommandWithWorld GCrowdShotsCommand(
	TEXT("Soccer.CrowdShots"), TEXT("Take review screenshots of each crowd mood"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC) { return; }
		struct FShot { EStand Stand; ECrowdMood Mood; bool bClose; const TCHAR* Name; float At; };
		static const FShot Shots[] = {
			{ EStand::North, ECrowdMood::Idle,    true,  TEXT("north_idle_close"),   1.5f },
			{ EStand::North, ECrowdMood::Cheer,   true,  TEXT("north_cheer_close"),  5.0f },
			{ EStand::North, ECrowdMood::Boo,     true,  TEXT("north_boo_close"),    8.5f },
			{ EStand::North, ECrowdMood::Taunted, true,  TEXT("north_taunt_close"), 12.0f },
			{ EStand::East,  ECrowdMood::Idle,    false, TEXT("east_idle_wide"),    15.5f },
			{ EStand::West,  ECrowdMood::Cheer,   false, TEXT("west_cheer_wide"),   19.0f },
			{ EStand::South, ECrowdMood::Idle,    true,  TEXT("south_idle_close"),  22.5f },
		};
		FTimerHandle QuitHandle;
		World->GetTimerManager().SetTimer(QuitHandle, FTimerDelegate::CreateWeakLambda(PC, []() { FPlatformMisc::RequestExit(false); }), 27.f, false);
		ACameraActor* Cam = World->SpawnActor<ACameraActor>();
		for (const FShot& Shot : Shots)
		{
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(PC, [World, PC, Cam, Shot]()
			{
				for (EStand Stand : TEnumRange<EStand>()) { SetMood(World, Stand, Stand == Shot.Stand ? Shot.Mood : ECrowdMood::Idle); }
				TArray<FCrowdSeat> Seats;
				ASoccerCrowdSection::BuildSeats(Shot.Stand, Seats);
				const FCrowdSeat& Seat = Seats[Seats.Num() / 2 + 3];
				const FVector Face = FRotator(0.f, Seat.Yaw, 0.f).Vector();
				const FVector Target = Seat.Location + FVector(0.f, 0.f, 100.f);
				const FVector From = Shot.bClose ? Target + Face * 420.f + FVector(0.f, 0.f, 60.f) : Target + Face * 2200.f + FVector(0.f, 0.f, 700.f);
				Cam->SetActorLocationAndRotation(From, (Target - From).Rotation());
				PC->SetViewTarget(Cam);
				FTimerHandle Later;
				World->GetTimerManager().SetTimer(Later, FTimerDelegate::CreateWeakLambda(PC, [Name = FString(Shot.Name)]()
				{
					FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("CROWD_%s"), *Name), false, false);
				}), 2.0f, false);
			}), Shot.At, false);
		}
	}));

// Soccer.CrowdVisible <0|1>: hides every stand so a perf run can measure the crowd's own cost (SoccerDebugPerf with and without).
static FAutoConsoleCommandWithWorldAndArgs GCrowdVisibleCommand(
	TEXT("Soccer.CrowdVisible"), TEXT("Soccer.CrowdVisible <0|1>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1 || !World) { return; }
		for (TActorIterator<ASoccerCrowdSection> It(World); It; ++It) { It->SetActorHiddenInGame(Args[0] == TEXT("0")); }
		for (TActorIterator<ASoccerCrowdManager> It(World); It; ++It) { It->ShowBowl(Args[0] != TEXT("0")); }
	}));

// Soccer.CrowdLook <x y z tx ty tz> [Mood] [Name]: one still from an arbitrary camera for review (CROWD_<Name>), then quits after 5 s.
static FAutoConsoleCommandWithWorldAndArgs GCrowdLookCommand(
	TEXT("Soccer.CrowdLook"), TEXT("Soccer.CrowdLook x y z tx ty tz [Idle|Cheer|Boo|Taunted] [Name]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC || Args.Num() < 6) { return; }
		const FVector From(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
		const FVector Target(FCString::Atof(*Args[3]), FCString::Atof(*Args[4]), FCString::Atof(*Args[5]));
		ECrowdMood Mood = ECrowdMood::Idle;
		if (Args.Num() > 6)
		{
			const int64 Value = StaticEnum<ECrowdMood>()->GetValueByNameString(Args[6]);
			if (Value != INDEX_NONE) { Mood = static_cast<ECrowdMood>(Value); }
		}
		const FString Name = Args.Num() > 7 ? Args[7] : TEXT("look");
		for (EStand Stand : TEnumRange<EStand>()) { SetMood(World, Stand, Mood); }
		ACameraActor* Cam = World->SpawnActor<ACameraActor>(From, (Target - From).Rotation());
		PC->SetViewTarget(Cam);
		FTimerHandle Shot, Quit;
		World->GetTimerManager().SetTimer(Shot, FTimerDelegate::CreateWeakLambda(PC, [Name]() { FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("CROWD_%s"), *Name), false, false); }), 2.5f, false);
		World->GetTimerManager().SetTimer(Quit, FTimerDelegate::CreateWeakLambda(PC, []() { FPlatformMisc::RequestExit(false); }), 5.f, false);
	}));

// Soccer.CrowdReel <seconds>: a review camera for the client video. Wide sweep over the pitch, with cuts to the stand that reacts when the
// crowd manager reports a real match event (cheer on a goal, boo on a foul). One frame per tick (CROWDVID_nnnnn) so run it with
// -benchmark -fps=30 and script the match with SoccerDebugMatch / SoccerDebugAIMatch / SoccerDebugBall / SoccerDebugFoul.
static FAutoConsoleCommandWithWorldAndArgs GCrowdReelCommand(
	TEXT("Soccer.CrowdReel"), TEXT("Soccer.CrowdReel <seconds> [goal seconds...]: goals at those seconds (negative = a Duck goal) through ASoccerGameMode::OnGoalScored"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC) { return; }
		struct FReel
		{
			TWeakObjectPtr<UWorld> World;
			TWeakObjectPtr<ACameraActor> Cam;
			float Start = 0.f, Length = 60.f, StandSince = -100.f, StandHold = 0.f;
			EStand Stand = EStand::North;
			int32 Frame = 0;
		};
		TSharedRef<FReel> Reel = MakeShared<FReel>();
		Reel->World = World;
		Reel->Length = Args.Num() ? FCString::Atof(*Args[0]) : 60.f;
		Reel->Start = World->GetTimeSeconds();
		Reel->Cam = World->SpawnActor<ACameraActor>();
		Reel->Cam->GetCameraComponent()->SetFieldOfView(58.f);
		PC->SetViewTarget(Reel->Cam.Get());
		for (int32 I = 1; I < Args.Num(); ++I)
		{
			FTimerHandle Goal;
			const float GoalAt = FCString::Atof(*Args[I]);
			const bool bDuck = GoalAt < 0.f;
			World->GetTimerManager().SetTimer(Goal, FTimerDelegate::CreateWeakLambda(PC, [World, bDuck]()
			{
				ASoccerGameMode* GM = World->GetAuthGameMode<ASoccerGameMode>();
				ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
				if (!GM || !GS) { return; }
				GS->SetMatchPhase(EMatchPhase::Playing); // OnGoalScored ignores goals outside play
				GM->OnGoalScored(bDuck ? ETeam::Duck : ETeam::Cat, FVector(bDuck ? -SoccerPitch::HalfLength : SoccerPitch::HalfLength, 0.f, 50.f));
			}), FMath::Abs(GoalAt), false);
		}
		// open on the north stand sitting idle, then pull back to the wide sweep
		Reel->StandSince = Reel->Start; Reel->StandHold = 6.f; Reel->Stand = EStand::North;
		ASoccerCrowdSection::OnAnyMood.AddWeakLambda(PC, [Reel](EStand InStand, ECrowdMood Mood)
		{
			UWorld* W = Reel->World.Get();
			if (!W || (Mood != ECrowdMood::Cheer && Mood != ECrowdMood::Boo)) { return; }
			const float Now = W->GetTimeSeconds();
			const float Free = Reel->StandSince + Reel->StandHold + 1.f; // one reaction shot at a time
			if (Now < Free || (Mood == ECrowdMood::Boo && Now < Free + 8.f)) { return; } // AI fouls boo often: keep the goal cheer for the cut
			Reel->Stand = InStand; Reel->StandSince = Now; Reel->StandHold = Mood == ECrowdMood::Cheer ? 6.5f : 5.f;
		});
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Reel, PCWeak = TWeakObjectPtr<APlayerController>(PC)](float)
		{
			UWorld* W = Reel->World.Get();
			ACameraActor* Cam = Reel->Cam.Get();
			if (!W || !Cam || !PCWeak.IsValid()) { return false; }
			const float T = W->GetTimeSeconds() - Reel->Start;
			if (T >= Reel->Length) { FPlatformMisc::RequestExit(false); return false; }
			const float InStand = W->GetTimeSeconds() - Reel->StandSince;
			FVector From, Target;
			if (InStand < Reel->StandHold)
			{
				TArray<FCrowdSeat> Seats;
				ASoccerCrowdSection::BuildSeats(Reel->Stand, Seats);
				const FCrowdSeat& Seat = Seats[Seats.Num() / 2 + 3];
				const FVector Face = FRotator(0.f, Seat.Yaw, 0.f).Vector();
				const float Dolly = 620.f - 40.f * InStand;
				if (PCWeak->GetViewTarget() != Cam) { PCWeak->SetViewTarget(Cam); } // a reaction shot outranks the game's own goal cameras
				Target = Seat.Location + FVector(0.f, 0.f, 120.f);
				const FVector Side = FVector::CrossProduct(Face, FVector::UpVector);
				From = Target + Face * Dolly + Side * (-120.f + 30.f * InStand) + FVector(0.f, 0.f, 70.f);
			}
			else
			{
				const float A = 0.5f + 0.5f * FMath::Sin(T * 0.22f);
				From = FMath::Lerp(FVector(-2000.f, -3100.f, 950.f), FVector(2000.f, -3000.f, 800.f), A);
				Target = FVector(0.f, 900.f, 260.f);
			}
			Cam->SetActorLocationAndRotation(From, (Target - From).Rotation());
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("CROWDVID_%05d"), Reel->Frame++), false, false);
			return true;
		}));
	}));
