#pragma once

#include "CoreMinimal.h"
#include "SoccerTypes.h"

class ASoccerCharacter;

/** SEN-201: football kits, shirt numbers, crests and per-player tint on the MetaHuman cloth meshes. */
namespace SoccerPlayerKit
{
	/** Formation slot index (0..4 in the default 2-2) to classic 5-a-side shirt numbers. */
	int32 ShirtNumberForSlot(int32 SlotIndex);

	/** Display name on the back (and for future HUD); empty when unknown. */
	FString ShirtNameFor(ETeam Team, int32 ShirtNumber);

	/** Hides the chef hat, dresses cloth components in kit materials, applies number and crest textures. */
	void ApplyMatchKit(ASoccerCharacter* Character);
}