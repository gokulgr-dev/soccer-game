#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Rules/SoccerFoulRules.h"
#include "SoccerSetPieceComponent.generated.h"

class ASoccerBall;
class ASoccerCharacter;
class ASoccerPlayerController;
class ASoccerReferee;
class UDecalComponent;
class UMaterialInterface;

/**
 * The free kick after a foul, on the GameMode. It drives every player from the whistle to the kick:
 *
 *   Setup   everyone walks or jogs to his place (taker, wall, keeper, runners, markers) while the referee deals with the card
 *   (cut)   hard camera cut behind the taker; whoever is still on the way is put on his place in that same frame, so nobody sees it
 *   Aiming  whistle; the human turns the aim and presses Pass or holds Shoot, an AI taker decides by himself
 *   RunUp   a short run, then the normal Pass / Shoot; the ball is dead until the foot meets it
 *   Flight  play is on; for a moment the ball is checked against the wall, because players do not block it physically
 *
 * Every step has a time limit, so the stoppage always ends.
 */
UCLASS(ClassGroup = "Soccer", meta = (BlueprintSpawnableComponent))
class SOCCERGAME_API USoccerSetPieceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoccerSetPieceComponent();

	/** Everyone stands and looks for this long (s) after the whistle before walking off to his place. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float ReactionSeconds = 0.6f;

	/** The cut to the taker comes at the latest this long (s) after the whistle, or as soon as the card is done if that is later. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float SetupSeconds = 3.f;

	/** The cut to the kick is a dip to black, this long (s) each way: whoever is late is put on his place while the screen is black.
	 * A hard cut does not hide that when the camera already stood behind the ball. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0.05"))
	float DipSeconds = 0.2f;

	/** From the cut to the referee's whistle (s): time to read the picture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float WhistleDelay = 0.5f;

	/** The human has this long (s) to aim and kick; then the kick is taken for him. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "1"))
	float HumanSeconds = 9.f;

	/** How fast the aim turns to the goal while Shoot is held (degrees/s), and the longest a shot waits for the taker to come round (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "1"))
	float ShotTurnSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float ShotWaitSeconds = 1.2f;

	/** An AI taker starts his run-up this long (s) after the whistle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece")
	FVector2f AIDecisionSeconds = FVector2f(0.6f, 1.4f);

	/** Length of the run-up (cm), and how far to the left of the aim it starts (degrees): he strikes with the right foot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float RunUpDistance = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece")
	float RunUpAngle = 25.f;

	/** Where the taker stands as his foot meets the ball: this far (cm) behind it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float StrikeDistance = 75.f;

	/** Closer to the goal than this (cm) the defence builds a wall. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float WallRange = 2600.f;

	/** An AI taker shoots from this distance (cm) or closer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "0"))
	float ShootRange = 2300.f;

	/** How fast full stick turns the aim (degrees/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Set piece", meta = (ClampMin = "1"))
	float AimTurnSpeed = 45.f;

	/** Whistle: the ball is dead and everyone heads for his place. OnDone is called when the ball has been kicked (or the free kick was given up). */
	void Begin(const FFoulCall& Call, ASoccerReferee* InReferee, FSimpleDelegate OnDone);

	/** The card and any argument are over (at once when there is no card): the free kick may go ahead. */
	void Ready();

	/** Ends it now, whatever the stage: players go back to their controllers and a dead ball is live again. Does not call OnDone. */
	void Stop();

	/** Longest it can take from Ready to the kick (s), for the failsafe. */
	float MaxSeconds() const;

	/** True from the whistle to the kick: this component moves the players. */
	bool IsDriving() const { return Stage == EStage::Setup || Stage == EStage::Aiming || Stage == EStage::RunUp; }

	/** The AI leaves its player alone while this is true: until the kick, and the wall holds until the ball has passed it. */
	bool Holds(const ASoccerCharacter& Who) const;

	/** True once the taker is on the ball (after the cut) until the kick. */
	bool IsTaking() const { return Stage == EStage::Aiming || Stage == EStage::RunUp; }

	/** The human is the taker, the whistle has gone and he has not kicked yet. */
	bool IsHumanAiming() const;

	/** Turns the human's aim, until he lets go of Shoot. False if he is not aiming: the caller then treats the input as usual. */
	bool TurnAim(float Degrees);

	/** The human's kick: a shot with Charge 0..1, or a pass. A shot first waits until the taker has come round to face it. False if he is not aiming. */
	bool RequestKick(bool bShoot, float Charge);

	/** The free-kick camera, while there is one: the point it orbits, on the ground, and where it looks. */
	bool GetCameraView(FVector& OutPivot, float& OutYaw) const;

	/** Where the aim marker points: along the aim, or while Shoot is held (Charge > 0) at the corner of the goal the shot will go for. */
	FVector GetMarkerDirection(float Charge) const;

	ASoccerCharacter* GetTaker() const { return Taker.Get(); }

	// ---- Pure rules, static so the automation tests can check them without a world. ----

	struct FTakerOption
	{
		FVector Location = FVector::ZeroVector;
		bool bKeeper = false;
		bool bDowned = false;
	};
	/** The nearest outfielder on his feet; then one still on the ground; the keeper only if there is nobody else. */
	static int32 ChooseTaker(const FVector& Spot, const TArray<FTakerOption>& Options);

	/** Players in the wall at this distance from goal: three close in, two further out, one man in front of the ball beyond Range. */
	static int32 WallSize(float GoalDistance, float Range);

	/**
	 * Wall places: Distance from the ball, the first man on the line to the goal and the others next to him towards the near post,
	 * so the far corner stays open for the keeper. Always inside the pitch, never behind the goal line.
	 */
	static TArray<FVector> ComputeWall(const FVector& Spot, const FVector& Goal, int32 Count, float Distance);

	/** The keeper stands off his line, on the side the wall leaves open. */
	static FVector ComputeKeeperSpot(const FVector& Spot, const FVector& Goal);

	/**
	 * Everyone else's places, the keepers excepted. OutAttack: a runner in each channel, then the short pass and the cover behind the
	 * ball. OutDefence: the wall (OutWall men), a marker goal-side of each runner, then the space in front of goal. Taken: places that are
	 * gone already (the taker, the keepers, the referee). Apart from the wall nobody stands closer than PlaceGap to anyone else.
	 */
	static void ComputePlaces(const FVector& Spot, const FVector& Goal, int32 Attackers, int32 Defenders, float WallRange, float WallDistance,
		TArray<FVector> Taken, TArray<FVector>& OutAttack, TArray<FVector>& OutDefence, int32& OutWall);
	static constexpr float PlaceGap = 150.f; // cm

	/** Want, or the nearest place to it on the pitch that is PlaceGap from everyone in Taken and at least FromBall from the ball. */
	static FVector FindFree(const FVector& Want, const FVector& Spot, float FromBall, const TArray<FVector>& Taken);

	/** The taking side's keeper stays at Home, or steps aside if somebody in Taken (the taker's run-up) needs that place. */
	static FVector ComputeOwnKeeperSpot(const FVector& Home, const TArray<FVector>& Taken);

	/** Furthest a free kick is aimed from the direction of the goal (degrees): a square or slightly backward pass, never a kick at the own goal. */
	static constexpr float MaxAimOff = 100.f;

	/** The aim at the team-mate with the most room, counting a metre up the pitch as much as a metre of space; at the goal when there is nobody to aim at. */
	static FVector ComputePassAim(const FVector& Spot, const FVector& Goal, const TArray<FVector>& Mates, const TArray<FVector>& Foes);

	/** The side of the goal (Y sign) nearer the ball: the wall's side. */
	static float NearSide(const FVector& Spot) { return Spot.Y >= 0.f ? 1.f : -1.f; }

	/** Where the run-up starts. Shortened if it would start in the goal or in the stands. */
	static FVector ComputeMark(const FVector& Plant, const FVector& AimDir, float Distance, float Angle);

	/** True if a ball that moved From -> To this frame hit a player standing at Man. */
	static bool HitsMan(const FVector& From, const FVector& To, const FVector& Man);

	/** Speed (cm/s) that covers Distance in TimeLeft, never slower than a walk or faster than a sprint, easing in at the end. */
	static float ApproachSpeed(float Distance, float TimeLeft, float SprintSpeed);

	/** Direction (unit, 2D) to Target that slides past everyone in Others instead of walking into them. */
	static FVector SteerAround(const FVector& From, const FVector& Target, const TArray<FVector>& Others);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	enum class EStage : uint8 { Idle, Setup, Aiming, RunUp, Flight };

	struct FPlace
	{
		TWeakObjectPtr<ASoccerCharacter> Who;
		FVector Spot = FVector::ZeroVector;
		bool bKey = false;   // the kick waits for him (taker, wall, keeper)
		bool bThere = false;
	};

	void AssignPlaces();
	/** Hard cut to the taker: places whoever is late, the ball and the referee, and gives the human his taker. */
	void CutToKick();
	void TickSetup(float DeltaTime);
	void TickAiming(float DeltaTime);
	void TickRunUp(float DeltaTime);
	void TickFlight();
	void DrivePlaces(float DeltaTime, float TimeLeft);
	void Drive(ASoccerCharacter& Who, FPlace& Place, const FVector& Look, float TimeLeft, float DeltaTime) const;
	/** Aim and kick for an AI taker, or a human who let his time run out. */
	void ChooseKick(bool bSetAim);
	void StartRunUp(bool bShoot, float Charge);
	/** True if the aim passes the goal outside the corners a shot goes for; between them the player picks his corner himself. */
	bool IsAimOffGoal() const;
	/** Turns the aim towards the corner a shot goes for, so body, camera and ball agree. True when it points there. */
	bool TurnAimToShot(float DeltaTime);
	void OnKicked();
	void ReleasePlayers() const;
	void OpenDip();
	void UpdateMarker(bool bShow);
	FVector Plant() const;
	ASoccerPlayerController* GetHuman() const;
	bool IsHumanTaker() const;

	EStage Stage = EStage::Idle;
	FFoulCall Foul;
	FSimpleDelegate Done;
	TWeakObjectPtr<ASoccerReferee> Referee;
	TWeakObjectPtr<ASoccerCharacter> Taker;
	TArray<FPlace> Places;
	TArray<TWeakObjectPtr<ASoccerCharacter>> Wall;
	FVector Goal = FVector::ZeroVector;    // the goal the free kick attacks
	FVector AimDir = FVector::ForwardVector;
	float StageTime = 0.f;                 // seconds in this stage
	float DecideAt = 0.f;
	float SwingTime = -1.f;                // seconds since Pass / Shoot was called, -1 = still running up
	float KickCharge = 0.f;
	bool bReady = false;
	bool bWhistled = false;
	float DipTime = -1.f; // since the dip to black began; negative = no dip
	bool bKickIsShot = false;
	float ShotWaits = -1.f;                // seconds since the human let go of Shoot and the taker still has to come round; -1 = no shot asked for
	FVector LastBall = FVector::ZeroVector; // ball position last frame, for the wall

	UPROPERTY()
	TObjectPtr<UMaterialInterface> MarkerMaterial;
	/** Aim marker on the grass: a row of dots from the ball, longer with power, and a ring under the receiver of a pass. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UDecalComponent>> Marker;

#if !UE_BUILD_SHIPPING
	/** QA: from the whistle to the kick, logs every player, referee or ball that jumps on screen, then one RESULT line. */
	void Probe(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void ReportProbe(const TCHAR* How);
	FDelegateHandle ProbeHandle;
	TMap<TWeakObjectPtr<AActor>, FVector> ProbeLast;
	FVector ProbeCamera = FVector::ZeroVector;
	FRotator ProbeView = FRotator::ZeroRotator;
	float ProbeStart = 0.f;
	int32 ProbeJumps = 0;
	int32 ProbePlaced = 0;
	int32 ProbeUnseen = 0;
	bool bProbing = false;
#endif
};
