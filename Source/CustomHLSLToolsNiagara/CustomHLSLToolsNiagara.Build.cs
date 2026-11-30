using System.IO;
using UnrealBuildTool;

public class CustomHLSLToolsNiagara : ModuleRules
{
	public CustomHLSLToolsNiagara(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Shares the shader utilities with the main module. Their declarations are exported with CUSTOMHLSLTOOLS_API.
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "..", "CustomHLSLTools", "Private"));

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"CustomHLSLTools",
				"Engine",
				"InputCore",
				"Niagara",
				"NiagaraEditor",
				"PropertyEditor",
				"RenderCore",
				"Slate",
				"SlateCore",
				"UnrealEd",
			}
		);
	}
}
