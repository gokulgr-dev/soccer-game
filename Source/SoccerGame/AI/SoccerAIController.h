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
	/** A team-mate's pass is on its way to me. */
	bool bReceiving = false;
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
	float TackleChance = 0.65f;

	/** Of the AI tackles that go in, the share that is the aggressive flying kick (SEN-112). Always a foul. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AggressiveTackleChance = 0.1f;

	/** The carrier shoots from this far (cm) when facing the goal with no opponent in the way of the ball. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float ShootRange = 2000.f;

	/** The carrier passes when an opponent is this close (cm). A pass takes 0.35 s to leave the foot, and a man at full sprint covers 2 m in that time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float PressRadius = 400.f;

	/** An unpressed carrier looks for a pass up the pitch after this long (s) on the ball. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float MaxCarrySeconds = 3.5f;

	/** After a kickoff the kicking team keeps the ball round halfway, for this long (s) at most: only until the other side has it, a man reaches the final third or just the keeper is left ahead of him. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float BuildUpSeconds = 15.f;

	/** Support runs this far (cm) ahead of the carrier, give or take 500 to find space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float SupportAhead = 1100.f;

	/** A supporting man looks for a better place every so many seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0.2"))
	float SupportRunSeconds = 2.f;

	/** The press goes in on a point this far (cm) goal-side of an opposing carrier, so a man he has run past drops off and one in front steps up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float PressAhead = 300.f;

	/** Off the ball, everyone keeps moving round his spot at this distance (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float ShuffleRadius = 110.f;

	/** Mark stands this far (cm) goal-side of the opponent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float MarkOffset = 150.f;

	/** Off the ball, a team-mate's spot is pushed away from any team-mate closer than this (cm), so the team keeps its shape instead of bunching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float SpacingRadius = 750.f;

	/** Cover (the second-nearest outfielder) waits this far (cm) behind the ball, on the line to its own goal, to catch what the chaser loses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float CoverBehind = 750.f;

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

	/** How fast (1/s) an outfield player's turning speeds up and slows down. Lower = calmer: he cannot twitch one way and back. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "1"))
	float TurnEase = 9.f;

	/** SEN-184: how fast an AI-run player turns (deg/s). A player-run one keeps the Blueprint's faster rate, so the stick stays sharp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|AI", meta = (ClampMin = "0"))
	float TurnRate = 540.f;

	// Pure rules, static so the automation tests can check them without a world.
	static EAIState ChooseState(const FAIContext& Context);
	/** The closer one chases; an exact tie goes to the lower name, so two team-mates never both chase or both hold back. */
	static bool WinsChase(float MyDistSq, const FString& MyName, float OtherDistSq, const FString& OtherName);
	/** One step of a turn toward an angle Delta (deg) away: eased in and out, at most MaxRate (deg/s). Rate is the turning speed it carries over. Returns the step (deg). */
	static float EaseTurn(float Delta, float& Rate, float MaxRate, float Ease, float DeltaSeconds);
	/** SEN-184: sprint with a gap between the on and off distance (cm) and a minimum hold (s), so the speed never flickers. A man going for the ball (bUrgent) sets off at once, over a short distance too. */
	static bool WantsSprint(bool bSprinting, bool bAsked, float Distance, float HeldSeconds, bool bUrgent = false);
	/** The line both defenders hold, as progress up the pitch (cm from halfway, own goal line = -HalfLength), for a ball at BallProgress. */
	static float DefensiveLine(float BallProgress, bool bTeamHasBall);
	/** Where a man running at Speed (cm/s) first meets something that moves at Velocity and slows by Damping (1/s): the ball, or a carrier with 0. */
	static FVector InterceptPoint(const FVector& From, const FVector& Velocity, float Damping, const FVector& Runner, float Speed);
	/** Distance (cm) of the closest opponent to the straight line From -> To, leaving out the first 2 m, where the man pressing the ball stands. */
	static float LaneGap(const FVector& From, const FVector& To, const TArray<FVector>& Foes);
	/** Can a pass from From reach Mate: 4 to 26 m away, no opponent in the lane, room round him. */
	static bool IsOpen(const FVector& From, const FVector& Mate, const TArray<FVector>& Foes);
	/** The team-mate worth a pass: open, at least MinGain (cm) further up the pitch. INDEX_NONE if nobody is. */
	static int32 ChoosePass(const FVector& From, float AttackSign, const TArray<FVector>& Mates, const TArray<FVector>& Foes, float MinGain);
	/** The place with the most room and the clearest lane from the carrier. Current (or INDEX_NONE) gets a head start, so nobody dithers between two. */
	static int32 ChooseSupportSpot(const FVector& Carrier, const TArray<FVector>& Spots, const TArray<FVector>& Foes, const TArray<FVector>& Mates, int32 Current);

	/** The opponent this defender marks: the one closest to his slot, unless another defender's slot (Others) is closer to that man and he is closest for him too. INDEX_NONE = nobody left. */
	static int32 ChooseMark(const FVector& Slot, const TArray<FVector>& Others, const TArray<FVector>& Foes);

private:
	void Decide(ASoccerCharacter& Me);
	void Act(ASoccerCharacter& Me);
	void ResetSteering();
	void SteerTo(ASoccerCharacter& Me, FVector Target, bool bAskSprint, float StopRadius, float EdgeMargin = 150.f, const ASoccerCharacter* Ignore = nullptr);
	/** SteerTo for off-ball places: spread from team-mates, and sliding when the place jumps. */
	void SteerToSpot(ASoccerCharacter& Me, const FVector& Spot, bool bMayRun, float StopRadius);
	/** Turns the body where it should look: the man it tackles, the ball while side-stepping, else the way it runs. */
	void TurnBody(ASoccerCharacter& Me);
	void ChaseBall(ASoccerCharacter& Me);
	void ActCarry(ASoccerCharacter& Me);
	void ActTackle(ASoccerCharacter& Me);
	void ActKeeper(ASoccerCharacter& Me);
	FVector HoldTarget(const ASoccerCharacter& Me) const;
	FVector MarkTarget(const ASoccerCharacter& Me) const;
	FVector SupportTarget(const ASoccerCharacter& Me);
	/** The way to run with the ball: at the goal, or round the man in front of it. */
	FVector CarryDirection(const ASoccerCharacter& Me, const FVector& ToGoal, bool bBuildUp);
	static TArray<FVector> Places(const TArray<TWeakObjectPtr<ASoccerCharacter>>& Who, bool bKeepers);
	FVector SpreadFromMates(const ASoccerCharacter& Me, FVector Target) const;
	float AttackSign(const ASoccerCharacter& Me) const;

	bool bSprint = false;      // what SteerTo last asked for...
	float SprintSince = -10.f; // ...and since when
	bool bArrived = false;     // standing on its spot: a small drift of the spot does not set it off again
	FVector LastLocation = FVector::ZeroVector;
	FVector SmoothSpot = FVector::ZeroVector;
	float SpotTime = -10.f;    // when SmoothSpot was last used
	float TurnSpeed = 0.f;     // deg/s, eased
	bool bFaceBall = false;    // close to its spot: side-steps with its eyes on the ball
	FVector Shuffle = FVector::ZeroVector; // where round the spot it stands now...
	float NextShuffle = 0.f;   // ...and when it moves on
	int32 SupportSpot = INDEX_NONE;
	float NextSupportLook = 0.f;
	float CarryAngle = 0.f;    // degrees off the straight line to goal
	float NextCarryLook = 0.f;
	float CarrySince = 0.f;
	FVector SteerDir = FVector::ZeroVector; // smoothed steering direction; zero = not steering
	float DecisionTimer = 0.f;
	bool bPlaying = false;
	TWeakObjectPtr<ASoccerBall> Ball;
	TWeakObjectPtr<ASoccerCharacter> Carrier;
	TWeakObjectPtr<ASoccerCharacter> Lead; // my team's man on the ball, or the one its pass is going to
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
