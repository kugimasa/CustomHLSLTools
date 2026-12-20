#pragma once

#include "CoreMinimal.h"

namespace CustomHLSLTools
{
	enum class EShaderParameterQualifier : uint8
	{
		In,
		Out,
		InOut,
	};

	struct FShaderFunctionParameter
	{
		/** The type without qualifiers, e.g. "float3". */
		FString Type;
		FString Name;
		EShaderParameterQualifier Qualifier = EShaderParameterQualifier::In;
	};

	struct FParsedShaderFunction
	{
		FString ReturnType;
		FString Name;
		TArray<FShaderFunctionParameter> Parameters;
	};

	/** Removes // and block comments, so that code can be searched or matched without them. */
	FString StripHlslComments(const FString& Source);

	/**
	 * Reads the signature of a function definition in a shader file. The function named PreferredName is used if there is one,
	 * otherwise the first one. Returns false and fills OutError if there is none or an argument cannot be read.
	 */
	CUSTOMHLSLTOOLS_API bool ParseShaderFunction(const FString& Source, const FString& PreferredName, FParsedShaderFunction& OutFunction, FText& OutError);
}
