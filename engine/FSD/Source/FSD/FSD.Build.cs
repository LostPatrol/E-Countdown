// Link the editor-only Blueprint authoring and validation modules.
using UnrealBuildTool;

public class FSD : ModuleRules
{
    // Keep the generated runtime graph on the stock engine modules.
    public FSD(ReadOnlyTargetRules target) : base(target)
    {
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "BlueprintGraph", "KismetCompiler",
            "AssetRegistry", "UMG", "UMGEditor", "Slate", "SlateCore", "RenderCore", "SlateRHIRenderer"
        });
    }
}
