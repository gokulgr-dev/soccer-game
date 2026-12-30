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

void FSoccerFootwork::Hold(FFoot& Foot, const FVector& Ankle0, float Yaw)
{
	Step(Foot, Ankle0, Ankle0, Yaw, Time + 0.1f);
	Foot.Land = Ankle0; // no way to go: only the toes settle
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

bool FSoccerFootwork::BeginStart(const FVector& Ground, const FVector& Wanted, float Facing, const FVector& LeftAnkle, const FVector& RightAnkle)
{
	Release();
	Move = EMove::Start;
	Time = 0.f;
	Speed = 0.f;
	Steps = 1;
	From = To = Wanted.GetSafeNormal2D();
	Facing0 = Facing;
	Spot = Ground;
	// Round to the right he opens with the right foot; straight on, the foot behind pushes. Backwards he goes the short way.
	const float Off = FMath::FindDeltaAngleDegrees(Facing, float(To.Rotation().Yaw));
	bLeftFirst = FMath::Abs(Off) > 25.f ? Off < 0.f : FVector::DotProduct(LeftAnkle - RightAnkle, To) > 0.f;
	FFoot& Push = bLeftFirst ? Right : Left;
	Hold(Push, bLeftFirst ? RightAnkle : LeftAnkle, Facing + FMath::Clamp(Off, -45.f, 45.f) * 0.5f);
	Step(bLeftFirst ? Left : Right, bLeftFirst ? LeftAnkle : RightAnkle, Ground, To.Rotation().Yaw, FirstStepSeconds); // Tick says where to
	return bLeftFirst;
}

void FSoccerFootwork::BeginShuffle(const FVector& Ground, float Facing, const FVector& LeftAnkle, const FVector& RightAnkle)
{
	Release();
	Move = EMove::Shuffle;
	Time = Still = 0.f;
	Speed = 0.f;
	Spot = Ground;
	LastFacing = Facing;
	Hold(Left, LeftAnkle, Facing);
	Hold(Right, RightAnkle, Facing);
}

void FSoccerFootwork::TickShuffle(float DeltaSeconds, const FVector& Ground, float Facing)
{
	Spot = Ground;
	const float Rate = FMath::FindDeltaAngleDegrees(LastFacing, Facing) / FMath::Max(DeltaSeconds, 0.001f);
	LastFacing = Facing;
	Still = FMath::Abs(Rate) > 5.f ? 0.f : Still + DeltaSeconds;
	if (Time < FMath::Max(Left.LandAt, Right.LandAt))
	{
		return; // one foot at a time
	}
	const float OffLeft = FMath::FindDeltaAngleDegrees(Left.LandYaw, Facing), OffRight = FMath::FindDeltaAngleDegrees(Right.LandYaw, Facing);
	auto Home = [&](const FVector& Seat, float Yaw) { return Ground + FRotator(0.f, Yaw, 0.f).RotateVector(Seat); };
	const float FarLeft = FVector::Dist2D(Left.Land, Home(HomeLeft, Facing)), FarRight = FVector::Dist2D(Right.Land, Home(HomeRight, Facing));
	// In degrees: a foot out of its place, or still in the air, counts like one that points the wrong way. Even, and he opens with the foot on the side he turns to.
	const float BadLeft = FMath::Abs(OffLeft) + 2.f * FarLeft + 4.f * float(Left.Land.Z - Ground.Z - Ankle) + (OffLeft < 0.f ? 1.f : 0.f), BadRight = FMath::Abs(OffRight) + 2.f * FarRight + 4.f * float(Right.Land.Z - Ground.Z - Ankle) + (OffRight > 0.f ? 1.f : 0.f);
	const bool bLeft = BadLeft > BadRight;
	if (FMath::Max(BadLeft, BadRight) > (Still > 0.1f ? 12.f : 25.f)) // done turning: the last small step puts his feet right
	{
		constexpr float StepSeconds = 0.17f;
		const float Yaw = Facing + FMath::Clamp(Rate * StepSeconds, -50.f, 50.f); // where the body will face, or the foot would always be late
		Step(bLeft ? Left : Right, bLeft ? Left.Land : Right.Land, Home(bLeft ? HomeLeft : HomeRight, Yaw), Yaw, Time + StepSeconds);
	}
	else if (Still > 0.15f)
	{
		Release(); // both feet are where the clip has them
	}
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

void FSoccerFootwork::Tick(float DeltaSeconds, const FVector& Ground, const FVector& Velocity, const FVector& LeftAnkle, const FVector& RightAnkle, float Facing)
{
	Time += DeltaSeconds;
	const float Hard = Move == EMove::Stop ? FMath::GetMappedRangeValueClamped(FVector2f(110.f, 400.f), FVector2f(0.35f, 1.f), Speed) : 1.f; // out of a walk he hardly has to brake
	const float Stride = Leg * 0.3f * Hard, Hip = Leg * 0.2f, Down = Move == EMove::Stop ? FMath::Max(FirstLanding(), 0.15f) : FirstLanding();
	if ((Move == EMove::Stop || Move == EMove::Turn) && Time < Brake)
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
		WantCrouch = 0.7f * Hard * FMath::SmoothStep(0.f, Brake * 0.6f, Time) * (1.f - FMath::SmoothStep(Brake, Brake + 0.35f, Time));
		if (Time >= Brake + 0.2f)
		{
			Move = EMove::Shuffle; // from the wide stance of the braking back to standing at ease, in small steps
			LastFacing = Facing;
			Still = 1.f;
			First.bHeld = Second.bHeld = true;
		}
	}
	else if (Move == EMove::Start)
	{
		FFoot& First = bLeftFirst ? Left : Right;
		if (Time < First.LandAt)
		{
			// Down where the body will be by then, a little ahead of the hips: he falls into his run.
			const float Rest = First.LandAt - Time;
			const FVector There = Ground + To * (FMath::Max(0.f, float(FVector::DotProduct(Velocity, To))) * Rest + 500.f * Rest * Rest + Leg * 0.15f);
			First.Land = FVector(There.X, There.Y, Ground.Z + Ankle) + RightOf(To) * (bLeftFirst ? -1.f : 1.f) * Hip * 0.7f;
		}
		WantCrouch = 0.6f * FMath::SmoothStep(0.f, 0.1f, Time) * (1.f - FMath::SmoothStep(0.15f, 0.4f, Time));
		if (Time > FirstStepSeconds && !Left.bHeld && !Right.bHeld)
		{
			Release();
		}
		else if (Time > 0.6f)
		{
			Release(); // held up by somebody
		}
	}
	else if (Move == EMove::Shuffle)
	{
		TickShuffle(DeltaSeconds, Ground, Facing);
		WantCrouch = Move == EMove::Shuffle ? 0.2f : 0.f;
	}
	// One move can take over from another half-way down: the hips go on from where they are.
	Crouch = Move == EMove::Run ? FMath::FInterpTo(Crouch, 0.f, DeltaSeconds, 8.f) : FMath::FInterpConstantTo(Crouch, WantCrouch, DeltaSeconds, 8.f);
	// How far the body may get from a planted foot before the heel comes up: less in the push-off, when the hips rise again.
	const float Reach = ((IsTurning() && MayPush()) || Move == EMove::Start ? 0.5f : 0.64f) * Leg;
	for (FFoot* Foot : { &Left, &Right })
	{
		Foot->bHeld &= Time < Foot->LandAt || FVector::Dist2D(Foot->Land, Ground) < Reach;
		if (Foot->bHeld)
		{
			const float U = FMath::Clamp((Time - Foot->TakeAt) / (Foot->LandAt - Foot->TakeAt), 0.f, 1.f);
			const float Way = FMath::SmoothStep(0.f, 1.f, U);
			Foot->Yaw = Foot->TakeYaw + FMath::FindDeltaAngleDegrees(Foot->TakeYaw, Foot->LandYaw) * Way;
			Foot->Turned = FMath::Max(Foot->Turned, Way);
			Foot->At = FMath::Lerp(Foot->Take, Foot->Land, Way) + FVector(0.f, 0.f, FMath::Min(Leg * 0.12f, 1.5f * float(FVector::Dist2D(Foot->Take, Foot->Land)) + (Foot->TakeYaw != Foot->LandYaw ? Leg * 0.05f : 0.f)) * FMath::Sin(PI * U)); // a foot that stays is not lifted
			Foot->Weight = 1.f;
		}
		else
		{
			if (Velocity.Size2D() > 100.f) { Foot->At.Z += 80.f * DeltaSeconds; } // he takes it off the grass, he does not drag it
			Foot->Weight = FMath::Max(0.f, Foot->Weight - DeltaSeconds / 0.16f);
			Foot->Turned = FMath::Min(Foot->Turned, Foot->Weight);
		}
	}
}
