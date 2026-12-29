#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerTypes.h"
#include "SoccerGoal.generated.h"

class ASoccerBall;
class UBoxComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

/** The ball pushing into one panel of the net. */
struct FSoccerNetContact
{
	/** 0 = not touching, +1 = pushing from inside the goal, -1 = from outside. */
	int32 Side = 0;
	/** How far the ball has pushed the net out of place (cm), and how fast it still goes (cm/s, negative = coming back). */
	float Depth = 0.f;
	float Speed = 0.f;
};

/** A soft bulge in the net that swings and dies out. */
struct FSoccerNetWave
{
	FVector Centre = FVector::ZeroVector; // goal-local, cm
	FVector Dir = FVector::ZeroVector;    // goal-local, unit
	float Size = 0.f;
	float Speed = 0.f;

	/** Frequency in rad/s; Damping 0 = swings for ever, 1 = no swing. */
	void Step(float Frequency, float Damping, float DeltaSeconds);
	bool IsAtRest() const { return FMath::Abs(Size) < 0.5f && FMath::Abs(Speed) < 5.f; }
};

/**
 * Goal line, and the net behind it. The net is a box 200 cm deep on the goal frame, in the art map's goal frame of reference:
 * X = 0 on the goal line and negative behind it, Y across the mouth, Z up. Hitting a panel stretches it like a soft spring, so the ball
 * is caught and drops; the same push bends the net mesh (SM_GoalNet_Soft, Tools/ue_build_goal_net.py) through its material.
 */
UCLASS()
class SOCCERGAME_API ASoccerGoal : public AActor
{
	GENERATED_BODY()

public:
	ASoccerGoal();

	/** The team that scores when the ball enters this goal (the attackers, not the defenders). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	ETeam ScoringTeam = ETeam::Cat;

	/** Where the goal is: covers the area behind the goal line. What counts as a goal is up to CountsAsGoal. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UBoxComponent> Trigger;

	/** The net that moves. Takes the place of the art map's rigid SM_GoalNet when that is found. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer|Net")
	TObjectPtr<UStaticMeshComponent> NetMesh;

	/** How tight the net is against the ball (rad/s). Higher = stops it sooner. 14 lets a 2500 cm/s shot push it out about 70 cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Net", meta = (ClampMin = "1"))
	float NetStiffness = 14.f;

	/** The whole net swings back and forth at this rate (rad/s) after a hit, and settles in about 3 / (rate x damping) seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Net", meta = (ClampMin = "1"))
	float NetSwayRate = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Net", meta = (ClampMin = "0.05", ClampMax = "1"))
	float NetSwayDamping = 0.2f;

	/** Size of that swing: cm/s given to the net per cm/s of the ball. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Net", meta = (ClampMin = "0"))
	float NetSwayKick = 0.11f;

	static constexpr float NetDepth = 200.f;
	static constexpr float BallRadius = 25.f;
	static constexpr int32 NumPanels = 4; // back, top, two sides

	/** True once the whole ball is over the line, between the posts, under the bar and in front of the back net at rest. Local = goal-local ball centre. */
	static bool IsInGoal(const FVector& Local);

	/** True for a ball in the goal, also while it pushes the net out past the posts or the bar. For StepNet. */
	static bool IsHeldInGoal(TConstArrayView<FSoccerNetContact> Contacts, const FVector& Local);

	/** The rule for a goal: the whole ball is over the line and in the goal, and it is not lying against the net from outside. */
	static bool CountsAsGoal(TConstArrayView<FSoccerNetContact> Contacts, const FVector& Local);

	/** Outward direction of a net panel (goal-local). */
	static FVector PanelOut(int32 Panel);

	/**
	 * Ball against one net panel for one frame. Previous is the goal-local centre last frame; Ball and Velocity are where physics put it
	 * (it knows nothing of the net) and are corrected. Works from either side. Pure, for the test. Returns true while they touch.
	 */
	static bool StepNet(int32 Panel, TArrayView<FSoccerNetContact> Contacts, bool bInGoal, const FVector& Previous, FVector& Ball, FVector& Velocity, float Stiffness, float DeltaSeconds);

	/** World <-> goal-local (see the class comment). */
	FTransform GetGoalTransform() const;

	/** How far the net is pushed out of place right now (cm), for the tests and the debug log. */
	float GetNetBulge() const { return FMath::Max(FMath::Abs(Bulge.Size), FMath::Abs(Sway.Size)); }

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void CheckGoal(const ASoccerBall& Ball);
	/** Hides the art map's net and puts NetMesh in its place. False until the art level is in. */
	bool TakeOverNet();
	/** Puts the advertising boards that stand inside the net behind it. */
	void ClearNet();
	void UpdateNetMaterial();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> NetMaterial;

	TWeakObjectPtr<ASoccerBall> Ball;
	FVector LastBall = FVector::ZeroVector;
	bool bHasLastBall = false;
	FSoccerNetContact Contacts[NumPanels];
	FSoccerNetWave Bulge, Sway;
	bool bNetMoving = false;
	FTimerHandle NetTimer;
};
