#include "SoccerLighting.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "EngineUtils.h"

const FName FSoccerLook::Tag(TEXT("SoccerLook"));

template <class T> static T* FindActor(UWorld* World, bool bOurs)
{
	for (TActorIterator<T> It(World); It; ++It)
	{
		if (It->ActorHasTag(FSoccerLook::Tag) == bOurs) { return *It; }
	}
	return nullptr;
}

template <class T> static T* FindOrSpawn(UWorld* World)
{
	T* Actor = FindActor<T>(World, true);
	if (!Actor && (Actor = World->SpawnActor<T>()) != nullptr) { Actor->Tags.Add(FSoccerLook::Tag); }
	return Actor;
}

ADirectionalLight* FSoccerLook::FindSun(const UWorld* World)
{
	ADirectionalLight* Sun = nullptr;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (!It->ActorHasTag(Tag) && (!Sun || It->GetLightComponent()->Intensity > Sun->GetLightComponent()->Intensity)) { Sun = *It; }
	}
	return Sun;
}

bool FSoccerLook::Apply(UWorld* World) const
{
	ADirectionalLight* SunActor = World ? FindSun(World) : nullptr;
	if (!SunActor)
	{
		return false;
	}
	UDirectionalLightComponent* SunLight = CastChecked<UDirectionalLightComponent>(SunActor->GetLightComponent()); // GetComponent is editor-only
	SunLight->SetIntensity(Sun);
	SunLight->SetTemperature(SunKelvin);
	SunLight->SetForwardShadingPriority(1); // it is the one for grass blades, glass and fog, not the fill light
	SunLight->ContactShadowLength = Contact;
	SunLight->MarkRenderStateDirty();
	if (ASkyLight* SkyActor = FindActor<ASkyLight>(World, false))
	{
		SkyActor->GetLightComponent()->SetIntensity(Sky);
	}
	if (ADirectionalLight* FillActor = FindOrSpawn<ADirectionalLight>(World))
	{
		UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(FillActor->GetLightComponent());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetAtmosphereSunLight(false);
		Light->SetCastShadows(false);
		Light->SetForwardShadingPriority(0);
		Light->SetSpecularScale(0.3f);
		Light->SetIntensity(Fill);
		Light->SetLightColor(FLinearColor(0.72f, 0.85f, 1.f));
		FillActor->SetActorRotation(FRotator(-25.f, SunActor->GetActorRotation().Yaw + 180.f, 0.f));
	}
	if (APostProcessVolume* Volume = FindOrSpawn<APostProcessVolume>(World))
	{
		Volume->bUnbound = true;
		Volume->Priority = 10.f; // over the level's own
		FPostProcessSettings& S = Volume->Settings;
		S.bOverride_AutoExposureBias = S.bOverride_FilmShoulder = S.bOverride_FilmSlope = S.bOverride_ColorSaturation = true;
		S.bOverride_AmbientOcclusionIntensity = S.bOverride_AmbientOcclusionRadius = S.bOverride_VignetteIntensity = S.bOverride_BloomIntensity = true;
		S.AutoExposureBias = Exposure;
		S.FilmShoulder = Shoulder;
		S.FilmSlope = Slope;
		S.ColorSaturation = FVector4(1.f, 1.f, 1.f, Saturation);
		S.AmbientOcclusionIntensity = Occlusion;
		S.AmbientOcclusionRadius = 80.f;
		S.VignetteIntensity = Vignette;
		S.BloomIntensity = Bloom;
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
		{ TEXT("Saturation="), &Look.Saturation }, { TEXT("Occlusion="), &Look.Occlusion }, { TEXT("Vignette="), &Look.Vignette }, { TEXT("Bloom="), &Look.Bloom } };
	for (const TPair<const TCHAR*, float*>& Field : Fields) { FParse::Value(*Line, Field.Key, *Field.Value); }
	UE_LOG(LogTemp, Display, TEXT("Light: %s, %s"), *Line, Look.Apply(World) ? TEXT("applied") : TEXT("no sun in this level"));
}));
#endif
