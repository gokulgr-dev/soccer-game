using UnrealBuildTool;

public class SoccerGame : ModuleRules
{
	public SoccerGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateIncludePaths.Add(ModuleDirectory); // so Source files in AI/ can include the module root headers
		PrivateDependencyModuleNames.AddRange(new[] { "RenderCore", "RHI" }); // SoccerDebugPerf frame/GPU timings
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"AnimGraphRuntime", "AnimationCore", "AIModule", "GameplayTasks", "StateTreeModule", "GameplayStateTreeModule", "MotionWarping", "UMG"
		});
	}
}
