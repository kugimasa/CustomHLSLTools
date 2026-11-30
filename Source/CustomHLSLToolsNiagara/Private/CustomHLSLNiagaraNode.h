#pragma once

#include "CoreMinimal.h"

class UObject;

/**
 * Access to the properties of a Niagara Custom Hlsl node. They are private in UNiagaraNodeCustomHlsl and the class is
 * not exported, so they are read and written through reflection.
 */
namespace CustomHLSLNiagara
{
	/** Returns the non-empty entries of VirtualIncludeFilePaths. */
	TArray<FString> GetVirtualIncludePaths(const UObject* Node);

	/** Replaces VirtualIncludeFilePaths and notifies the node like the details panel does. */
	bool SetVirtualIncludePaths(UObject* Node, const TArray<FString>& Paths);

	/** Returns the HLSL of the node. */
	FString GetCustomHlsl(const UObject* Node);

	/** Replaces the HLSL of the node and notifies it like the details panel does. */
	bool SetCustomHlsl(UObject* Node, const FString& Hlsl);
}
