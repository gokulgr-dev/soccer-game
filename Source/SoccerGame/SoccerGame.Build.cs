using UnrealBuildTool;

public class SoccerGame : ModuleRules
{
	public SoccerGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"AIModule", "StateTreeModule", "GameplayStateTreeModule", "MotionWarping", "UMG"
		});
	}
}
