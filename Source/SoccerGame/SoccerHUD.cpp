#include "SoccerHUD.h"
#include "SoccerPlayerController.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"

void ASoccerHUD::DrawHUD()
{
	Super::DrawHUD();
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if (!Canvas || !PC)
	{
		return;
	}

	const float Scale = FMath::Max(Canvas->ClipY / 1080.f, 0.6f);
	const float Time = GetWorld()->GetTimeSeconds();

	if (Time < HintSeconds + 2.f)
	{
		const float Alpha = FMath::Clamp((HintSeconds + 2.f - Time) / 2.f, 0.f, 1.f);
		static const TCHAR* Lines[] = {
			TEXT("MOVE  WASD / Arrows / Left stick"),
			TEXT("SPRINT  Shift / RT"),
			TEXT("PASS  E / A"),
			TEXT("SHOOT  hold + release Space / B"),
			TEXT("TACKLE  Q / X"),
			TEXT("SLIDE TACKLE  F / Y"),
			TEXT("SWITCH PLAYER  Tab / LB"),
		};
		const float Line = 38.f * Scale;
		const float X = 24.f * Scale;
		float Y = Canvas->ClipY - 24.f * Scale - Line * UE_ARRAY_COUNT(Lines);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f * Alpha), X - 10.f * Scale, Y - 8.f * Scale, 520.f * Scale, Line * UE_ARRAY_COUNT(Lines) + 16.f * Scale);
		for (const TCHAR* Text : Lines)
		{
			DrawText(Text, FLinearColor(1.f, 1.f, 1.f, Alpha), X, Y, GEngine->GetSmallFont(), Scale * 1.7f);
			Y += Line;
		}
	}

	const float Charge = PC->GetShootCharge();
	if (Charge > 0.f)
	{
		const float W = 260.f * Scale;
		const float H = 16.f * Scale;
		const float X = (Canvas->ClipX - W) * 0.5f;
		const float Y = Canvas->ClipY - 90.f * Scale;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X - 3.f, Y - 3.f, W + 6.f, H + 6.f);
		DrawRect(FLinearColor::LerpUsingHSV(FLinearColor::Yellow, FLinearColor::Red, Charge), X, Y, W * Charge, H);
	}
}
