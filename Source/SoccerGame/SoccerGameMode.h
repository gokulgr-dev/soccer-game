#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SoccerTypes.h"
#include "SoccerJitterProbe.h"
#include "Rules/SoccerFoulRules.h"
#include "SoccerGameMode.generated.h"

class ASoccerCharacter;
class ASoccerReferee;
class USoccerFoulComponent;
class USoccerConfrontationComponent;
class USoccerReplayComponent;
class USoccerSetPieceComponent;
class ASoccerBall;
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

	/** The goal moment, from the ball crossing the line to the reset for the kickoff (s of game time; the slow motion makes it about 1 s longer to watch). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float CelebrationSeconds = 11.5f;

	/** The ball hits the net in slow motion: this fraction of normal speed, for this long (s of game time), then it eases back in the same time again. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0.05", ClampMax = "1"))
	float GoalSlowMotion = 0.3f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float GoalSlowMotionSeconds = 0.35f;

	/** A main button skips the rest of the goal moment once this long (s, real time) has passed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float GoalSkipAfterSeconds = 1.f;

	/** A ball that goes out over or beside the net is left to hit it for this long (s) before the restart. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float OutAtNetSeconds = 0.8f;

	/** Players and ball stand in place after a reset before the whistle starts play (s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float KickoffDelaySeconds = 3.f;

	/** Pause between the halves, while the teams swap ends (s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float HalfTimeSeconds = 5.f;

	/**
	 * Called by ASoccerGoal. Ignored unless the phase is Playing (the ball rolling in the net, the final whistle).
	 * The clock stops during the celebration and kickoff, so a goal with 1 s left is followed by that last second of play.
	 */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void OnGoalScored(ETeam Team, FVector Location);

	/** Ends the goal moment now and goes on to the kickoff exactly as if it had run out. False if there is none, or it has only just started. */
	bool SkipGoalMoment();
	bool CanSkipGoalMoment() const;

	/** True from a goal until the teams line up for the kickoff. */
	bool IsCelebrating() const;

	/** The ball is out beside a goal and its restart is on the way: nobody may play it until then. */
	bool IsWaitingForRestart() const { return OutUntil >= 0.f; }

	/** Seconds until the whistle once the teams have lined up, 0 at any other time. For the HUD. */
	float GetKickoffCountdown() const;

	/** Speed of the game Time seconds after a goal. Pure, for the test. */
	static float ComputeSlowMotion(float Time, float Hold, float Rate);

	/** The last goal scorer, for the camera cut onto the celebration (SEN-115). */
	TWeakObjectPtr<ASoccerCharacter> LastScorer;

	/** World time of the last kickoff whistle (s). The player's control stays put for a while after it. */
	float LastKickoffTime = -1000.f;

	/** The team that kicked off is still playing out from it: true until the other side touches the ball. */
	bool bBuildUp = false;

	/** Whoever takes this kickoff, until his first touch: a pass. */
	TWeakObjectPtr<ASoccerCharacter> KickoffTaker;

	/** Reloads the level: a fresh 0-0 match from kickoff. The full-time screen's Restart button calls this. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void RestartMatch();

	/**
	 * Out-of-bounds test. True if Ball is past a touchline, or past a goal line outside the goal mouth (the goal trigger
	 * decides those). Fills the restart spot (just inside the line) and the direction pointing back onto the pitch.
	 */
	static bool ComputeOutOfBounds(const FVector& Ball, FVector& OutSpot, FVector& OutInward);

	static ETeam OtherTeam(ETeam Team) { return Team == ETeam::Cat ? ETeam::Duck : ETeam::Cat; }

	/** The character Blueprints spawned for each team (BP_Cat_Player / BP_Duck_Player). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TSubclassOf<ASoccerCharacter> CatClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TSubclassOf<ASoccerCharacter> DuckClass;

	/** Slots for each team (DA_Formation_2_2). Empty means the built-in 2-2 defaults. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TObjectPtr<USoccerFormation> Formation;

	/** The Blueprint spawned as the referee (BP_Referee). Empty: no referee, and a card is shown after a short pause. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Teams")
	TSubclassOf<ASoccerReferee> RefereeClass;

	/** Judges every tackle (SEN-113). Thresholds come from DA_FoulRules. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer|Rules")
	TObjectPtr<USoccerFoulComponent> Fouls;

	/** Red-card confrontation, goal celebrations and the taunt (SEN-114). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer|Rules")
	TObjectPtr<USoccerConfrontationComponent> Confrontation;

	/** Records play and shows a goal again after the celebration. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<USoccerReplayComponent> Replay;

	/** Walks everyone to his place after a foul and runs the free kick. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer|Rules")
	TObjectPtr<USoccerSetPieceComponent> SetPiece;

	/** Without a referee, the card goes up after this long (s), and play restarts CardHoldSeconds after that. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float NoRefereeCardDelay = 1.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Flow", meta = (ClampMin = "0"))
	float NoRefereeCardHold = 2.5f;

	/**
	 * A foul stops play (called by USoccerFoulComponent). Phase becomes Stoppage, the whistle and Foul events fire, the players walk
	 * to their places and the referee shows the card; then the fouled team takes the free kick and play resumes with it. Ignored unless the phase is Playing.
	 */
	void BeginFoulStoppage(const FFoulCall& Call);

	/** True for FoulRules.RestartGraceSeconds after a free kick: plain contact tackles are not called (see USoccerFoulRules). */
	bool IsInFoulGrace() const { return GetWorld() && GetWorld()->GetTimeSeconds() < FoulGraceUntil; }

	/** Console / -ExecCmds: "SoccerDebugConfront argue|shove|none|window [Delay] [human]" forces the next red card's choice ("window" forces nothing: a human gets the 4 s window), then has the Cat nearest the ball foul a Duck for a red card; "human" makes the player-controlled Cat the offender (SEN-114). */
	UFUNCTION(Exec)
	void SoccerDebugConfront(const FString& Choice = TEXT("argue"));

	/** Console / -ExecCmds: "SoccerDebugFoul plain|yellow|red|stomp [DelaySeconds] [cat|duck|human] [X Y]" has the Cat (or Duck) nearest the ball foul the nearest opponent, there or at X Y. */
	UFUNCTION(Exec)
	void SoccerDebugFoul(const FString& Args = TEXT("yellow"));

	/** Spawns 5 Cats and 5 Ducks on their formation slots, each with an ASoccerAIController. Once only; skipped in maps with no ball. */
	void SpawnTeams();

	/** True until the front-end flow calls BeginMatchFromMenu (automation skips straight to play). */
	bool IsWaitingForMenu() const { return bWaitingForMenu; }

	/** Applies saved settings and kicks off the clock and first whistle. */
	void BeginMatchFromMenu();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Console: reloads the level (same as RestartMatch), after an optional delay in seconds so a script can queue it. */
	UFUNCTION(Exec)
	void SoccerRestart(const FString& DelaySeconds = TEXT(""));

	/**
	 * Console / -ExecCmds: restarts the match from a fresh kickoff with halves of this many seconds, so a whole match
	 * can be tested quickly. Meant for the start of a match (scores and ends reset).
	 */
	UFUNCTION(Exec)
	void SoccerDebugMatch(const FString& HalfSeconds);

	/**
	 * -ExecCmds: saves a game screenshot (UI included) every frame to Saved/Screenshots (SEN108_0000.png ...) until the match reaches
	 * full time. With -benchmark -fps=30 the frames play back at real speed: the source for a test video.
	 */
	UFUNCTION(Exec)
	void SoccerDebugShots();

	/**
	 * -ExecCmds: "SoccerDebugBall X Y Z VX VY DelaySeconds" puts the ball there with that ground velocity after the delay,
	 * so edge cases (out of bounds, a goal in the last second, a goal at half time) can be scripted headless.
	 */
	UFUNCTION(Exec)
	void SoccerDebugBall(const FString& Args);

	/** With a ball in the level, the human player takes the Cat nearest it; otherwise (test maps) the engine default pawn. */
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

	/** Console / F9 in PIE: fires every GameState event once so UI, crowd and audio can test their bindings. */
	UFUNCTION(Exec)
	void SoccerDebugEvents();

	/** F5 / F6 in PIE: plays "Barge", "Pass", "Shot" or (anything else) the celebration on every SoccerCharacter (SEN-100, SEN-152). */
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
	 * The match flow (SEN-108) handles goals and resets as in a real match; this only logs the score, phases and events.
	 */
	UFUNCTION(Exec)
	void SoccerDebugAIMatch();

	/**
	 * -ExecCmds (SEN-109): after a short warm-up, samples frame, game, render and GPU time for this many seconds,
	 * logs avg / 1% low / worst and the movement-shake counts (SEN-207), then quits. Use with SoccerDebugAIMatch on a real (non -nullrhi) -game run.
	 */
	UFUNCTION(Exec)
	void SoccerDebugPerf(const FString& Seconds = TEXT("30"));

	/** -ExecCmds with -benchmark -fps=20: saves one screenshot per frame for this many seconds (PERFCLIP_nnnn), then quits. */
	UFUNCTION(Exec)
	void SoccerDebugClip(const FString& Seconds = TEXT("20"));

protected:
	int32 ClipFrames = 0, ClipFrame = 0;
	FDelegateHandle ClipHandle;
	FTimerHandle PerfTimer;
	FDelegateHandle PerfFrameHandle;
	TArray<float> PerfFrameMs, PerfGameMs, PerfRenderMs, PerfGpuMs;
	TMap<TWeakObjectPtr<ASoccerCharacter>, FSoccerJitterProbe> JitterProbes;
	/** What open play looks like, for SoccerDebugPerf. Seconds; Carrying and OpenPasses are the man on the ball's, the rest all outfield players'. */
	struct FPlayStats { double Carrying = 0.0, OpenPasses = 0.0, Played = 0.0, Sprinting = 0.0, Running = 0.0, Sideways = 0.0; } PlayStats;
	void SamplePlay();
	TWeakObjectPtr<ASoccerCharacter> LoggedToucher;
	void SamplePerfFrame();
	void FinishPerf();

	UFUNCTION()
	void OnAIMatchEvent(EMatchEvent Event, FVector Location);
	UFUNCTION()
	void OnAIPhase(EMatchPhase Phase);
	UFUNCTION()
	void OnAIScore(int32 Cats, int32 Ducks);
	UFUNCTION()
	void OnAITime(float SecondsLeft);
	void ReportAIMatch();

	ASoccerGameState* GetSoccerState() const;
	ASoccerBall* GetBall();
	void TickMatchClock();

	// ---- Match flow (SEN-108) ----
	/** 0-0, first half, Cats kick off. */
	void StartMatch();
	/** Resets players and ball for a restart, shows the Kickoff event, and starts play after KickoffDelaySeconds. */
	void StartKickoff(ETeam KickingTeam);
	UFUNCTION()
	void BeginPlaying();
	// The replay ends the celebration behind its wipe, and comes back for the kickoff.
	friend class USoccerReplayComponent;
	UFUNCTION()

	void KickoffAfterGoal();
	/** Gives the players and the clock back after a goal moment. Safe to call when there is none. */
	void EndGoalMoment();
	float GoalRealTime = 0.f;
	/** The ball went out at a net: the restart it will get at OutUntil (game time). */
	float OutUntil = -1.f;
	ETeam OutReceiver = ETeam::Cat;
	FVector OutSpot = FVector::ZeroVector;
	FVector OutInward = FVector::ZeroVector;
	void EndHalf();
	UFUNCTION()
	void StartSecondHalf();
	/** Puts everyone on their formation spot, facing the ball, and stops them. */
	void ResetPositions();
	/** The nearest forward on the ball and the next one beside it, both in their own half. If the player's team kicks off, the player takes it. */
	void PlaceKickoffPair(ETeam KickingTeam, const FVector& Attack);
	/** Freezes (or releases) every character's movement while the match is not being played. */
	void SetCharactersFrozen(bool bFrozen);
	/** Swaps (or restores) the ends: mirrors the formation spots and flips which goal each team scores in. */
	void SetSidesSwapped(bool bSwapped);
	/** Ball on BallSpot, handed to the nearest outfielder of Team, standing just behind it facing Facing. */
	bool GiveBall(ETeam Team, const FVector& BallSpot, const FVector& Facing);

	FTimerHandle PhaseTimer;
	FTimerHandle FoulTimer;
	FFoulCall ActiveFoul;
	float FoulGraceUntil = 0.f;
	/** The card and any argument are over: the free kick may be taken. Also the failsafe for a stuck referee. */
	void ResumeAfterFoul();
	/** The free kick has been struck (or given up): play is on. Safe to call twice; the last failsafe of a stoppage. */
	void EndFoulStoppage();
	/** The referee has shown the card: a red one goes on to the confrontation and the send-off, anything else resumes at once. */
	void AfterCardSequence();
	ASoccerReferee* FindReferee() const;
	bool bDebugShots = false;
	int32 DebugFrameIndex = 0;
	float DebugShotsEndTime = -1.f;
	ETeam PendingKickoffTeam = ETeam::Cat;
	TWeakObjectPtr<ASoccerBall> CachedBall;
	int32 AITimeTicks = 0;

	FTimerHandle ClockTimer;
	FTimerHandle DebugShotTimer;
	int32 DebugShotIndex = 0;
	bool bDebugDemoOn = false;
	bool bTeamsSpawned = false;
	bool bWaitingForMenu = false;
	bool bMatchBegun = false;
	FTimerHandle AIMatchTimer;
	void ApplyMatchSettings();
	void ApplyDifficulty(int32 Level);
	void SpawnLocalTwoPlayer();
	float AIMatchStart = 0.f;
	float FirstGoalTime = -1.f;
	int32 ClumpedSamples = 0;
};
