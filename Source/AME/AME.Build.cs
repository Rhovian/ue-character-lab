using UnrealBuildTool;

public class AME : ModuleRules
{
	public AME(ReadOnlyTargetRules Target) : base(Target)
	{
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "StateTreeEditorModule", "PropertyBindingUtils", "UnrealEd", "AssetRegistry" });
		}
		// CollisionsManager stays public for blade traces and the Core game-mode collision master.
		// NavigationSystem is public for the drone's ground-navmesh queries through its native StateTree flight task.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine",
			"GameplayAbilities", "GameplayTags", "GameplayTasks", "CollisionsManager",
			"StateTreeModule", "GameplayStateTreeModule", "DeveloperSettings", "NavigationSystem", "EnhancedInput", "InputCore", "IKRig" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Niagara", "ProceduralMeshComponent" });
		PrivateDependencyModuleNames.AddRange(new string[] { "AnimGraphRuntime", "BlendStack", "AnimationWarpingRuntime" });
	}
}
