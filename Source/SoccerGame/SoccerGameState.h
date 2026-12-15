#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "SoccerTypes.h"
#include "SoccerGameState.generated.h"

class ASoccerCharacter;

/*
 * Event contract (SEN-99). HUD, crowd and audio bind to these; do not rename them.
 * Get it in Blueprint with: Get Game State -> Cast To SoccerGameState -> Bind Event to ...
 *
 *   OnScoreChanged(Cats, Ducks)        After every goal, and once at kickoff with 0-0.
 *   OnMatchTimeChanged(SecondsLeft)    Once per second while the phase is Playing, and once at the start of each half
 *                                        (during Kickoff) with the full half length.
 *   OnMatchPhaseChanged(Phase)         Kickoff (start of each half and after every goal), Playing, HalfTime, FullTime,
 *                                        Stoppage (a foul: whistle, card, then Playing again at the free kick).
 *   OnCardShown(Player, Card)          When the referee shows Yellow or Red. Player->CardState is already updated.
 *   OnMatchEvent(Event, Location)      One-shot cue for audio, crowd and camera. Location is in world space:
 *                                        Goal     ball position as it crosses the line
 *                                        Foul     where the foul happened
 *                                        Card     the carded player's position
 *                                        Kickoff  the centre spot (players and ball are in place, play starts after the delay)
 *                                        Whistle  the centre spot: play starts, half time, full time
 *                                        BigHit   where a tackle won the ball
 *                                        Taunt    the taunting player
 *
 * Testing: in PIE press F9 (or type SoccerDebugEvents in the console) to fire every event once.
 */

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnScoreChanged, int32, Cats, int32, Ducks);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMatchTimeChanged, float, SecondsLeft);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMatchPhaseChanged, EMatchPhase, Phase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCardShown, ASoccerCharacter*, Player, ECardType, Card);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMatchEvent, EMatchEvent, Event, FVector, Location);

UCLASS()
class SOCCERGAME_API ASoccerGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnScoreChanged OnScoreChanged;

	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnMatchTimeChanged OnMatchTimeChanged;

	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnMatchPhaseChanged OnMatchPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnCardShown OnCardShown;

	UPROPERTY(BlueprintAssignable, Category = "Soccer|Events")
	FOnMatchEvent OnMatchEvent;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	int32 CatsScore = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	int32 DucksScore = 0;

	/** Seconds left in the current half. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	float MatchTime = 0.f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	EMatchPhase MatchPhase = EMatchPhase::Kickoff;

	/** True in the second half: the teams have swapped ends. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	bool bSidesSwapped = false;

	/** +1 if Team attacks the +X goal, -1 for the -X goal. Cats attack +X in the first half, and the ends swap at half time. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	float GetAttackSign(ETeam Team) const { return AttackSignFor(Team, bSidesSwapped); }

	static float AttackSignFor(ETeam Team, bool bSwapped) { return (Team == ETeam::Cat) != bSwapped ? 1.f : -1.f; }

	// Setters: change the value and broadcast. Only the GameMode (and the referee, for cards) should call them.
	void AddGoal(ETeam Team);
	void SetMatchTime(float SecondsLeft);
	void SetMatchPhase(EMatchPhase Phase);

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void ShowCard(ASoccerCharacter* Player, ECardType Card);

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void BroadcastMatchEvent(EMatchEvent Event, FVector Location) { OnMatchEvent.Broadcast(Event, Location); }

	/** Fires every event once with dummy values, for testing bindings. */
	void FireDebugEvents();
};
