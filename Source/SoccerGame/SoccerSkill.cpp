#include "SoccerSkill.h"

namespace
{
	constexpr float BallZ = 25.f;    // its centre, at rest
	constexpr float SoleOnTop = 60.f; // the ankle with the sole on top of the ball

	/** 0 to 1 and back: up over In, down over Out (shares of the move). */
	float Window(float T, float From, float In, float To, float Out)
	{
		return FMath::SmoothStep(From, From + In, T) * (1.f - FMath::SmoothStep(To - Out, To, T));
	}
}

float SoccerSkill::Duration(ESoccerSkill Skill)
{
	switch (Skill)
	{
	case ESoccerSkill::StepOver: return 0.6f;
	case ESoccerSkill::DragBack: return 0.62f;
	case ESoccerSkill::BallRoll: return 0.48f;
	default: return 0.f;
	}
}

SoccerSkill::FPose SoccerSkill::Pose(ESoccerSkill Skill, float T, float Side)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	FPose P;
	switch (Skill)
	{
	case ESoccerSkill::StepOver:
	{
		// He leaves to Side, so the foot of the other side does the circle: from inside, round the front, down on the outside.
		P.bRightFoot = Side < 0.f;
		P.Ball = FVector(72.f, 10.f * Side * FMath::SmoothStep(0.7f, 1.f, T), BallZ);
		const float Turn = FMath::DegreesToRadians(FMath::Lerp(-140.f, 115.f, FMath::SmoothStep(0.05f, 0.72f, T)));
		P.Foot = FVector(P.Ball.X + 40.f * FMath::Cos(Turn), -Side * 44.f * FMath::Sin(Turn), 14.f + 26.f * FMath::Sin(PI * FMath::Clamp(T / 0.75f, 0.f, 1.f)));
		P.FootWeight = Window(T, 0.f, 0.15f, 0.95f, 0.2f);
		// The shoulders go with the foot, then the other way as he pushes off.
		P.Lean = FVector2f(-Side * 13.f * Window(T, 0.1f, 0.35f, 0.85f, 0.25f) + Side * 10.f * FMath::SmoothStep(0.75f, 1.f, T), 6.f);
		break;
	}
	case ESoccerSkill::DragBack:
	{
		P.bRightFoot = Side >= 0.f;
		const float Back = FMath::SmoothStep(0.2f, 0.8f, T);
		P.Ball = FVector(FMath::Lerp(68.f, -80.f, Back), Side * (12.f + 34.f * FMath::Sin(PI * Back)), BallZ); // wide of the standing foot
		P.Foot = FVector(P.Ball.X - 6.f, P.Ball.Y, SoleOnTop);
		P.FootWeight = Window(T, 0.f, 0.18f, 0.62f, 0.2f); // once it is past him the foot lets it go
		P.Lean = FVector2f(0.f, -12.f * Window(T, 0.05f, 0.25f, 0.8f, 0.3f));
		break;
	}
	case ESoccerSkill::BallRoll:
	{
		P.bRightFoot = Side < 0.f; // across his body
		const float Across = FMath::SmoothStep(0.15f, 0.85f, T);
		P.Ball = FVector(66.f, Side * FMath::Lerp(-14.f, 34.f, Across), BallZ);
		P.Foot = FVector(P.Ball.X - 6.f, P.Ball.Y, SoleOnTop);
		P.FootWeight = Window(T, 0.f, 0.18f, 0.9f, 0.25f);
		P.Lean = FVector2f(Side * 10.f * FMath::SmoothStep(0.2f, 0.7f, T), 3.f);
		break;
	}
	default:
		break;
	}
	return P;
}

FVector SoccerSkill::Drive(ESoccerSkill Skill, float T, float Side)
{
	switch (Skill)
	{
	case ESoccerSkill::StepOver: return FVector(0.75f, 0.f, 0.f);
	case ESoccerSkill::DragBack: return T < 0.5f ? FVector::ZeroVector : FVector(-0.5f, 0.f, 0.f); // stands on the other leg, then turns after it
	case ESoccerSkill::BallRoll: return FVector(0.5f, Side * 0.6f, 0.f);
	default: return FVector::ZeroVector;
	}
}

FVector SoccerSkill::Exit(ESoccerSkill Skill, float Side)
{
	const float Turn = Skill == ESoccerSkill::DragBack ? 180.f : (Skill == ESoccerSkill::StepOver ? 42.f : 30.f);
	return FVector::ForwardVector.RotateAngleAxis(Turn * Side, FVector::UpVector);
}

ESoccerSkill SoccerSkill::Choose(const FVector& Stick, const FVector& Facing, bool bSecondButton, float LastSide, float& OutSide)
{
	const FVector To = Stick.GetSafeNormal2D(), Ahead = Facing.GetSafeNormal2D();
	const float Along = FVector::DotProduct(To, Ahead), Across = FVector::CrossProduct(Ahead, To).Z; // + = to his right
	OutSide = FMath::Abs(Across) > 0.25f ? FMath::Sign(Across) : (LastSide > 0.f ? -1.f : 1.f); // nothing asked: the other side than last time
	if (Along < -0.5f)
	{
		return ESoccerSkill::DragBack;
	}
	return bSecondButton ? ESoccerSkill::BallRoll : ESoccerSkill::StepOver;
}

bool SoccerSkill::Fools(const FVector& Player, const FVector& Facing, const FVector& Opponent)
{
	const FVector To = (Opponent - Player) * FVector(1.f, 1.f, 0.f);
	const float Dist = To.Size();
	return Dist > 110.f && Dist < 380.f && FVector::DotProduct(To / Dist, Facing.GetSafeNormal2D()) > 0.35f;
}
