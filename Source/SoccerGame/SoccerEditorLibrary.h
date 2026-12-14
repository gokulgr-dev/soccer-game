#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SoccerEditorLibrary.generated.h"

class UBlendSpace;

/** Editor-script helpers the Python tools in Tools/ need; they do nothing in a packaged game. */
UCLASS()
class SOCCERGAME_API USoccerEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Builds the blend space's runtime triangulation. Samples set from Python (set_editor_property) are stored but the
	 * grid is not built, so the blend space returns no samples and outputs the reference pose (characters slide in place).
	 * Returns the number of samples a query in the middle of the grid resolves to, 0 if the blend space is still empty.
	 */
	UFUNCTION(BlueprintCallable, Category = "Soccer|Editor")
	static int32 RebuildBlendSpace(UBlendSpace* BlendSpace);
};
