#include "SoccerHUD.h"
#include "SoccerPlayerController.h"
#include "Engine/Canvas.h"

void ASoccerHUD::DrawHUD()
{
	Super::DrawHUD();
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if (!Canvas || !PC)
	{
		return;
	}

	const float Charge = PC->GetShootCharge();
	if (Charge > 0.f)
	{
		const float Scale = FMath::Max(Canvas->ClipY / 1080.f, 0.6f);
		const float W = 260.f * Scale;
		const float H = 16.f * Scale;
		const float X = (Canvas->ClipX - W) * 0.5f;
		const float Y = Canvas->ClipY - 90.f * Scale;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X - 3.f, Y - 3.f, W + 6.f, H + 6.f);
		DrawRect(FLinearColor::LerpUsingHSV(FLinearColor::Yellow, FLinearColor::Red, Charge), X, Y, W * Charge, H);
	}
}
