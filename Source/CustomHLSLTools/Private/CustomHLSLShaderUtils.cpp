#include "CustomHLSLShaderUtils.h"

#include "CustomHLSLToolsLog.h"
#include "CustomHLSLToolsSettings.h"
#include "ISourceCodeAccessModule.h"
#include "ISourceCodeAccessor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCompilerCore.h"
#include "ShaderCore.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "CustomHLSLTools"

namespace CustomHLSLTools
{

FString GetAbsoluteShaderPath(const FString& VirtualPath)
{
	TArray<FShaderCompilerError> Errors;
	const FString RealPath = GetShaderSourceFilePath(VirtualPath, &Errors);
	if (RealPath.IsEmpty())
	{
		return FString();
	}
	return IFileManager::Get().ConvertToAbsolutePathForExternalAppForWrite(*RealPath);
}

bool IsShaderFileMissing(const FString& VirtualPath)
{
	const FString AbsolutePath = GetAbsoluteShaderPath(VirtualPath);
	return !AbsolutePath.IsEmpty() && !FPaths::FileExists(AbsolutePath);
}

bool IsNiagaraInlineSource(const FString& Source)
{
	return Source.Contains(NiagaraInlineMarker, ESearchCase::CaseSensitive) || Source.Contains(LegacyNiagaraInlineMarker, ESearchCase::CaseSensitive);
}

bool IsNiagaraFunctionSource(const FString& Source)
{
	return Source.Contains(NiagaraFunctionMarker, ESearchCase::CaseSensitive);
}

TArray<FString> FindProjectShaderFiles(EShaderFileFilter Filter)
{
	const FString Directory = GetProjectShaderDirectory();
	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *Directory, TEXT("*.ush"), true, false);

	TArray<FString> Names;
	for (const FString& File : Files)
	{
		if (Filter != EShaderFileFilter::All)
		{
			FString Source;
			FFileHelper::LoadFileToString(Source, *File);
			const bool bNiagara = IsNiagaraInlineSource(Source) || IsNiagaraFunctionSource(Source);
			if (bNiagara != (Filter == EShaderFileFilter::NiagaraOnly))
			{
				continue;
			}
		}

		FString Relative = File;
		if (FPaths::MakePathRelativeTo(Relative, *(Directory + TEXT("/"))))
		{
			Names.Add(FPaths::ChangeExtension(Relative, FString()));
		}
	}
	Names.Sort();
	return Names;
}

FString ResolveVirtualShaderPath(const FString& VirtualPath, FText& OutError)
{
	const FString AbsolutePath = GetAbsoluteShaderPath(VirtualPath);
	if (AbsolutePath.IsEmpty())
	{
		OutError = FText::Format(
			LOCTEXT("CannotMapPath", "Cannot map '{0}' to a shader directory. Check the extension (.ush/.usf) and that the directory is registered (/Project requires a Shaders folder at editor startup)."),
			FText::FromString(VirtualPath));
		return FString();
	}

	if (!FPaths::FileExists(AbsolutePath))
	{
		OutError = FText::Format(LOCTEXT("FileMissing", "File not found: {0}"), FText::FromString(AbsolutePath));
		return FString();
	}

	return AbsolutePath;
}

bool OpenFilesInExternalEditor(const TArray<FString>& AbsoluteFilePaths)
{
	const UCustomHLSLToolsSettings* Settings = GetDefault<UCustomHLSLToolsSettings>();
	bool bAnyOpened = false;

	ECustomHLSLOpenMode OpenMode = Settings->OpenMode;
	ISourceCodeAccessModule* AccessModule = nullptr;
	if (OpenMode == ECustomHLSLOpenMode::SourceCodeAccessor)
	{
		AccessModule = &FModuleManager::LoadModuleChecked<ISourceCodeAccessModule>("SourceCodeAccess");

		// The VS Code accessor launches "code <Project>.code-workspace -g <file>". If the workspace file was never generated,
		// VS Code opens it as a new empty document next to the file, so open just the file instead.
		if (AccessModule->GetAccessor().GetFName() == TEXT("VisualStudioCode") && !AccessModule->GetAccessor().DoesSolutionExist())
		{
			OpenMode = Settings->CustomEditorPath.FilePath.IsEmpty() ? ECustomHLSLOpenMode::SystemDefault : ECustomHLSLOpenMode::CustomCommand;
			UE_LOGF(LogCustomHLSLTools, Log, "The VS Code workspace file does not exist, so the file is opened without it.");
		}
	}

	switch (OpenMode)
	{
	case ECustomHLSLOpenMode::SourceCodeAccessor:
	{
		ISourceCodeAccessor& Accessor = AccessModule->GetAccessor();
		for (const FString& File : AbsoluteFilePaths)
		{
			bAnyOpened |= Accessor.OpenFileAtLine(File, 1);
		}
		break;
	}
	case ECustomHLSLOpenMode::SystemDefault:
		for (const FString& File : AbsoluteFilePaths)
		{
			FPlatformProcess::LaunchFileInDefaultExternalApplication(*File);
			bAnyOpened = true;
		}
		break;
	case ECustomHLSLOpenMode::CustomCommand:
	{
		const FString& Executable = Settings->CustomEditorPath.FilePath;
		if (Executable.IsEmpty())
		{
			UE_LOGF(LogCustomHLSLTools, Warning, "OpenMode is CustomCommand but CustomEditorPath is empty.");
			break;
		}
		for (const FString& File : AbsoluteFilePaths)
		{
			const FString Arguments = Settings->CustomEditorArguments.Replace(TEXT("{File}"), *File);
			FProcHandle Proc = FPlatformProcess::CreateProc(*Executable, *Arguments, true, false, false, nullptr, 0, nullptr, nullptr);
			if (Proc.IsValid())
			{
				FPlatformProcess::CloseProc(Proc);
				bAnyOpened = true;
			}
			else
			{
				UE_LOGF(LogCustomHLSLTools, Warning, "Failed to launch '%ls %ls'.", *Executable, *Arguments);
			}
		}
		break;
	}
	}

	return bAnyOpened;
}

FString GetProjectShaderDirectory()
{
	FString Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
	FPaths::NormalizeDirectoryName(Directory);
	return Directory;
}

bool EnsureProjectShaderDirectory(FText& OutError)
{
	const FString Directory = GetProjectShaderDirectory();

	bool bCreated = false;
	if (!IFileManager::Get().DirectoryExists(*Directory))
	{
		if (!IFileManager::Get().MakeDirectory(*Directory, true))
		{
			OutError = FText::Format(LOCTEXT("CannotCreateDirectory", "Failed to create directory: {0}"), FText::FromString(Directory));
			return false;
		}
		bCreated = true;
	}

	// The engine only maps /Project at startup if the folder existed then, so add the mapping ourselves.
	if (!AllShaderSourceDirectoryMappings().Contains(TEXT("/Project")))
	{
		AddShaderSourceDirectoryMapping(TEXT("/Project"), Directory);
	}

	if (bCreated)
	{
		OnShaderDirectoryCreated().Broadcast();
	}
	return true;
}

FSimpleMulticastDelegate& OnShaderDirectoryCreated()
{
	static FSimpleMulticastDelegate Delegate;
	return Delegate;
}

FOnShaderFilesChanged& OnShaderFilesChanged()
{
	static FOnShaderFilesChanged Delegate;
	return Delegate;
}

bool GetProjectShaderRelativeName(const FString& VirtualPath, FString& OutName)
{
	const FString Prefix = TEXT("/Project/");
	if (!VirtualPath.StartsWith(Prefix, ESearchCase::IgnoreCase) || !VirtualPath.EndsWith(TEXT(".ush"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	OutName = VirtualPath.Mid(Prefix.Len(), VirtualPath.Len() - Prefix.Len() - 4);
	return !OutName.IsEmpty();
}

bool NormalizeShaderRelativeName(const FString& RelativeName, FString& OutName, FText& OutError)
{
	FString Name = RelativeName.TrimStartAndEnd().Replace(TEXT("\\"), TEXT("/"));
	if (Name.EndsWith(TEXT(".ush"), ESearchCase::IgnoreCase))
	{
		Name.LeftChopInline(4);
	}

	TArray<FString> Parts;
	Name.ParseIntoArray(Parts, TEXT("/"), true);
	if (Parts.IsEmpty())
	{
		OutError = LOCTEXT("EmptyName", "Enter a file name such as MyFunc or Sub/MyFunc.");
		return false;
	}
	for (const FString& Part : Parts)
	{
		if (Part == TEXT("..") || Part == TEXT(".") || Part.Contains(TEXT(":")))
		{
			OutError = LOCTEXT("InvalidName", "The file name must be a relative path inside <Project>/Shaders.");
			return false;
		}
	}

	OutName = FString::Join(Parts, TEXT("/"));
	return true;
}

FString ToHlslIdentifier(const FString& Name)
{
	FString Result;
	for (const TCHAR Char : Name)
	{
		Result.AppendChar((FChar::IsAlnum(Char) || Char == TEXT('_')) ? Char : TEXT('_'));
	}
	if (Result.IsEmpty() || FChar::IsDigit(Result[0]))
	{
		Result.InsertAt(0, TEXT('_'));
	}
	return Result;
}

FString ReplaceHlslIdentifier(const FString& Source, const FString& OldName, const FString& NewName)
{
	if (OldName.IsEmpty() || OldName == NewName)
	{
		return Source;
	}

	FString Result;
	int32 Index = 0;
	while (Index < Source.Len())
	{
		const int32 Found = Source.Find(OldName, ESearchCase::CaseSensitive, ESearchDir::FromStart, Index);
		if (Found == INDEX_NONE)
		{
			break;
		}

		const int32 End = Found + OldName.Len();
		const bool bStartsWord = Found == 0 || !(FChar::IsAlnum(Source[Found - 1]) || Source[Found - 1] == TEXT('_'));
		const bool bEndsWord = End >= Source.Len() || !(FChar::IsAlnum(Source[End]) || Source[End] == TEXT('_'));

		Result.AppendChars(*Source + Index, Found - Index);
		Result.Append(bStartsWord && bEndsWord ? NewName : OldName);
		Index = End;
	}
	Result.AppendChars(*Source + Index, Source.Len() - Index);
	return Result;
}

bool CreateProjectShaderFile(const FString& RelativeName, const FString& Source, FString& OutVirtualPath, FText& OutError)
{
	FString Name;
	if (!NormalizeShaderRelativeName(RelativeName, Name, OutError))
	{
		return false;
	}

	const FString FilePath = FPaths::Combine(GetProjectShaderDirectory(), Name + TEXT(".ush"));
	if (FPaths::FileExists(FilePath))
	{
		OutError = FText::Format(LOCTEXT("AlreadyExists", "File already exists: {0}"), FText::FromString(FilePath));
		return false;
	}
	if (!EnsureProjectShaderDirectory(OutError))
	{
		return false;
	}

	if (!FFileHelper::SaveStringToFile(Source, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FText::Format(LOCTEXT("WriteFailed", "Failed to write file: {0}"), FText::FromString(FilePath));
		return false;
	}
	FlushShaderFileCache();

	OutVirtualPath = FString::Printf(TEXT("/Project/%s.ush"), *Name);
	return true;
}

bool RenameProjectShaderFile(const FString& VirtualPath, const FString& NewRelativeName, FString& OutNewVirtualPath, FString& OutOldFunction, FString& OutNewFunction, FText& OutError)
{
	FString OldName;
	if (!GetProjectShaderRelativeName(VirtualPath, OldName))
	{
		OutError = LOCTEXT("RenameProjectOnly", "Only files in <Project>/Shaders (/Project/...) can be renamed here.");
		return false;
	}

	FString NewName;
	if (!NormalizeShaderRelativeName(NewRelativeName, NewName, OutError))
	{
		return false;
	}

	OutNewVirtualPath = VirtualPath;
	OutOldFunction = ToHlslIdentifier(FPaths::GetBaseFilename(OldName));
	OutNewFunction = OutOldFunction;
	if (NewName == OldName)
	{
		return true;
	}

	const FString OldFile = ResolveVirtualShaderPath(VirtualPath, OutError);
	if (OldFile.IsEmpty())
	{
		return false;
	}

	const FString NewFile = FPaths::Combine(GetProjectShaderDirectory(), NewName + TEXT(".ush"));
	if (FPaths::FileExists(NewFile) && !OldFile.Equals(NewFile, ESearchCase::IgnoreCase))
	{
		OutError = FText::Format(LOCTEXT("RenameTargetExists", "File already exists: {0}"), FText::FromString(NewFile));
		return false;
	}
	if (!EnsureProjectShaderDirectory(OutError))
	{
		return false;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(NewFile), true);
	if (!IFileManager::Get().Move(*NewFile, *OldFile, false))
	{
		OutError = FText::Format(LOCTEXT("RenameFailed", "Failed to rename the file to: {0}"), FText::FromString(NewFile));
		return false;
	}

	// Keep the function name in sync with the file name, which is what the node setup looks for.
	OutNewFunction = ToHlslIdentifier(FPaths::GetBaseFilename(NewName));
	FString Source;
	if (OutOldFunction != OutNewFunction && FFileHelper::LoadFileToString(Source, *NewFile))
	{
		FFileHelper::SaveStringToFile(ReplaceHlslIdentifier(Source, OutOldFunction, OutNewFunction), *NewFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	FlushShaderFileCache();

	OutNewVirtualPath = FString::Printf(TEXT("/Project/%s.ush"), *NewName);
	return true;
}

void ShowNotification(const FText& Message, bool bSuccess)
{
	FNotificationInfo Info(Message);
	Info.ExpireDuration = 4.0f;
	Info.bUseLargeFont = false;
	TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
	if (Item.IsValid())
	{
		Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	}
}

}

#undef LOCTEXT_NAMESPACE
