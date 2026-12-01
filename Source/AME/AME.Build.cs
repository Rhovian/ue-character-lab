using UnrealBuildTool;

public class AME : ModuleRules
{
	public AME(ReadOnlyTargetRules Target) : base(Target)
	{
		// CollisionsManager stays public for A10 blade traces and the Core game-mode collision master.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine",
			"GameplayAbilities", "GameplayTags", "GameplayTasks", "CollisionsManager",
			"StateTreeModule", "GameplayStateTreeModule", "EnhancedInput", "InputCore" });
	}
}
