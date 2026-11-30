#pragma once

#include "CoreMinimal.h"

class UObject;

namespace CustomHLSLNiagara
{
	/**
	 * Returns the non-empty entries of VirtualIncludeFilePaths of a Niagara Custom Hlsl node.
	 * The property is private in UNiagaraNodeCustomHlsl and the class is not exported, so it is read through reflection.
	 */
	TArray<FString> GetVirtualIncludePaths(const UObject* Node);
}
