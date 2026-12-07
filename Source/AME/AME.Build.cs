using UnrealBuildTool;

public class AME : ModuleRules
{
	public AME(ReadOnlyTargetRules Target) : base(Target)
	{
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "StateTreeEditorModule", "PropertyBindingUtils", "UnrealEd", "AssetRegistry" });
		}
		// CollisionsManager stays public for A10 blade traces and the Core game-mode collision master.
		// NavigationSystem is public for A20 ground-navmesh queries through its native StateTree flight task.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine",
			"GameplayAbilities", "GameplayTags", "GameplayTasks", "CollisionsManager",
			"StateTreeModule", "GameplayStateTreeModule", "NavigationSystem", "EnhancedInput", "InputCore", "IKRig" });
		PrivateDependencyModuleNames.Add("Niagara");
		PrivateDependencyModuleNames.AddRange(new string[] { "AnimGraphRuntime", "BlendStack", "AnimationWarpingRuntime" });
	}
}
