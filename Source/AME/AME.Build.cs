using UnrealBuildTool;

public class AME : ModuleRules
{
	public AME(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine",
			"GameplayAbilities", "GameplayTags", "GameplayTasks", "CollisionsManager",
			"StateTreeModule", "GameplayStateTreeModule", "EnhancedInput", "InputCore" });
	}
}
