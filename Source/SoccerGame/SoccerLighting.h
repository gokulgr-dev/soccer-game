#pragma once

#include "CoreMinimal.h"

class ADirectionalLight;
class APostProcessVolume;
class UWorld;
struct FPostProcessSettings;

/** Afternoon (default match) or roof floodlights — see Soccer.MatchLook. */
enum class ESoccerMatchLook : uint8
{
	Afternoon = 0,
	Floodlit = 1,
};

/**
 * The match's light and picture, laid over the level's own sun, sky light and post process when a match starts.
 * Tune live with: SoccerDebugLight Sky=1.5 Fill=1.2 ... (any of the names below).
 */
struct FSoccerLook
{
	static const FName Tag; // on the actors Apply spawns

	ESoccerMatchLook SkyLook = ESoccerMatchLook::Afternoon;

	float Sun = 7.5f;
	float SunKelvin = 4800.f;
	float Sky = 1.0f;
	float Fill = 3.5f;
	float Contact = 0.05f;
	float Exposure = -0.35f;
	float Shoulder = 0.34f;
	float Slope = 0.86f;
	float Saturation = 1.08f;
	float Occlusion = 0.55f;
	float Vignette = 0.22f;
	float Bloom = 0.28f;

	/** Floodlit rig (matches Tools/ue_stadium_polish.py night capture). */
	float FloodSun = 0.35f;
	float FloodMoon = 0.12f;
	float FloodSpot = 45000.f;
	float FloodSky = 0.35f;
	float FloodFill = 0.f;
	float FloodExposure = 0.1f;
	float FloodBloom = 0.55f;

	/** The level's main sun (not Night_*, not our fill light). Null in a test world. */
	static ADirectionalLight* FindSun(const UWorld* World);

	static ESoccerMatchLook GetActiveLook();

	/** Film grade only — no depth of field. Use on cut and replay cameras so gameplay PP stays the source of truth. */
	void ApplyGradeTo(FPostProcessSettings& Settings) const;

	/** Applies lighting and the shared grade. Returns false if the level has no sun (a test world). */
	bool Apply(UWorld* World) const;

private:
	static bool IsNightActor(const AActor* Actor);
	static ADirectionalLight* FindDaySun(const UWorld* World);
	static APostProcessVolume* FindMatchPostProcess(const UWorld* World, bool bFloodlit);
	void ApplyRig(UWorld* World) const;
	void WritePostProcess(APostProcessVolume* Volume) const;
};