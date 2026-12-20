#include "CustomHLSLNiagaraNode.h"

#include "NiagaraNodeCustomHlsl.h"
#include "UObject/UnrealType.h"

namespace
{
	const FArrayProperty* FindIncludeProperty(const UObject* Node)
	{
		return Node ? CastField<FArrayProperty>(Node->GetClass()->FindPropertyByName(TEXT("VirtualIncludeFilePaths"))) : nullptr;
	}

	const FStrProperty* FindHlslProperty(const UObject* Node)
	{
		return Node ? CastField<FStrProperty>(Node->GetClass()->FindPropertyByName(TEXT("CustomHlsl"))) : nullptr;
	}
}

namespace CustomHLSLNiagara
{

TArray<FString> GetVirtualIncludePaths(const UObject* Node)
{
	TArray<FString> Paths;

	const FArrayProperty* Array = FindIncludeProperty(Node);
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

bool SetVirtualIncludePaths(UObject* Node, const TArray<FString>& Paths)
{
	const FArrayProperty* Array = FindIncludeProperty(Node);
	const FStrProperty* Inner = Array ? CastField<FStrProperty>(Array->Inner) : nullptr;
	if (!Inner)
	{
		return false;
	}

	Node->Modify();
	Node->PreEditChange(const_cast<FArrayProperty*>(Array));

	FScriptArrayHelper Helper(Array, Array->ContainerPtrToValuePtr<void>(Node));
	Helper.Resize(Paths.Num());
	for (int32 Index = 0; Index < Paths.Num(); ++Index)
	{
		Inner->SetPropertyValue(Helper.GetElementPtr(Index), Paths[Index]);
	}

	FPropertyChangedEvent Event(const_cast<FArrayProperty*>(Array));
	Node->PostEditChangeProperty(Event);
	return true;
}

FString GetCustomHlsl(const UObject* Node)
{
	const FStrProperty* Property = FindHlslProperty(Node);
	return Property ? Property->GetPropertyValue_InContainer(Node) : FString();
}

bool SetCustomHlsl(UObject* Node, const FString& Hlsl)
{
	const FStrProperty* Property = FindHlslProperty(Node);
	if (!Property)
	{
		return false;
	}

	Node->Modify();
	Node->PreEditChange(const_cast<FStrProperty*>(Property));
	Property->SetPropertyValue_InContainer(Node, Hlsl);
	FPropertyChangedEvent Event(const_cast<FStrProperty*>(Property));
	Node->PostEditChangeProperty(Event);
	return true;
}

FString GetNodeName(const UObject* Node)
{
	const UNiagaraNodeCustomHlsl* CustomHlsl = Cast<UNiagaraNodeCustomHlsl>(Node);
	return CustomHlsl ? CustomHlsl->GetFunctionName() : FString();
}

bool SetNodeName(UObject* Node, const FString& Name)
{
	UNiagaraNodeCustomHlsl* CustomHlsl = Cast<UNiagaraNodeCustomHlsl>(Node);
	if (!CustomHlsl)
	{
		return false;
	}
	if (CustomHlsl->GetFunctionName() != Name)
	{
		CustomHlsl->Modify();
		CustomHlsl->OnRenameNode(Name);
		if (UEdGraph* Graph = CustomHlsl->GetGraph())
		{
			Graph->NotifyGraphChanged();
		}
	}
	return true;
}

}
