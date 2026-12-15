#include "SoccerHUD.h"
#include "SoccerPlayerController.h"
#include "SoccerCharacter.h"
#include "SoccerGameState.h"
#include "SoccerGameMode.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"

void ASoccerHUD::BeginPlay()
{
	Super::BeginPlay();
	if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
	{
		GS->OnCardShown.AddDynamic(this, &ASoccerHUD::HandleCardShown);
	}
}

void ASoccerHUD::HandleCardShown(ASoccerCharacter* Player, ECardType Card)
{
	if (!Player || Card == ECardType::None)
	{
		return;
	}
	ShownCard = Card;
	ShownWho = FString::Printf(TEXT("%s %s"), Player->Team == ETeam::Cat ? TEXT("CAT") : TEXT("DUCK"),
		*StaticEnum<EFormationRole>()->GetNameStringByValue(static_cast<int64>(Player->FormationRole)).ToUpper());
	ShownUntil = GetWorld()->GetTimeSeconds() + CardPopupSeconds;
}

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
			TEXT("TAUNT  T / R3  (near the touchline)"),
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

	if (ShownCard != ECardType::None && Time < ShownUntil)
	{
		const bool bRed = ShownCard == ECardType::Red;
		const float W = 70.f * Scale, H = 100.f * Scale;
		const float X = (Canvas->ClipX - W) * 0.5f, Y = 110.f * Scale;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X - 8.f * Scale, Y - 8.f * Scale, W + 16.f * Scale, H + 16.f * Scale);
		DrawRect(bRed ? FLinearColor(0.9f, 0.02f, 0.02f) : FLinearColor(1.f, 0.8f, 0.f), X, Y, W, H);
		const FString Text = FString::Printf(TEXT("%s CARD  -  %s"), bRed ? TEXT("RED") : TEXT("YELLOW"), *ShownWho);
		float TextW = 0.f, TextH = 0.f;
		GetTextSize(Text, TextW, TextH, GEngine->GetSmallFont(), Scale * 2.f);
		DrawText(Text, FLinearColor::White, (Canvas->ClipX - TextW) * 0.5f, Y + H + 18.f * Scale, GEngine->GetSmallFont(), Scale * 2.f);
	}

	// shortcut: canvas prompts until SEN-110's WBP_Prompts.SetConfrontationPrompts(true) replaces them.
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (Mode && Mode->Confrontation && Mode->Confrontation->IsWindowOpenFor(Cast<ASoccerCharacter>(PC->GetPawn())))
	{
		const FString Text = FString::Printf(TEXT("RED CARD    E  ARGUE      F  SHOVE THE REF      %.1f"), Mode->Confrontation->GetWindowRemaining());
		float TextW = 0.f, TextH = 0.f;
		GetTextSize(Text, TextW, TextH, GEngine->GetSmallFont(), Scale * 2.f);
		const float X = (Canvas->ClipX - TextW) * 0.5f, Y = Canvas->ClipY * 0.72f;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.7f), X - 20.f * Scale, Y - 12.f * Scale, TextW + 40.f * Scale, TextH + 24.f * Scale);
		DrawText(Text, FLinearColor(1.f, 0.35f, 0.35f), X, Y, GEngine->GetSmallFont(), Scale * 2.f);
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
