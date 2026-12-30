#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SoccerTypes.h"
#include "SoccerSkill.h"
#include "SoccerFootwork.h"
#include "Combat/SoccerTackle.h"
#include "SoccerCharacter.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UBlendSpace;
class UDecalComponent;
class ASoccerBall;
class ASoccerGoal;
class USoccerCombatComponent;
class UMotionWarpingComponent;

/*
 * Base for BP_Cat_Player and BP_Duck_Player (SEN-100), which are BP_Cat_MH1 / BP_Duck_MH reparented here
 * so their MetaHuman component tree (sockets, HeadAnchor, the Cat's x2.2 Root) stays exactly as built.
 * The animated mesh is therefore the "Body" component, not CharacterMesh0: use GetBodyMesh().
 * Body runs ABP_SoccerPlayer. Skeletal parts attached directly to Body follow it by Leader Pose
 * (OnConstruction; the BP construction script runs after and may re-set it), unless the template already has a leader, the part runs its own AnimClass
 * (the Face copies Body's pose in ABP_Face), or it is tagged "NoLeaderPose".
 */
UCLASS()
class SOCCERGAME_API ASoccerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASoccerCharacter();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	ETeam Team = ETeam::Cat;

	/** Set by the game mode when it spawns the team (SEN-107). Lives on the pawn so it follows it when player and AI controllers swap. */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	EFormationRole FormationRole = EFormationRole::Forward;

	/** Formation slot in world space: where the AI returns to after a goal and holds between plays. */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	FVector HomeLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	ECardType CardState = ECardType::None;

	/** True for ASoccerReferee: it is not on a team, so every loop over the players skips it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	bool bIsReferee = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer", meta = (ClampMin = "0"))
	float MaxStamina = 100.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	float Stamina = 100.f;

	/** This character's own locomotion blend space (BS_Cat_ / BS_Duck_Locomotion). Its speed axis is in the clips' natural cm/s. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UBlendSpace> LocomotionBlendSpace;

	/**
	 * Gameplay speed / clip speed. Both teams move at the same gameplay speeds (the Duck's natural ones),
	 * so the Duck is 1.0 and the shorter-legged Cat plays its locomotion about 1.5x faster to keep its feet planted.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation", meta = (ClampMin = "0.1"))
	float AnimSpeedScale = 1.f;

	// shortcut: Mixamo stand-ins until the SEN-101 Maya clips land (barge = SlideTackle, celebration = Victory).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> BargeMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> CelebrationMontage;

	/** SEN-114: goal celebrations are picked at random from these (the scorer, and the teammate who runs in). Empty falls back to CelebrationMontage. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Confrontation")
	TArray<TObjectPtr<UAnimMontage>> CelebrationMontages;

	/** A captured celebration that covers ground: he runs with his arms up, pumps his fists and stands with them wide. Its root motion carries him. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UAnimMontage> CelebrationRunMontage;

	// SEN-114. shortcut: Mixamo stand-ins (Argue, Taunt, WalkOff, ShovedBack; the shove is the Barge) until the SEN-111 paired clips land.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Confrontation")
	TObjectPtr<UAnimMontage> ArgueMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Confrontation")
	TObjectPtr<UAnimMontage> ShoveMontage;

	/** The referee's stumble when it is shoved. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Confrontation")
	TObjectPtr<UAnimMontage> ShovedBackMontage;

	/** The sad walk to the tunnel after a red card; replayed until the player arrives. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Confrontation")
	TObjectPtr<UAnimMontage> WalkOffMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Confrontation")
	TObjectPtr<UAnimMontage> TauntMontage;

	// shortcut: Mixamo Pass / Shot stand-ins until SEN-101. Pass plays on the UpperBody slot (legs keep running), Shot on FullBody.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> PassMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> ShotMontage;

	// Keeper dives (Mixamo GK_DiveSave2 to the body's right, its mirror image to the left). FullBody slot; played by ASoccerAIController::ActKeeper.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> DiveLeftMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Animation")
	TObjectPtr<UAnimMontage> DiveRightMontage;

	// The keeper's other clips (Tools/ue_keeper_setup.py). Each has a KickContact notify where the hands meet the ball, or let go of it.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Keeper")
	TObjectPtr<UAnimMontage> CatchMontage;

	/** Off his feet with both hands over his head. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Keeper")
	TObjectPtr<UAnimMontage> HighCatchMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Keeper")
	TObjectPtr<UAnimMontage> ScoopMontage;

	/** Pass() throws with this while the ball is in his hands. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Keeper")
	TObjectPtr<UAnimMontage> ThrowMontage;

	/** The crouch he waits for a shot in, looped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Keeper")
	TObjectPtr<UAnimSequenceBase> KeeperReadyAnim;

	/** Seconds from the decision to the ball leaving the hand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Keeper", meta = (ClampMin = "0.05"))
	float ThrowContactDelay = 0.7f;

	/** A skill move with the ball at his feet. Side = +1 to leave to his right. False if he has no ball, or is busy. */
	bool TrySkill(ESoccerSkill NewSkill, float Side);
	/** The move he is in, how far through it (0..1) and where he faced when it began. None when he is not in one. */
	ESoccerSkill GetSkill(float& OutT, FRotator& OutFrame) const;
	float GetSkillSide() const { return SkillSide; }
	/** He fell for a skill move: for a moment he goes the wrong way and cannot tackle. */
	void WrongFoot(const FVector& Way, float Seconds);
	/** The wrong way he is going; zero when nobody has fooled him. */
	FVector GetWrongWay() const;

	/** Just after a skill move he is this much faster, for this long (s): the reward for beating a man. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Skills", meta = (ClampMin = "1"))
	float SkillBurst = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Skills", meta = (ClampMin = "0"))
	float SkillBurstSeconds = 0.7f;

	/** Stretches the arms towards Point (world), Weight 0..1, and lifts the whole body by Lift (cm). For this frame only: call it every frame, and the arms go back by themselves. */
	void ReachFor(const FVector& Point, float Weight, float Lift = 0.f);
	/**
	 * Holds the arms out over whatever clip runs: each hand this far (cm; X forward, Y right, Z up) from its own shoulder; further than the arm is long = straight that way.
	 * Hop lifts the body (cm). Like ReachFor: call it every frame, and the arms go back by themselves.
	 */
	void PoseArms(const FVector& Left, const FVector& Right, float Hop = 0.f);
	bool GetArms(FVector& OutLeft, FVector& OutRight, float& OutHop) const;

	/** What ReachFor asked for in this frame or the last; Weight 0 when nothing did. */
	float GetReach(FVector& OutPoint, float& OutLift) const;
	/** Where a ball in his hands is: against the chest, or in the throwing hand once he throws. */
	FVector GetHoldPoint() const;
	/** The middle of a ball held against the chest, from the hips and both shoulders. Any space; Size = its units per cm. Pure, shared with the arm pose. */
	static FVector ComputeHoldPoint(const FVector& Hips, const FVector& LeftShoulder, const FVector& RightShoulder, float Size);
	/** Time (s) of a montage's KickContact notify, or -1. */
	static float GetContactTime(const UAnimMontage* Montage);

	// SEN-112 combat. shortcut: Mixamo stand-ins (FlyingKick, FallBack, FallenIdle, GetUp, Shot/Pass kicks) until the SEN-111 Maya clips land.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> FlyingKickMontage;

	/** First touch of a man who stands or walks (Tools/ue_receive_setup.py). Its KickContact notify is where the foot is up for the ball. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Kick")
	TObjectPtr<UAnimMontage> ReceiveMontage;

	/** A hard ball hits him: his arms come up, the legs go on (upper body slot; Tools/ue_loco_clips.py, LOCO=slide). Unset: he stumbles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Movement")
	TObjectPtr<UAnimMontage> HitByBallMontage;

	/** The plain (clean) tackle: a real slide along the grass. Falls back to the barge if unset. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> SlideTackleMontage;

	/** Characters closer than this (cm, 2D) are pushed apart so capsules and meshes never pin or clip into each other. 0 = off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float SeparationRadius = 95.f;

	/** Speed (cm/s) of the push at full overlap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float SeparationSpeed = 220.f;

	/** How hard (cm/s2) the push is at full overlap; a light brush is a light push. At touching capsules (28% overlap) it about matches MaxAcceleration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float SeparationAcceleration = 8000.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> StompMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> HeadKickMontage;

	/** The victim's fall. Then FallenIdle replays until the lie time is up, then GetUp. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> HitFallMontage;

	/**
	 * SEN-168: the victim half of a paired Maya shot (same shot as the attacker's FlyingKickMontage). It starts at HitFromKickStart (s),
	 * the contact frame, so the victim is hit as the attacker's foot lands. Empty = HitFallMontage.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> HitFromKickMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float HitFromKickStart = 0.f;

	/** What someone already lying does when a stomp or head kick lands on them (from the Maya shot), starting at HitFromStompStart (s). Empty = keeps lying. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> HitFromStompMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat", meta = (ClampMin = "0"))
	float HitFromStompStart = 0.f;

	/** Falling, lying and getting up, on his front and on his back: each starts in the pose the one before it ends in (Tools/ue_loco_clips.py, LOCO=falls). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> FallFrontMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> LieFrontMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> UpFrontMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> FallBackMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> LieBackMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> UpBackMontage;

	/** For a body without the clips above. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> FallenIdleMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UAnimMontage> GetUpMontage;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<USoccerCombatComponent> Combat;

	/** No warp target is set any more (see BeginFlyingKick); the flying-kick montages still have a MotionWarping window that looks for this. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer|Combat")
	TObjectPtr<UMotionWarpingComponent> MotionWarping;

	/** True while knocked down (SEN-112). Downed players cannot pass, shoot or tackle, and the AI stands still. */
	UFUNCTION(BlueprintPure, Category = "Soccer|Combat")
	bool IsDowned() const;

	/** Ring under the player-controlled character; hidden on everyone else. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UDecalComponent> SelectionRing;

	// ---- Movement (SEN-106). Same values for both teams. ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float RunSpeed = 380.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float SprintSpeed = 600.f;

	/** Stamina per second spent sprinting; it comes back at StaminaRegen per second otherwise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float SprintStaminaDrain = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0"))
	float StaminaRegen = 10.f;

	// ---- Ball actions (SEN-106). The AI (SEN-107) calls the same functions. ----
	/** Pass, shot and tackle only touch the ball within this distance (cm), or while dribbling it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float BallReach = 150.f;

	/** Pass aim assist: a teammate counts when dot(aim, direction to them) is above this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "-1", ClampMax = "1"))
	float PassAssistMinDot = 0.7f;

	/** Ground pass speed = PassBaseSpeed + PassSpeedPerCm * distance, clamped to PassSpeedRange (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float PassBaseSpeed = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float PassSpeedPerCm = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball")
	FVector2f PassSpeedRange = FVector2f(700.f, 2600.f);

	/** No teammate in the aim cone: pass as if to someone this far along the aim (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float BlindPassDistance = 1200.f;

	/** Horizontal shot speed at no charge and at full charge (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball")
	FVector2f ShotSpeedRange = FVector2f(1400.f, 3200.f);

	/** Height the shot aims for at the goal line: low at no charge, under the bar (244 cm) at full charge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball")
	FVector2f ShotHeightRange = FVector2f(20.f, 190.f);

	/** Shots aim this far either side of the goal centre (the mouth is 732 cm wide). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float ShotCornerOffset = 300.f;

	/** Curl (rad/s) of a shot struck square across his run. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer|Ball")
	float ShotCurl = 0.6f;

	/** Why shots miss. The same for both teams, human or AI. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball")
	FShotError ShotError;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float TackleLungeSpeed = 1100.f;

	/** How far (cm) the slide tackle carries the player. The same for both teams, whatever their clips travel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float SlideDistance = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float TackleCooldown = 1.f;

	/** For this long after the slide starts, his leg plays the ball or the man it meets. The clip has it out until then. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float TackleWindow = 0.6f;

	/** How wide (cm, from the middle) he is for other players while he slides. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "1"))
	float SlideRadius = 16.f;

	/** A slide turns this far (deg) at most towards where the ball will be. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float MaxTackleTurn = 40.f;

	/** Aggressive (slide) tackle, SEN-112: a longer lunge and window and more reach than the standing tackle, with a long recovery if it misses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float AggressiveLungeSpeed = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float AggressiveWindow = 0.6f;

	/** Added to BallReach while the aggressive window is open. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float AggressiveReachBonus = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float AggressiveCooldown = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float AggressiveKnockSpeed = 1100.f;

	/** After stamina runs out, sprint comes back only above this fraction of MaxStamina (no on/off flicker at 0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Movement", meta = (ClampMin = "0", ClampMax = "1"))
	float SprintRecoverFraction = 0.25f;

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void SetSprinting(bool bSprint);

	UFUNCTION(BlueprintPure, Category = "Soccer")
	bool IsSprinting() const { return bWantsSprint && !bExhausted; }
	/** Knocked off balance: the body swings this way (world, deg/s) and comes back up. A heavy one also costs him a few steps. */
	void Stagger(const FVector& Push, bool bHeavy);
	/** Up again after a fall: arms out, and no tackle, for this long (s). */
	void FindBalance(float Seconds);
	/** How far a bump or a tackle has him off balance (deg, world). */
	const FVector& GetSway() const { return Sway; }

	/** True if this character may kick the ball now: they dribble it, or it is free, within BallReach and low enough for the feet. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	bool CanKick(const ASoccerBall* Ball) const;

	/** Passes to the teammate nearest AimDir (aim assist), else along AimDir. False if the ball is out of reach. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	bool Pass(FVector AimDir);

	/** Shoots at the goal this team attacks, at the corner nearest AimDir. Charge 0..1 sets speed and height. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	bool Shoot(float Charge, FVector AimDir);

	/** The KickContact anim notify: releases the kick queued by Pass/Shoot, if MontageInstanceID is the swing that kick started (SEN-187). */
	void OnKickContact(int32 MontageInstanceID);

	/** True from the press until the foot meets the ball. Tackle, stomp and taunt wait for it, so they can't swallow a pass or shot. */
	bool IsKickPending() const { return bKickPending; }

	/** Starts, stops and turns with weight (issues 3 to 6): where the feet are planted, for the pose. */
	const FSoccerFootwork& GetFootwork() const { return Footwork; }
	/** In a planted turn his own footwork turns him: nobody else may. */
	bool IsTurning() const { return Footwork.IsTurning(); }
	/** Where he wants to go (the world, up to 1 long), zero when nobody asks him to. */
	FVector GetMoveWish() const { return GFrameCounter - MoveFrame <= 1 ? MoveWish : FVector::ZeroVector; }

	/**
	 * Everybody runs through here: stick, AI and set pieces. A run bends as tightly as its speed allows, and one that goes back on itself plants a foot first.
	 * During a wind-up any direction carries on into the kick, so the body never turns away from the ball it is about to hit.
	 */
	virtual void AddMovementInput(FVector WorldDirection, float ScaleValue = 1.f, bool bForce = false) override;

	/** Forgets the queued kick: play was stopped, or the ball was handed over for a restart. */
	void CancelKick() { bKickPending = false; }

	/** Seconds from the press to the foot meeting the ball. A longer wind-up in the clip is trimmed at the front, not rushed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0.05"))
	float PassContactDelay = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0.05"))
	float ShotContactDelay = 0.5f;

	/** Top speed while the kick winds up, as a fraction of the normal one: the player plants a foot instead of skating through the swing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0", ClampMax = "1"))
	float KickMoveScale = 0.55f;

	/** Seconds to slow into the swing, and to get going again after it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0.01"))
	float KickMoveEase = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "1"))
	float MaxKickPlayRate = 1.25f;

	/** Playback rate and start position (s) that put a clip's contact frame Delay seconds after the press, at no more than MaxRate. Pure, for the test. */
	static void ComputeKickTiming(float ContactTime, float Delay, float MaxRate, float& OutRate, float& OutStart);

	/** A slide: the ball comes loose when his leg meets it. bAggressive = the flying kick (longer, harder, slower recovery). False while cooling down. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	bool Tackle(bool bAggressive = false);

	/** Which way (flat, unit) a slide started now meets the ball. False = his leg would not get to it. bOutClean: he is sure of it: in good time, and the man on the ball is not in the way. */
	bool AimTackle(FVector& OutWay, bool* bOutClean = nullptr, float Elapsed = 0.f) const;

	/** True while a tackle's winning window is open (for the AI and the HUD). */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	bool IsTackling() const;

	/** The tackle or stomp under way hits nobody any more (a restart). */
	void EndTackle();

	UFUNCTION(BlueprintPure, Category = "Soccer")
	bool HasBall() const;

	/** The ball in this world (cached), or null. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	ASoccerBall* GetBall() const;

	/** The goal this character's team shoots at, or null. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	ASoccerGoal* GetAttackedGoal() const;

	// Pure maths, static so the automation tests can check them without a world.
	/** Index of the candidate with the best dot(AimDir, direction From -> candidate) above MinDot, or INDEX_NONE. */
	static int32 ChoosePassTarget(const FVector& From, const FVector& AimDir, const TArray<FVector>& Candidates, float MinDot);
	/** Clamp(Base + PerCm * Distance, Range.X, Range.Y). */
	static float ComputePassSpeed(float Distance, float Base, float PerCm, const FVector2f& Range);
	/** Curl (rad/s, + = right) of a shot struck in the direction Shot by a man running along Run: the way his leg swings across. */
	static float ComputeCurl(const FVector& Run, const FVector& Shot, float PerSwing, float Max);
	/** Velocity, turned at random by about Degrees (one standard deviation, at most 2.5 of them) sideways and up or down, never into the grass. As fast as before. */
	static FVector Misdirect(const FVector& Velocity, float Degrees, FRandomStream& Dice);
	/** Launch velocity from BallLocation to the goal corner (GoalCentre, on the goal line, +-CornerOffset in Y) nearest AimDir, ignoring drag. Further in than the corner from a tight angle. */
	static FVector ComputeShotVelocity(const FVector& BallLocation, const FVector& GoalCentre, const FVector& AimDir, float Charge,
		float CornerOffset, const FVector2f& SpeedRange, const FVector2f& HeightRange, float Gravity);

	/** The MetaHuman "Body" component if the Blueprint has one, else CharacterMesh0. */
	UFUNCTION(BlueprintPure, Category = "Soccer")
	USkeletalMeshComponent* GetBodyMesh() const;

	static constexpr float HoldStill = 0.01f; // travel scale: root motion too small to see still holds the capsule

	/**
	 * Plays a montage on the body mesh from StartPosition (s); the other parts follow through Leader Pose. Returns the full length at rate 1, 0 on failure.
	 * The clip's root motion moves the capsule, with collision, times TravelScale. 0 = the clip plays in place and the player keeps running under it; HoldStill = in place, and he cannot run or turn.
	 */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	float PlaySoccerMontage(UAnimMontage* Montage, float PlayRate = 1.f, FName Section = NAME_None, float StartPosition = 0.f, float TravelScale = 1.f);

	/** How far a montage's root motion carries this character from StartPosition (s) on, in its own frame (X forward, Y right), cm. Zero for a clip that plays in place. */
	FVector GetMontageTravel(const UAnimMontage* Montage, float StartPosition = 0.f) const;

	/**
	 * Debug only, so locomotion can be checked before SEN-106 input exists. SoccerDebugRun: runs in a circle,
	 * 4 s jog then 4 s sprint. SoccerDebugDemo: 8 s of that, then barge, then celebration, repeating every 16 s.
	 */
	void SetDebugRun(bool bEnable, bool bWithMontages = false);
	bool IsDebugRunning() const { return bDebugRun; }

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;

	/** SEN-109: LOD index (0 = full detail) forced on every mesh of an AI player; meshes with fewer LODs use their last. The controlled player always gets LOD0. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Performance", meta = (ClampMin = "0", ClampMax = "7"))
	int32 AIForcedLOD = 3;

	/** SEN-109: hide Groom components on AI players (fur-card / fur-mesh parts stay). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Soccer|Performance")
	bool bHideGroomOnAI = true;

	/** Controlled player: full detail. AI: forced LOD, no groom, URO. Called when the controller changes, and for the scorer's close-up. */
	void ApplyPerformanceTier(bool bControlled);

private:
	void UpdateMaxWalkSpeed();

	FSoccerFootwork Footwork;
	bool bFootPlanted = false; // his pose is made every frame meanwhile
	bool bThinAfterPlant = false; // whether it may skip frames again after that
	FVector FootworkAt = FVector::ZeroVector; // where TickFootwork last saw him
	uint64 MoveFrame = 0; // the last frame somebody asked him to move
	FVector MoveWish = FVector::ZeroVector; // and where to: the world, up to 1 long
	float RunBefore = 0.f; // cm/s, a frame ago
	bool bStarted = false; // he has pushed off and is not under way yet
	float StandYaw = 0.f; // the way he faced when he came to a stand
	/** Out of a stand he pushes off; turned where he stands he steps round. */
	void TickStand(const FVector& Ground, const FVector& Left, const FVector& Right, bool bWeight, bool bAsked);
	bool RunsWithWeight() const;
	void TickFootwork(float DeltaSeconds);
	/** Brakes as hard as the planted feet need, or as the class says when he is not braking. */
	void ApplyBraking();

	void TickSkill();
	/** Lifts the foot in time for a pass that comes to him, and puts it down again. */
	void TickReceive();
	ESoccerSkill Skill = ESoccerSkill::None;
	float SkillStart = 0.f, SkillReady = 0.f, SkillSide = -1.f, BurstUntil = 0.f, WrongUntil = 0.f;
	bool bSkillFooled = false;
	FRotator SkillFrame = FRotator::ZeroRotator;
	FVector WrongWay = FVector::ZeroVector;

	FVector ReachPoint = FVector::ZeroVector;
	float ReachWeight = 0.f, ReachLift = 0.f;
	uint64 ReachFrame = 0;
	FVector ArmLeft = FVector::ZeroVector, ArmRight = FVector::ZeroVector;
	float ArmHop = 0.f;
	uint64 ArmFrame = 0;

	bool bWantsSprint = false;
	bool bExhausted = false;
	float TackleReadyTime = 0.f;
	float TackleWindowEnd = 0.f;
	bool bActiveAggressive = false;
	bool bTackleLegs = false; // his bones are kept up to date for the tackle
	float TackleFacing = 0.f; // when he went in
	float TackleYaw = 0.f, TackleTurnEnd = 0.f, LegOutAt = 0.f;
	SoccerTackle::FLeg LastLegs[2];

	void TickTackle(float DeltaSeconds);
	void WinBall(ASoccerCharacter* Victim, const FVector& BallVelocity, const FVector& Push);
	/** bAfterBall: he had the ball first, so it is no foul. */
	void HitMan(ASoccerCharacter* Victim, const FVector& Blow, bool bAfterBall);
	bool bBallWon = false;
	bool bHumanTackle = false; // who started it: switching to another man half way does not make it an AI's
	bool MayFoul() const;
	/** Flying kick: an opponent (not the referee) within the rules' ContactReach of it, or null. */
	ASoccerCharacter* FindTackleContact() const;
	/** Tells the foul judge about a tackle that connected with Victim (SEN-113). */
	void ReportTackle(ASoccerCharacter* Victim, bool bTouchedBallFirst);

	void TickStagger(float DeltaSeconds);
	FVector Sway = FVector::ZeroVector, SwaySpeed = FVector::ZeroVector; // deg and deg/s, world
	float NextBump = 0.f, StumbleUntil = 0.f;

	/**
	 * Plays Montage and holds the kick until its KickContact notify; with no montage the ball goes now. Returns the montage length.
	 * Velocity is worked out as the ball leaves: the player and the target move during the wind-up.
	 * The player steps toward Facing during the swing.
	 */
	float QueueKick(TFunction<FVector()> Velocity, UAnimMontage* Montage, float ContactDelay, const FVector& Facing);
	/** Safety net for a queued kick with no notify: drops it if its swing was interrupted, releases it if the swing is past the contact frame. */
	void UpdatePendingKick();
	void ReleaseKick();
	bool bKickPending = false;
	float KickPace = 1.f; // eases between 1 and KickMoveScale
	bool bKickOverdue = false; // the notify was due by the last tick
	int32 KickMontageID = INDEX_NONE; // the montage instance swinging for the queued kick
	float KickContactTime = -1.f; // montage position of its KickContact notify, -1 = none
	TFunction<FVector()> PendingKickVelocity;
	float KickCurl = 0.f; // of the kick that is being struck; the shot sets it with its velocity
	TWeakObjectPtr<ASoccerCharacter> KickTarget; // the team-mate the queued kick is meant for; null for a shot or a pass into space
	FVector KickFacing = FVector::ForwardVector;
	float KickPressTime = 0.f;
	mutable TWeakObjectPtr<ASoccerBall> CachedBall;

	bool bDebugRun = false;
	bool bDebugMontages = false;
	float DebugRunTime = 0.f;
};
