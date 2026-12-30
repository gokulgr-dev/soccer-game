#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SoccerTypes.h"
#include "SoccerMenuTypes.h"
#include "Camera/SoccerGoalShots.h"
#include "SoccerPlayerController.generated.h"

class ACameraActor;
class ASoccerCharacter;
class UInputAction;
class ASoccerReferee;
class UInputMappingContext;
class USoccerSetPieceComponent;
class UTextBlock;
class UUserWidget;
class UWidget;
struct FInputActionValue;
enum class EConfrontationChoice : uint8;

/*
 * SEN-106: the human player. Enhanced Input (IMC_Soccer, keyboard and gamepad) drives the possessed ASoccerCharacter's
 * shared actions (Pass, Shoot, Tackle, SetSprinting), and a low camera behind the player follows play.
 *
 *   Move        WASD / left stick       relative to the camera: up = away from it
 *   Look        Mouse / right stick     turns the camera, and with it the direction you run and aim
 *   Camera      C / D-pad up            behind the player, or broadcast (side-on)
 *   Sprint      Shift / RT (hold)
 *   Walk        Left Ctrl (hold); on a pad, tilt the stick a little
 *   Pass        E / A
 *   Shoot       Space / B (hold to charge, 0-1 s)
 *   Tackle      Q / X
 *   Aggressive  F / Y                   slide tackle (SEN-112): longer reach, slower recovery
 *   Switch      Tab / LB                to the team-mate the stick points at; stick at rest: the best placed one, then the next best
 *
 * shortcut: the camera is a stand-in for SEN-115's broadcast camera; replace FollowCamera there.
 */
UCLASS()
class SOCCERGAME_API ASoccerPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASoccerPlayerController();

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> SprintAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> WalkAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> PassAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> ShootAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> TackleAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> AggressiveTackleAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> SwitchAction;

	/** SEN-114: T / right stick click, near a touchline. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> TauntAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LookStickAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CameraAction;

	/** Degrees the camera turns per unit of mouse input. The engine passes on 0.07 units per pixel (measured with SoccerDebugLook), so 1.5 is about 0.1 degrees a pixel. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.01"))
	float MouseLookSpeed = 1.5f;

	/** Degrees per second at full right stick. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "1"))
	float StickLookSpeed = 150.f;

	// ---- The camera behind the player (Soccer.Camera 0). ----
	/** Distance (cm) from the player to the camera. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind", meta = (ClampMin = "150"))
	float BehindDistance = 600.f;

	/** The camera sits this far (cm) to the right of the player, so their body does not hide the ball. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind")
	float BehindSide = 120.f;

	/** The camera orbits a point this far (cm) above the middle of the player. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind")
	float BehindPivotHeight = 60.f;

	/** Resting pitch, and the range the player can look through (degrees, negative = down). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind")
	float BehindPitch = -17.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind")
	FVector2f BehindPitchRange = FVector2f(-40.f, 5.f);

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind", meta = (ClampMin = "5", ClampMax = "170"))
	float BehindFOV = 72.f;

	/** After this long (s) without look input the camera eases round to face the ball, or the goal once you have the ball. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind", meta = (ClampMin = "0"))
	float RecentreDelay = 1.5f;

	/** How fast that turn is (per second). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind", meta = (ClampMin = "0"))
	float RecentreSpeed = 1.5f;

	/** Camera position behind Pivot, pulled in along the view line so it never enters the stands. Pure, for the test. */
	static FVector ComputeBehindPosition(const FVector& Pivot, const FRotator& View, float Distance);

	/** The free-kick camera is a little flatter than the resting one, so the wall and the goal stand up in the picture. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind")
	float FreeKickPitch = -13.f;

	/** ...and this much (cm) further back, so the whole run-up is in it. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Behind", meta = (ClampMin = "0"))
	float FreeKickExtraDistance = 220.f;

	/** Free kick (USoccerSetPieceComponent): cuts to the camera behind the taker, and hands the taker to the human if he is on the human's team (null = not). */
	void CutToFreeKick(ASoccerCharacter* Taker);

	/** Holding Shoot this long (s) gives full power. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.05"))
	float ShootChargeTime = 1.f;

	/** Camera position relative to the point it watches: out past the +Y touchline and up, so screen right is +X. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera")
	FVector CameraOffset = FVector(0.f, 2300.f, 800.f);

	/** The camera watches the player's Y scaled by this. 1 keeps the player level on screen (no drift toward the touchlines). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0", ClampMax = "1"))
	float CameraFollowY = 1.f;

	/** The watched point stays within this |X| (cm), so the camera stops near the goal lines. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float CameraMaxX = 2600.f;

	/** The watched point stays within this |Y| (cm), so the camera doesn't leave the pitch at the touchlines. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float CameraMaxY = 1500.f;

	/** How far the watched point leans from the player toward the ball (0 = on the player, 1 = on the ball). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0", ClampMax = "1"))
	float CameraBallBias = 0.35f;

	/** The ball pull never exceeds this distance (cm), so the player stays on screen. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float CameraMaxBallPull = 700.f;

	/** The camera leads the player's velocity by this many seconds (cancels the position lag at speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float CameraLookAhead = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float CameraLag = 6.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "5", ClampMax = "170"))
	float CameraFOV = 58.f;

	/** A pass or tackle press that can't act yet is retried for this long (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0"))
	float InputBufferTime = 0.15f;

	/** 0..1 charge of a held Shoot press (0 when not held), for the HUD. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	float GetShootCharge() const;

	/** Forgets a held Shoot press: letting go of it does nothing. */
	void DropShootCharge() { ShootPressTime = -1.f; }

	/** Shoots with this charge (0..1); if the ball is not at his feet yet, tries again for InputBufferTime. */
	void ShootBuffered(float Charge);

	/** Possesses the team-mate GetSwitchTarget names. False if there is none. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	bool SwitchPlayer();

	/** Hands control to Target, and his AI to the man you leave. False if he is already yours. */
	bool SwitchTo(ASoccerCharacter* Target);

	/** The team-mate the switch button would pick right now (refreshed every frame), for the HUD marker. Null if none. */
	ASoccerCharacter* GetSwitchTarget() const { return SwitchTarget.Get(); }

	/**
	 * The best placed team-mate, or null. Never a downed player or the referee, and a keeper only while he holds the ball.
	 * bAuto = nobody asked for it: the stick and the last presses don't count, and never the keeper.
	 */
	ASoccerCharacter* PickSwitchTarget(const ASoccerCharacter* Current, bool bAuto) const;

	/** What the switch rules know about the moment, so they can be tested without a world. */
	struct FSwitchView
	{
		float SinceSwitch = 100.f;   // s
		float SinceKickoff = 100.f;  // s since the kickoff whistle
		bool bBusy = false;          // your man has the ball, is about to get it, or is in a tackle
		bool bPassedToMate = false;  // your own pass is on its way to a team-mate
		bool bOurBall = false;       // a team-mate has it, or a pass between team-mates is under way
		bool bMateHasBall = false;   // an outfield team-mate has it
		bool bFollowBall = true;     // ...and he won it: since your last press the opponents have had the ball or your own man has played it
		bool bJustLost = true;       // your team had the ball since the last switch: this is a turnover, not the opponents passing it round
		bool bGoalSide = false;      // your man is between the ball and your goal, or running back to be
		bool bRunningAtBall = false; // the stick points at the ball
		float MyDistance = 0.f;      // cm to the ball, and the best placed team-mate's
		float MateDistance = 0.f;
	};
	/** Should control move by itself? Only to the receiver of your pass or a team-mate who won the ball, or when your man is clearly out of the play. */
	static bool WantsAutoSwitch(const FSwitchView& View, float Closer, float Cooldown, float KickoffHold);

	/**
	 * The team-mate the switch button picks. Stick held (world direction): the one best in line with it, of equals the closer to you and the ball.
	 * At rest, or nobody that way: the best defender (near the ball and goal-side of it), or the best receiver when your team has the ball;
	 * Visited men (the last few presses) come after all the others. Shown gets a small head start, so the marker holds still.
	 */
	static int32 ChooseSwitch(const FVector& Me, const FVector& Stick, const FVector& Ball, const FVector& OwnGoal, bool bTeamHasBall,
		const TArray<FVector>& Mates, const TArray<bool>& Visited, int32 Shown);

	/** Stick direction in world space (camera relative), or the player's facing when the stick is idle. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	FVector GetAimDirection() const;

	/** Shows or hides the Argue / Shove ref button hints on WBP_Prompts (SEN-110). No-op if the widget is missing. */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetConfrontationPrompts(bool bShow);

	/** SEN-204: canvas menu and pause overlay. */
	void EnsureMenuFlow();
	bool NeedsFrontEndBootstrap() const { return MenuScreen == ESoccerMenuScreen::None; }
	bool ShouldDrawMenuOverlay() const;
	void BuildMenuView(FSoccerMenuView& Out) const;
	bool IsMatchPaused() const { return bMatchPaused; }
	bool IsTutorialActive() const { return bTutorialActive; }

	/** Short name of the first keyboard or gamepad key bound to Action in Context, e.g. "E" or "A" (SEN-189). "?" if there is none. */
	static FText GetPromptLabel(const UInputMappingContext* Context, const UInputAction* Action, bool bGamepad);

	/**
	 * Console / Home key: plays the whole control set hands-free in L_Match (run to the ball, dribble, pass, switch, shoot,
	 * then tackle the Duck), logging every step. "SoccerDebugControls shots" also saves a screenshot every 0.5 s.
	 */
	UFUNCTION(Exec)
	void SoccerDebugControls(const FString& Option = TEXT(""));

	/**
	 * QA: runs, sprints, turns and stops a Cat, then a Duck, and logs planted-foot speed against ground speed (1.0 = no foot sliding).
	 * "SoccerAnimProbe shots" also films it from the side: Saved/Screenshots/.../PROBE_<team>_<gait>_<nn>.png, 10 a second.
	 */
	UFUNCTION(Exec)
	void SoccerAnimProbe(const FString& Option = TEXT(""));

	/** QA: parks the camera at a world position and rotation (stops following) and saves Saved/Screenshots/.../CAMAT.png 2 s later. */
	UFUNCTION(Exec)
	void SoccerCamAt(float X, float Y, float Z, float Pitch, float Yaw);

	/** Cinematic cuts (SEN-115): seconds to blend to the cut camera and back, and how long a cut holds. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float CutBlendSeconds = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.1"))
	float CutHoldSeconds = 2.5f;

	/** The goal moment (see EGoalShot): how long the ball in the net is shown, then the scorer (s of game time). The rest is the group shot. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "0"))
	float NetShotSeconds = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "0.1"))
	float ScorerShotSeconds = 5.9f;

	/** The broadcast camera pulls in to this fraction of its distance while the controlled player has the ball (1 = no zoom). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.3", ClampMax = "1"))
	float CameraBallZoom = 0.85f;

	/** How fast the zoom eases in and out (per second). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0.1"))
	float CameraZoomSpeed = 3.f;

	/** Distance (cm) to the scorer while he runs (waist to head), once he celebrates (room for his arms), and to the group. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "150"))
	float ScorerRunDistance = 440.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "150"))
	float ScorerCelebrateDistance = 470.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "300"))
	float GroupDistance = 620.f;

	/** Lens for the scorer and group shots: a long one, so he fills the frame and the background falls away. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "5", ClampMax = "170"))
	float ScorerFOV = 38.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "5", ClampMax = "170"))
	float GroupFOV = 45.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "5", ClampMax = "170"))
	float NetFOV = 62.f;

	/** The scorer shot starts this far (degrees) off straight ahead of him and drifts round at GoalOrbitSpeed (degrees per second). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal")
	float ScorerTurn = 14.f;

	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal")
	float GoalOrbitSpeed = 2.5f;

	/** Extra exposure (stops) for the net of the goal that has its back to the sun: it stands in its own shade, and that of the seats behind it. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal")
	float NetShadeExposure = 1.2f;

	/** Blur behind the scorer: lower = shallower focus, 0 = off. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "0"))
	float ScorerFStop = 2.8f;

	/** Auto-switch: control follows your pass, and leaves a man who is out of the play (like every football game). */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	bool bAutoSwitch = true;

	/** The candidate must be this fraction of your own distance to the ball (or less) before the switch happens. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.1", ClampMax = "1"))
	float AutoSwitchCloser = 0.65f;

	/** Minimum seconds between two switches, manual or automatic, so control doesn't flicker. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0"))
	float AutoSwitchCooldown = 2.f;

	/** After a kickoff whistle control stays put for this long (s), unless you pass. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0"))
	float AutoSwitchKickoffHold = 4.f;

	/** Presses of the switch button closer together than this (s) walk on to the next man instead of starting again with the best one. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0"))
	float SwitchWalkSeconds = 2.5f;

	/** Pure rule for the test: should control move from a player at CurrentDist to one at CandidateDist (both from the ball)? */
	static bool ShouldAutoSwitch(float CurrentDist, float CandidateDist, float Closer);

	/** QA: saves Saved/Screenshots/.../<Name>.png (with the HUD) after Delay seconds. */
	UFUNCTION(Exec)
	void SoccerShot(const FString& Name, float Delay = 1.f);

	/**
	 * QA: shoots Count goals in a row (default 20), alternating ends, with other scorers, places and shots each time, from a kickoff each. Saves
	 * stills of every one (CUT_<goal>_<stage>.png: 0-3 net, 4-6 scorer, 7-8 group, 9 kickoff) and logs whether the scorer was in plain view.
	 * SoccerDebugCuts 20 noshots only logs; SoccerDebugCuts 2 film saves a still every quarter of a second instead.
	 * A third argument starts at that goal: SoccerDebugCuts 3 shots 17.
	 */
	UFUNCTION(Exec)
	void SoccerDebugCuts(const FString& Count = TEXT("20"), const FString& Option = TEXT(""), const FString& First = TEXT("0"));

	/** QA: presses the switch button eight times, 0.7 s apart (four with the stick at rest, four with it held right), with a screenshot (SWITCH_n) before each. */
	UFUNCTION(Exec)
	void SoccerDebugSwitch(float Delay = 6.f);

	/** QA: holds W and moves the mouse right for 2 s through the real key mappings, then logs whether the run turned with the view. */
	UFUNCTION(Exec)
	void SoccerDebugLook();

	/** The goal moment's cameras are on (not on a test map, nor with a parked QA camera). */
	bool IsGoalViewOn() const { return GoalShot != EGoalShot::None; }
	bool IsCardViewOn() const { return CardReferee.IsValid(); }

	/** True while WBP_Prompts should be seen (first minute of play, toggled with H / View, or a red-card choice to make). */
	bool ShouldShowControlsHelp() const;

	/** The rule itself, for the test. The Argue / Shove prompts share the widget with the controls list, so they always show. */
	static bool ShowsPrompts(bool bRedCardChoice, bool bPinned, float PlaySeconds) { return bRedCardChoice || bPinned || PlaySeconds < 60.f; }

	/** Shows or hides the controls list. Not in IMC_Soccer, so it must not be a key that is (Tab switches player). */
	static FKey ControlsHelpKey() { return EKeys::H; }

	/** QA: ten shots at a keeper and two past him, each once he is back in his place, seen from beside his goal: SoccerDebugKeeper cat | duck. */
	UFUNCTION(Exec)
	void SoccerDebugKeeper(const FString& Side = TEXT("duck"));

	/** QA: a player runs with the ball and does each skill move both ways, seen from the side: SoccerDebugSkills cat | duck. */
	UFUNCTION(Exec)
	void SoccerDebugSkills(const FString& Side = TEXT("cat"));

	/** QA: the Cat, then the Duck, sprints, turns 90 and 180 degrees, stops and jogs with the ball, on the same clock as the FIFA reference drills. Logs every frame ("Drill:"). */
	UFUNCTION(Exec)
	void SoccerDebugDrill();

	/** QA: the Cat, then the Duck, gets a normal pass standing, one on the run, a very hard one and a shot at his body, seen from the side. */
	UFUNCTION(Exec)
	void SoccerDebugReceive();

	/** Cuts to a camera at Position looking at LookAt, holds Hold seconds, then blends back to the broadcast camera. */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void PlayCinematic(FVector Position, FVector LookAt, float Hold = 2.5f);

	/** Where the card cut puts the camera, relative to the carded player. The referee stands to the side of this shot (SEN-113). */
	static inline const FVector CardCutOffset = FVector(300.f, -450.f, 170.f);

	/** Where the cut camera goes for an event (card: close on the player). False if the event has no cut; a goal has its own shots (SoccerGoalShots). Pure, for the test. */
	/** The card moment: over the offender's shoulder as the referee reaches for the card and raises it, then the other way round for the offender's face. */
	void StartCardShots(ASoccerReferee* Referee, ASoccerCharacter* Offender);
	/** One of those two shots. Side = which side of the line between them (+1 / -1), Push = 0..1, how far the slow move in has come. */
	static void ComputeCardShot(const FVector& Referee, const FVector& Offender, bool bReverse, float Side, float Push, FVector& OutPosition, FVector& OutLookAt);

	static bool ComputeCut(EMatchEvent Event, const FVector& Location, FVector& OutPosition, FVector& OutLookAt);

	/** The candidate nearest Target, skipping Exclude. INDEX_NONE if none. Static for the automation test. */
	static int32 ChooseNearest(const FVector& Target, const TArray<FVector>& Candidates, int32 Exclude);

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	void OnToggleControlsHelp();
	void UpdateControlsPrompts();
	virtual void OnPossess(APawn* InPawn) override;
	virtual void PlayerTick(float DeltaTime) override;

private:
	enum class EBufferedAction : uint8 { Pass, Tackle, Aggressive, Shoot };
	bool TryBuffered(EBufferedAction Action);
	void PressBuffered(EBufferedAction Action);
	TStaticArray<float, 4> BufferedUntil = TStaticArray<float, 4>(-1.f);
	float BufferedCharge = 0.f;

	void OnMove(const FInputActionValue& Value);
	void OnMoveStopped(const FInputActionValue& Value);
	void OnSprintStarted(const FInputActionValue& Value);
	void OnWalk(const FInputActionValue& Value);
	void OnSprintStopped(const FInputActionValue& Value);
	void OnPass(const FInputActionValue& Value);
	void OnShootStarted(const FInputActionValue& Value);
	void OnShootReleased(const FInputActionValue& Value);
	void OnTackle(const FInputActionValue& Value);
	void OnAggressiveTackle(const FInputActionValue& Value);
	void OnSwitch(const FInputActionValue& Value);
	void OnTaunt(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnLookStick(const FInputActionValue& Value);
	void OnCamera(const FInputActionValue& Value);
	void AddLook(const FVector2D& Degrees);
	/** The E / F press while the red-card window is open for this pawn: consumed by the confrontation. */
	bool TryConfront(EConfrontationChoice Choice);

	ASoccerCharacter* GetSoccerPawn() const;
	/** False while the match is frozen (kickoff, celebration, half time, full time): movement and ball actions are ignored. */
	bool IsPlayAllowed() const;
	FVector CameraFocus() const;
	void UpdateCamera(float DeltaTime, bool bSnap);
	/** True when the camera behind the player is on: Soccer.Camera 0 and a soccer player to follow. */
	bool IsBehindCamera() const;
	void UpdateBehindCamera(const ASoccerCharacter& Me, float DeltaTime, bool bSnap);
	/** Free kick: the camera behind the taker, while there is one. Sets bSnap when leaving it has to be a cut. */
	bool UpdateFreeKickCamera(bool& bSnap);
	void TickFreeKick(float DeltaTime);
	USoccerSetPieceComponent* GetSetPiece() const;
	bool bFreeKickCamera = false;
#if !UE_BUILD_SHIPPING
	float FreeKickTestTime = 0.f;
#endif
	float ExtraDistance = 0.f; // on top of BehindDistance; runs out after a free kick
	FRotator LookView = FRotator::ZeroRotator;
	FVector LookPivot = FVector::ZeroVector;
	float LastLookTime = -1000.f;
	bool bWasBehind = false;
	float DebugLookTime = -1.f;
	float DebugLookYaw = 0.f;
	void TickDebugLook(float DeltaTime);
	void TickDebugControls(float DeltaTime);
	/** Debug script: parks (or resumes) every AI controller by turning its tick off. */
	void SetDebugAIEnabled(bool bEnabled) const;
	/** Ends the debug script and resumes the AI. */
	void EndDebugControls();

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> FollowCamera;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> CutCamera;

	UFUNCTION()
	void OnCutEvent(EMatchEvent Event, FVector Location);
	void EndCinematic();
	FTimerHandle CutTimer;
	float CurrentZoom = 1.f;
	void SpawnCutCamera();

	// ---- The goal moment: net, scorer, group, then a cut to the kickoff ----
	void StartGoalShots(const FVector& Location);
	void TickGoalShots(float DeltaTime);
	void TickCardShots();
	TWeakObjectPtr<ASoccerReferee> CardReferee; // set while the card shots run
	TWeakObjectPtr<ASoccerCharacter> CardOffender;
	float CardShotStart = 0.f, CardShotSide = 1.f;
	bool bCardReverse = false;
	TArray<TWeakObjectPtr<ASoccerCharacter>> CardHidden; // out of the way of the lens
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> CardWidget;
	// QA stages
	void TickDebugStage(float DeltaTime);
	int32 StageKind = 0, StageStep = -1; // 1 = keeper, 2 = skills, 3 = drill
	float StageTime = 0.f, StageSet = 0.f; // StageSet: how long the keeper has stood ready for the next shot
	TWeakObjectPtr<ASoccerCharacter> StageActor;
	/** Straight back to the camera behind the player, already in place: no blend, so it never flies through a body. */
	void EndGoalShots();
	/** The tackle buttons do skill moves while his player has the ball; the stick picks which. True if the press was used up. */
	bool TrySkill(bool bSecondButton);
	/** Any main button during the goal moment skips it. True if the press was used up. */
	bool TrySkipGoal();
	/** Everyone who can get between the camera and Subject. */
	TArray<FVector> GetOthers(const ASoccerCharacter* Subject) const;
	EGoalShot GoalShot = EGoalShot::None;
	float GoalTurn = 0.f;
	float GoalOrbit = 1.f; // which way it drifts: toward the sun
	float GoalDistance = 0.f;
	float GoalBlockedFor = 0.f;
	float GoalCutAge = 0.f;
	FVector GoalBodyOffset = FVector::ZeroVector; // from the scorer's capsule to his body, eased
	FVector GoalAim = FVector::ZeroVector;
	float GoalHead = 0.f; // height of the scorer's head bone, eased: he jumps, bows and drops to his knees

	// SoccerDebugCuts
	void TickDebugCuts();
	void LogDebugKickoff() const;
	void ShootDebugGoal();
	void CheckScorerView(int32 Stage) const;
	int32 DebugCutsLeft = 0;
	int32 DebugCut = 0;
	int32 DebugCutTries = 0;
	TWeakObjectPtr<ASoccerCharacter> DebugCutRunner; // on his way to the shot
	FVector DebugCutAim = FVector::ForwardVector;
	int32 DebugCutStage = 0;
	int32 DebugCutFrame = -1;
	float DebugCutTime = 0.f;
	bool bDebugCutShots = true;
	bool bDebugCutFilm = false;
	mutable int32 DebugCutChecks = 0;
	mutable int32 DebugCutBad = 0;
	void TickAutoSwitch();
	TWeakObjectPtr<ASoccerCharacter> SwitchTarget;
	/** The men the last presses went through. */
	TArray<TWeakObjectPtr<ASoccerCharacter>> SwitchWalk;
	float SwitchWalkUntil = 0.f;
	float LastSwitchTime = -100.f;
	float LastOurBallTime = 0.f;
	TWeakObjectPtr<ASoccerCharacter> LastHolder; // on the ball now, or the last one who was
	bool bFollowBall = true;                     // see FSwitchView
	FTimerHandle DebugSwitchTimer;
	int32 DebugSwitchPress = 0;
	void OnRematch();

	// SEN-204 menus
	void InitMenuFlow();
	void TickMenuInput();
	void OpenPauseMenu();
	void ClosePauseMenu();
	void MenuNavigate(int32 Delta);
	void MenuConfirm();
	void MenuBack();
	void BeginMatchFromMenuUI();
	void RefreshStartWidgetTeamText();
	void SaveMenuSettings() const;
	void ApplyOverrideMapping();
	void MenuAdjustSetting(int32 Delta);
	void SetMenuInputBlocked(bool bBlocked);
	void OnMenuInteractConfirm();
	void OnMenuInteractBack();
	void OnMenuInteractPause();
	void OnMenuNavUp();
	void OnMenuNavDown();
	void OnMenuNavLeft();
	void OnMenuNavRight();
	bool IsMenuNavigationActive() const;
	void StampMenuCooldown(float Hold = 0.12f);
	UFUNCTION()
	void OnPressStartClicked();
	UFUNCTION()
	void OnMenuKeyPressed(FKey Key);

	ESoccerMenuScreen MenuScreen = ESoccerMenuScreen::None;
	/** Where ESC returns from Settings / Controls (Main from front-end settings, Pause from in-match). */
	ESoccerMenuScreen MenuReturnScreen = ESoccerMenuScreen::Main;
	int32 MenuIndex = 0;
	int32 SettingsRow = 0;
	bool bMatchPaused = false;
	bool bTutorialActive = false;
	int32 TutorialStep = 0;
	bool bRebindWait = false;
	FName RebindAction;
	ETeam PendingTeam = ETeam::Cat;
	int32 PendingHalfIndex = 1;
	int32 PendingDifficulty = 1;
	bool bPendingPractice = false;
	bool bPendingTwoPlayer = false;
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> StartWidget;
	float MenuNavigateCooldown = 0.f;
	bool bMenuInputBlocked = false;

	FVector2D MoveInput = FVector2D::ZeroVector;
	bool bSprintHeld = false;
	bool bWalkHeld = false;
	bool bWasPlayAllowed = true;
	bool bCameraParked = false;

	// SoccerAnimProbe
	void TickAnimProbe(float DeltaTime);
	void ResetProbePhase();
	TWeakObjectPtr<ASoccerCharacter> ProbePawn;
	bool bProbe = false;
	bool bProbeShots = false;
	int32 ProbeShot = 0;
	int32 ProbePhase = 0;
	int32 ProbeSamples = 0;
	float ProbeTime = 0.f;
	float ProbeGround = 0.f;
	float ProbeLastDelta = 1.f;
	float ProbeTravelMin = 0.f;
	float ProbeTravelMax = 0.f;
	TMap<FName, FVector> ProbeFootPrev;
	TArray<float> ProbeBackSpeeds;
	FTransform ParkedCamera;

	/** Writes the Argue / Shove ref key names into WBP_Prompts. */
	void FillConfrontationLabels();
	/** Sprint and walk in the controls list. */
	void AddPaceRows();
	UPROPERTY(Transient)
	TObjectPtr<UWidget> PaceRows;

	/** WBP_Prompts, kept so SetConfrontationPrompts can reach it. */
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> PromptsWidget;
	bool bConfrontationPromptsShown = false;
	bool bControlsHelpPinned = false;
	float ControlsPlaySeconds = 0.f;
	float ShootPressTime = -1.f;

	// SoccerDebugControls
	bool bDebugControls = false;
	bool bDebugShots = false;
	float DebugTime = 0.f;
	float DebugShotClock = 0.f;
	int32 DebugStep = 0;
	int32 DebugShotIndex = 0;
	TWeakObjectPtr<ASoccerCharacter> DebugOpponent;
};
