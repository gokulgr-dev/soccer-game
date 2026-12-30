#include "Camera/SoccerCrowdManager.h"
#include "Camera/SoccerCrowdSection.h"
#include "AI/SoccerFormation.h"
#include "SoccerBall.h"
#include "SoccerGameState.h"
#include "Components/AudioComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerCrowd, Log, All);

static TAutoConsoleVariable<int32> CVarSoccerCrowd(TEXT("Soccer.Crowd"), 1,
	TEXT("1 = fans in the stands and crowd sound, 0 = neither. Read when a match starts."));

ASoccerCrowdManager::ASoccerCrowdManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // only with fans to turn their heads
	static ConstructorHelpers::FObjectFinder<USoundClass> Crowd(TEXT("/Game/Audio/Mix/SC_Crowd.SC_Crowd"));
	CrowdSoundClass = Crowd.Object;
	static ConstructorHelpers::FObjectFinder<USoundBase> AttackWave(TEXT("/Game/Audio/Waves/SW_CrowdAttack.SW_CrowdAttack"));
	AttackSound = AttackWave.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Dude(TEXT("/Game/Crowd/Dude/SM_DudeFan.SM_DudeFan"));
	FanMesh = Dude.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Moving(TEXT("/Game/Gameplay/Crowd/M_CrowdFan.M_CrowdFan"));
	FanMaterial = Moving.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Shell(TEXT("/Game/Gameplay/Crowd/SM_FanSeat.SM_FanSeat"));
	SeatMesh = Shell.Object;
	// The cast of Tools/crowd_people.py
	for (const TCHAR* Name : { TEXT("Quiff"), TEXT("Crop"), TEXT("CapMan"), TEXT("Beard"), TEXT("LongHair"), TEXT("Ponytail"),
		TEXT("BaldMan"), TEXT("Beanie"), TEXT("Curly"), TEXT("WomanCap"), TEXT("ScarfMan"), TEXT("Bob") })
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> Person(*FString::Printf(TEXT("/Game/Gameplay/Crowd/SM_Fan_%s.SM_Fan_%s"), Name, Name));
		if (Person.Succeeded()) { Folk.Add(Person.Object); }
	}
}

bool ASoccerCrowdManager::IsCrowdEnabled()
{
	return CVarSoccerCrowd.GetValueOnGameThread() != 0;
}

float ASoccerCrowdManager::Excitement(const FVector& BallAt)
{
	const float ToGoal = FVector2D(SoccerPitch::HalfLength - FMath::Abs(BallAt.X), BallAt.Y).Size();
	return FMath::GetMappedRangeValueClamped(FVector2f(2200.f, 700.f), FVector2f(0.f, 1.f), ToGoal);
}

EStand ASoccerCrowdManager::NearestStand(const FVector& Location)
{
	// Distance to each pitch edge, scaled by the pitch size so the long and short sides compare fairly.
	const float ToEast = (SoccerPitch::HalfLength - Location.X) / SoccerPitch::HalfLength;
	const float ToWest = (SoccerPitch::HalfLength + Location.X) / SoccerPitch::HalfLength;
	const float ToNorth = (SoccerPitch::HalfWidth - Location.Y) / SoccerPitch::HalfWidth;
	const float ToSouth = (SoccerPitch::HalfWidth + Location.Y) / SoccerPitch::HalfWidth;
	const float Best = FMath::Min(FMath::Min(ToEast, ToWest), FMath::Min(ToNorth, ToSouth));
	if (Best == ToEast) { return EStand::East; }
	if (Best == ToWest) { return EStand::West; }
	return Best == ToNorth ? EStand::North : EStand::South;
}

bool ASoccerCrowdManager::StandTeam(EStand Stand, ETeam& OutTeam)
{
	if (Stand == EStand::East) { OutTeam = ETeam::Cat; return true; }
	if (Stand == EStand::West) { OutTeam = ETeam::Duck; return true; }
	return false;
}

void ASoccerCrowdManager::ComputeMoods(EMatchEvent Event, const FVector& Location, bool bSidesSwapped, ECrowdMood (&Out)[4])
{
	for (ECrowdMood& M : Out) { M = ECrowdMood::Idle; }
	const EStand Near = NearestStand(Location);
	switch (Event)
	{
	case EMatchEvent::Goal:
	{
		// The ball crossed the +X or -X line; the scorer is the team attacking that end.
		const float Sign = Location.X >= 0.f ? 1.f : -1.f;
		const ETeam Scorer = ASoccerGameState::AttackSignFor(ETeam::Cat, bSidesSwapped) == Sign ? ETeam::Cat : ETeam::Duck;
		for (EStand Stand : TEnumRange<EStand>())
		{
			ETeam Fans;
			const bool bPartisan = StandTeam(Stand, Fans);
			Out[static_cast<int32>(Stand)] = (!bPartisan || Fans == Scorer) ? ECrowdMood::Cheer : ECrowdMood::Boo;
		}
		break;
	}
	case EMatchEvent::Foul:
	case EMatchEvent::Card:
	case EMatchEvent::BigHit:
		Out[static_cast<int32>(Near)] = ECrowdMood::Boo;
		break;
	case EMatchEvent::Taunt:
		Out[static_cast<int32>(Near)] = ECrowdMood::Taunted;
		break;
	default: // Kickoff, Whistle
		break;
	}
}

void ASoccerCrowdManager::BeginPlay()
{
	Super::BeginPlay();
	if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
	{
		GS->OnMatchEvent.AddDynamic(this, &ASoccerCrowdManager::HandleMatchEvent);
	}
	// The stadium bowl holds its fans in one instanced mesh, with no code of its own.
	for (TActorIterator<AActor> It(GetWorld()); It && !Bowl; ++It)
	{
		UHierarchicalInstancedStaticMeshComponent* Fans = It->IsA<ASoccerCrowdSection>() ? nullptr : It->FindComponentByClass<UHierarchicalInstancedStaticMeshComponent>();
		if (Fans && FanMesh && Fans->GetStaticMesh() == FanMesh && Fans->NumCustomDataFloats == 6)
		{
			Bowl = Fans;
			if (FanMaterial && SeatMesh && Folk.Num() > 0) { FillBowl(); }
			else { UE_LOG(LogSoccerCrowd, Error, TEXT("Content/Gameplay/Crowd is not complete: see Tools/blender_crowd_motion.py")); }
			ShowBowl(IsCrowdEnabled());
			UE_LOG(LogSoccerCrowd, Display, TEXT("%d fans in the bowl follow the match"), NumFans());
		}
	}
	if (IsCrowdEnabled())
	{
		if (Bowl)
		{
			SetActorTickEnabled(true);
			GetWorldTimerManager().SetTimer(FidgetTimer, this, &ASoccerCrowdManager::Fidget, 1.7f, true);
		}
		UE_CLOG(!Bowl && !TActorIterator<ASoccerCrowdSection>(GetWorld()), LogSoccerCrowd, Warning, TEXT("The crowd is on, but this level has no fans"));
		Attack = UGameplayStatics::SpawnSound2D(this, AttackSound, 0.01f, 1.f, 0.f, nullptr, false, false); // null without an audio device
		if (Attack)
		{
			GetWorldTimerManager().SetTimer(AttackTimer, this, &ASoccerCrowdManager::FollowBall, 0.1f, true);
		}
	}
	else if (CrowdSoundClass)
	{
		MuteMix = NewObject<USoundMix>(this);
		MuteMix->Duration = -1.f; // until popped
		MuteMix->FadeOutTime = 0.f; // gone at once when popped: a rematch destroys this object straight after EndPlay
		UGameplayStatics::SetSoundMixClassOverride(this, MuteMix, CrowdSoundClass, 0.f, 1.f, 0.f);
		UGameplayStatics::PushSoundMixModifier(this, MuteMix);
		UE_LOG(LogSoccerCrowd, Display, TEXT("Crowd off: fans hidden, %s muted (Soccer.Crowd 1 brings both back at the next match)"), *CrowdSoundClass->GetName());
	}
}

TArray<int32> ASoccerCrowdManager::OnePerSeat(const TArray<FVector>& Seats, float Apart)
{
	TArray<int32> Kept;
	for (int32 Seat = 0; Seat < Seats.Num(); ++Seat)
	{
		if (!Kept.ContainsByPredicate([&](int32 Other) { return FVector::DistSquared(Seats[Seat], Seats[Other]) < FMath::Square(Apart); }))
		{
			Kept.Add(Seat);
		}
	}
	return Kept;
}

TArray<FTransform> ASoccerCrowdManager::CloseGaps(const TArray<FTransform>& Seats, float Spacing)
{
	TArray<FTransform> All = Seats;
	for (const FTransform& Seat : Seats)
	{
		// the next man to his right on the same step
		const FTransform* Next = nullptr;
		float Away = 260.f;
		for (const FTransform& Other : Seats)
		{
			const FVector To = Seat.InverseTransformPositionNoScale(Other.GetLocation());
			if (To.X > 1.f && To.X < Away && FMath::Abs(To.Y) < 0.3f * To.X && FMath::Abs(To.Z) < 5.f && Seat.GetRotation().AngularDistance(Other.GetRotation()) < 0.1f)
			{
				Next = &Other;
				Away = To.X;
			}
		}
		const int32 Parts = Next ? FMath::RoundToInt(FVector::Dist(Seat.GetLocation(), Next->GetLocation()) / Spacing) : 0;
		for (int32 Part = 1; Part < Parts; ++Part)
		{
			FTransform& Between = All.Add_GetRef(Seat);
			Between.SetLocation(FMath::Lerp(Seat.GetLocation(), Next->GetLocation(), float(Part) / Parts));
			Between.SetRotation(FQuat::Slerp(Seat.GetRotation(), Next->GetRotation(), float(Part) / Parts));
		}
	}
	return All;
}

UHierarchicalInstancedStaticMeshComponent* ASoccerCrowdManager::AddRow(UStaticMesh* Mesh, int32 Floats)
{
	UHierarchicalInstancedStaticMeshComponent* Row = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
	Row->SetMobility(EComponentMobility::Movable);
	Row->SetStaticMesh(Mesh);
	Row->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Row->bDisableCollision = true;
	Row->SetCastShadow(Bowl->CastShadow);
	Row->SetNumCustomDataFloats(Floats);
	Row->RegisterComponent();
	AddInstanceComponent(Row);
	return Row;
}

int32 ASoccerCrowdManager::NumFans() const
{
	int32 Total = 0;
	for (const UHierarchicalInstancedStaticMeshComponent* Row : People) { Total += Row->GetInstanceCount(); }
	return Total;
}

void ASoccerCrowdManager::FillBowl()
{
	TArray<FTransform> Placed;
	TArray<FVector> Seats;
	for (int32 Fan = 0; Fan < Bowl->GetInstanceCount(); ++Fan)
	{
		Bowl->GetInstanceTransform(Fan, Placed.AddDefaulted_GetRef(), true);
		Seats.Add(Placed.Last().GetLocation());
	}
	TArray<FTransform> Kept;
	for (const int32 Seat : OnePerSeat(Seats, 60.f))
	{
		FTransform& At = Kept.Add_GetRef(Placed[Seat]);
		At.SetScale3D(FVector::OneVector);
		At.AddToTranslation(At.TransformVectorNoScale(FVector(0.f, -30.f, 0.f))); // the map seats them at the edge of the step, with their feet in the row in front
	}
	const TArray<FTransform> All = CloseGaps(Kept, SeatSpacing);

	for (UStaticMesh* Person : Folk) { People.Add(AddRow(Person, ASoccerCrowdSection::CustomFloats)); }
	Chairs = AddRow(SeatMesh, 2);
	TArray<TPair<FVector, int32>> Who; // which person sits where, to keep his double away from him
	for (int32 Seat = 0; Seat < All.Num(); ++Seat)
	{
		const FTransform& At = All[Seat];
		const FVector Place = At.GetLocation();
		FRandomStream Own(Seat * 7919 + 17);
		// East is the Cats' end and West the Ducks', nobody else sits there. Along the touchlines one side fades into the other.
		const float Cats = 0.5f + 0.5f * Place.X / SoccerPitch::HalfLength;
		const bool bCat = Own.FRand() < Cats;
		const int32 Chair = Chairs->AddInstance(At, true);
		Chairs->SetCustomDataValue(Chair, 0, Place.X > 0.f ? 0.f : 1.f, false);
		Chairs->SetCustomDataValue(Chair, 1, Own.FRand(), false);
		if (Own.FRand() < EmptySeats) { continue; }

		TArray<int32> Free;
		for (int32 Person = 0; Person < People.Num(); ++Person) { Free.Add(Person); }
		for (const TPair<FVector, int32>& Other : Who)
		{
			if (Free.Num() > 1 && FVector::DistSquared(Other.Key, Place) < FMath::Square(130.f)) { Free.Remove(Other.Value); }
		}
		const int32 Person = Free[Own.RandHelper(Free.Num())];
		Who.Emplace(Place, Person);

		FTransform Sits = At;
		const float Height = Own.FRandRange(0.94f, 1.04f);
		const float Girth = Height * Own.FRandRange(0.95f, 1.05f);
		Sits.SetScale3D(FVector(Girth, Girth, Height));
		Sits.ConcatenateRotation(FRotator(0.f, Own.FRandRange(-8.f, 8.f), 0.f).Quaternion());
		Sits.AddToTranslation(At.TransformVectorNoScale(FVector(Own.FRandRange(-3.f, 3.f), Own.FRandRange(-2.f, 2.f), 0.f)));
		UHierarchicalInstancedStaticMeshComponent& Row = *People[Person];
		const int32 Fan = Row.AddInstance(Sits, true);
		const int32 Team = (bCat ? 0 : 2) + (Own.FRand() < 0.35f ? 1 : 0);
		ASoccerCrowdSection::Seat(Row, Fan, SaltOf(Person, Fan), Team, Own.RandRange(0, 15));
	}

	// What the map put there: two men and two chairs to a seat, the chairs on their side.
	Bowl->SetVisibility(false);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		UHierarchicalInstancedStaticMeshComponent* Row = It->FindComponentByClass<UHierarchicalInstancedStaticMeshComponent>();
		if (Row && Row->GetStaticMesh() && Row->GetStaticMesh()->GetFName() == TEXT("SM_StadiumSeat")) { Row->SetVisibility(false); }
	}
	UE_LOG(LogSoccerCrowd, Display, TEXT("%d seats where the map had %d, %d taken"), All.Num(), Kept.Num(), NumFans());
}

void ASoccerCrowdManager::Fidget()
{
	++FidgetRound;
	for (int32 Person = 0; Person < People.Num(); ++Person)
	{
		UHierarchicalInstancedStaticMeshComponent& Row = *People[Person];
		for (int32 Fan = FMath::RandHelper(40); Fan < Row.GetInstanceCount(); Fan += 1 + FMath::RandHelper(80))
		{
			FTransform Seat;
			Row.GetInstanceTransform(Fan, Seat, true);
			if (GetMood(NearestStand(Seat.GetLocation())) == ECrowdMood::Idle)
			{
				ASoccerCrowdSection::React(Row, Fan, SaltOf(Person, Fan) + FidgetRound * 7919, ECrowdMood::Idle);
			}
		}
		Row.MarkRenderInstancesDirty();
	}
}

void ASoccerCrowdManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	BallSeen = FMath::VInterpTo(BallSeen, FindBall() ? Ball->GetActorLocation() : FVector::ZeroVector, DeltaSeconds, 3.5f); // eyes, then the head
	// From here on a fan is so small (about 100 pixels in 1080p) that the material poses him roughly: 30 m for the match camera, farther through a longer lens.
	// Doubling this costs 3.5 ms on an AMD 860M and cannot be seen.
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const float Lens = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 90.f;
	const float Far = 1700.f / FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Lens, 5.f, 150.f) * 0.5f));
	for (UHierarchicalInstancedStaticMeshComponent* Row : People) { Row->SetCustomPrimitiveDataVector4(0, FVector4(BallSeen, Far)); }
}

ASoccerBall* ASoccerCrowdManager::FindBall()
{
	if (!Ball.IsValid())
	{
		Ball = Cast<ASoccerBall>(UGameplayStatics::GetActorOfClass(this, ASoccerBall::StaticClass()));
	}
	return Ball.Get();
}

void ASoccerCrowdManager::FollowBall()
{
	const float Wanted = FindBall() ? Excitement(Ball->GetActorLocation()) : 0.f;
	AttackLevel = FMath::FInterpTo(AttackLevel, Wanted, 0.1f, Wanted > AttackLevel ? 1.5f : 0.4f); // up in a second, down over several
	Attack->SetVolumeMultiplier(FMath::Max(AttackLevel, 0.01f)); // never quite silent, so the loop is not dropped
}

void ASoccerCrowdManager::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Attack)
	{
		Attack->DestroyComponent();
	}
	if (MuteMix)
	{
		// The audio device outlives the level.
		UGameplayStatics::PopSoundMixModifier(this, MuteMix);
		UGameplayStatics::ClearSoundMixClassOverride(this, MuteMix, CrowdSoundClass, 0.f); // after the pop, so it is removed and not faded
	}
	Super::EndPlay(Reason);
}

void ASoccerCrowdManager::HandleMatchEvent(EMatchEvent Event, FVector Location)
{
	if (bIgnoreMatch) { return; }
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	ECrowdMood Wanted[4];
	ComputeMoods(Event, Location, GS && GS->bSidesSwapped, Wanted);
	bool bAnyActive = false;
	for (EStand Stand : TEnumRange<EStand>())
	{
		const ECrowdMood Mood = Wanted[static_cast<int32>(Stand)];
		SetMood(Stand, Mood);
		bAnyActive |= Mood != ECrowdMood::Idle;
	}
	if (bAnyActive)
	{
		GetWorldTimerManager().SetTimer(HoldTimer, this, &ASoccerCrowdManager::ResetToIdle, Event == EMatchEvent::Goal ? GoalHoldSeconds : MoodHoldSeconds, false);
	}
	else
	{
		GetWorldTimerManager().ClearTimer(HoldTimer);
	}
}

void ASoccerCrowdManager::ResetToIdle()
{
	for (EStand Stand : TEnumRange<EStand>())
	{
		SetMood(Stand, ECrowdMood::Idle);
	}
}

void ASoccerCrowdManager::SetMood(EStand Stand, ECrowdMood Mood)
{
	ECrowdMood& Current = Moods[static_cast<int32>(Stand)];
	if (Current == Mood)
	{
		return;
	}
	Current = Mood;
	for (int32 Person = 0; Person < People.Num(); ++Person)
	{
		UHierarchicalInstancedStaticMeshComponent& Row = *People[Person];
		for (int32 Fan = 0; Fan < Row.GetInstanceCount(); ++Fan)
		{
			FTransform Seat;
			Row.GetInstanceTransform(Fan, Seat, true);
			if (NearestStand(Seat.GetLocation()) == Stand)
			{
				ASoccerCrowdSection::React(Row, Fan, SaltOf(Person, Fan), Mood);
			}
		}
		Row.MarkRenderInstancesDirty();
	}
	UE_LOG(LogSoccerCrowd, Display, TEXT("OnCrowdMood: %s -> %s"), *UEnum::GetValueAsString(Stand), *UEnum::GetValueAsString(Mood));
	OnCrowdMood.Broadcast(Stand, Mood);
	ASoccerCrowdSection::OnAnyMood.Broadcast(Stand, Mood);
}

void ASoccerCrowdManager::ShowBowl(bool bShow)
{
	for (UHierarchicalInstancedStaticMeshComponent* Row : People) { Row->SetHiddenInGame(!bShow); } // the chairs stay
	if (Bowl)
	{
		Bowl->SetHiddenInGame(!bShow);
	}
}
