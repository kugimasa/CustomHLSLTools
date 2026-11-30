#include "CustomHLSLNiagaraNode.h"

#include "UObject/UnrealType.h"

namespace CustomHLSLNiagara
{

TArray<FString> GetVirtualIncludePaths(const UObject* Node)
{
	TArray<FString> Paths;

	const FArrayProperty* Array = Node ? CastField<FArrayProperty>(Node->GetClass()->FindPropertyByName(TEXT("VirtualIncludeFilePaths"))) : nullptr;
	const FStrProperty* Inner = Array ? CastField<FStrProperty>(Array->Inner) : nullptr;
	if (!Inner)
	{
		return Paths;
	}

	FScriptArrayHelper Helper(Array, Array->ContainerPtrToValuePtr<void>(Node));
	for (int32 Index = 0; Index < Helper.Num(); ++Index)
	{
		const FString Path = Inner->GetPropertyValue(Helper.GetElementPtr(Index));
		if (!Path.IsEmpty())
		{
			Paths.Add(Path);
		}
	}
	return Paths;
}

}
