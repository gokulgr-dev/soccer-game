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

	/** A ball that comes to him is first touched this near (cm, from his centre): a toe's reach and the ball's radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float FirstTouchReach = 55.f;

	/** Meeting it faster than this (cm/s, his own run included) makes a heavy touch: the ball comes off him with HeavyTouchBounce of that speed. In AI matches half the balls come under 850, one in 15 over this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float HeavyTouchSpeed = 1150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float HeavyTouchBounce = 0.15f;

	/** A man as the ball meets him (cm): how wide from his middle, how high, and how much of the speed into him comes back. With the ball it is just wide enough to close a wall of men 95 cm apart. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float BodyRadius = 23.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float BodyHeight = 170.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float BodyBounce = 0.25f;

	/** Blocked or saved at more than this (cm/s) it was a shot, and worth a replay. */
	static constexpr float ShotSpeed = 1300.f;

	/** Standing, turning on the spot: the ball lies this far in front of him (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float DribbleLead = 62.f;

	/** While he swings for a pass or shot: where the kicking foot of the clips arrives (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float KickLead = 75.f;

	/** The ball runs this many degrees to the right of straight ahead: on the right foot, and in view of the camera behind the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble")
	float DribbleAngle = 22.f;

	/** How hard the ball is pulled to the lead point, 1/s. Higher = tighter control. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float DribbleStiffness = 6.f;

	/** Running, a toe this close to the ball (cm, to its surface) on its way forward plays it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float TouchReach = 9.f;

	/** Between touches the grass takes this much off its speed (cm/s2), on top of the damping. More = knocked further ahead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float TouchDrag = 250.f;

	/** The most the grass may take off it (cm/s2) when he runs slower than he did at the touch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Dribble", meta = (ClampMin = "0"))
	float MaxTouchDrag = 900.f;

	/** Ground velocity that takes the ball from Ball to Meet in Gap seconds while it loses Drag cm/s2. */
	static FVector ComputeTouchVelocity(const FVector& Ball, const FVector& Meet, float Gap, float Drag);

	/** The last touch of a running foot, and whether the ball now rolls free (nothing steers it). For the tests and the drill. */
	struct FTouch { float Time = -10.f; bool bRight = false; bool bFoot = false; };
	const FTouch& GetTouch() const { return Touch; }
	bool IsRollingFree() const { return Dribbler && bRolling; }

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

	/** Who kicked it, until somebody has it at his feet. Not changed when it comes off a man: a deflected shot is still his goal. */
	ASoccerCharacter* GetLastKicker() const { return Shooter.Get(); }

	/** Releases the ball from any dribbler and sets its velocity (cm/s). Kicker, if given, can't regain it for KickerIgnoreTime. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void Kick(FVector Velocity, ASoccerCharacter* Kicker = nullptr, float Curl = 0.f);

	/** How fast its side spin turns its flight now (rad/s, + = to the right). */
	float GetCurl() const;
	static constexpr float MaxCurl = 0.35f;
	static constexpr float CurlPerSpin = 0.01f; // 35 rad/s, five and a half turns a second, for the most curl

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
	/** In his own box the AI keeper has it with his hands (ASoccerAIController::ActKeeper). */
	static bool IsKeepersBall(const ASoccerCharacter& Player, const FVector& At);
	/** Stops it at the first body on its way in this frame and lets it come off him. False = nobody was in the way. */
	bool ComeOffBody(float DeltaSeconds);
	FVector LastAt = FVector::ZeroVector;
	TWeakObjectPtr<ASoccerCharacter> Shooter;
	TWeakObjectPtr<ASoccerCharacter> IgnoredKicker;
	float IgnoreKickerUntil = 0.f;
	/** Running: a foot plays it to where a foot will be some steps on, and until then it rolls free. */
	void TickDribble(float DeltaSeconds);
	/** Where a foot meets the ball Seconds from now, if he runs on as he does. */
	FVector MeetPoint(float Seconds, bool bRight) const;
	/** Another man, or a skill move in between: nothing of the run so far counts for the next touch. */
	void ForgetRun();
	FTouch Touch;
	bool bRolling = false;
	FVector Nudge = FVector::ZeroVector; // part of its velocity that is only a foot shoving it out of the way
	float NextTouch = 0.f;    // when a foot should be there again
	float StepTime = 0.27f;   // s from one foot coming through to the other
	float LastStep = -10.f;
	float ToeReach = 26.f;    // how far a toe gets in front of him, cm: learnt from his steps, and the Duck's until then (the Cat's is 20)
	float LastToe[2] = { 0.f, 0.f };
	bool bToeRises[2] = { false, false };
	float TurnRate = 0.f, LastWay = 0.f; // deg/s, deg: how his run bends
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
