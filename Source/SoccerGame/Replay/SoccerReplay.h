#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SoccerReplay.generated.h"

class ACameraActor;
class ASoccerBall;
class ASoccerCharacter;
class ASoccerGameMode;
class ASoccerPlayerController;

/** What a replay shows. Everything but a goal is a key moment: it is shown at once, over a stopped match. */
enum class EReplayMoment : uint8 { Goal, Dribble, Tackle, Block, Save };

/** The rules of a replay, without a world. Times are match seconds, cm. */
namespace SoccerReplay
{
	/** One camera's run through the recording: From..To at Rate times real speed. */
	struct FPass
	{
		float From = 0.f, To = 0.f, Rate = 1.f;
		float Length() const { return (To - From) / Rate; }
	};

	/** Pass 0 shows the build-up and the shot from the side; pass 1 the strike to the net again, slowly, from beside the post. Kept inside First..Last. */
	FPass GetPass(int32 Pass, float Shot, float Goal, float First, float Last);

	/** When the ball was struck: the last moment before the goal that somebody had it. A ball nobody had is taken as struck 1.2 s before the goal. */
	float FindShot(TConstArrayView<float> Times, TConstArrayView<bool> Carried, float Goal);

	/** Index of the last time that is not after At, and how far (0..1) At is towards the next one. */
	int32 FindFrame(TConstArrayView<float> Times, float At, float& OutBlend);

	/** Where the camera of a pass stands. Side = +1/-1, the touchline of pass 0. */
	FVector PlaceCamera(int32 Pass, const FVector& ShotFrom, const FVector& InNet, float Side);

	/** A key moment: pass 0 is the action from the grass, pass 1 the man who did it, close and slower. Kept inside First..Last. */
	FPass GetMomentPass(EReplayMoment Kind, int32 Pass, float Moment, float First, float Last);

	/** Way = where the man was going, flat and unit. */
	struct FShot { FVector Lens = FVector::ZeroVector, Aim = FVector::ZeroVector; float Fov = 60.f; };
	/**
	 * Pass 0 of a key moment. A tackle, a block or a save is seen from the grass in front of the man, with the ball and the opponent's legs in the foreground.
	 * A dribble is followed from low beside him, with the beaten man in front. Hero, Other and Ball: actor locations.
	 */
	FShot FrameAction(EReplayMoment Kind, const FVector& Hero, const FVector& Way, const FVector& Other, const FVector& Ball, float Side);

	/** Where the man is and looks at one instant of the close-up, and where everybody else is. */
	struct FLook { FVector At = FVector::ZeroVector, Facing = FVector::ForwardVector; TArray<FVector> Others; };
	/** Which way from him the close-up stands (flat, unit): his face is seen and nobody is in front of it, in as much of the shot as possible; the sunny side if it can be had. */
	FVector PickCloseUp(TConstArrayView<FLook> Looks, const FVector& ToSun);

	/** The man on the ball has gone past this opponent: he was in front (Ahead cm along the run, before) and is now behind him, near enough to have been a duel. */
	bool IsBeaten(float AheadBefore, float AheadNow, float Aside);

	/** Seconds until the next key moment may be shown: longer for the same kind again. */
	float GetCooldown(EReplayMoment Next, EReplayMoment Last, float Cooldown);
}

/**
 * Remembers the last seconds of play (every player's bones, and the ball) and shows them again after a goal, or straight after a key moment (SEN-182).
 * The real players are moved through it, not copies, so furs, hats and tails come along. After a goal the kickoff puts everybody in place,
 * exactly as it does without a replay. For a key moment the world stands still meanwhile, and everybody goes back to the frame it stopped in.
 */
UCLASS()
class SOCCERGAME_API USoccerReplayComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoccerReplayComponent();

	/** Off: the celebration goes straight to the kickoff. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Replay")
	bool bEnabled = true;

	/** The wipe takes this long to cover the picture, and again to clear it (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Replay", meta = (ClampMin = "0.05"))
	float WipeSeconds = 0.32f;

	/** At least this long (s of play) between two key moments; twice as long before the same kind comes again, less than half before a block or a save. Soccer.MomentReplays 0 turns them off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Replay", meta = (ClampMin = "0"))
	float MomentCooldown = 35.f;

	/**
	 * Something worth seeing again has just happened. Shown a moment later if play is calm by then and it still counts (he kept the ball), else forgotten.
	 * Hero = who did it, Other = the man he did it to.
	 */
	void MarkMoment(EReplayMoment What, ASoccerCharacter* Hero, ASoccerCharacter* Other);

	/** The match stands still for a key moment: nobody may move the players, the ball or the clock. */
	bool IsFrozen() const { return bFrozen; }

	/** What it was, in a word for the screen. */
	FString GetTitle() const;
	/** Whose moment or goal it is. Null = not known. */
	const ASoccerCharacter* GetHero() const { return Shooter.Get(); }

	/** Starts the replay of the goal just scored. False if there is nothing to show or nobody watching: go on without. */
	bool Start(ASoccerCharacter* Scorer);

	/** The last wipe, then the kickoff. */
	void Finish();

	/** From the first wipe until the kickoff is behind the last one. */
	bool IsPlaying() const { return Stage != EStage::Off; }

	/** True while old pictures are on the screen. */
	bool IsShowing() const { return Stage == EStage::Showing || Stage == EStage::Leaving; }

	/** The time (world s) of the pictures on the screen now. -1 = the match itself. */
	float GetShownTime() const { return IsShowing() ? ShownTime : -1.f; }

	/** 0 = no wipe, 1 = it covers the picture, 2 = gone again. */
	float GetWipe() const { return Wipe; }

	/** Forgets what was recorded: positions jump at a restart. */
	void Reset();

	/** A goal: record on for a moment, for the ball in the net. */
	void MarkGoal();

	/** Gives players and ball back to the match. After a goal the kickoff places them; after a key moment they stand where they were. */
	void Stop();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	enum class EStage : uint8 { Off, Covering, Showing, Leaving, Clearing }; // Clearing: a key moment is over, the wipe goes, the match waits for it

	struct FBody
	{
		TWeakObjectPtr<ASoccerCharacter> Who;
		FVector3f At = FVector3f::ZeroVector;
		FQuat4f Facing = FQuat4f::Identity;
		TArray<FTransform3f> Bones;
	};

	struct FFrame
	{
		float Time = 0.f;
		bool bCarried = false;
		FVector3f Ball = FVector3f::ZeroVector;
		FQuat4f BallTurn = FQuat4f::Identity;
		TArray<FBody> Bodies;
	};

	void Record(UWorld* World, ELevelTick TickType, float DeltaTime);
	void TakeOver();
	void Show(float At, float DeltaTime, bool bCut);
	void GoalCamera(float At, const FVector& BallAt, const FBody* Man, float DeltaTime, bool bCut);
	void MomentCamera(float At, const FVector& BallAt, float DeltaTime, bool bCut);
	void WatchDribble();
	void TickMoment();
	bool IsCalm(const ASoccerPlayerController& PC) const;
	void Freeze();
	void PutBack();
	void Thaw();
	void SpawnCamera();
	void TakeOverMoment();
	FVector HeadOf(const ASoccerCharacter& Who) const;
	ASoccerBall* GetBall() const;
	ASoccerGameMode* GetMode() const;

	TArray<FFrame> Frames; // oldest first
	TArray<FFrame> Spare;  // their memory, used again
	FDelegateHandle RecordHandle;
	float GoalTime = -1.f; // match seconds; -1 = none
	EStage Stage = EStage::Off;
	float Wipe = 0.f;
	TWeakObjectPtr<ASoccerCharacter> Shooter;

	int32 Pass = 0;
	float PassTime = 0.f, ShotTime = 0.f, Side = 1.f;
	FVector ShotFrom = FVector::ZeroVector, InNet = FVector::ZeroVector, Aim = FVector::ZeroVector;
	TMap<TWeakObjectPtr<ASoccerCharacter>, FTransform> Before; // the referee goes back to where he stood

	// ---- Key moments ----
	/** One man as the match was stopped. */
	struct FKept
	{
		TWeakObjectPtr<ASoccerCharacter> Who;
		FTransform At;
		FVector Velocity = FVector::ZeroVector;
	};
	EReplayMoment Kind = EReplayMoment::Goal, LastKind = EReplayMoment::Goal;
	TWeakObjectPtr<ASoccerCharacter> Victim;
	float MomentTime = -1.f; // match seconds; -1 = none
	float LastShown = -1000.f;
	bool bFrozen = false;
	TArray<FKept> KeptMen;
	TArray<TWeakObjectPtr<UActorComponent>> SleepingParts;
	TArray<TWeakObjectPtr<AActor>> Sleeping; // whose tick is off until the match goes on
	FTransform KeptBall;
	FVector KeptBallSpeed = FVector::ZeroVector, KeptBallSpin = FVector::ZeroVector;
	bool bKeptBallSimulates = true;
	TWeakObjectPtr<AActor> KeptView;
	FVector Way = FVector::ForwardVector, CloseFrom = FVector::ForwardVector; // where he was going; the side the close-up stands on
	float ShownTime = -1.f;
	FVector HeroThen = FVector::ZeroVector, OtherThen = FVector::ZeroVector, HeroAt = FVector::ZeroVector;
	TWeakObjectPtr<ASoccerCharacter> Runner;               // the man on the ball
	TMap<TWeakObjectPtr<ASoccerCharacter>, float> AheadOf; // opponents, and how far along his run they were in the last frame (cm)

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;
};
