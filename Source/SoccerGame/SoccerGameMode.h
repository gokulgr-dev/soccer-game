#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SoccerTypes.h"
#include "SoccerGameMode.generated.h"

class ASoccerCharacter;
class ASoccerGameState;
class USoccerFormation;

UCLASS()
class SOCCERGAME_API ASoccerGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASoccerGameMode();

	/** Length of one half in seconds (2 x 3 min match). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer", meta = (ClampMin = "1"))
	float HalfLengthSeconds = 180.f;

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void OnGoalScored(ETeam Team, FVector Location);

	/** The character Blueprints spawned for each team (BP_Cat_Player / BP_Duck_Player). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TSubclassOf<ASoccerCharacter> CatClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TSubclassOf<ASoccerCharacter> DuckClass;

	/** Slots for each team (DA_Formation_2_2). Empty means the built-in 2-2 defaults. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TObjectPtr<USoccerFormation> Formation;

	/** Spawns 5 Cats and 5 Ducks on their formation slots, each with an ASoccerAIController. Once only; skipped in maps with no ball. */
	void SpawnTeams();

	virtual void StartPlay() override;

	/** With a ball in the level, the human player takes the Cat nearest it; otherwise (test maps) the engine default pawn. */
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

	/** Console / F9 in PIE: fires every GameState event once so UI, crowd and audio can test their bindings. */
	UFUNCTION(Exec)
	void SoccerDebugEvents();

	/** F5 / F6 in PIE: plays "Barge" or "Celebrate" on every SoccerCharacter (SEN-100). */
	UFUNCTION(Exec)
	void SoccerDebugMontage(const FString& Which);

	/** F7 in PIE: toggles every SoccerCharacter running a circle, alternating jog and sprint (SEN-100). */
	UFUNCTION(Exec)
	void SoccerDebugRun();

	/**
	 * F10 / -ExecCmds: loops run, barge, celebration on every SoccerCharacter, for watching all of SEN-100 hands-free.
	 * "SoccerDebugDemo shots" also saves a game screenshot every second to Saved/Screenshots (for review without a person).
	 */
	UFUNCTION(Exec)
	void SoccerDebugDemo(const FString& Option = TEXT(""));

	/**
	 * -ExecCmds: hands every character to the AI (no human) and logs score, time to first goal and clumping every 5 s.
	 * shortcut: after a goal it puts the ball back on the centre spot and resumes play after 2 s. SEN-108 replaces that.
	 */
	UFUNCTION(Exec)
	void SoccerDebugAIMatch();

protected:
	UFUNCTION()
	void OnAIMatchEvent(EMatchEvent Event, FVector Location);
	void ReportAIMatch();

	ASoccerGameState* GetSoccerState() const;
	void TickMatchClock();

	FTimerHandle ClockTimer;
	FTimerHandle DebugShotTimer;
	int32 DebugShotIndex = 0;
	bool bDebugDemoOn = false;
	bool bTeamsSpawned = false;
	FTimerHandle AIMatchTimer;
	float AIMatchStart = 0.f;
	float FirstGoalTime = -1.f;
	int32 ClumpedSamples = 0;
};
