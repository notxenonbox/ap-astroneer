using UnrealBuildTool;

// Editor-only tooling for the Astroneer Archipelago mod. Never part of the shipped .pak:
// it only generates assets (WBP_ArchipelagoConnect, the catalog proxies, logo texture and mesh) that are then cooked normally.
public class ArchipelagoEditorTools : ModuleRules {
    public ArchipelagoEditorTools(ReadOnlyTargetRules Target) : base(Target) {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new string[] {
            "Core",
            "CoreUObject",
            "Engine",
            "SlateCore",
            "Slate",
            "UMG",
            "UMGEditor",
            "UnrealEd",
            "Kismet",
            "AssetRegistry",
            "Astro",
            "Json",
            "MeshDescription",
            "StaticMeshDescription",
        });
    }
}
