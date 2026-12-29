#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SoccerReplay.generated.h"

class ACameraActor;
class ASoccerBall;
class ASoccerCharacter;
class ASoccerGameMode;

/** The rules of a goal replay, without a world. Times are match seconds, cm. */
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
}

/**
 * Remembers the last seconds of play (every player's bones, and the ball) and shows them again after a goal.
 * The real players are moved through it, not copies, so furs, hats and tails come along; the kickoff that follows puts everybody in place,
 * exactly as it does without a replay.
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

	/** Starts the replay of the goal just scored. False if there is nothing to show or nobody watching: go on without. */
	bool Start(ASoccerCharacter* Scorer);

	/** The last wipe, then the kickoff. */
	void Finish();

	/** From the first wipe until the kickoff is behind the last one. */
	bool IsPlaying() const { return Stage != EStage::Off; }

	/** True while old pictures are on the screen. */
	bool IsShowing() const { return Stage == EStage::Showing || Stage == EStage::Leaving; }

	/** 0 = no wipe, 1 = it covers the picture, 2 = gone again. */
	float GetWipe() const { return Wipe; }

	/** Forgets what was recorded: positions jump at a restart. */
	void Reset();

	/** A goal: record on for a moment, for the ball in the net. */
	void MarkGoal();

	/** Gives players and ball back to the match. The kickoff places them. */
	void Stop();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	enum class EStage : uint8 { Off, Covering, Showing, Leaving };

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

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;
};
