#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SoccerTypes.h"
#include "Camera/SoccerGoalShots.h"
#include "SoccerPlayerController.generated.h"

class ACameraActor;
class ASoccerCharacter;
class UInputAction;
class UInputMappingContext;
class USoccerSetPieceComponent;
class UUserWidget;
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
 *   Pass        E / A
 *   Shoot       Space / B (hold to charge, 0-1 s)
 *   Tackle      Q / X
 *   Aggressive  F / Y                   slide tackle (SEN-112): longer reach, slower recovery
 *   Switch      Tab / LB                to the teammate nearest the ball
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

	/** Possesses the teammate nearest the ball (not the current player). False if there is none. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	bool SwitchPlayer();

	/** Stick direction in world space (camera relative), or the player's facing when the stick is idle. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	FVector GetAimDirection() const;

	/** Shows or hides the Argue / Shove ref button hints on WBP_Prompts (SEN-110). No-op if the widget is missing. */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetConfrontationPrompts(bool bShow);

	/** Short name of the first keyboard or gamepad key bound to Action in Context, e.g. "E" or "A" (SEN-189). "?" if there is none. */
	static FText GetPromptLabel(const UInputMappingContext* Context, const UInputAction* Action, bool bGamepad);

	/**
	 * Console / Home key: plays the whole control set hands-free in L_Match (run to the ball, dribble, pass, switch, shoot,
	 * then tackle the Duck), logging every step. "SoccerDebugControls shots" also saves a screenshot every 0.5 s.
	 */
	UFUNCTION(Exec)
	void SoccerDebugControls(const FString& Option = TEXT(""));

	/** QA: runs then sprints the player and logs planted-foot speed against ground speed (1.0 = no foot sliding). */
	UFUNCTION(Exec)
	void SoccerAnimProbe();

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
	float NetShadeExposure = 2.f;

	/** Blur behind the scorer: lower = shallower focus, 0 = off. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Goal", meta = (ClampMin = "0"))
	float ScorerFStop = 2.8f;

	/** Auto-switch: the player nearest the ball becomes yours when you are not the one on the ball (like every football game). */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	bool bAutoSwitch = true;

	/** The candidate must be this fraction of your own distance to the ball (or less) before the switch happens. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0.1", ClampMax = "1"))
	float AutoSwitchCloser = 0.65f;

	/** Minimum seconds between two switches, manual or automatic, so control doesn't flicker. */
	UPROPERTY(EditDefaultsOnly, Category = "Input", meta = (ClampMin = "0"))
	float AutoSwitchCooldown = 1.2f;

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

	/** QA: holds W and moves the mouse right for 2 s through the real key mappings, then logs whether the run turned with the view. */
	UFUNCTION(Exec)
	void SoccerDebugLook();

	/** Cuts to a camera at Position looking at LookAt, holds Hold seconds, then blends back to the broadcast camera. */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void PlayCinematic(FVector Position, FVector LookAt, float Hold = 2.5f);

	/** Where the card cut puts the camera, relative to the carded player. The referee stands to the side of this shot (SEN-113). */
	static inline const FVector CardCutOffset = FVector(300.f, -450.f, 170.f);

	/** Where the cut camera goes for an event (card: close on the player). False if the event has no cut; a goal has its own shots (SoccerGoalShots). Pure, for the test. */
	static bool ComputeCut(EMatchEvent Event, const FVector& Location, FVector& OutPosition, FVector& OutLookAt);

	/** The candidate nearest Target, skipping Exclude. INDEX_NONE if none. Static for the automation test. */
	static int32 ChooseNearest(const FVector& Target, const TArray<FVector>& Candidates, int32 Exclude);

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void PlayerTick(float DeltaTime) override;

private:
	enum class EBufferedAction : uint8 { Pass, Tackle, Aggressive };
	bool TryBuffered(EBufferedAction Action);
	void PressBuffered(EBufferedAction Action);
	TStaticArray<float, 3> BufferedUntil = TStaticArray<float, 3>(-1.f);

	void OnMove(const FInputActionValue& Value);
	void OnMoveStopped(const FInputActionValue& Value);
	void OnSprintStarted(const FInputActionValue& Value);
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
	/** Straight back to the camera behind the player, already in place: no blend, so it never flies through a body. */
	void EndGoalShots();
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
	int32 DebugCutStage = 0;
	int32 DebugCutFrame = -1;
	float DebugCutTime = 0.f;
	bool bDebugCutShots = true;
	bool bDebugCutFilm = false;
	mutable int32 DebugCutChecks = 0;
	mutable int32 DebugCutBad = 0;
	/** The teammate control should go to, or null. Never the keeper, a downed player or the referee. */
	ASoccerCharacter* PickSwitchTarget(const ASoccerCharacter* Current, bool bAuto) const;
	bool SwitchTo(ASoccerCharacter* Target);
	void TickAutoSwitch();
	void OnRematch();
	float NextSwitchTime = 0.f;
	float NextAutoCheck = 0.f;

	FVector2D MoveInput = FVector2D::ZeroVector;
	bool bSprintHeld = false;
	bool bWasPlayAllowed = true;
	bool bCameraParked = false;

	// SoccerAnimProbe
	void TickAnimProbe(float DeltaTime);
	bool bProbe = false;
	int32 ProbePhase = 0;
	int32 ProbeSamples = 0;
	float ProbeTime = 0.f;
	float ProbeGround = 0.f;
	float ProbeTravelMin = 0.f;
	float ProbeTravelMax = 0.f;
	TMap<FName, FVector> ProbeFootPrev;
	TArray<float> ProbeBackSpeeds;
	FTransform ParkedCamera;

	/** Writes the Argue / Shove ref key names into WBP_Prompts. */
	void FillConfrontationLabels();

	/** WBP_Prompts, kept so SetConfrontationPrompts can reach it. */
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> PromptsWidget;
	bool bConfrontationPromptsShown = false;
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
