#include "SoccerTurf.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Replay/SoccerReplay.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 MostBits = 600; // the slides of the last seconds, which a replay may still show
	constexpr float Fall = 620.f;   // cm/s^2: the air holds a blade of grass up
	constexpr float Lying = 1.f;    // cm: it comes down on the grass
}

FTransform SoccerTurf::GetBit(const FBit& Bit, float Now)
{
	const float Age = Now - Bit.Born;
	if (Age < 0.f || Age >= Bit.Life)
	{
		return FTransform(FQuat::Identity, Bit.From, FVector::ZeroVector);
	}
	// Up and down again, and then it lies there until it is gone.
	const float Lands = (Bit.Speed.Z + FMath::Sqrt(FMath::Square(Bit.Speed.Z) + 2.f * Fall * FMath::Max(Bit.From.Z - Lying, 0.f))) / Fall;
	const float T = FMath::Min(Age, Lands);
	const FVector At = Bit.From + Bit.Speed * T - FVector(0.f, 0.f, 0.5f * Fall * T * T);
	const float Left = FMath::Clamp((Bit.Life - Age) / 0.25f, 0.f, 1.f);
	return FTransform(FQuat(Bit.Axis, FMath::DegreesToRadians(Bit.Spin * T)), At, FVector(0.055f, 0.012f, 1.f) * Bit.Size * Left); // of the engine's plane of one metre
}

ASoccerTurf::ASoccerTurf()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	Blades = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Blades"));
	SetRootComponent(Blades);
	Blades->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Blades->SetCastShadow(false);
	Blades->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Grass(TEXT("/Game/Effects/M_TurfBit.M_TurfBit")); // Tools/ue_turf_setup.py
	Blades->SetStaticMesh(Plane.Object);
	Blades->SetMaterial(0, Grass.Object);
}

void ASoccerTurf::BeginPlay()
{
	Super::BeginPlay();
	Random.Initialize(7);
	Bits.SetNum(MostBits);
	Placed.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), MostBits);
	Blades->AddInstances(Placed, false);
}

void ASoccerTurf::Throw(int32 Count, const FVector& At, const FVector& Speed)
{
	const float Now = GetWorld()->GetTimeSeconds();
	for (int32 i = 0; i < Count && Bits.Num(); ++i)
	{
		SoccerTurf::FBit& Bit = Bits[Next];
		Next = (Next + 1) % Bits.Num();
		Bit.Born = Now;
		Bit.Life = Random.FRandRange(0.7f, 1.3f);
		Bit.Size = Random.FRandRange(0.6f, 1.4f);
		Bit.From = FVector(At.X + Random.FRandRange(-22.f, 22.f), At.Y + Random.FRandRange(-22.f, 22.f), 2.f);
		Bit.Speed = Speed * Random.FRandRange(0.3f, 0.9f) + FVector(Random.FRandRange(-90.f, 90.f), Random.FRandRange(-90.f, 90.f), Random.FRandRange(60.f, 260.f));
		Bit.Axis = Random.GetUnitVector();
		Bit.Spin = Random.FRandRange(-900.f, 900.f);
	}
}

void ASoccerTurf::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const USoccerReplayComponent* Replay = Mode ? Mode->Replay : nullptr;
	if (!Replay || !Replay->IsPlaying())
	{
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			const USkeletalMeshComponent* Body = It->GetBodyMesh();
			const FVector Speed = It->GetVelocity() * FVector(1.f, 1.f, 0.f);
			if (!Body || !It->SlideTackleMontage || It->GetCurrentMontage() != It->SlideTackleMontage || Speed.Size() < 120.f) { continue; }
			// He is down, and not still on his way there.
			if (Body->GetBoneLocation(TEXT("pelvis")).Z - It->GetActorLocation().Z > -45.f) { continue; }
			Owed += Rate * DeltaSeconds * FMath::Min(Speed.Size() / 400.f, 1.f);
			const int32 Count = FMath::FloorToInt(Owed);
			Owed -= Count;
			const FVector Left = Body->GetBoneLocation(TEXT("ball_l")), Right = Body->GetBoneLocation(TEXT("ball_r"));
			Throw(Count, Left.Z < Right.Z ? Left : Right, Speed);
		}
	}
	const float Shown = Replay ? Replay->GetShownTime() : -1.f, Now = Shown >= 0.f ? Shown : GetWorld()->GetTimeSeconds();
	const int32 Before = Flying;
	Flying = 0;
	for (int32 i = 0; i < Bits.Num(); ++i)
	{
		Placed[i] = SoccerTurf::GetBit(Bits[i], Now);
		Flying += Placed[i].GetScale3D().X > 0.f;
	}
	if (Flying || Before)
	{
		Blades->BatchUpdateInstancesTransforms(0, Placed, true, true, true);
	}
}
