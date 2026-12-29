#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SoccerConfrontationComponent.generated.h"

class ASoccerCharacter;
class ASoccerReferee;
class UAnimMontage;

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

	/** Goal: the scorer follows his shot through for this long (s), then runs off for RunOffSeconds before he celebrates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Celebration", meta = (ClampMin = "0"))
	float RunOffDelay = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Celebration", meta = (ClampMin = "0"))
	float RunOffSeconds = 3.4f;

	/** Team-mates who run in, and how far from the scorer they stop (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Celebration", meta = (ClampMin = "0", ClampMax = "3"))
	int32 MatesJoining = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Celebration", meta = (ClampMin = "0"))
	float HugDistance = 75.f; // an arm's reach: the capsules touch at 68

	/** The scorer does his own celebration for this long (s), then the ones who have joined him put their arms round each other and jump together for HuddleSeconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Celebration", meta = (ClampMin = "0"))
	float SoloSeconds = 1.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Celebration", meta = (ClampMin = "0"))
	float HuddleSeconds = 3.f;

	/** How a scorer runs off. Every player keeps to one, so a goal says who scored it. The last two run off in CelebrationRunMontage if there is room, and pose their arms if not. */
	enum class ERunStyle : uint8 { Aeroplane, ArmsWide, PointUp, FistPump, Count };
	static ERunStyle StyleOf(const FString& PlayerName) { return ERunStyle(GetTypeHash(PlayerName) % uint32(ERunStyle::Count)); }
	/** The arms in that run, Time seconds into it (ASoccerCharacter::PoseArms). */
	static void ArmsOf(ERunStyle Style, float Time, FVector& OutLeft, FVector& OutRight);

	/** CelebrationRunMontage: from here (s) he stands with his arms wide, and it starts no earlier than its run at full stride. */
	static constexpr float RunClipStands = 6.9f;
	static constexpr float RunClipFrom = 2.f;
	static constexpr float RunClipLatest = 3.8f;
	static constexpr float RunClipRate = 1.1f;
	/** Where to start it so that what is left of its travel fits into Room cm. INDEX_NONE if it does not fit. Travel(s) = cm from s to the end. */
	static float PickRunClipStart(float Room, TFunctionRef<float(float)> Travel);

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

	/**
	 * A goal: the scorer runs off toward the light and celebrates, the nearest team-mates join him, and the side that conceded walks back
	 * with its heads down. Every AI controller is parked for it. EndCelebration gives them back and leaves everyone ready for a kickoff.
	 */
	void StartCelebration(ASoccerCharacter* Scorer);
	void EndCelebration();

	bool IsCelebrating() const { return bCelebrating; }
	/** Seconds since the goal, in game time (slow motion included). */
	float GetCelebrationTime() const { return CelebTime; }
	/** The way the scorer runs and faces: the camera goes on that side. */
	FVector GetCelebrationFacing() const { return CelebFacing; }
	/** True once the run is over and he celebrates on the spot. */
	bool HasRunOff() const { return CelebRunEnd >= 0.f; }
	/** True while they jump in each other's arms. */
	bool IsHuddling() const { return CelebHugFrom >= 0.f && CelebTime < CelebHugFrom + HuddleSeconds; }
	/** Appends the team-mates who have reached the scorer. */
	void GetArrivedMates(TArray<const ASoccerCharacter*>& Out) const;

	/** Console: forces the next confrontation's choice (human and AI alike). Cleared again with ClearDebugChoice. */
	void SetDebugChoice(EConfrontationChoice Choice) { DebugChoice = Choice; bHasDebugChoice = true; }
	void ClearDebugChoice() { bHasDebugChoice = false; }

	// Pure rules, static so the automation tests can check them without a world.
	/** The window is open from 0 to Window seconds, and closes as soon as a choice is made. */
	static bool IsWindowOpen(float ElapsedSeconds, float Window, EConfrontationChoice Chosen);
	/** Index for a 0..1 roll over Count items (the roll is clamped); INDEX_NONE when there are none. */
	static int32 PickIndex(int32 Count, float Roll);
	/** PickIndex that never returns Except (the clip played last), unless it is the only one. */
	static int32 PickIndexExcept(int32 Count, float Roll, int32 Except);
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
	/** Plays a celebration the team did not just play. */
	void PlayCelebration(ASoccerCharacter* Who);
	void TickMate(int32 Index, ASoccerCharacter& Scorer);
	/** One player of the huddle: his arms round Left and Right (null = nobody on that side: that arm goes up). */
	/** How high they are in the jump of the hug (cm): all of them on the same beat. */
	float HuddleHop() const;
	void Huddle(ASoccerCharacter& Me, const ASoccerCharacter* Left, const ASoccerCharacter* Right);
	void TickLoser(int32 Index, const ASoccerCharacter* Scorer);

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
	struct FMate { TWeakObjectPtr<ASoccerCharacter> Who; bool bArrived = false; };
	TArray<FMate> CelebMates;
	TArray<TWeakObjectPtr<ASoccerCharacter>> CelebLosers;
	TArray<TWeakObjectPtr<AController>> ParkedAI;
	FVector CelebFacing = FVector::ForwardVector;
	bool bCelebrating = false;
	bool bRunClip = false; // the scorer runs off in CelebrationRunMontage, not under his own steam
	bool bRunClipTried = false;
	FVector CelebAt = FVector::ZeroVector; // where that clip had carried him a frame ago
	float CelebStuck = 0.f; // s without getting any further
	bool bRunStarted = false;
	float CelebTime = 0.f;
	float CelebRunEnd = -1.f;
	float CelebHugFrom = -1.f; // his own celebration is over and the first mate is there
	int32 LastCelebration[2] = { INDEX_NONE, INDEX_NONE }; // per team
	FVector CelebRunFrom = FVector::ZeroVector;
	float CelebRunLength = 0.f;
	TMap<TWeakObjectPtr<ASoccerCharacter>, int32> LastOwn; // and per player, for the rest of one goal
};
