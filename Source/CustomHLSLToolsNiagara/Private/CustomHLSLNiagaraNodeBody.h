#pragma once

#include "CoreMinimal.h"

class UObject;

/**
 * Node body files. A shader file that contains the comment "// CustomHLSLTools: Niagara node body" holds the body of a Niagara
 * Custom Hlsl node, written the way Niagara reads it (Particles.Velocity, Engine.DeltaTime, DI.Function(...)). It is not a
 * standalone HLSL file: its function only declares the pins, and its body is copied into the node.
 *
 * The node's code starts with comments that say where it was synced from and which pins were created from the file, and with a
 * #line directive, so that compile errors point to the file and the line in it.
 */
namespace CustomHLSLNiagara
{
	/** True if the source of a shader file is a node body file. */
	bool IsNodeBodySource(const FString& Source);

	/** Returns the virtual path the node's code was synced from, or an empty string. */
	FString GetSyncedSourcePath(const UObject* Node);

	/**
	 * Creates <Project>/Shaders/<RelativeName>.ush with a function whose arguments are the node's pins and an empty body,
	 * and syncs the node from it. Existing files are never overwritten. Returns false and fills OutError on failure.
	 */
	bool CreateNodeBodyFile(UObject* Node, const FString& RelativeName, FText& OutError);

	/**
	 * Copies the body of the function in the file into the node and updates the pins from its arguments: in arguments are inputs
	 * and out arguments are outputs. A Parameter Map input and output are added if the body uses a Niagara variable. Pins that
	 * an earlier sync created and the signature no longer lists are removed; other pins, such as a data interface pin added by
	 * hand, are left alone. Returns false and fills OutError, without changing the node, if the file cannot be used.
	 */
	bool SyncNodeBody(UObject* Node, const FString& VirtualPath, FText& OutError);
}
