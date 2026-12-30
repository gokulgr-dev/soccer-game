#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerTypes.h"
#include "SoccerCrowdManager.generated.h"

class ASoccerBall;
class UAudioComponent;
class UHierarchicalInstancedStaticMeshComponent;
class USoundBase;
class USoundClass;
class USoundMix;
class UMaterialInterface;
class UStaticMesh;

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

	/** The Soccer.Crowd switch (0 or 1, read when a match starts). 0: no fans, and SC_Crowd is muted. */
	static bool IsCrowdEnabled();

	/** Fires once per stand whose mood changes. */
	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnCrowdMood OnCrowdMood;

	/** How long (s) a Cheer, Boo or Taunted mood lasts before the stand goes back to Idle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd", meta = (ClampMin = "0.1"))
	float MoodHoldSeconds = 4.f;

	/** The same after a goal: nobody sits down while the scorer is still running. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd", meta = (ClampMin = "0.1"))
	float GoalHoldSeconds = 9.f;

	/** The review commands set the moods themselves. */
	bool bIgnoreMatch = false;

	/** Which seats stay taken when nobody sits closer than Apart (cm) to a man already seated. Pure, for the automation test. */
	static TArray<int32> OnePerSeat(const TArray<FVector>& Seats, float Apart);

	UFUNCTION(BlueprintPure, Category = "Crowd")
	ECrowdMood GetMood(EStand Stand) const { return Moods[static_cast<int32>(Stand)]; }

	/** How much the ball's place excites the crowd: 0 in midfield, 1 in front of a goal. */
	static float Excitement(const FVector& BallAt);

	/** The fans of one stand start a mood; it lasts until the next one. */
	void SetMood(EStand Stand, ECrowdMood Mood);

	/** How far apart people sit on one step (cm). The map has a seat every two metres; the gaps are filled up to this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd", meta = (ClampMin = "50"))
	float SeatSpacing = 67.f;

	/** The share of seats nobody came for. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd", meta = (ClampMin = "0", ClampMax = "1"))
	float EmptySeats = 0.05f;

	/** The seats, and new ones between two on the same step until they are Spacing (cm) apart. Pure, for the automation test. */
	static TArray<FTransform> CloseGaps(const TArray<FTransform>& Seats, float Spacing);

	/** The fans of the bowl: one instanced mesh for each person of the cast. */
	const TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>>& GetPeople() const { return People; }
	int32 NumFans() const;

	/** What makes one fan himself: his clips and his timing. */
	static int32 SaltOf(int32 Person, int32 Fan) { return Person * 4099 + Fan; }

	/** Shows or hides the fans of the stadium bowl. */
	void ShowBowl(bool bShow);

	/** The stand a world position is nearest to (by the pitch edges). */
	static EStand NearestStand(const FVector& Location);

	/** The team whose fans sit in Stand, or false for the touchline stands (mixed crowd). */
	static bool StandTeam(EStand Stand, ETeam& OutTeam);

	/** The mood of every stand for one event. Pure, for the automation test. bSidesSwapped decides who scored a goal at Location. */
	static void ComputeMoods(EMatchEvent Event, const FVector& Location, bool bSidesSwapped, ECrowdMood (&Out)[4]);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION()
	void HandleMatchEvent(EMatchEvent Event, FVector Location);

	void ResetToIdle();

	UHierarchicalInstancedStaticMeshComponent* AddRow(UStaticMesh* Mesh, int32 Floats);

	/** The map puts two copies of one man and two chairs on every seat, two metres apart: hide them and seat a full house of different people there.
	 *  The map is not edited (L_Match_Art is Asmita's). */
	void FillBowl();

	class ASoccerBall* FindBall();

	/** Now and then a seated fan sits another way. */
	void Fidget();

	/** The louder voices come up when the ball nears a goal, and die away after it. */
	void FollowBall();

	ECrowdMood Moods[4] = { ECrowdMood::Idle, ECrowdMood::Idle, ECrowdMood::Idle, ECrowdMood::Idle };
	FTimerHandle HoldTimer;
	FTimerHandle AttackTimer;
	FTimerHandle FidgetTimer;
	int32 FidgetRound = 0;
	FVector BallSeen = FVector::ZeroVector;
	float AttackLevel = 0.f;
	TWeakObjectPtr<ASoccerBall> Ball;

	UPROPERTY()
	TObjectPtr<UStaticMesh> FanMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> FanMaterial;

	/** The people of Tools/crowd_people.py, and their seat. */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Folk;

	UPROPERTY()
	TObjectPtr<UStaticMesh> SeatMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> People;

	UPROPERTY(Transient)
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Chairs;

	/** The fans the map has, if any. They show where the seats are. */
	UPROPERTY(Transient)
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Bowl;

	UPROPERTY()
	TObjectPtr<USoundBase> AttackSound;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Attack;

	UPROPERTY()
	TObjectPtr<USoundClass> CrowdSoundClass;

	/** Mutes CrowdSoundClass while the crowd is off. */
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> MuteMix;
};
