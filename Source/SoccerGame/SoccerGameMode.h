#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SoccerTypes.h"
#include "SoccerGameMode.generated.h"

class ASoccerGameState;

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

protected:
	ASoccerGameState* GetSoccerState() const;
	void TickMatchClock();

	FTimerHandle ClockTimer;
	FTimerHandle DebugShotTimer;
	int32 DebugShotIndex = 0;
	bool bDebugDemoOn = false;
};
