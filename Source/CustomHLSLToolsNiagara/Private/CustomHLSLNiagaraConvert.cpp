#include "CustomHLSLNiagaraConvert.h"

#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraInline.h"
#include "CustomHLSLNiagaraPins.h"
#include "CustomHLSLNiagaraSetup.h"
#include "CustomHLSLNiagaraSource.h"
#include "CustomHLSLShaderParser.h"
#include "CustomHLSLShaderUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraConstants.h"
#include "NiagaraTypes.h"
#include "ShaderCore.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	/** A use of a Niagara variable in a body. */
	struct FVariableUse
	{
		/** Where the variable name starts in the body, and how long it is, without a swizzle after it. */
		int32 Start = 0;
		int32 Length = 0;
		FString Variable;
		FString HlslType;
		bool bWritten = false;
	};

	bool IsWriteAfter(const FString& Code, int32 Position)
	{
		const int32 Length = Code.Len();
		while (Position < Length && FChar::IsWhitespace(Code[Position]))
		{
			++Position;
		}
		if (Position >= Length)
		{
			return false;
		}

		const TCHAR Char = Code[Position];
		const TCHAR Next = Position + 1 < Length ? Code[Position + 1] : TEXT('\0');
		return (Char == TEXT('=') && Next != TEXT('='))
			|| (FCString::Strchr(TEXT("+-*/%&|^"), Char) && Next == TEXT('='))
			|| (Char == TEXT('+') && Next == TEXT('+'))
			|| (Char == TEXT('-') && Next == TEXT('-'));
	}

	bool IsIncrementBefore(const FString& Code, int32 Position)
	{
		while (Position > 0 && FChar::IsWhitespace(Code[Position - 1]))
		{
			--Position;
		}
		return Position >= 2 && ((Code[Position - 1] == TEXT('+') && Code[Position - 2] == TEXT('+')) || (Code[Position - 1] == TEXT('-') && Code[Position - 2] == TEXT('-')));
	}

	/** Finds the Niagara variables a body uses, with the type Niagara knows them by. A swizzle after a variable stays out of the name. */
	bool CollectVariableUses(const FString& Body, TArray<FVariableUse>& OutUses, FText& OutError)
	{
		const FString Code = CustomHLSLNiagara::BlankCommentsAndStrings(Body);
		const int32 Length = Code.Len();

		int32 Index = 0;
		while (Index < Length)
		{
			const bool bStartsWord = CustomHLSLNiagara::IsIdentifierChar(Code[Index]) && (Index == 0 || (!CustomHLSLNiagara::IsIdentifierChar(Code[Index - 1]) && Code[Index - 1] != TEXT('.')));
			if (!bStartsWord)
			{
				++Index;
				continue;
			}

			int32 End = Index;
			while (End < Length && (CustomHLSLNiagara::IsIdentifierChar(Code[End]) || (Code[End] == TEXT('.') && End + 1 < Length && CustomHLSLNiagara::IsIdentifierChar(Code[End + 1]))))
			{
				++End;
			}

			TArray<FString> Parts;
			Code.Mid(Index, End - Index).ParseIntoArray(Parts, TEXT("."), true);
			if (Parts.Num() < 2 || !CustomHLSLNiagara::IsNiagaraNamespace(Parts[0]))
			{
				Index = End;
				continue;
			}

			// The longest start of the chain that Niagara knows is the variable; the rest is a swizzle or a member.
			const FNiagaraVariable* Known = nullptr;
			FString Name;
			for (int32 Count = Parts.Num(); Count >= 2 && !Known; --Count)
			{
				Name = FString::Join(TArrayView<const FString>(Parts).Left(Count), TEXT("."));
				Known = FNiagaraConstants::GetKnownConstant(*Name, false);
			}
			if (!Known)
			{
				OutError = FText::Format(LOCTEXT("UnknownVariable", "Niagara does not know the type of '{0}', so it cannot be made an argument."), FText::FromString(Code.Mid(Index, End - Index)));
				return false;
			}

			FVariableUse Use;
			Use.Start = Index;
			Use.Length = Name.Len();
			Use.Variable = Name;
			if (!CustomHLSLNiagara::TryGetHlslType(Known->GetType(), Use.HlslType))
			{
				OutError = FText::Format(LOCTEXT("UnsupportedVariableType", "'{0}' has the type '{1}', which cannot be an argument."), FText::FromString(Name), Known->GetType().GetNameText());
				return false;
			}
			Use.bWritten = IsWriteAfter(Code, End) || IsIncrementBefore(Code, Index);
			OutUses.Add(Use);
			Index = End;
		}
		return true;
	}

	FString PinDeclaration(const CustomHLSLTools::FShaderFunctionParameter& Parameter)
	{
		const TCHAR* Qualifier = Parameter.Qualifier == CustomHLSLTools::EShaderParameterQualifier::Out ? TEXT("out ")
			: Parameter.Qualifier == CustomHLSLTools::EShaderParameterQualifier::InOut ? TEXT("inout ") : TEXT("");
		return FString::Printf(TEXT("%s%s %s"), Qualifier, *Parameter.Type, *Parameter.Name);
	}

	/** The file read for a conversion. Line breaks are made LF, and written back as they were. */
	struct FShaderFile
	{
		FString Path;
		FString Original;
		FString Source;
		bool bCrLf = false;

		bool Load(const FString& VirtualPath, FText& OutError)
		{
			Path = CustomHLSLTools::ResolveVirtualShaderPath(VirtualPath, OutError);
			if (Path.IsEmpty())
			{
				return false;
			}
			if (!FFileHelper::LoadFileToString(Original, *Path))
			{
				OutError = FText::Format(LOCTEXT("ReadFailed", "Failed to read file: {0}"), FText::FromString(Path));
				return false;
			}

			bCrLf = Original.Contains(TEXT("\r\n"));
			Source = Original.Replace(TEXT("\r\n"), TEXT("\n"));
			return true;
		}

		bool Write(const FString& NewSource, FText& OutError) const
		{
			FString Text = bCrLf ? NewSource.Replace(TEXT("\n"), TEXT("\r\n")) : NewSource;
			if (!FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				OutError = FText::Format(LOCTEXT("WriteFailed", "Failed to write file: {0}"), FText::FromString(Path));
				return false;
			}
			FlushShaderFileCache();
			return true;
		}

		void Restore() const
		{
			FFileHelper::SaveStringToFile(Original, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			FlushShaderFileCache();
		}
	};

	/** The part of a source before and after the function, which must hold nothing but comments and #pragma once. */
	bool SplitAroundFunction(const FString& Source, const CustomHLSLNiagara::FFunctionSpan& Span, FString& OutBefore, FString& OutAfter, FText& OutError)
	{
		OutBefore = Source.Left(Span.Start);
		OutAfter = Source.Mid(Span.Close + 1);

		FString Rest = CustomHLSLNiagara::BlankCommentsAndStrings(OutBefore + OutAfter);
		Rest.ReplaceInline(TEXT("#pragma once"), TEXT(""), ESearchCase::CaseSensitive);
		if (!Rest.TrimStartAndEnd().IsEmpty())
		{
			OutError = LOCTEXT("OtherContent", "The file has other content than the function and comments, such as #include or helper functions, which cannot be converted.");
			return false;
		}
		return true;
	}

	/** Removes the "#pragma once" lines. */
	FString RemovePragmaOnce(FString Text)
	{
		Text.ReplaceInline(TEXT("#pragma once\n"), TEXT(""), ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("#pragma once"), TEXT(""), ESearchCase::CaseSensitive);
		return Text;
	}
}

namespace CustomHLSLNiagara
{

EShaderFileType GetShaderFileType(const UObject* Node, const FString& VirtualPath)
{
	return GetSyncedSourcePath(Node) == VirtualPath ? EShaderFileType::Inline : EShaderFileType::Function;
}

bool ConvertToFunction(UObject* Node, const FString& VirtualPath, FText& OutError)
{
	if (!SupportsShaderFiles(Node))
	{
		OutError = LOCTEXT("ConvertUnsupported", "A shader file can only be converted for a Custom Hlsl node that is not a dynamic input expression.");
		return false;
	}

	FShaderFile File;
	if (!File.Load(VirtualPath, OutError))
	{
		return false;
	}
	if (!IsInlineSource(File.Source))
	{
		OutError = LOCTEXT("NotInline", "The file is not an inline file.");
		return false;
	}

	CustomHLSLTools::FParsedShaderFunction Function;
	FFunctionSpan Span;
	FString Before;
	FString After;
	if (!CustomHLSLTools::ParseShaderFunction(File.Source, FPaths::GetBaseFilename(File.Path), Function, OutError)
		|| !FindFunctionSpan(File.Source, Function.Name, Span, OutError)
		|| !SplitAroundFunction(File.Source, Span, Before, After, OutError))
	{
		return false;
	}

	FString Body = File.Source.Mid(Span.Open + 1, Span.Close - Span.Open - 1);
	TArray<FVariableUse> Uses;
	if (!CollectVariableUses(Body, Uses, OutError))
	{
		return false;
	}

	// Each variable becomes one argument, inout if the body writes it anywhere.
	TArray<FString> Variables;
	TMap<FString, FVariableUse> ByVariable;
	for (const FVariableUse& Use : Uses)
	{
		FVariableUse& Merged = ByVariable.FindOrAdd(Use.Variable, Use);
		Merged.bWritten |= Use.bWritten;
		Variables.AddUnique(Use.Variable);
	}

	TArray<FString> Parameters;
	for (const CustomHLSLTools::FShaderFunctionParameter& Parameter : Function.Parameters)
	{
		Parameters.Add(PinDeclaration(Parameter));
	}
	for (const FString& Variable : Variables)
	{
		const FVariableUse& Use = ByVariable[Variable];
		Parameters.Add(FString::Printf(TEXT("%s%s %s"), Use.bWritten ? TEXT("inout ") : TEXT(""), *Use.HlslType, *GetBoundParameterName(Variable)));
	}

	for (int32 Index = Uses.Num() - 1; Index >= 0; --Index)
	{
		const FVariableUse& Use = Uses[Index];
		Body = Body.Left(Use.Start) + GetBoundParameterName(Use.Variable) + Body.Mid(Use.Start + Use.Length);
	}

	// The comments that the inline template adds do not apply to a function file.
	Before.ReplaceInline(*(FString(InlineMarker) + TEXT("\n")), TEXT(""), ESearchCase::CaseSensitive);
	Before.ReplaceInline(*(FString(LegacyInlineMarker) + TEXT("\n")), TEXT(""), ESearchCase::CaseSensitive);
	Before.ReplaceInline(InlineHelp, TEXT(""), ESearchCase::CaseSensitive);
	Before = RemovePragmaOnce(Before).TrimStart();

	const FString NewSource = FString::Printf(TEXT("%s\n#pragma once\n\n%svoid %s(%s)\n{%s}%s"), CustomHLSLTools::NiagaraFunctionMarker, *Before, *Function.Name, *FString::Join(Parameters, TEXT(", ")), *Body, *After);
	if (!File.Write(NewSource, OutError))
	{
		return false;
	}

	if (!SetUpFromShaderFile(Node, VirtualPath, FString(), OutError))
	{
		File.Restore();
		return false;
	}
	return true;
}

bool ConvertToInline(UObject* Node, const FString& VirtualPath, FText& OutError)
{
	if (!SupportsShaderFiles(Node))
	{
		OutError = LOCTEXT("ConvertUnsupportedBody", "A shader file can only be converted for a Custom Hlsl node that is not a dynamic input expression.");
		return false;
	}

	FShaderFile File;
	if (!File.Load(VirtualPath, OutError))
	{
		return false;
	}
	if (IsInlineSource(File.Source))
	{
		OutError = LOCTEXT("AlreadyInline", "The file is already an inline file.");
		return false;
	}

	CustomHLSLTools::FParsedShaderFunction Function;
	FFunctionSpan Span;
	FString Before;
	FString After;
	if (!CustomHLSLTools::ParseShaderFunction(File.Source, FPaths::GetBaseFilename(File.Path), Function, OutError)
		|| !FindFunctionSpan(File.Source, Function.Name, Span, OutError)
		|| CountFunctionDefinitions(File.Source) != 1
		|| !SplitAroundFunction(File.Source, Span, Before, After, OutError))
	{
		if (OutError.IsEmpty())
		{
			OutError = LOCTEXT("SeveralFunctions", "The file has more than one function, which an inline file cannot hold.");
		}
		return false;
	}

	FString Body = File.Source.Mid(Span.Open + 1, Span.Close - Span.Open - 1);

	// A return value becomes the out argument Result. Only a single return at the end can be written as an assignment.
	TArray<FString> Parameters;
	TSet<FString> UsedNames;
	TArray<TPair<FString, FString>> Bindings;
	for (const CustomHLSLTools::FShaderFunctionParameter& Parameter : Function.Parameters)
	{
		UsedNames.Add(Parameter.Name);

		FString Variable;
		if (TryGetBoundVariable(Parameter.Name, Variable))
		{
			Bindings.Emplace(Parameter.Name, Variable);
			continue;
		}

		FNiagaraTypeDefinition Type;
		if (Parameter.Qualifier == CustomHLSLTools::EShaderParameterQualifier::InOut)
		{
			OutError = FText::Format(LOCTEXT("InOutParameter", "'{0}' is an inout argument, which a pin cannot represent. Name it after a Niagara variable, or split it into in and out arguments."), FText::FromString(Parameter.Name));
			return false;
		}
		if (!TryGetNiagaraType(Parameter.Type, Type))
		{
			OutError = FText::Format(LOCTEXT("UnsupportedParameter", "The argument '{0}' has the type '{1}' (supported: float, float2, float3, float4, int, bool)."), FText::FromString(Parameter.Name), FText::FromString(Parameter.Type));
			return false;
		}
		Parameters.Add(PinDeclaration(Parameter));
	}

	if (Function.ReturnType != TEXT("void"))
	{
		FNiagaraTypeDefinition Type;
		if (!TryGetNiagaraType(Function.ReturnType, Type))
		{
			OutError = FText::Format(LOCTEXT("UnsupportedReturn", "The return type '{0}' is not supported (supported: void, float, float2, float3, float4, int, bool)."), FText::FromString(Function.ReturnType));
			return false;
		}

		FString ResultName = TEXT("Result");
		while (UsedNames.Contains(ResultName))
		{
			ResultName += TEXT("_");
		}

		const FString Code = BlankCommentsAndStrings(Body);
		TArray<int32> Returns;
		for (int32 Found = Code.Find(TEXT("return"), ESearchCase::CaseSensitive); Found != INDEX_NONE; Found = Code.Find(TEXT("return"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Found + 1))
		{
			const bool bWord = (Found == 0 || !IsIdentifierChar(Code[Found - 1])) && (Found + 6 >= Code.Len() || !IsIdentifierChar(Code[Found + 6]));
			if (bWord)
			{
				Returns.Add(Found);
			}
		}

		int32 Semicolon = INDEX_NONE;
		if (Returns.Num() == 1)
		{
			int32 Depth = 0;
			for (int32 Index = Returns[0]; Index < Code.Len(); ++Index)
			{
				Depth += Code[Index] == TEXT('(') ? 1 : Code[Index] == TEXT(')') ? -1 : 0;
				if (Code[Index] == TEXT(';') && Depth == 0)
				{
					Semicolon = Index;
					break;
				}
			}
		}
		if (Returns.Num() != 1 || Semicolon == INDEX_NONE || !Code.Mid(Semicolon + 1).TrimStartAndEnd().IsEmpty())
		{
			OutError = LOCTEXT("ReturnPlacement", "A function that returns a value can only be converted if it has a single return, as its last statement.");
			return false;
		}

		const FString Expression = Body.Mid(Returns[0] + 6, Semicolon - Returns[0] - 6).TrimStartAndEnd();
		Body = Body.Left(Returns[0]) + ResultName + TEXT(" = ") + Expression + TEXT(";") + Body.Mid(Semicolon + 1);
		Parameters.Add(FString::Printf(TEXT("out %s %s"), *Function.ReturnType, *ResultName));
	}

	for (const TPair<FString, FString>& Binding : Bindings)
	{
		Body = CustomHLSLTools::ReplaceHlslIdentifier(Body, Binding.Key, Binding.Value);
	}

	Before.ReplaceInline(*(FString(CustomHLSLTools::NiagaraFunctionMarker) + TEXT("\n")), TEXT(""), ESearchCase::CaseSensitive);
	Before = RemovePragmaOnce(Before).TrimStartAndEnd();
	const FString NewSource = FString::Printf(TEXT("%s\n%s%s%svoid %s(%s)\n{%s}%s"),
		InlineMarker, InlineHelp, *Before, Before.IsEmpty() ? TEXT("") : TEXT("\n"), *Function.Name, *FString::Join(Parameters, TEXT(", ")), *Body, *After);
	if (!File.Write(NewSource, OutError))
	{
		return false;
	}

	if (!SyncInline(Node, VirtualPath, OutError))
	{
		File.Restore();
		return false;
	}
	return true;
}

}

#undef LOCTEXT_NAMESPACE
