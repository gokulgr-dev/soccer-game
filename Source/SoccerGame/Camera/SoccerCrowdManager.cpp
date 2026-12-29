#include "Camera/SoccerCrowdManager.h"
#include "Camera/SoccerCrowdSection.h"
#include "AI/SoccerFormation.h"
#include "SoccerBall.h"
#include "SoccerGameState.h"
#include "Components/AudioComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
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
	PrimaryActorTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinder<USoundClass> Crowd(TEXT("/Game/Audio/Mix/SC_Crowd.SC_Crowd"));
	CrowdSoundClass = Crowd.Object;
	static ConstructorHelpers::FObjectFinder<USoundBase> AttackWave(TEXT("/Game/Audio/Waves/SW_CrowdAttack.SW_CrowdAttack"));
	AttackSound = AttackWave.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Dude(TEXT("/Game/Crowd/Dude/SM_DudeFan.SM_DudeFan"));
	FanMesh = Dude.Object;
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
	// The stadium bowl holds its fans in one instanced mesh with the same custom data as an ASoccerCrowdSection, but no code of its own.
	for (TActorIterator<AActor> It(GetWorld()); It && !Bowl; ++It)
	{
		UHierarchicalInstancedStaticMeshComponent* Fans = It->IsA<ASoccerCrowdSection>() ? nullptr : It->FindComponentByClass<UHierarchicalInstancedStaticMeshComponent>();
		if (Fans && FanMesh && Fans->GetStaticMesh() == FanMesh && Fans->NumCustomDataFloats == 6)
		{
			Bowl = Fans;
			ShowBowl(IsCrowdEnabled());
			UE_LOG(LogSoccerCrowd, Display, TEXT("%d fans in the bowl follow the match"), Bowl->GetInstanceCount());
		}
	}
	if (IsCrowdEnabled())
	{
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

void ASoccerCrowdManager::FollowBall()
{
	if (!Ball.IsValid())
	{
		Ball = Cast<ASoccerBall>(UGameplayStatics::GetActorOfClass(this, ASoccerBall::StaticClass()));
	}
	const float Wanted = Ball.IsValid() ? Excitement(Ball->GetActorLocation()) : 0.f;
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
		GetWorldTimerManager().SetTimer(HoldTimer, this, &ASoccerCrowdManager::ResetToIdle, MoodHoldSeconds, false);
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
	if (Bowl)
	{
		for (int32 Fan = 0; Fan < Bowl->GetInstanceCount(); ++Fan)
		{
			FTransform Seat;
			Bowl->GetInstanceTransform(Fan, Seat, true);
			if (NearestStand(Seat.GetLocation()) == Stand)
			{
				ASoccerCrowdSection::React(*Bowl, Fan, Fan, Mood);
			}
		}
		Bowl->MarkRenderStateDirty();
	}
	UE_LOG(LogSoccerCrowd, Display, TEXT("OnCrowdMood: %s -> %s"), *UEnum::GetValueAsString(Stand), *UEnum::GetValueAsString(Mood));
	OnCrowdMood.Broadcast(Stand, Mood);
	ASoccerCrowdSection::OnAnyMood.Broadcast(Stand, Mood);
}

void ASoccerCrowdManager::ShowBowl(bool bShow)
{
	if (Bowl)
	{
		Bowl->SetHiddenInGame(!bShow);
	}
}
