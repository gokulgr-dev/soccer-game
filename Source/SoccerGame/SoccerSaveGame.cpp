#include "SoccerSaveGame.h"

void USoccerSaveGame::ClampValues()
{
	HalfLengthSeconds = FMath::Clamp(HalfLengthSeconds, 60.f, 2700.f);
	Difficulty = FMath::Clamp(Difficulty, 0, 2);
	DefaultCamera = FMath::Clamp(DefaultCamera, 0, 1);
	GraphicsQuality = FMath::Clamp(GraphicsQuality, 0, 3);
	MasterVolume = FMath::Clamp(MasterVolume, 0.f, 1.f);
	MusicVolume = FMath::Clamp(MusicVolume, 0.f, 1.f);
	SfxVolume = FMath::Clamp(SfxVolume, 0.f, 1.f);
}