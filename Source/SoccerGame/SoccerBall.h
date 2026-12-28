#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerBall.generated.h"

class UStaticMeshComponent;
class ASoccerCharacter;

/*
 * Chaos-simulated ball with soft-attach dribbling (SEN-106). The ball never stops simulating: while someone dribbles,
 * Tick steers its ground velocity toward a point just ahead of their feet, so it rolls, bounces off posts and can be
 * knocked loose like a real ball.
 */
UCLASS()
class SOCCERGAME_API ASoccerBall : public AActor
{
	GENERATED_BODY()

public:
	ASoccerBall();

	/** Swap the mesh for SM_Ball in a Blueprint child. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** A running player this close (2D, cm) to a free ball starts dribbling it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float PickupRadius = 110.f;

	/** The player must be moving at least this fast (cm/s) to pick the ball up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float PickupMinSpeed = 50.f;

	/** A standing player (slower than PickupMinSpeed) still takes a free ball that rolls this close (cm): two players pinned together must not leave the ball dead between them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float StandingPickupRadius = 75.f;

	/** Only a ball lower than this above the player's feet (cm) can be picked up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float PickupMaxHeight = 50.f;

	/** A ball faster than this (cm/s, ground speed) runs past players instead of being trapped dead (a hard shot). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float PickupMaxBallSpeed = 1800.f;

	/** Where the ball is steered to: this far ahead of the dribbler (cm), further while sprinting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float DribbleLead = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float SprintDribbleLead = 150.f;

	/** The ball runs this many degrees to the right of straight ahead: on the right foot, and in view of the camera behind the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble")
	float DribbleAngle = 22.f;

	/** How hard the ball is pulled to the lead point, 1/s. Higher = tighter control. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float DribbleStiffness = 6.f;

	/** Running, each touch of the foot sends the ball this much (cm) further ahead before he catches up with it. 0 = it glides at a fixed distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float TouchRoll = 55.f;

	/** Seconds from one touch to the next at a run, at most: he then nudges it anyway. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0.1"))
	float MaxTouchGap = 0.75f;

	/** How far (0..1 of TouchRoll) the ball is ahead of its nearest, Since seconds after a touch with the next one Gap seconds after that. */
	static float TouchCurve(float Since, float Gap) { return FMath::Sin(PI * FMath::Clamp(Since / FMath::Max(Gap, 0.05f), 0.f, 1.f)); }

	/** The dribble is lost when the ball gets this far (2D, cm) from the dribbler. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float DribbleBreakDistance = 210.f;

	/** The last kicker can't pick the ball straight back up for this long (s), so a pass leaves their feet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float KickerIgnoreTime = 0.4f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<ASoccerCharacter> Dribbler;

	/** Last character to dribble or kick the ball. The match flow uses it for the scorer and for out-of-bounds possession. */
	UPROPERTY(Transient)
	TWeakObjectPtr<ASoccerCharacter> LastToucher;

	/** Who the pass under way is meant for. Set by the passer right after his Kick; any new touch, kick or release forgets it. */
	UPROPERTY(Transient)
	TWeakObjectPtr<ASoccerCharacter> PassTarget;

	/** PassTarget while the ball still rolls towards him: null once it has gone past him, stopped, or he is on the ground. */
	ASoccerCharacter* GetReceiver() const;

	/** Low enough for this player's feet (PickupMaxHeight): a ball over his head is not his to trap or kick. */
	bool IsAtFeetOf(const ASoccerCharacter& Player) const;

	/** True just after this player kicked or lost the ball: they can't take or kick it again yet. */
	bool IsLockedOut(const ASoccerCharacter* Player) const;

	/** Releases the ball from any dribbler and sets its velocity (cm/s). Kicker, if given, can't regain it for KickerIgnoreTime. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void Kick(FVector Velocity, ASoccerCharacter* Kicker = nullptr);

	/** Character starts dribbling the ball (soft attach; the ball keeps simulating). */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void AttachToDribbler(ASoccerCharacter* Character);

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void Release();

	/** A keeper takes it in his hands: it goes where they go until he throws it, or Release. Nobody can tackle it away. */
	void HoldBy(ASoccerCharacter* Keeper);
	bool IsHeld() const { return bHeld; }

	/** A free kick: nobody may play the ball until Taker strikes it (null = nobody at all yet). Kick, Release and AttachToDribbler end it. */
	void SetDead(ASoccerCharacter* Taker);
	bool IsDead() const { return bDead; }

	/** Who may play a dead ball: the taker, and nobody while there is none. Pure, for the test. */
	static bool MayPlayDead(const ASoccerCharacter* Player, const ASoccerCharacter* Taker) { return Player && Player == Taker; }

	/** Ground velocity that steers the ball from BallLocation toward the dribbler's lead point (Z untouched by callers). */
	static FVector ComputeDribbleVelocity(const FVector& BallLocation, const FVector& DribblerLocation, const FVector& DribblerForward,
		const FVector& DribblerVelocity, float Lead, float Stiffness);

	virtual void Tick(float DeltaSeconds) override;

private:
#if !UE_BUILD_SHIPPING
	void LogBodyPass(const FVector& Now);
	FVector PassFrom = FVector::ZeroVector;
	TWeakObjectPtr<ASoccerCharacter> LastPassed;
	float LastPassTime = -10.f;
#endif
	TWeakObjectPtr<ASoccerCharacter> IgnoredKicker;
	float IgnoreKickerUntil = 0.f;
	/** Sees the running feet meet the ball: returns TouchCurve for now. */
	float TickTouches();
	float LastTouch = -10.f, TouchGap = 0.5f, LastFoot = 0.f;
	/** A foot moves it over the grass: it rolls as fast as it goes, instead of sliding until friction has turned it. */
	void Push(const FVector& Velocity);
	void EndHold();
	bool bHeld = false;
	/** A human in control of the keeper may keep it in his hands this long (s); then it is at his feet. The AI throws it sooner by itself. */
	static constexpr float MaxHumanHold = 6.f;
	float HeldSince = 0.f;
	FVector HeldFrom = FVector::ZeroVector; // where his hands met it
	bool bDead = false;
	TWeakObjectPtr<ASoccerCharacter> DeadBallTaker;
};
