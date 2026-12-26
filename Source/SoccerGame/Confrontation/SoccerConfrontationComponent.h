#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SoccerConfrontationComponent.generated.h"

class ASoccerCharacter;
class ASoccerReferee;

UENUM(BlueprintType)
enum class EConfrontationChoice : uint8
{
	None,
	Argue,
	Shove
};

/**
 * Red-card confrontation, goal celebrations and the taunt (SEN-114), on the GameMode next to USoccerFoulComponent.
 *
 * Red card: after the referee has shown it, ASoccerGameMode hands over here. The carded player gets WindowSeconds to Argue (E) or
 * Shove the referee (F); an AI player rolls. Then the walk-off to the tunnel, and the player is sent off: the actor is destroyed
 * (every team loop iterates live actors, so the team plays one down with no per-loop filter), and if a human was in it control
 * moves to the teammate nearest the ball. The foul stoppage (Phase = Stoppage) stays in force the whole time; OnDone ends it.
 */
UCLASS(ClassGroup = "Soccer", meta = (BlueprintSpawnableComponent))
class SOCCERGAME_API USoccerConfrontationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoccerConfrontationComponent();

	/** How long the carded player may choose Argue or Shove (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float WindowSeconds = 4.f;

	/** How long the argue / shove plays before the walk-off (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float ReactionSeconds = 2.f;

	/** The shove lands this long after the press (s): when the referee stumbles and the crowd boos. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float ShoveImpactDelay = 0.4f;

	/** How far the referee is knocked back (cm/s launch speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float ShoveKnockback = 450.f;

	/** The sad walk: speed in cm/s, and the tunnel it heads for (world space; its Y is mirrored to whichever touchline is nearer). The send-off happens once they are off the pitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float WalkOffSpeed = 280.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation")
	FVector TunnelLocation = FVector(0.f, 2500.f, 0.f);

	/** A walk-off that takes longer than this (s) ends with the send-off anyway, so the match cannot hang on a blocked walker. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "1"))
	float WalkOffTimeout = 12.f;

	/** AI offenders: chance to argue, then to shove (the rest walk off quietly). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0", ClampMax = "1"))
	FVector2f AIArgueShoveChance = FVector2f(0.4f, 0.2f);

	/** The taunt works this close to a touchline (cm) and then waits TauntCooldown (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float TauntBand = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float TauntCooldown = 3.f;

	/** The scorer's teammate runs in until this close (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "0"))
	float HugDistance = 130.f;

	/** A team is never sent down below this many players (an AI that fouls a lot would otherwise empty a side): the card stands, the player stays. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Confrontation", meta = (ClampMin = "1"))
	int32 MinPlayersPerTeam = 3;

	/** Called by ASoccerGameMode once the referee has shown a red card. OnDone is called once the player has been sent off. */
	void Begin(ASoccerCharacter* InOffender, ASoccerReferee* InReferee, FSimpleDelegate OnDone);

	/** The stoppage ended from outside (failsafe): sends the player off now, without calling OnDone. */
	void Abort();

	bool IsActive() const { return State != EState::Idle; }

	/** Longest a confrontation can take (s): the stoppage failsafe is re-armed to this. */
	float MaxDuration() const { return WindowSeconds + ReactionSeconds + WalkOffTimeout + 1.f; }

	/** True while Player is the carded player and may still choose. For the controller and the HUD prompts. */
	bool IsWindowOpenFor(const ASoccerCharacter* Player) const;

	float GetWindowRemaining() const { return State == EState::Window ? FMath::Max(WindowSeconds - Elapsed, 0.f) : 0.f; }

	/** The player's Argue / Shove press. False if the window is not open for them. */
	bool Choose(const ASoccerCharacter* Player, EConfrontationChoice Choice);

	/** The taunt key: near a touchline, while Playing, off cooldown. Plays the taunt and fires OnMatchEvent(Taunt). */
	bool TryTaunt(ASoccerCharacter* Player);

	/** Head down: the sad walk on the upper body only, until another montage stops it. Its own steps cover 50 cm/s, so on the whole body he would glide; the legs run on with his speed. */
	static void PlayHeadDown(ASoccerCharacter& Who);

	/** A goal: the scorer plays a random celebration and the nearest teammate runs in. EndCelebration stops it. */
	void StartCelebration(ASoccerCharacter* Scorer);
	void EndCelebration();

	/** Console: forces the next confrontation's choice (human and AI alike). Cleared again with ClearDebugChoice. */
	void SetDebugChoice(EConfrontationChoice Choice) { DebugChoice = Choice; bHasDebugChoice = true; }
	void ClearDebugChoice() { bHasDebugChoice = false; }

	// Pure rules, static so the automation tests can check them without a world.
	/** The window is open from 0 to Window seconds, and closes as soon as a choice is made. */
	static bool IsWindowOpen(float ElapsedSeconds, float Window, EConfrontationChoice Chosen);
	/** Index for a 0..1 roll over Count items (the roll is clamped); INDEX_NONE when there are none. */
	static int32 PickIndex(int32 Count, float Roll);
	/** True if a team of TeamSize may lose a player and still have more than MinPlayers. */
	static bool CanSendOff(int32 TeamSize, int32 MinPlayers);
	/** Past a touchline by more than Margin cm: the walk-off is over. */
	static bool HasLeftPitch(const FVector& Location, float Margin);
	/** Within Band cm of a touchline (Y = +-HalfWidth), on or just off the pitch lengthwise. */
	static bool IsNearTouchline(const FVector& Location, float Band);
	/** AI roll: Argue below ArgueChance, Shove up to ArgueChance + ShoveChance, else None. */
	static EConfrontationChoice RollAIChoice(float Roll, float ArgueChance, float ShoveChance);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	enum class EState : uint8 { Idle, Window, Reacting, WalkOff };

	void StartReaction(EConfrontationChoice Choice);
	void StartWalkOff();
	void SendOff();
	void FinishAndNotify();
	void TickCelebration(float DeltaTime);

	EState State = EState::Idle;
	EConfrontationChoice Chosen = EConfrontationChoice::None;
	TWeakObjectPtr<ASoccerCharacter> Offender;
	TWeakObjectPtr<ASoccerReferee> Referee;
	FSimpleDelegate Done;
	float Elapsed = 0.f;
	float StateEnd = 0.f;
	float ShoveImpactAt = -1.f;

	EConfrontationChoice DebugChoice = EConfrontationChoice::None;
	bool bHasDebugChoice = false;
	float NextTauntTime = 0.f;

	TWeakObjectPtr<ASoccerCharacter> CelebScorer;
	TWeakObjectPtr<ASoccerCharacter> CelebHugger;
	bool bHugged = false;
};
