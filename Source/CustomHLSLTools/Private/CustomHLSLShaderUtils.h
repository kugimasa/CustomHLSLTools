#pragma once

#include "CoreMinimal.h"

namespace CustomHLSLTools
{
	/**
	 * Resolves a virtual shader path (e.g. /Project/MyFunc.ush) to an absolute file path.
	 * Returns an empty string and fills OutError if the path cannot be mapped or the file does not exist.
	 */
	CUSTOMHLSLTOOLS_API FString ResolveVirtualShaderPath(const FString& VirtualPath, FText& OutError);

	/** Maps a virtual shader path to an absolute file path without checking that the file exists. Returns an empty string if it cannot be mapped. */
	CUSTOMHLSLTOOLS_API FString GetAbsoluteShaderPath(const FString& VirtualPath);

	/** True if the virtual path maps to a shader directory but the file is not there (e.g. deleted in the file explorer). */
	bool IsShaderFileMissing(const FString& VirtualPath);

	/** Returns the relative names (e.g. "Sub/MyFunc") of every .ush file in <Project>/Shaders, sorted. */
	TArray<FString> FindProjectShaderFiles();

	/** Opens the files using the method chosen in the plugin settings. Returns false if nothing could be opened. */
	CUSTOMHLSLTOOLS_API bool OpenFilesInExternalEditor(const TArray<FString>& AbsoluteFilePaths);

	/** Returns <Project>/Shaders as an absolute path. */
	FString GetProjectShaderDirectory();

	/**
	 * Creates <Project>/Shaders if needed and makes sure it is mapped as /Project.
	 * Broadcasts OnShaderDirectoryCreated() when the folder was newly created. Returns false on failure.
	 */
	bool EnsureProjectShaderDirectory(FText& OutError);

	/** Broadcast after <Project>/Shaders was created at runtime, so that it can be watched without restarting the editor. */
	FSimpleMulticastDelegate& OnShaderDirectoryCreated();

	/**
	 * Broadcast after the watcher flushed the shader file cache for saved .ush/.usf files and recompiled materials.
	 * The argument is the absolute path of each watched Shaders folder that had changes. Other modules, such as the Niagara
	 * one, subscribe to recompile their own assets.
	 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnShaderFilesChanged, const TArray<FString>& /*ChangedRoots*/);
	CUSTOMHLSLTOOLS_API FOnShaderFilesChanged& OnShaderFilesChanged();

	/** Shows a Slate toast notification. */
	CUSTOMHLSLTOOLS_API void ShowNotification(const FText& Message, bool bSuccess);
}
