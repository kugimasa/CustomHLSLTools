#include "CustomHLSLNiagaraCustomization.h"
#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLShaderUtils.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraSystem.h"
#include "PropertyEditorModule.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

class FCustomHLSLToolsNiagaraModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyModule.RegisterCustomClassLayout(
			"NiagaraNodeCustomHlsl",
			FOnGetDetailCustomizationInstance::CreateStatic(&FCustomHLSLNiagaraCustomization::MakeInstance));

		ShaderFilesChangedHandle = CustomHLSLTools::OnShaderFilesChanged().AddRaw(this, &FCustomHLSLToolsNiagaraModule::OnShaderFilesChanged);
	}

	virtual void ShutdownModule() override
	{
		CustomHLSLTools::OnShaderFilesChanged().Remove(ShaderFilesChangedHandle);

		if (FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
		{
			PropertyModule->UnregisterCustomClassLayout("NiagaraNodeCustomHlsl");
		}
	}

private:
	/**
	 * Niagara does not watch the shader files its Custom Hlsl nodes include, so saving one does nothing until the next Compile.
	 * The shader file cache was already flushed by the caller, so it is enough to request a compile of the affected systems.
	 */
	void OnShaderFilesChanged(const TArray<FString>& ChangedRoots)
	{
		TSet<UNiagaraSystem*> Systems;
		bool bIncludedOutsideSystem = false;
		CollectAffectedSystems(ChangedRoots, Systems, bIncludedOutsideSystem);

		// A node in a standalone module, dynamic input or emitter asset can be used by any system, so all of them are compiled.
		if (bIncludedOutsideSystem)
		{
			for (TObjectIterator<UNiagaraSystem> It; It; ++It)
			{
				Systems.Add(*It);
			}
		}

		int32 NumSystems = 0;
		for (UNiagaraSystem* System : Systems)
		{
			if (IsValid(System) && !System->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				System->RequestCompile(false);
				++NumSystems;
			}
		}

		if (NumSystems > 0)
		{
			CustomHLSLTools::ShowNotification(
				FText::Format(LOCTEXT("Recompiled", "Requested a compile of {0} Niagara system(s) after shader file change."), NumSystems), true);
		}
	}

	/**
	 * Finds the loaded Custom Hlsl nodes that include a file under one of the changed folders.
	 * A node that lives inside a system (its graph, emitters and Scratch Pad) only affects that system.
	 */
	static void CollectAffectedSystems(const TArray<FString>& ChangedRoots, TSet<UNiagaraSystem*>& OutSystems, bool& bOutIncludedOutsideSystem)
	{
		for (TObjectIterator<UNiagaraNodeCustomHlsl> It; It; ++It)
		{
			const UNiagaraNodeCustomHlsl* Node = *It;
			if (!IsValid(Node) || Node->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				continue;
			}

			// The Scratch Pad editor works on a duplicate of the script in the transient package. It is not part of any system and
			// the original script is checked on its own.
			if (Node->GetOutermost() == GetTransientPackage())
			{
				continue;
			}

			if (!IncludesChangedFile(*Node, ChangedRoots))
			{
				continue;
			}

			if (UNiagaraSystem* System = Node->GetTypedOuter<UNiagaraSystem>())
			{
				OutSystems.Add(System);
			}
			else
			{
				bOutIncludedOutsideSystem = true;
			}
		}
	}

	static bool IncludesChangedFile(const UNiagaraNodeCustomHlsl& Node, const TArray<FString>& ChangedRoots)
	{
		for (const FString& VirtualPath : CustomHLSLNiagara::GetVirtualIncludePaths(&Node))
		{
			const FString RealPath = CustomHLSLTools::GetAbsoluteShaderPath(VirtualPath);
			if (RealPath.IsEmpty())
			{
				continue;
			}

			const FString AbsolutePath = FPaths::ConvertRelativePathToFull(RealPath);
			for (const FString& Root : ChangedRoots)
			{
				if (FPaths::IsUnderDirectory(AbsolutePath, Root))
				{
					return true;
				}
			}
		}
		return false;
	}

	FDelegateHandle ShaderFilesChangedHandle;
};

IMPLEMENT_MODULE(FCustomHLSLToolsNiagaraModule, CustomHLSLToolsNiagara)

#undef LOCTEXT_NAMESPACE
