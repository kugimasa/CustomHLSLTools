#pragma once

#include "CoreMinimal.h"

class UObject;

namespace CustomHLSLNiagara
{
	/** The two types of shader files a Custom Hlsl node can use. */
	enum class EShaderFileType : uint8
	{
		/** The body of the node, copied into it whenever the file is saved. */
		Inline,
		/** A plain HLSL function that the node includes and calls. */
		Function,
	};

	/** A node whose code was synced from the file uses it as an inline file, otherwise it is a function the node includes. */
	EShaderFileType GetShaderFileType(const UObject* Node, const FString& VirtualPath);

	/**
	 * Rewrites an inline file as a function file and sets the node up from it. The Niagara variables the body uses become
	 * arguments named after them (Particles.Velocity becomes Particles_Velocity), inout if the body writes them. Variables that
	 * Niagara does not know, or of a type without an HLSL type, cannot be converted. The file is rewritten; on failure it is
	 * restored.
	 */
	bool ConvertToFunction(UObject* Node, const FString& VirtualPath, FText& OutError);

	/**
	 * Rewrites a function file as an inline file and syncs the node from it. Arguments named after Niagara variables turn into
	 * the variables, and a return value becomes the out argument Result. The file must hold a single function, with nothing else
	 * but comments, and at most one return, at its end. The file is rewritten; on failure it is restored.
	 */
	bool ConvertToInline(UObject* Node, const FString& VirtualPath, FText& OutError);
}
