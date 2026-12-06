#include "CustomHLSLNiagaraCustomization.h"
#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraNodeBody.h"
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
	 * Niagara does not watch the shader files its Custom Hlsl nodes use, so saving one does nothing until the next Compile.
	 * The shader file cache was already flushed by the caller. Nodes that were synced from a saved node body file get the new
	 * body, and then the systems that are affected are asked to compile.
	 */
	void OnShaderFilesChanged(const TArray<FString>& ChangedRoots, const TArray<FString>& ChangedFiles)
	{
		TSet<UNiagaraSystem*> Systems;
		bool bIncludedOutsideSystem = false;
		SyncChangedNodes(ChangedFiles, Systems, bIncludedOutsideSystem);
		CollectIncludingSystems(ChangedRoots, Systems, bIncludedOutsideSystem);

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

	/** True for the copy of a script that the Scratch Pad editor works on. It is in the transient package, outside of any system. */
	static bool IsScratchPadEditCopy(const UObject* Node)
	{
		return Node->GetOutermost() == GetTransientPackage();
	}

	static bool IsLiveNode(const UNiagaraNodeCustomHlsl* Node)
	{
		return IsValid(Node) && !Node->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject);
	}

	static FString GetAbsolutePath(const FString& VirtualPath)
	{
		const FString RealPath = CustomHLSLTools::GetAbsoluteShaderPath(VirtualPath);
		if (RealPath.IsEmpty())
		{
			return FString();
		}

		FString AbsolutePath = FPaths::ConvertRelativePathToFull(RealPath);
		FPaths::NormalizeFilename(AbsolutePath);
		return AbsolutePath;
	}

	static void AddSystemOf(const UNiagaraNodeCustomHlsl& Node, TSet<UNiagaraSystem*>& OutSystems, bool& bOutIncludedOutsideSystem)
	{
		if (UNiagaraSystem* System = Node.GetTypedOuter<UNiagaraSystem>())
		{
			OutSystems.Add(System);
		}
		else
		{
			bOutIncludedOutsideSystem = true;
		}
	}

	/**
	 * Copies the body of a changed node body file into every node that was synced from it. The Scratch Pad editor's copy of a
	 * script is synced as well, so that applying the Scratch Pad later does not bring the old body back, but only the nodes in a
	 * system or an asset decide which systems are compiled.
	 */
	static void SyncChangedNodes(const TArray<FString>& ChangedFiles, TSet<UNiagaraSystem*>& OutSystems, bool& bOutIncludedOutsideSystem)
	{
		if (ChangedFiles.IsEmpty())
		{
			return;
		}

		TSet<FString> ShownErrors;
		int32 NumSynced = 0;
		for (TObjectIterator<UNiagaraNodeCustomHlsl> It; It; ++It)
		{
			UNiagaraNodeCustomHlsl* Node = *It;
			if (!IsLiveNode(Node))
			{
				continue;
			}

			const FString VirtualPath = CustomHLSLNiagara::GetSyncedSourcePath(Node);
			if (VirtualPath.IsEmpty())
			{
				continue;
			}

			const FString AbsolutePath = GetAbsolutePath(VirtualPath);
			const bool bChanged = ChangedFiles.ContainsByPredicate([&AbsolutePath](const FString& File)
			{
				return File.Equals(AbsolutePath, ESearchCase::IgnoreCase);
			});
			if (!bChanged)
			{
				continue;
			}

			FText Error;
			if (!CustomHLSLNiagara::SyncNodeBody(Node, VirtualPath, Error))
			{
				// A node and its Scratch Pad copy fail the same way, so each message is shown once.
				const FString Message = FString::Printf(TEXT("%s: %s"), *VirtualPath, *Error.ToString());
				bool bAlreadyShown = false;
				ShownErrors.Add(Message, &bAlreadyShown);
				if (!bAlreadyShown)
				{
					CustomHLSLTools::ShowNotification(FText::FromString(Message), false);
				}
				continue;
			}

			++NumSynced;
			if (!IsScratchPadEditCopy(Node))
			{
				AddSystemOf(*Node, OutSystems, bOutIncludedOutsideSystem);
			}
		}

		if (NumSynced > 0)
		{
			CustomHLSLTools::ShowNotification(FText::Format(LOCTEXT("Synced", "Updated {0} Custom Hlsl node(s) from shader files."), NumSynced), true);
		}
	}

	/** Finds the loaded Custom Hlsl nodes that include a file under one of the changed folders. */
	static void CollectIncludingSystems(const TArray<FString>& ChangedRoots, TSet<UNiagaraSystem*>& OutSystems, bool& bOutIncludedOutsideSystem)
	{
		for (TObjectIterator<UNiagaraNodeCustomHlsl> It; It; ++It)
		{
			const UNiagaraNodeCustomHlsl* Node = *It;
			if (!IsLiveNode(Node) || IsScratchPadEditCopy(Node) || !IncludesChangedFile(*Node, ChangedRoots))
			{
				continue;
			}
			AddSystemOf(*Node, OutSystems, bOutIncludedOutsideSystem);
		}
	}

	static bool IncludesChangedFile(const UNiagaraNodeCustomHlsl& Node, const TArray<FString>& ChangedRoots)
	{
		for (const FString& VirtualPath : CustomHLSLNiagara::GetVirtualIncludePaths(&Node))
		{
			const FString AbsolutePath = GetAbsolutePath(VirtualPath);
			if (AbsolutePath.IsEmpty())
			{
				continue;
			}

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
