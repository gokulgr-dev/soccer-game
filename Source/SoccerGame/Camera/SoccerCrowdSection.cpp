#include "Camera/SoccerCrowdSection.h"
#include "Camera/SoccerCrowdManager.h"
#include "AI/SoccerFormation.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerCrowdSection, Log, All);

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
	Clips.Reset();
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
		Clips.Add(Clip);
	}
	Fans->MarkRenderStateDirty();
	Current = ECrowdMood::Idle;
}

void ASoccerCrowdSection::ApplyMood(ECrowdMood Mood)
{
	if (!Fans || Fans->GetInstanceCount() != Salts.Num())
	{
		return;
	}
	Current = Mood;
	const float Time = Now(GetWorld());
	for (int32 I = 0; I < Salts.Num(); ++I)
	{
		const int32 Next = ClipFor(Mood, Salts[I]);
		const float Change = Time + Hash01(Salts[I], 8) * ReactSpread;
		Fans->SetCustomDataValue(I, 1, Change, false);
		Fans->SetCustomDataValue(I, 2, Clips[I], false);
		Fans->SetCustomDataValue(I, 3, static_cast<float>(Next), false);
		Clips[I] = Next;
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

// Soccer.CrowdMood <North|South|East|West|All> <Idle|Cheer|Boo|Taunted>: sets the mood straight on the sections (debug and screenshots).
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
		for (TActorIterator<ASoccerCrowdSection> It(World); It; ++It)
		{
			if (bAll || static_cast<int64>(It->Stand) == StandValue)
			{
				It->ApplyMood(static_cast<ECrowdMood>(MoodValue));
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
				for (TActorIterator<ASoccerCrowdSection> It(World); It; ++It) { It->ApplyMood(It->Stand == Shot.Stand ? Shot.Mood : ECrowdMood::Idle); }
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
	}));
