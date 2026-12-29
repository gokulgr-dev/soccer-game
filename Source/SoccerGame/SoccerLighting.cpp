#include "SoccerLighting.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/Scene.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

const FName FSoccerLook::Tag(TEXT("SoccerLook"));

static TAutoConsoleVariable<int32> CVarSoccerMatchLook(
	TEXT("Soccer.MatchLook"), 0, TEXT("0 = afternoon broadcast sun, 1 = floodlit night (roof spots)."));

template <class T> static T* FindTaggedActor(UWorld* World, bool bOurs)
{
	for (TActorIterator<T> It(World); It; ++It)
	{
		if (It->ActorHasTag(FSoccerLook::Tag) == bOurs) { return *It; }
	}
	return nullptr;
}

template <class T> static T* FindOrSpawn(UWorld* World)
{
	T* Actor = FindTaggedActor<T>(World, true);
	if (!Actor && (Actor = World->SpawnActor<T>()) != nullptr) { Actor->Tags.Add(FSoccerLook::Tag); }
	return Actor;
}

bool FSoccerLook::IsNightActor(const AActor* Actor)
{
	return Actor && Actor->GetName().StartsWith(TEXT("Night_"));
}

ESoccerMatchLook FSoccerLook::GetActiveLook()
{
	return CVarSoccerMatchLook.GetValueOnGameThread() != 0 ? ESoccerMatchLook::Floodlit : ESoccerMatchLook::Afternoon;
}

ADirectionalLight* FSoccerLook::FindDaySun(const UWorld* World)
{
	ADirectionalLight* Sun = nullptr;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (It->ActorHasTag(Tag) || IsNightActor(*It)) { continue; }
		if (!Sun || It->GetLightComponent()->Intensity > Sun->GetLightComponent()->Intensity) { Sun = *It; }
	}
	return Sun;
}

ADirectionalLight* FSoccerLook::FindSun(const UWorld* World)
{
	return FindDaySun(World);
}

APostProcessVolume* FSoccerLook::FindMatchPostProcess(const UWorld* World, bool bFloodlit)
{
	APostProcessVolume* Pick = nullptr;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (It->ActorHasTag(Tag)) { continue; }
		const FString Name = It->GetName();
		const bool bNight = Name.Contains(TEXT("Night_PostProcess"));
		const bool bMatch = Name.Contains(TEXT("MatchPostProcess"));
		if (bFloodlit)
		{
			if (bNight) { return *It; }
			continue;
		}
		if (bNight) { continue; }
		Pick = *It;
		if (bMatch) { break; }
	}
	return Pick;
}

void FSoccerLook::ApplyGradeTo(FPostProcessSettings& S) const
{
	const bool bFlood = SkyLook == ESoccerMatchLook::Floodlit;
	S.bOverride_AutoExposureBias = S.bOverride_FilmShoulder = S.bOverride_FilmSlope = S.bOverride_ColorSaturation = true;
	S.bOverride_AmbientOcclusionIntensity = S.bOverride_AmbientOcclusionRadius = S.bOverride_VignetteIntensity = S.bOverride_BloomIntensity = true;
	S.bOverride_DepthOfFieldFstop = S.bOverride_DepthOfFieldFocalDistance = S.bOverride_DepthOfFieldSensorWidth = false;
	S.AutoExposureBias = bFlood ? FloodExposure : Exposure;
	S.FilmShoulder = Shoulder;
	S.FilmSlope = Slope;
	S.ColorSaturation = FVector4(1.f, 1.f, 1.f, bFlood ? 1.02f : Saturation);
	S.AmbientOcclusionIntensity = Occlusion;
	S.AmbientOcclusionRadius = 80.f;
	S.VignetteIntensity = bFlood ? 0.35f : Vignette;
	S.BloomIntensity = bFlood ? FloodBloom : Bloom;
}

void FSoccerLook::WritePostProcess(APostProcessVolume* Volume) const
{
	if (!Volume) { return; }
	Volume->bUnbound = true;
	Volume->Priority = 5.f;
	ApplyGradeTo(Volume->Settings);
}

void FSoccerLook::ApplyRig(UWorld* World) const
{
	const bool bFlood = SkyLook == ESoccerMatchLook::Floodlit;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsNightActor(Actor)) { continue; }
		Actor->SetActorHiddenInGame(!bFlood);
		for (UActorComponent* Comp : Actor->GetComponents())
		{
			ULightComponent* Light = Cast<ULightComponent>(Comp);
			if (!Light) { continue; }
			const bool bFloodSpot = Actor->GetName().StartsWith(TEXT("Night_Flood_"));
			const bool bMoon = Actor->GetName().StartsWith(TEXT("Night_Moon"));
			const bool bOn = bFlood && (bFloodSpot || bMoon);
			Light->SetVisibility(bOn);
			Light->SetIntensity(bFloodSpot ? FloodSpot : (bMoon ? FloodMoon : 0.f));
		}
		if (APostProcessVolume* NightPP = Cast<APostProcessVolume>(Actor))
		{
			NightPP->bEnabled = bFlood;
			NightPP->bUnbound = bFlood;
			NightPP->Priority = bFlood ? 8.f : 0.f;
		}
	}
	if (APostProcessVolume* MatchPP = FindMatchPostProcess(World, false))
	{
		MatchPP->bEnabled = !bFlood;
		MatchPP->bUnbound = !bFlood;
	}
	if (bFlood)
	{
		if (APostProcessVolume* NightPP = FindMatchPostProcess(World, true))
		{
			WritePostProcess(NightPP);
		}
	}
}

bool FSoccerLook::Apply(UWorld* World) const
{
	if (!World) { return false; }
	FSoccerLook Look = *this;
	Look.SkyLook = GetActiveLook();
	ADirectionalLight* SunActor = FindDaySun(World);
	if (!SunActor)
	{
		return false;
	}
	Look.ApplyRig(World);
	UDirectionalLightComponent* SunLight = CastChecked<UDirectionalLightComponent>(SunActor->GetLightComponent());
	const bool bFlood = Look.SkyLook == ESoccerMatchLook::Floodlit;
	SunLight->SetIntensity(bFlood ? Look.FloodSun : Look.Sun);
	SunLight->SetTemperature(Look.SunKelvin);
	SunLight->SetForwardShadingPriority(1);
	SunLight->ContactShadowLength = Contact;
	SunLight->MarkRenderStateDirty();
	if (ASkyLight* SkyActor = FindTaggedActor<ASkyLight>(World, false))
	{
		SkyActor->GetLightComponent()->SetIntensity(bFlood ? Look.FloodSky : Look.Sky);
	}
	if (ADirectionalLight* FillActor = FindOrSpawn<ADirectionalLight>(World))
	{
		UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(FillActor->GetLightComponent());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetAtmosphereSunLight(false);
		Light->SetCastShadows(false);
		Light->SetForwardShadingPriority(0);
		Light->SetSpecularScale(0.3f);
		Light->SetIntensity(bFlood ? Look.FloodFill : Look.Fill);
		Light->SetLightColor(FLinearColor(0.72f, 0.85f, 1.f));
		Light->SetVisibility(!bFlood || Look.FloodFill > 0.f);
		FillActor->SetActorRotation(FRotator(-25.f, SunActor->GetActorRotation().Yaw + 180.f, 0.f));
	}
	if (APostProcessVolume* Volume = FSoccerLook::FindMatchPostProcess(World, bFlood))
	{
		Look.WritePostProcess(Volume);
	}
	else if (APostProcessVolume* Spawned = FindOrSpawn<APostProcessVolume>(World))
	{
		Look.WritePostProcess(Spawned);
	}
	return true;
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs LightCommand(TEXT("SoccerDebugLight"), TEXT("The match's light with other values: SoccerDebugLight Sky=1.5 Fill=1 Exposure=-0.3 ..."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	const FString Line = FString::Join(Args, TEXT(" "));
	FSoccerLook Look;
	const TPair<const TCHAR*, float*> Fields[] = { { TEXT("Sun="), &Look.Sun }, { TEXT("SunKelvin="), &Look.SunKelvin }, { TEXT("Sky="), &Look.Sky }, { TEXT("Fill="), &Look.Fill },
		{ TEXT("Contact="), &Look.Contact }, { TEXT("Exposure="), &Look.Exposure }, { TEXT("Shoulder="), &Look.Shoulder }, { TEXT("Slope="), &Look.Slope },
		{ TEXT("Saturation="), &Look.Saturation }, { TEXT("Occlusion="), &Look.Occlusion }, { TEXT("Vignette="), &Look.Vignette }, { TEXT("Bloom="), &Look.Bloom },
		{ TEXT("FloodSpot="), &Look.FloodSpot }, { TEXT("FloodMoon="), &Look.FloodMoon }, { TEXT("FloodExposure="), &Look.FloodExposure } };
	for (const TPair<const TCHAR*, float*>& Field : Fields) { FParse::Value(*Line, Field.Key, *Field.Value); }
	UE_LOG(LogTemp, Display, TEXT("Light: %s, %s"), *Line, Look.Apply(World) ? TEXT("applied") : TEXT("no sun in this level"));
}));
#endif