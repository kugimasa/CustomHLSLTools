#pragma once

#include "CoreMinimal.h"

class UObject;

namespace CustomHLSLNiagara
{
	/** True if the shader file helpers apply to the node: a Custom Hlsl node whose code is a function body, not a dynamic input expression. */
	bool SupportsShaderFiles(const UObject* Node);

	/**
	 * Creates <Project>/Shaders/<RelativeName>.ush with a void function built from the node's pins, then sets up the node
	 * (Virtual Include File Paths, code) to call it. Inputs become arguments and outputs become out arguments; Parameter Map
	 * pins are left out because namespaced parameters are read and written in the node's own code.
	 * Existing files are never overwritten. Returns false and fills OutError on failure.
	 */
	bool CreateShaderFile(UObject* Node, const FString& RelativeName, FText& OutError);

	/**
	 * Renames the file for VirtualPath (a /Project path) and the function inside it, and updates the node's include path and code.
	 * Existing files are never overwritten. Returns false and fills OutError on failure.
	 */
	bool RenameShaderFile(UObject* Node, const FString& VirtualPath, const FString& NewRelativeName, FText& OutError);

	/**
	 * Sets up the node from the signature of the function in a shader file: the include path (replacing ReplacedVirtualPath if it is
	 * set), the pins and the code that calls the function. Pins that already fit stay connected.
	 *
	 * Arguments named after a Niagara variable, with the dots written as underscores (Particles_Velocity, Engine_DeltaTime,
	 * Module_Strength, ...), are bound to that variable: the code passes it in, and writes it back for out and inout arguments.
	 * Any other argument becomes a pin: in arguments are inputs and out arguments are outputs. A return value becomes the
	 * output pin Result. The node gets a Parameter Map input and output if it binds any variable.
	 * A node body file (see SyncNodeBody) is synced into the node instead of being included.
	 * Returns false and fills OutError, without changing the node, if the signature cannot be represented.
	 */
	bool SetUpFromShaderFile(UObject* Node, const FString& VirtualPath, const FString& ReplacedVirtualPath, FText& OutError);
}
