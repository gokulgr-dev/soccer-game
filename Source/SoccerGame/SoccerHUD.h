#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SoccerTypes.h"
#include "SoccerHUD.generated.h"

class UFont;
class ASoccerCharacter;

/**
 * Broadcast-style match HUD, drawn on the canvas so it needs no UMG assets: scoreboard with clock and possession,
 * minimap radar, sprint and shot-power bars, the marker over the player you control, and the goal / kickoff /
 * half-time / full-time / foul screens. It replaces WBP_HUD and WBP_FullTime (ASoccerPlayerController no longer adds
 * them); the card popup and the ref button prompts are still UMG.
 * Everything is laid out on a 1920 x 1080 grid and scaled to the viewport.
 */
UCLASS()
class SOCCERGAME_API ASoccerHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** Team colours shared by every element (sRGB hex 2BA8FF and FFB31A). */
	static FLinearColor TeamColor(ETeam Team);

	/** "M:SS" for a clock of whole seconds, never negative. Pure, for the test. */
	static FString FormatClock(float Seconds);

	/** Share (0..1) of the held ball time that went to the Cats; 0.5 before anyone has held it. Pure, for the test. */
	static float PossessionShare(float CatSeconds, float DuckSeconds);

	/** Broadcast minute tick for a goal lower-third, e.g. 64.2 s elapsed -> "2'". Pure, for the test. */
	static FString FormatMatchMinute(float ElapsedSeconds);

	/** Short on-screen name from formation role. Pure, for the test. */
	static FString PlayerLabel(EFormationRole Role);

	/** Width of the GOAL! panel in the bottom left corner (1080p units), which the scorer's shot keeps clear of. */
	static constexpr float GoalPanelWidth = 460.f;

	/** TV-safe inset from the 1920x1080 design edges (overscan / Steam Deck). */
	static constexpr float SafeMargin = 48.f;

	/** The top of the foul and free kick chips, above the minimap, which stays on during a stoppage. */
	static constexpr float ChipFromBottom = 300.f;

private:
	// ---- drawing helpers (all in 1080p units; S is the viewport scale) ----
	void Quad(FVector2D A, FVector2D B, FVector2D C, FVector2D D, FLinearColor CA, FLinearColor CB, FLinearColor CC, FLinearColor CD) const;
	void Slab(float X, float Y, float W, float H, float Skew, FLinearColor Top, FLinearColor Bottom) const;
	void Label(const FString& Text, float X, float Y, float Size, FLinearColor Color, int32 Align = 0, bool bShadow = true) const;
	void Ring(FVector2D Centre, float Radius, FLinearColor Color, float Thickness = 2.f) const;
	void Disc(FVector2D Centre, float Radius, FLinearColor Color) const;

	void DrawScoreboard(float Now);
	void DrawMinimap();
	void DrawControlledMarker(float Now);
	void DrawOffScreenTeammates() const;
	void DrawLiveStats() const;
	void DrawGoalBanner(float Now);
	void DrawReplay();
	void DrawKickoff(float Now);
	void DrawIntro(float Now);
	void DrawHalfTime();
	void DrawFullTime(float Now);
	void DrawFoul(float Now);
	void DrawMenus(float Now);
	void Track(float Now, float DeltaTime);

	float S = 1.f;     // viewport scale
	float OffX = 0.f;  // letterbox offset when the viewport is wider than 16:9
	UPROPERTY(Transient) TObjectPtr<UFont> Font;

	// Change tracking (the HUD polls the game state instead of binding events, so it works in every map).
	int32 LastCats = 0, LastDucks = 0;
	float CatScoreFlash = -10.f, DuckScoreFlash = -10.f;
	float GoalTime = -10.f;
	ETeam GoalTeam = ETeam::Cat;
	EMatchPhase LastPhase = EMatchPhase::FullTime;
	float PhaseSince = 0.f;
	float FirstDrawTime = -1.f;
	float CatPossession = 0.f, DuckPossession = 0.f;
	float GoalElapsed = 0.f; // s of play, both halves
	float LastDrawTime = 0.f;
};
