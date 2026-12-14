#include "SoccerEditorLibrary.h"
#include "Animation/BlendSpace.h"

int32 USoccerEditorLibrary::RebuildBlendSpace(UBlendSpace* BlendSpace)
{
	if (!BlendSpace)
	{
		return 0;
	}
#if WITH_EDITOR
	BlendSpace->Modify();
	BlendSpace->ValidateSampleData();
	BlendSpace->ResampleData();
	BlendSpace->MarkPackageDirty();
#endif
	// Query the middle of the grid: a built blend space resolves it to at least one sample.
	const FVector Middle(0.5 * (BlendSpace->GetBlendParameter(0).Min + BlendSpace->GetBlendParameter(0).Max),
		0.5 * (BlendSpace->GetBlendParameter(1).Min + BlendSpace->GetBlendParameter(1).Max), 0.0);
	TArray<FBlendSampleData> Out;
	int32 Cache = INDEX_NONE;
	BlendSpace->GetSamplesFromBlendInput(Middle, Out, Cache, true);
	return Out.Num();
}
