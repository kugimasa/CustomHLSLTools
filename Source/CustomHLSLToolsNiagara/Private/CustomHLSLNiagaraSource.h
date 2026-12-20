#pragma once

#include "CoreMinimal.h"

/** Text helpers for the shader files of Niagara Custom Hlsl nodes. */
namespace CustomHLSLNiagara
{
	bool IsIdentifierChar(TCHAR Char);

	/** Replaces comments and string literals with spaces, keeping the line breaks, so that the code can be searched without being fooled by them. */
	FString BlankCommentsAndStrings(const FString& Source);

	/** Where a function definition is in a source: Start is its return type, Open and Close are its braces. */
	struct FFunctionSpan
	{
		int32 Start = INDEX_NONE;
		int32 Open = INDEX_NONE;
		int32 Close = INDEX_NONE;
	};

	/** Finds the definition of a function. Returns false and fills OutError if there is none. */
	bool FindFunctionSpan(const FString& Source, const FString& FunctionName, FFunctionSpan& OutSpan, FText& OutError);

	/** Counts the function definitions in a source. */
	int32 CountFunctionDefinitions(const FString& Source);

	/** True if the name is a namespace of Niagara variables (Particles, Engine, Module, ...). */
	bool IsNiagaraNamespace(const FString& Name);

	/** True if the code names a variable in one of the Niagara namespaces, such as Particles.Velocity. */
	bool UsesNiagaraVariable(const FString& Code);

	/** Maps an argument name such as "Particles_Velocity" to the variable "Particles.Velocity". A double underscore stands for one underscore of the variable's name. */
	bool TryGetBoundVariable(const FString& ParameterName, FString& OutVariable);

	/** The reverse of TryGetBoundVariable: "Particles.Velocity" becomes "Particles_Velocity". */
	FString GetBoundParameterName(const FString& Variable);
}
