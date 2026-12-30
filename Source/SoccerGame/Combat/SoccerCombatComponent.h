#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SoccerCombatComponent.generated.h"

class ASoccerCharacter;
class UAnimMontage;
class UCameraShakeBase;

/** Where a man is between being knocked over and running again. */
enum class ERecovery : uint8 { None, Falling, Lying, GettingUp, Balancing };

/**
 * Combat on every ASoccerCharacter (SEN-112): the flying-kick tackle, the stomp, and the victim's hit, lie-down and get-up.
 * The montages live on ASoccerCharacter (per Cat/Duck Blueprint); this holds the state and the tuning.
 * The tackle itself (lunge, ball win, foul report) stays in ASoccerCharacter::Tackle; it calls BeginFlyingKick and Impact here.
 */
UCLASS(ClassGroup = "Soccer", meta = (BlueprintSpawnableComponent))
class SOCCERGAME_API USoccerCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoccerCombatComponent();

	/** A downed opponent within this distance (cm) can be stomped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float StompRange = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float StompCooldown = 1.f;

	/** The victim lies on the ground for a random time in this range (s), measured after the fall clip ends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat")
	FVector2f DownTimeRange = FVector2f(1.5f, 3.f);

	/** A fall clip longer than this (s) is played faster to fit it (the Mixamo FallBack runs 4.6 s, most of it lying still). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0.1"))
	float MaxFallTime = 1.6f;

	/** Used for the get-up when the character has no GetUp montage (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float GetUpFallbackTime = 1.f;

	/** Real seconds both fighters freeze at the moment of impact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float HitStopTime = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0.001", ClampMax = "1"))
	float HitStopDilation = 0.02f;

	/** Played at the impact for cameras near the victim. Null = none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat")
	TSubclassOf<UCameraShakeBase> ImpactShake;

	/**
	 * A stomp or head kick lands on the montage's Impact notify, but never later than this (s) after the press: Maya's Cat stomp (SH05) is a
	 * 3.7 s leap that only comes down at about 3 s, by when the victim would be up and gone.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0.01"))
	float StompMaxImpactDelay = 1.f;

	/** The notify path (USoccerImpactNotify) only lands if the victim is this close (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float ImpactMaxDistance = 220.f;

	/** The flying kick looks for a victim this far ahead (cm) inside the cone below. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float KickSearchDistance = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "-1", ClampMax = "1"))
	float KickSearchMinDot = 0.3f;

	/** Tripped, he lies there for a random time in this range (s): shorter than after a kick. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat")
	FVector2f TripDownTimeRange = FVector2f(0.2f, 0.7f);

	/** A leg that meets his at this speed (cm/s, his own run included) or more takes his feet away; less only makes him stumble. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float TripSpeed = 380.f;

	/** Back on his feet he needs this long (s) to find his balance: he can walk at once and run at the end of it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float BalanceTime = 0.6f;

	/** True from the hit until the get-up has finished. Downed players cannot act and cannot be tackled again; a stomp needs it. */
	UFUNCTION(BlueprintPure, Category = "Soccer|Combat")
	bool IsDowned() const { return bDowned; }

	ERecovery GetRecovery() const;
	bool IsOnFront() const { return bOnFront; }
	/** 0..1: how much of his speed he has while he finds his balance. */
	float GetBalance() const;

	/** His legs are taken from under him by a leg that moves at Blow (cm/s, world). He goes over the way his run and the blow send him, with the speed he had. */
	void Trip(const FVector& Blow);

	/** His feet go with the blow and the rest of him with his run: true = he comes down on his front. Pure, for the tests. */
	static bool FallsForward(const FVector& Facing, const FVector& Run, const FVector& Blow);

	/** The flying kick's victim: the opponent in front, preferring the ball carrier. Null if nobody is there. */
	ASoccerCharacter* FindKickVictim() const;

	/** Turns the flying-kick montage's leap towards the victim, scales it to end at him, and plays it. Returns its length, 0 if there is none. */
	float BeginFlyingKick(ASoccerCharacter* Victim);

	/** Forgets a kick or a stomp whose hit has not landed yet. */
	void CancelAttack();

	/** The same button near a downed opponent: stomp or head kick, reported to the foul judge. False if nobody can be stomped. */
	UFUNCTION(BlueprintCallable, Category = "Soccer|Combat")
	bool TryStomp();

	/**
	 * The hit lands. Victim null = the one BeginFlyingKick picked (the USoccerImpactNotify path, only if within ImpactMaxDistance).
	 * Knocks the victim down, then hit-stop, camera shake and the BigHit event. Safe to call twice for the same hit.
	 */
	void Impact(ASoccerCharacter* Victim = nullptr);

	/** Victim side: falls (the paired Maya clip if the character has one), lies for a random time, gets up. */
	void ReceiveHit(ASoccerCharacter* Attacker);

	/** Victim side of a stomp or head kick: someone already lying reacts (HitFromStompMontage), then goes on lying. */
	void ReceiveStomp();

	/** Back on his feet at once, without the get-up clip: a camera cut hides it (free kick). */
	void StandUp();

	/** Playback rate and real duration (s) of a fall clip of Length that starts at Start: played faster if what is left exceeds MaxFall. */
	static void ComputeFall(float Length, float Start, float MaxFall, float& OutRate, float& OutDuration);

	/** Stomp target rule (pure, for the tests): a downed opponent that is not the referee and is within Range. */
	static bool IsStompable(bool bVictimDowned, bool bSameTeam, bool bVictimIsReferee, float Distance2D, float Range);
	/** Lerps the range by a 0..1 roll. */
	static float PickDownTime(const FVector2f& Range, float Roll);

	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	ASoccerCharacter* Self() const;
	void FaceTowards(const FVector& Location) const;
	/** Off his feet, from here on no other move of his counts. */
	void GoDown();
	void LieAfter(float Fall, const FVector2f& Range);
	void StartLying();
	void StartGetUp();
	void FinishGetUp();
	void ReleaseHitStop();

	bool bDowned = false;
	bool bOnFront = false;
	bool bGettingUp = false;
	float BalanceUntil = 0.f;
	float NextStompTime = 0.f;
	TWeakObjectPtr<ASoccerCharacter> PendingVictim;
	TWeakObjectPtr<ASoccerCharacter> HitStopOther;
	FTimerHandle LieTimer;
	FTimerHandle HitStopTimer;
	FTimerHandle StompTimer;
	bool bStompPending = false; // TryStomp's hit has not landed yet (it needs a downed victim and a standing attacker)
	float LieStart = 0.f;
	float LieUntil = 0.f;
};
