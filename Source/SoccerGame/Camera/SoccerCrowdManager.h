#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerTypes.h"
#include "SoccerCrowdManager.generated.h"

class USoundClass;
class USoundMix;

/*
 * Crowd event bridge (SEN-115). Listens to ASoccerGameState::OnMatchEvent and works out a mood for each stand.
 * Asmita's crowd (SEN-117) and audio (SEN-118) bind to OnCrowdMood; the GameMode spawns one manager, so nothing is placed in a map.
 *
 *   Goal           the scoring team's stand and the touchline stands Cheer, the other team's stand Boos
 *   Foul/Card/BigHit  the stand nearest the action Boos, the others stay Idle
 *   Taunt          the stand nearest the taunting player is Taunted, the others stay Idle
 *   Kickoff/Whistle  every stand goes Idle
 *
 * A mood is held for MoodHoldSeconds, then every stand that changed goes back to Idle (and is broadcast).
 * East supports the Cats and West the Ducks, in both halves (the fans do not swap ends).
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCrowdMood, EStand, Stand, ECrowdMood, Mood);

UCLASS()
class SOCCERGAME_API ASoccerCrowdManager : public AActor
{
	GENERATED_BODY()

public:
	ASoccerCrowdManager();

	/** The Soccer.Crowd switch (0 or 1, read when a match starts). Off for now: no fans, and SC_Crowd is muted. */
	static bool IsCrowdEnabled();

	/** Fires once per stand whose mood changes. */
	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnCrowdMood OnCrowdMood;

	/** How long (s) a Cheer, Boo or Taunted mood lasts before the stand goes back to Idle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd", meta = (ClampMin = "0.1"))
	float MoodHoldSeconds = 4.f;

	UFUNCTION(BlueprintPure, Category = "Crowd")
	ECrowdMood GetMood(EStand Stand) const { return Moods[static_cast<int32>(Stand)]; }

	/** The stand a world position is nearest to (by the pitch edges). */
	static EStand NearestStand(const FVector& Location);

	/** The team whose fans sit in Stand, or false for the touchline stands (mixed crowd). */
	static bool StandTeam(EStand Stand, ETeam& OutTeam);

	/** The mood of every stand for one event. Pure, for the automation test. bSidesSwapped decides who scored a goal at Location. */
	static void ComputeMoods(EMatchEvent Event, const FVector& Location, bool bSidesSwapped, ECrowdMood (&Out)[4]);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION()
	void HandleMatchEvent(EMatchEvent Event, FVector Location);

	void SetMood(EStand Stand, ECrowdMood Mood);
	void ResetToIdle();

	ECrowdMood Moods[4] = { ECrowdMood::Idle, ECrowdMood::Idle, ECrowdMood::Idle, ECrowdMood::Idle };
	FTimerHandle HoldTimer;

	UPROPERTY()
	TObjectPtr<USoundClass> CrowdSoundClass;

	/** Mutes CrowdSoundClass while the crowd is off. */
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> MuteMix;
};
