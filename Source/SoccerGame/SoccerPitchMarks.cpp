#include "SoccerPitchMarks.h"
#include "AI/SoccerFormation.h"
#include "SoccerCharacter.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"

USoccerPitchMarksComponent::USoccerPitchMarksComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void USoccerPitchMarksComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!FootprintMaterial)
	{
		FootprintMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Environments/Pitch/M_Footprint.M_Footprint"));
	}
	Pool.Reserve(MaxFootprints);
	FootprintAge.Reserve(MaxFootprints);
}

void USoccerPitchMarksComponent::PlaceFootprint(const FVector& At, float Yaw, float Scale)
{
	if (!FootprintMaterial || !GetWorld()) { return; }
	const FVector Size(32.f, 28.f * Scale, 28.f * Scale);
	const FRotator Face(-90.f, Yaw + FMath::FRandRange(-18.f, 18.f), 0.f);
	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), FootprintMaterial, Size, FVector(At.X, At.Y, 2.f), Face, FadeSeconds);
	if (!Decal) { return; }
	Pool.Add(Decal);
	FootprintAge.Add(FadeSeconds);
	while (Pool.Num() > MaxFootprints)
	{
		if (Pool[0]) { Pool[0]->DestroyComponent(); }
		Pool.RemoveAt(0);
		FootprintAge.RemoveAt(0);
	}
}

void USoccerPitchMarksComponent::Track(ASoccerCharacter* Player, float DeltaTime)
{
	if (!Player || Player->bIsReferee) { return; }
	const FVector At = Player->GetActorLocation();
	if (FMath::Abs(At.X) > SoccerPitch::HalfLength || FMath::Abs(At.Y) > SoccerPitch::HalfWidth) { return; }
	const float Speed = Player->GetVelocity().Size2D();
	if (Speed < MinSpeed) { return; }
	float& Since = SinceStep.FindOrAdd(Player);
	Since += DeltaTime * Speed;
	if (Since < StepSpacing) { return; }
	Since = 0.f;
	const float Yaw = Player->GetVelocity().Rotation().Yaw;
	PlaceFootprint(At, Yaw, FMath::GetMappedRangeValueClamped(FVector2D(MinSpeed, 600.f), FVector2D(0.85f, 1.15f), Speed));
}

void USoccerPitchMarksComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UWorld* World = GetWorld();
	if (!World) { return; }
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
	{
		Track(*It, DeltaTime);
	}
	for (int32 i = Pool.Num() - 1; i >= 0; --i)
	{
		if (!Pool[i]) { Pool.RemoveAt(i); FootprintAge.RemoveAt(i); continue; }
		FootprintAge[i] -= DeltaTime;
		if (FootprintAge[i] <= 0.f)
		{
			Pool[i]->DestroyComponent();
			Pool.RemoveAt(i);
			FootprintAge.RemoveAt(i);
		}
	}
}