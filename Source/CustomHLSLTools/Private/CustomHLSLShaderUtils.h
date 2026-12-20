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

	/** The comment that marks a shader file as the body of a Niagara Custom Hlsl node (see CustomHLSLNiagaraInline.h). */
	inline const TCHAR* const NiagaraInlineMarker = TEXT("// CustomHLSLTools: Niagara inline");

	/** The marker that earlier files were written with. It is still recognized. */
	inline const TCHAR* const LegacyNiagaraInlineMarker = TEXT("// CustomHLSLTools: Niagara node body");

	/** True if the source of a shader file is the body of a Niagara Custom Hlsl node. */
	CUSTOMHLSLTOOLS_API bool IsNiagaraInlineSource(const FString& Source);

	/** The comment that marks a shader file as a function file written for a Niagara Custom Hlsl node. */
	inline const TCHAR* const NiagaraFunctionMarker = TEXT("// CustomHLSLTools: Niagara function");

	/** True if the source of a shader file is a function file written for a Niagara Custom Hlsl node. */
	CUSTOMHLSLTOOLS_API bool IsNiagaraFunctionSource(const FString& Source);

	/** Which of the .ush files in <Project>/Shaders a list shows. */
	enum class EShaderFileFilter : uint8
	{
		/** Every file. */
		All,
		/** Every file that is not marked as a Niagara file. */
		NotNiagara,
		/** Only the files marked as Niagara inline or function files. */
		NiagaraOnly,
	};

	/** Returns the relative names (e.g. "Sub/MyFunc") of the .ush files in <Project>/Shaders that pass the filter, sorted. */
	CUSTOMHLSLTOOLS_API TArray<FString> FindProjectShaderFiles(EShaderFileFilter Filter = EShaderFileFilter::All);

	/** Opens the files using the method chosen in the plugin settings. Returns false if nothing could be opened. */
	CUSTOMHLSLTOOLS_API bool OpenFilesInExternalEditor(const TArray<FString>& AbsoluteFilePaths);

	/** Converts "/Project/Sub/MyFunc.ush" to "Sub/MyFunc". Returns false for any other kind of path. */
	CUSTOMHLSLTOOLS_API bool GetProjectShaderRelativeName(const FString& VirtualPath, FString& OutName);

	/** Validates a user supplied path such as "Sub/MyFunc" and returns it with forward slashes and without extension. */
	CUSTOMHLSLTOOLS_API bool NormalizeShaderRelativeName(const FString& RelativeName, FString& OutName, FText& OutError);

	/** Replaces every character that cannot be part of an HLSL identifier with an underscore. */
	CUSTOMHLSLTOOLS_API FString ToHlslIdentifier(const FString& Name);

	/** Replaces whole-word occurrences of an identifier. */
	CUSTOMHLSLTOOLS_API FString ReplaceHlslIdentifier(const FString& Source, const FString& OldName, const FString& NewName);

	/**
	 * Writes <Project>/Shaders/<RelativeName>.ush with the given source, creating the folder and the /Project mapping if needed.
	 * Existing files are never overwritten. Returns false and fills OutError on failure.
	 */
	CUSTOMHLSLTOOLS_API bool CreateProjectShaderFile(const FString& RelativeName, const FString& Source, FString& OutVirtualPath, FText& OutError);

	/**
	 * Renames a /Project shader file to <Project>/Shaders/<NewRelativeName>.ush and renames the function inside it that is named like the file.
	 * OutNewVirtualPath equals VirtualPath if the name did not change. Existing files are never overwritten.
	 */
	CUSTOMHLSLTOOLS_API bool RenameProjectShaderFile(const FString& VirtualPath, const FString& NewRelativeName, FString& OutNewVirtualPath, FString& OutOldFunction, FString& OutNewFunction, FText& OutError);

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
	 * The arguments are the absolute path of each watched Shaders folder that had changes, and of each .ush/.usf file that was
	 * added or modified. Other modules, such as the Niagara one, subscribe to update and recompile their own assets.
	 */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnShaderFilesChanged, const TArray<FString>& /*ChangedRoots*/, const TArray<FString>& /*ChangedFiles*/);
	CUSTOMHLSLTOOLS_API FOnShaderFilesChanged& OnShaderFilesChanged();

	/** Shows a Slate toast notification. */
	CUSTOMHLSLTOOLS_API void ShowNotification(const FText& Message, bool bSuccess);
}
