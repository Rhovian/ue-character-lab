using System.IO;
using UnrealBuildTool;

public class AMEAnimationEditor : ModuleRules
{
    public AMEAnimationEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "..", "AME"));
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "AME", "Core", "CoreUObject", "EditorFramework", "Engine", "GameplayAbilities", "InputCore",
            "IKRigEditor", "PropertyEditor", "LevelEditor", "Persona", "Slate", "SlateCore", "ToolMenus", "UnrealEd",
            "AssetRegistry", "WorkspaceMenuStructure"
        });
    }
}
