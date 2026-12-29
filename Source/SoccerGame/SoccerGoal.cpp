#include "SoccerGoal.h"
#include "AI/SoccerFormation.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Replay/SoccerReplay.h"
#include "SoccerBall.h"
#include "SoccerGameMode.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Net panels, goal-local: the axis they face, where they hang, and which way is out. */
	struct FPanel { int32 Axis; float Plane; float Out; };
	constexpr FPanel Panels[ASoccerGoal::NumPanels] = {
		{ 0, -ASoccerGoal::NetDepth, -1.f }, { 2, SoccerPitch::GoalHeight, 1.f },
		{ 1, SoccerPitch::GoalHalfWidth, 1.f }, { 1, -SoccerPitch::GoalHalfWidth, -1.f } };

	/** Slack: how far (cm) the panel reaches past its edges. */
	bool IsOnPanel(int32 Axis, const FVector& P, float Slack)
	{
		return (Axis == 0 || (P.X <= 0.f && P.X >= -ASoccerGoal::NetDepth - Slack))
			&& (Axis == 1 || FMath::Abs(P.Y) <= SoccerPitch::GoalHalfWidth + Slack)
			&& (Axis == 2 || P.Z <= SoccerPitch::GoalHeight + Slack);
	}
}

void FSoccerNetWave::Step(float Frequency, float Damping, float DeltaSeconds)
{
	for (float Left = DeltaSeconds; Left > 0.f; Left -= 1.f / 240.f)
	{
		const float H = FMath::Min(Left, 1.f / 240.f);
		Speed -= (Frequency * Frequency * Size + 2.f * Damping * Frequency * Speed) * H;
		Size += Speed * H;
	}
}

ASoccerGoal::ASoccerGoal()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics; // the net catches the ball where this frame's physics put it

	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	RootComponent = Trigger;
	Trigger->InitBoxExtent(FVector(50.f, 366.f, 122.f)); // 7.32 m x 2.44 m mouth, 1 m deep
	Trigger->SetCollisionProfileName(UCollisionProfile::CustomCollisionProfileName);
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Overlap);
	Trigger->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);

	NetMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("NetMesh"));
	NetMesh->SetupAttachment(Trigger);
	NetMesh->SetUsingAbsoluteLocation(true); // the trigger is placed and sized by hand; the net belongs on the goal line
	NetMesh->SetUsingAbsoluteRotation(true);
	NetMesh->SetUsingAbsoluteScale(true);
	NetMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	NetMesh->SetVisibility(false);
	NetMesh->bEvaluateWorldPositionOffset = false; // only while it moves
	NetMesh->SetBoundsScale(1.4f); // the bulge leaves the mesh's own bounds
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Net(TEXT("/Game/Gameplay/Goal/SM_GoalNet_Soft.SM_GoalNet_Soft"));
	if (Net.Succeeded())
	{
		NetMesh->SetStaticMesh(Net.Object);
	}
}

void ASoccerGoal::BeginPlay()
{
	Super::BeginPlay();
	NetMaterial = NetMesh->CreateDynamicMaterialInstance(0);
	if (!TakeOverNet())
	{
		GetWorldTimerManager().SetTimer(NetTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (TakeOverNet()) { GetWorldTimerManager().ClearTimer(NetTimer); }
		}), 0.5f, true); // the art level can stream in later
	}
}

FTransform ASoccerGoal::GetGoalTransform() const
{
	const bool bPositive = GetActorLocation().X > 0.f;
	return FTransform(FRotator(0.f, bPositive ? 180.f : 0.f, 0.f), FVector(bPositive ? SoccerPitch::HalfLength : -SoccerPitch::HalfLength, 0.f, 0.f));
}

bool ASoccerGoal::TakeOverNet()
{
	if (!NetMesh->GetStaticMesh())
	{
		return false; // Tools/ue_build_goal_net.py has not been run: the rigid net stays
	}
	const FTransform Goal = GetGoalTransform();
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		UStaticMeshComponent* Old = It->GetStaticMeshComponent();
		if (Old && Old->GetStaticMesh() && Old->GetStaticMesh()->GetFName() == TEXT("SM_GoalNet") && FVector::Dist2D(It->GetActorLocation(), Goal.GetLocation()) < 100.f)
		{
			Old->SetVisibility(false);
			NetMesh->SetWorldTransform(Old->GetComponentTransform());
			NetMesh->SetVisibility(true);
			ClearNet();
			return true;
		}
	}
	return false;
}

void ASoccerGoal::ClearNet()
{
	// The art map has its row of boards 70 cm behind the line, straight through the goal: they hid the ball and the net it hits.
	constexpr float Room = 120.f; // the net gives about 95 cm to the hardest shot
	const FTransform Goal = GetGoalTransform();
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		const UStaticMesh* Mesh = It->GetStaticMeshComponent() ? It->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
		FVector At = Goal.InverseTransformPosition(It->GetActorLocation());
		if (Mesh && Mesh->GetFName() == TEXT("SM_LedBoard") && At.X < 0.f && At.X > -NetDepth - Room)
		{
			At.X = -NetDepth - Room; // the whole row, so it stays straight
			It->SetMobility(EComponentMobility::Movable);
			It->SetActorLocation(Goal.TransformPosition(At));
		}
	}
}

FVector ASoccerGoal::PanelOut(int32 Panel)
{
	FVector Out = FVector::ZeroVector;
	Out[Panels[Panel].Axis] = Panels[Panel].Out;
	return Out;
}

bool ASoccerGoal::IsInGoal(const FVector& Local)
{
	return Local.X < -BallRadius && Local.X > -NetDepth && FMath::Abs(Local.Y) < SoccerPitch::GoalHalfWidth && Local.Z < SoccerPitch::GoalHeight;
}

bool ASoccerGoal::IsHeldInGoal(TConstArrayView<FSoccerNetContact> InContacts, const FVector& Local)
{
	return IsInGoal(Local) || InContacts.ContainsByPredicate([](const FSoccerNetContact& Contact) { return Contact.Side > 0; });
}

bool ASoccerGoal::CountsAsGoal(TConstArrayView<FSoccerNetContact> InContacts, const FVector& Local)
{
	return Local.X < -BallRadius && IsHeldInGoal(InContacts, Local) && !InContacts.ContainsByPredicate([](const FSoccerNetContact& Contact) { return Contact.Side < 0; });
}

bool ASoccerGoal::StepNet(int32 Panel, TArrayView<FSoccerNetContact> InContacts, bool bInGoal, const FVector& Previous, FVector& Ball, FVector& Velocity, float Stiffness, float DeltaSeconds)
{
	const FPanel& P = Panels[Panel];
	FSoccerNetContact& Contact = InContacts[Panel];
	auto Beyond = [&P](const FVector& At) { return P.Out * (At[P.Axis] - P.Plane); }; // cm outside the panel, negative inside
	if (Contact.Side < 0 && !IsOnPanel(P.Axis, Ball, 0.f))
	{
		Contact = FSoccerNetContact(); // it rolled off the edge, or a restart took it away
		return false;
	}
	float Time = DeltaSeconds;
	if (Contact.Side == 0)
	{
		if (InContacts.ContainsByPredicate([](const FSoccerNetContact& Other) { return Other.Side < 0; }))
		{
			return false; // it has pushed a panel in from outside: it is not in the goal, so the other panels cannot catch it there
		}
		const int32 Side = Beyond(Previous) <= 0.f ? 1 : -1;
		if (Side > 0 && !bInGoal)
		{
			// It can only meet a panel from inside if it came in through the mouth, not through another panel within this frame.
			const FVector Entry = Previous.X > 0.f && Ball.X < 0.f ? FMath::Lerp(Previous, Ball, Previous.X / (Previous.X - Ball.X)) : Previous;
			if (Entry.X < -BallRadius || FMath::Abs(Entry.Y) > SoccerPitch::GoalHalfWidth || Entry.Z > SoccerPitch::GoalHeight)
			{
				return false;
			}
		}
		const float Now = Side * Beyond(Ball) + BallRadius;       // > 0: the ball's surface is through the panel
		const float Before = Side * Beyond(Previous) + BallRadius;
		const float Speed = Side * P.Out * Velocity[P.Axis];
		if (Now <= 0.f || Speed <= 0.f)
		{
			return false;
		}
		const float Alpha = Before >= 0.f ? 0.f : Before / (Before - Now); // the moment it met the net within this frame
		// A ball in the goal pushes one panel out and slides along it into the next: that corner is deeper than the net at rest.
		if (!IsOnPanel(P.Axis, FMath::Lerp(Previous, Ball, Alpha), bInGoal ? 150.f : 0.f))
		{
			return false;
		}
		Contact = { Side, 0.f, Speed };
		Time *= 1.f - Alpha;
	}
	const float Push = Contact.Side * P.Out; // world sign of "into the net" along the axis
	const float Gravity = P.Axis == 2 ? -980.f * Push : 0.f;
	for (float Left = Time; Left > 0.f; Left -= 1.f / 480.f)
	{
		const float H = FMath::Min(Left, 1.f / 480.f);
		Contact.Speed += (Gravity - Stiffness * Stiffness * Contact.Depth - 1.8f * Stiffness * Contact.Speed) * H; // 0.9 of critical: gives, and does not throw the ball back out
		Contact.Depth += Contact.Speed * H;
	}
	const float Grab = FMath::Exp(-4.f * FMath::Min(Contact.Depth / 30.f, 1.f) * Time); // deep in the mesh it drags on the ball along the panel too; then the ball drops
	Velocity *= Grab;
	Velocity[P.Axis] = Push * Contact.Speed;
	Contact.Depth = FMath::Max(Contact.Depth, 0.f);
	Ball[P.Axis] = P.Plane + Push * (Contact.Depth - BallRadius);
	if (Contact.Depth <= 0.f)
	{
		Contact = FSoccerNetContact();
		return false;
	}
	return true;
}

void ASoccerGoal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Ball.IsValid())
	{
		TActorIterator<ASoccerBall> It(GetWorld());
		Ball = It ? *It : nullptr;
		AddTickPrerequisiteActor(Ball.Get()); // it may still come off a man in this frame, in front of the line
		bHasLastBall = false;
	}
	const FTransform Goal = GetGoalTransform();
	const FVector Now = Ball.IsValid() ? Goal.InverseTransformPosition(Ball->GetActorLocation()) : FVector(1e6f);
	const bool bNear = Now.Size() < 900.f;
	// A longer jump than any shot makes in a frame is a restart putting the ball elsewhere.
	const bool bTeleported = bHasLastBall && FVector::Dist(Now, LastBall) > FMath::Max(6000.f * DeltaSeconds, 150.f);
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (Mode && Mode->Replay && Mode->Replay->IsShowing())
	{
		// The ball goes where it went: the net only shows how deep it lies in it.
		for (FSoccerNetContact& Contact : Contacts) { Contact = FSoccerNetContact(); }
		float Deepest = 0.f;
		for (int32 i = 0; bNear && Now.X < BallRadius && i < NumPanels; ++i)
		{
			const float Depth = Panels[i].Out * (Now[Panels[i].Axis] - Panels[i].Plane) + BallRadius;
			if (Depth > Deepest && Depth < 150.f)
			{
				Deepest = Depth;
				FVector Centre = Now;
				Centre[Panels[i].Axis] = Panels[i].Plane;
				Bulge = { Centre, PanelOut(i), Depth, 0.f };
			}
		}
		if (Deepest <= 0.f) { Bulge.Step(NetSwayRate * 1.4f, 0.35f, DeltaSeconds); }
		LastBall = Now;
		bHasLastBall = Ball.IsValid();
		Sway.Step(NetSwayRate, NetSwayDamping, DeltaSeconds);
		UpdateNetMaterial();
		return;
	}
	if (!bNear || !bHasLastBall || bTeleported)
	{
		for (FSoccerNetContact& Contact : Contacts) { Contact = FSoccerNetContact(); }
	}
	else if (DeltaSeconds > 0.f)
	{
		FVector Corrected = Now;
		FVector Velocity = Goal.InverseTransformVectorNoScale(Ball->Mesh->GetPhysicsLinearVelocity());
		float Deepest = 0.f;
		// A ball pressing the roof or a side in from outside is not in the goal, however deep it goes.
		const bool bInGoal = IsHeldInGoal(Contacts, LastBall) && !MakeArrayView(Contacts).ContainsByPredicate([](const FSoccerNetContact& Contact) { return Contact.Side < 0; });
		bool bTouched = false;
		for (int32 i = 0; i < NumPanels; ++i)
		{
			const bool bWasTouching = Contacts[i].Side != 0;
			const float Impact = FMath::Abs(Velocity[Panels[i].Axis]);
			const FVector Before = Corrected;
			const bool bTouching = StepNet(i, Contacts, bInGoal, LastBall, Corrected, Velocity, NetStiffness, DeltaSeconds);
			bTouched |= bTouching || bWasTouching || Before != Corrected;
			if (!bTouching)
			{
				continue;
			}
			const FVector Dir = PanelOut(i) * Contacts[i].Side;
			FVector Centre = Corrected;
			Centre[Panels[i].Axis] = Panels[i].Plane;
			if (!bWasTouching && Impact > 150.f)
			{
				Sway = { Centre, Dir, 0.f, Impact * NetSwayKick };
				UE_LOG(LogTemp, Display, TEXT("Net %s: panel %d hit at %.0f cm/s, (%.0f, %.0f, %.0f) in the goal"), *GetName(), i, Impact, Centre.X, Centre.Y, Centre.Z);
			}
			if (Contacts[i].Depth >= Deepest)
			{
				Deepest = Contacts[i].Depth;
				Bulge = { Centre, Dir, Contacts[i].Depth, Contacts[i].Speed };
			}
		}
		if (bTouched)
		{
			Ball->SetActorLocation(Goal.TransformPosition(Corrected), false, nullptr, ETeleportType::TeleportPhysics);
			Ball->Mesh->SetPhysicsLinearVelocity(Goal.TransformVectorNoScale(Velocity));
		}
		if (Deepest <= 0.f)
		{
			Bulge.Step(NetSwayRate * 1.4f, 0.35f, DeltaSeconds);
		}
		LastBall = Corrected;
	}
	if (!bNear || bTeleported || !bHasLastBall)
	{
		Bulge.Step(NetSwayRate * 1.4f, 0.35f, DeltaSeconds);
		LastBall = Now;
	}
	bHasLastBall = Ball.IsValid();
	Sway.Step(NetSwayRate, NetSwayDamping, DeltaSeconds);
	UpdateNetMaterial();
	if (bNear)
	{
		CheckGoal(*Ball);
	}
}

void ASoccerGoal::UpdateNetMaterial()
{
	const bool bMoving = !Bulge.IsAtRest() || !Sway.IsAtRest();
	if (!NetMaterial || (!bMoving && !bNetMoving))
	{
		return;
	}
	if (bMoving != bNetMoving)
	{
		bNetMoving = bMoving;
		NetMesh->SetEvaluateWorldPositionOffset(bMoving); // a net at rest costs nothing extra and keeps its shadow cached
	}
	auto Vector4 = [](const FVector& V, float W) { return FLinearColor(V.X, V.Y, V.Z, W); };
	const FTransform Goal = GetGoalTransform();
	const float BulgeSize = bMoving ? Bulge.Size : 0.f, SwaySize = bMoving ? Sway.Size : 0.f;
	NetMaterial->SetVectorParameterValue(TEXT("Hit"), Vector4(Bulge.Centre, 45.f + 0.6f * FMath::Abs(BulgeSize))); // wider than the ball, so it wraps round it
	NetMaterial->SetVectorParameterValue(TEXT("Push"), Vector4(Goal.TransformVectorNoScale(Bulge.Dir * BulgeSize), 0.f));
	NetMaterial->SetVectorParameterValue(TEXT("SwayHit"), Vector4(Sway.Centre, 210.f));
	NetMaterial->SetVectorParameterValue(TEXT("Sway"), Vector4(Goal.TransformVectorNoScale(Sway.Dir * SwaySize), 0.f));
}

void ASoccerGoal::CheckGoal(const ASoccerBall& InBall)
{
	ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (GM && CountsAsGoal(Contacts, GetGoalTransform().InverseTransformPosition(InBall.GetActorLocation())))
	{
		GM->OnGoalScored(ScoringTeam, InBall.GetActorLocation()); // ignored unless the ball is in play
	}
}
