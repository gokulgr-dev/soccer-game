#pragma once

#include "CoreMinimal.h"

class ADirectionalLight;
class UWorld;

/**
 * The match's light and picture, laid over the level's own sun, sky light and post process when a match starts, so the map stays as it is.
 * Tune it live with: SoccerDebugLight Sky=1.5 Fill=1.2 ... (any of the names below).
 */
struct FSoccerLook
{
	static const FName Tag; // on the actors Apply spawns

	float Sun = 8.f;            // lux
	float SunKelvin = 5200.f;
	float Sky = 2.5f;           // sky light: the captured sky alone leaves every back turned to the sun nearly black
	float Fill = 4.f;           // lux of a cool, shadowless light from opposite the sun: the stadium roof puts half the pitch in shade, and play must be easy to follow there
	float Contact = 0.04f;      // contact shadow length (share of the screen): feet and ball sit on the grass
	float Exposure = 0.85f;     // stops; 1 is what the level had. The Cats' white suits were burnt out
	float Shoulder = 0.32f;     // film curve: how softly highlights roll off
	float Slope = 0.88f;        // film curve: contrast
	float Saturation = 1.12f;
	float Occlusion = 0.6f;     // ambient occlusion in creases and under bodies
	float Vignette = 0.3f;
	float Bloom = 0.35f;

	/** The level's own sun: not our fill light, and not the moon a night match would use. Null in a test world. */
	static ADirectionalLight* FindSun(const UWorld* World);

	/** Applies it. Returns false if the level has no sun (a test world). */
	bool Apply(UWorld* World) const;
};
