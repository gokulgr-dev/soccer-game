#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "SoccerTypes.h"
#include "SoccerAIController.generated.h"

class ASoccerBall;
class ASoccerCharacter;
class ASoccerGoal;

UENUM(BlueprintType)
enum class EAIState : uint8
{
	ReturnToPosition,
	ChaseBall,
	Support,
	Mark,
	Carry,
	Tackle,
	Keeper,
	Cover
};

/** Everything ChooseState needs, so the decision table can be tested without a world. */
struct FAIContext
{
	bool bPlaying = false;
	EFormationRole Role = EFormationRole::Forward;
	bool bHasBall = false;
	bool bTeamHasBall = false;
	bool bNearestToBall = false;
	bool bSecondNearest = false;
	bool bFoeCarrierInTackleRange = false;
};

/**
 * Team AI (SEN-107): a small state machine that drives one ASoccerCharacter with the same actions the player uses
 * (Pass, Shoot, Tackle, SetSprinting, AddMovementInput). Decides at DecisionInterval, moves every frame.
 * No navmesh: the pitch has no obstacles, so it steers straight at its target.
 * The slot (Role, HomeLocation) lives on the pawn, so it survives a player/AI controller swap.
 */
UCLASS()
class SOCCERGAME_API ASoccerAIController : public AAIController
{
	GENERATED_BODY()

public:
	ASoccerAIController();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	EAIState State = EAIState::ReturnToPosition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0.05"))
	float DecisionInterval = 0.2f;

	/** An opponent's dribbler this close (cm) gets tackled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float TackleRange = 200.f;

	/** Chance (0..1) an AI in range actually lunges, rolled at most every 1.2 s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float TackleChance = 0.5f;

	/** Of the AI tackles that go in, the share that is the aggressive flying kick (SEN-112). Always a foul. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AggressiveTackleChance = 0.1f;

	/** The carrier shoots from this far (cm) when facing the goal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float ShootRange = 2000.f;

	/** The carrier passes when an opponent is this close (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float PressRadius = 250.f;

	/** Support runs this far (cm) ahead of the carrier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float SupportAhead = 1250.f;

	/** Mark stands this far (cm) goal-side of the opponent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float MarkOffset = 150.f;

	/** Off the ball, a team-mate's spot is pushed away from any team-mate closer than this (cm), so the team keeps its shape instead of bunching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float SpacingRadius = 750.f;

	/** Cover (the second-nearest outfielder) waits this far (cm) behind the ball, on the line to its own goal, to catch what the chaser loses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float CoverBehind = 900.f;

	/** How far (0..1) the rest of the team's formation slides toward the ball along X. Lower = players hold their zones instead of bunching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float HoldBallPull = 0.3f;

	/** Keeper: the ball must come within this distance (cm) to be saved. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float SaveReach = 220.f;

	/** Keeper: chance (0..1) to stop a shot that comes within SaveReach. Rolled once per shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float SaveChance = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float DiveSpeed = 800.f;

	/** Keeper: a dive clip's own travel is stretched up to this much to reach a wide ball. More looks like sliding on ice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0.7"))
	float MaxDiveStretch = 1.8f;

	/** Keeper: play rate of the dive clip (the Mixamo clip is 3.4 s with a slow get-up). The keeper stays put until it ends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0.1"))
	float DiveMontageRate = 1.8f;

	/** SEN-184: how fast the steering direction follows its target (1/s). Lower = smoother and later; 0 = instant. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float SteerSmoothing = 3.f;

	/** SEN-184: how fast an AI-run player turns (deg/s). A player-run one keeps the Blueprint's faster rate, so the stick stays sharp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float TurnRate = 540.f;

	// Pure rules, static so the automation tests can check them without a world.
	static EAIState ChooseState(const FAIContext& Context);
	/** The closer one chases; an exact tie goes to the lower name, so two team-mates never both chase or both hold back. */
	static bool WinsChase(float MyDistSq, const FString& MyName, float OtherDistSq, const FString& OtherName);
	/** SEN-184: sprint with a gap between the on and off distance (cm) and a minimum hold (s), so the speed never flickers. */
	static bool WantsSprint(bool bSprinting, bool bAsked, float Distance, float HeldSeconds);

private:
	void Decide(ASoccerCharacter& Me);
	void Act(ASoccerCharacter& Me);
	void ResetSteering();
	void SteerTo(ASoccerCharacter& Me, FVector Target, bool bAskSprint, float StopRadius, float EdgeMargin = 150.f, const ASoccerCharacter* Ignore = nullptr);
	/** SteerTo for off-ball places: spread from team-mates, and sliding when the place jumps. */
	void SteerToSpot(ASoccerCharacter& Me, const FVector& Spot, bool bMayRun, float StopRadius);
	void ChaseBall(ASoccerCharacter& Me);
	void ActCarry(ASoccerCharacter& Me);
	void ActTackle(ASoccerCharacter& Me);
	void ActKeeper(ASoccerCharacter& Me);
	FVector HoldTarget(const ASoccerCharacter& Me) const;
	FVector SpreadFromMates(const ASoccerCharacter& Me, FVector Target) const;
	float AttackSign(const ASoccerCharacter& Me) const;

	bool bSprint = false;      // what SteerTo last asked for...
	float SprintSince = -10.f; // ...and since when
	bool bArrived = false;     // standing on its spot: a small drift of the spot does not set it off again
	FVector LastLocation = FVector::ZeroVector;
	FVector SmoothSpot = FVector::ZeroVector;
	float SpotTime = -10.f;    // when SmoothSpot was last used
	FVector SteerDir = FVector::ZeroVector; // smoothed steering direction; zero = not steering
	float DecisionTimer = 0.f;
	bool bPlaying = false;
	TWeakObjectPtr<ASoccerBall> Ball;
	TWeakObjectPtr<ASoccerCharacter> Carrier;
	TArray<TWeakObjectPtr<ASoccerCharacter>> Mates;
	TArray<TWeakObjectPtr<ASoccerCharacter>> Foes;
	float DiveReadyTime = 0.f;  // next dive allowed
	float DiveBusyUntil = 0.f;  // the clip ends: the keeper stands still until then
	bool bDiveLocked = false;
	float NextTackleTime = 0.f;
	bool bWantedMove = false;  // SteerTo asked for movement this frame
	float StuckTime = 0.f;     // how long it wanted to move but did not
	float NudgeUntil = 0.f;    // sidestep to break out of a pin until then
	FVector NudgeDir = FVector::ZeroVector;
	bool bSaveRolled = false;
};
