using UnrealBuildTool;

public class SoccerGame : ModuleRules
{
	public SoccerGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateIncludePaths.Add(ModuleDirectory); // so Source files in AI/ can include the module root headers
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"AnimGraphRuntime", "AIModule", "GameplayTasks", "StateTreeModule", "GameplayStateTreeModule", "MotionWarping", "UMG"
		});
	}
}
