#include "SoccerFootwork.h"

float FSoccerFootwork::TurnLead(float Speed)
{
	// A walk turns on the spot, a run in about 0.4 s for a quarter turn, a sprint in 0.7.
	return Speed < 380.f ? FMath::GetMappedRangeValueClamped(FVector2f(150.f, 380.f), FVector2f(180.f, 32.f), Speed)
		: FMath::GetMappedRangeValueClamped(FVector2f(380.f, 600.f), FVector2f(32.f, 14.f), Speed);
}

FVector FSoccerFootwork::Steer(const FVector& Velocity, const FVector& Wanted)
{
	const FVector To = Wanted.GetSafeNormal2D();
	const float Speed = Velocity.Size2D();
	if (To.IsNearlyZero() || Speed < 1.f)
	{
		return To;
	}
	const float Yaw = Velocity.Rotation().Yaw, Off = FMath::FindDeltaAngleDegrees(Yaw, float(To.Rotation().Yaw)), Lead = TurnLead(Speed);
	return FMath::Abs(Off) <= Lead ? To : FRotator(0.f, Yaw + FMath::Sign(Off) * Lead, 0.f).Vector();
}

float FSoccerFootwork::Acceleration(float Speed, float TopSpeed)
{
	return FMath::Lerp(1500.f, 350.f, FMath::Clamp(Speed / FMath::Max(TopSpeed, 1.f), 0.f, 1.f));
}

bool FSoccerFootwork::NeedsPlant(const FVector& Velocity, const FVector& Wanted)
{
	return Velocity.Size2D() > 300.f && Wanted.Size2D() > 0.3f
		&& FVector::DotProduct(Velocity.GetSafeNormal2D(), Wanted.GetSafeNormal2D()) < -0.42f; // more than 115 degrees
}

float FSoccerFootwork::StopSeconds(float InSpeed)
{
	return 0.2f + 0.00045f * InSpeed;
}

float FSoccerFootwork::BrakeSeconds(float InSpeed)
{
	return FMath::Clamp(InSpeed / 1900.f, 0.16f, 0.34f);
}

void FSoccerFootwork::Step(FFoot& Foot, const FVector& Ankle0, const FVector& Land, float Yaw, float LandAt)
{
	Foot.bHeld = true;
	Foot.Take = Foot.At = Ankle0;
	Foot.Land = FVector(Land.X, Land.Y, Spot.Z + Ankle);
	Foot.LandYaw = Yaw;
	Foot.TakeYaw = Foot.Turned > 0.f ? Foot.Yaw : Yaw;
	Foot.TakeAt = Time;
	Foot.LandAt = FMath::Max(LandAt, Time + 0.05f);
}

float FSoccerFootwork::FirstLanding() const
{
	// He can put it down once the rest of the way and the stride are within the leg's reach.
	return Brake * FMath::Clamp(1.f - FMath::Sqrt(0.4f * Leg / FMath::Max(Speed * Brake, 1.f)), 0.3f, 0.9f);
}

void FSoccerFootwork::BeginTurn(const FVector& Ground, const FVector& Velocity, const FVector& Wanted, float Facing)
{
	Release();
	Move = EMove::Turn;
	Time = 0.f;
	Steps = 0;
	Speed = Velocity.Size2D();
	Brake = BrakeSeconds(Speed);
	From = Velocity.GetSafeNormal2D();
	To = Wanted.GetSafeNormal2D();
	Facing0 = Facing;
	Side = FMath::FindDeltaAngleDegrees(Facing, float(To.Rotation().Yaw)) >= 0.f ? 1.f : -1.f;
	Spot = Ground + From * (Speed * Brake * 0.5f);
}

void FSoccerFootwork::BeginStop(const FVector& Ground, const FVector& Velocity, float Facing, bool bLeftAhead)
{
	Release();
	Move = EMove::Stop;
	Time = 0.f;
	Steps = 0;
	Speed = Velocity.Size2D();
	Brake = StopSeconds(Speed);
	From = To = Velocity.GetSafeNormal2D();
	Facing0 = Facing;
	bLeftFirst = !bLeftAhead; // the foot behind swings through and lands in front
	Spot = Ground + From * (Speed * Brake * 0.5f);
}

void FSoccerFootwork::Release()
{
	Move = EMove::Run;
	Left.bHeld = Right.bHeld = false;
}

void FSoccerFootwork::Reset()
{
	Release();
	Left.Weight = Right.Weight = Left.Turned = Right.Turned = Crouch = 0.f;
}

bool FSoccerFootwork::Redirect(const FVector& Wanted)
{
	const FVector Way = Wanted.GetSafeNormal2D();
	if (Move != EMove::Turn || Way.IsNearlyZero() || Time > Brake)
	{
		return true; // round he goes
	}
	if (FVector::DotProduct(From, Way) > 0.35f)
	{
		Release();
		return false;
	}
	if (MayChange() && Steps == 0)
	{
		To = Way;
		Side = FMath::FindDeltaAngleDegrees(Facing0, float(To.Rotation().Yaw)) >= 0.f ? 1.f : -1.f;
	}
	return true;
}

float FSoccerFootwork::BodyYaw() const
{
	float Turn = FMath::FindDeltaAngleDegrees(Facing0, float(To.Rotation().Yaw));
	if (Turn * Side < -90.f)
	{
		Turn += 360.f * Side; // half a turn: keep going the way he began
	}
	const float Start = Brake * 0.3f;
	return Facing0 + Turn * FMath::SmoothStep(0.f, 1.f, (Time - Start) / (Brake + TurnSeconds - Start));
}

void FSoccerFootwork::Tick(float DeltaSeconds, const FVector& Ground, const FVector& Velocity, const FVector& LeftAnkle, const FVector& RightAnkle)
{
	Time += DeltaSeconds;
	const float Stride = Leg * 0.3f, Hip = Leg * 0.2f, Down = FirstLanding();
	if (Move != EMove::Run && Time < Brake)
	{
		// Where he comes to a stand, from where he is now. The movement goes in steps, so he gets half a frame less far than the curve.
		const float Now = FMath::Min(Speed * (1.f - Time / Brake), float(FVector::DotProduct(Velocity, From)));
		Spot = Ground + From * FMath::Max(0.f, Now * (Brake - Time) * 0.5f - Now * DeltaSeconds * 0.5f);
	}
	float WantCrouch = 0.f;
	if (Move == EMove::Turn)
	{
		// The outside foot goes out in front across the way he came, takes the weight, and is behind him when he faces the other way: the push-off.
		FFoot& Outer = Side > 0.f ? Left : Right;
		FFoot& Inner = Side > 0.f ? Right : Left;
		const float End = Brake + TurnSeconds;
		if (Steps == 0 && Time >= Down - 0.12f)
		{
			++Steps;
			Step(Outer, Side > 0.f ? LeftAnkle : RightAnkle, Spot + From * Stride - RightOf(From) * Side * Hip * 0.5f, From.Rotation().Yaw + Side * 65.f, Down);
		}
		if (Steps == 1 && Time >= FMath::Max(Down + 0.03f, Brake * 0.8f))
		{
			++Steps;
			Step(Inner, Side > 0.f ? RightAnkle : LeftAnkle, Spot + To * Stride * 0.6f + RightOf(To) * Side * Hip, To.Rotation().Yaw, Brake + TurnSeconds * 0.5f);
		}
		WantCrouch = FMath::SmoothStep(0.f, Brake * 0.7f, Time) * (1.f - 0.5f * FMath::SmoothStep(Brake + TurnSeconds * 0.4f, End, Time));
		if (Time >= End + 0.1f)
		{
			Release();
		}
		else if (Time >= End)
		{
			Inner.bHeld = false; // the first step of the new run; the other foot still pushes
		}
	}
	else if (Move == EMove::Stop)
	{
		FFoot& First = bLeftFirst ? Left : Right;
		FFoot& Second = bLeftFirst ? Right : Left;
		const float FirstSide = bLeftFirst ? -1.f : 1.f;
		if (Steps == 0 && Time >= Down - 0.14f)
		{
			++Steps;
			Step(First, bLeftFirst ? LeftAnkle : RightAnkle, Spot + From * Stride * 0.8f + RightOf(From) * FirstSide * Hip, From.Rotation().Yaw + FirstSide * 20.f, Down);
		}
		if (Steps == 1 && Time >= Down + 0.03f)
		{
			++Steps;
			Step(Second, bLeftFirst ? RightAnkle : LeftAnkle, Spot - From * Stride * 0.4f - RightOf(From) * FirstSide * Hip, From.Rotation().Yaw - FirstSide * 25.f, Down + 0.17f);
		}
		WantCrouch = 0.7f * FMath::SmoothStep(0.f, Brake * 0.6f, Time) * (1.f - FMath::SmoothStep(Brake, Brake + 0.35f, Time));
		if (Time >= Brake + 0.3f)
		{
			First.bHeld = false;
		}
		if (Time >= Brake + 0.45f)
		{
			Release();
		}
	}
	// One move can take over from another half-way down: the hips go on from where they are.
	Crouch = Move == EMove::Run ? FMath::FInterpTo(Crouch, 0.f, DeltaSeconds, 8.f) : FMath::FInterpConstantTo(Crouch, WantCrouch, DeltaSeconds, 8.f);
	// How far the body may get from a planted foot before the heel comes up: less in the push-off, when the hips rise again.
	const float Reach = (IsTurning() && MayPush() ? 0.5f : 0.64f) * Leg;
	for (FFoot* Foot : { &Left, &Right })
	{
		Foot->bHeld &= Time < Foot->LandAt || FVector::Dist2D(Foot->Land, Ground) < Reach;
		if (Foot->bHeld)
		{
			const float U = FMath::Clamp((Time - Foot->TakeAt) / (Foot->LandAt - Foot->TakeAt), 0.f, 1.f);
			const float Way = FMath::SmoothStep(0.f, 1.f, U);
			Foot->Yaw = Foot->TakeYaw + FMath::FindDeltaAngleDegrees(Foot->TakeYaw, Foot->LandYaw) * Way;
			Foot->Turned = FMath::Max(Foot->Turned, Way);
			Foot->At = FMath::Lerp(Foot->Take, Foot->Land, Way) + FVector(0.f, 0.f, Leg * 0.12f * FMath::Sin(PI * U));
			Foot->Weight = 1.f;
		}
		else
		{
			Foot->Weight = FMath::Max(0.f, Foot->Weight - DeltaSeconds / 0.16f);
			Foot->Turned = FMath::Min(Foot->Turned, Foot->Weight);
		}
	}
}
