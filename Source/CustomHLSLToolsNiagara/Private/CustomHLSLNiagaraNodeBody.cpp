#include "CustomHLSLNiagaraNodeBody.h"

#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraPins.h"
#include "CustomHLSLShaderParser.h"
#include "CustomHLSLShaderUtils.h"
#include "EdGraph/EdGraph.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	const TCHAR* const SourceMarker = TEXT("// CustomHLSLTools: Niagara node body");
	const TCHAR* const SyncedPrefix = TEXT("// CustomHLSLTools: synced from ");
	const TCHAR* const SyncedSuffix = TEXT(" (do not edit)");
	const TCHAR* const PinsPrefix = TEXT("// CustomHLSLTools: pins ");

	/** The namespaces of Niagara variables. A body that uses one needs the Parameter Map pins. */
	const TCHAR* const NiagaraNamespaces[] =
	{
		TEXT("Particles"), TEXT("Emitter"), TEXT("System"), TEXT("Engine"), TEXT("Module"), TEXT("User"), TEXT("Transient"), TEXT("Local"),
	};

	bool IsIdentifierChar(TCHAR Char)
	{
		return FChar::IsAlnum(Char) || Char == TEXT('_');
	}

	/** Replaces comments and string literals with spaces, keeping the line breaks, so that the code can be searched without being fooled by them. */
	FString BlankCommentsAndStrings(const FString& Source)
	{
		FString Result = Source;
		const int32 Length = Source.Len();
		for (int32 Index = 0; Index < Length; ++Index)
		{
			const TCHAR Char = Source[Index];
			const TCHAR Next = Index + 1 < Length ? Source[Index + 1] : TEXT('\0');
			if (Char == TEXT('/') && Next == TEXT('/'))
			{
				for (; Index < Length && Source[Index] != TEXT('\n'); ++Index)
				{
					Result[Index] = TEXT(' ');
				}
			}
			else if (Char == TEXT('/') && Next == TEXT('*'))
			{
				for (; Index < Length && !(Source[Index] == TEXT('*') && Index + 1 < Length && Source[Index + 1] == TEXT('/')); ++Index)
				{
					if (Source[Index] != TEXT('\n'))
					{
						Result[Index] = TEXT(' ');
					}
				}
				if (Index < Length)
				{
					Result[Index] = TEXT(' ');
					if (Index + 1 < Length)
					{
						Result[Index + 1] = TEXT(' ');
					}
					++Index;
				}
			}
			else if (Char == TEXT('"'))
			{
				Result[Index] = TEXT(' ');
				for (++Index; Index < Length && Source[Index] != TEXT('"') && Source[Index] != TEXT('\n'); ++Index)
				{
					if (Source[Index] == TEXT('\\') && Index + 1 < Length)
					{
						Result[Index++] = TEXT(' ');
					}
					Result[Index] = TEXT(' ');
				}
				if (Index < Length && Source[Index] == TEXT('"'))
				{
					Result[Index] = TEXT(' ');
				}
			}
		}
		return Result;
	}

	/** Finds the body of the function, without the braces. OutBraceLine is the 1-based line of the opening brace. */
	bool FindFunctionBody(const FString& Source, const FString& FunctionName, FString& OutBody, int32& OutBraceLine, FText& OutError)
	{
		const FString Code = BlankCommentsAndStrings(Source);
		const int32 Length = Code.Len();

		int32 Search = 0;
		int32 Open = INDEX_NONE;
		while (Open == INDEX_NONE)
		{
			const int32 NamePos = Code.Find(FunctionName, ESearchCase::CaseSensitive, ESearchDir::FromStart, Search);
			if (NamePos == INDEX_NONE)
			{
				break;
			}
			Search = NamePos + 1;

			const int32 NameEnd = NamePos + FunctionName.Len();
			if ((NamePos > 0 && IsIdentifierChar(Code[NamePos - 1])) || (NameEnd < Length && IsIdentifierChar(Code[NameEnd])))
			{
				continue;
			}

			// The name must be followed by an argument list and then by the body, not by a semicolon.
			int32 Cursor = NameEnd;
			while (Cursor < Length && FChar::IsWhitespace(Code[Cursor]))
			{
				++Cursor;
			}
			if (Cursor >= Length || Code[Cursor] != TEXT('('))
			{
				continue;
			}
			int32 Depth = 0;
			for (; Cursor < Length; ++Cursor)
			{
				Depth += Code[Cursor] == TEXT('(') ? 1 : Code[Cursor] == TEXT(')') ? -1 : 0;
				if (Depth == 0)
				{
					break;
				}
			}
			for (++Cursor; Cursor < Length && FChar::IsWhitespace(Code[Cursor]); ++Cursor)
			{
			}
			if (Cursor < Length && Code[Cursor] == TEXT('{'))
			{
				Open = Cursor;
			}
		}

		int32 Close = INDEX_NONE;
		int32 Depth = 0;
		for (int32 Index = Open; Open != INDEX_NONE && Index < Length; ++Index)
		{
			Depth += Code[Index] == TEXT('{') ? 1 : Code[Index] == TEXT('}') ? -1 : 0;
			if (Depth == 0)
			{
				Close = Index;
				break;
			}
		}
		if (Open == INDEX_NONE || Close == INDEX_NONE)
		{
			OutError = FText::Format(LOCTEXT("NoBody", "Could not find the body of the function '{0}' in the file."), FText::FromString(FunctionName));
			return false;
		}

		OutBody = Source.Mid(Open + 1, Close - Open - 1).Replace(TEXT("\r\n"), TEXT("\n"));
		OutBraceLine = 1;
		for (int32 Index = 0; Index < Open; ++Index)
		{
			OutBraceLine += Source[Index] == TEXT('\n') ? 1 : 0;
		}
		return true;
	}

	/** True if the code names a variable in one of the Niagara namespaces, such as Particles.Velocity. */
	bool UsesNiagaraVariable(const FString& Body)
	{
		const FString Code = BlankCommentsAndStrings(Body);
		for (const TCHAR* Namespace : NiagaraNamespaces)
		{
			const FString Prefix = FString(Namespace) + TEXT(".");
			int32 Search = 0;
			for (int32 Found = Code.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, Search); Found != INDEX_NONE;
				Found = Code.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, Search))
			{
				if (Found == 0 || !IsIdentifierChar(Code[Found - 1]))
				{
					return true;
				}
				Search = Found + 1;
			}
		}
		return false;
	}

	FString PinKey(const FName& Name, EEdGraphPinDirection Direction)
	{
		return FString::Printf(TEXT("%s:%s"), Direction == EGPD_Input ? TEXT("In") : TEXT("Out"), *Name.ToString());
	}

	/** Reads the pins an earlier sync created from the node's code. */
	TSet<FString> GetManagedPinKeys(const UObject* Node)
	{
		TSet<FString> Keys;
		TArray<FString> Lines;
		CustomHLSLNiagara::GetCustomHlsl(Node).ParseIntoArrayLines(Lines, false);
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(PinsPrefix))
			{
				TArray<FString> Parts;
				Line.Mid(FCString::Strlen(PinsPrefix)).TrimStartAndEnd().ParseIntoArray(Parts, TEXT(","), true);
				Keys.Append(Parts);
				break;
			}
		}
		return Keys;
	}

	/** Pins from the arguments of the function. */
	bool BuildPinSpecs(const CustomHLSLTools::FParsedShaderFunction& Function, TArray<CustomHLSLNiagara::FPinSpec>& OutPins, FText& OutError)
	{
		using namespace CustomHLSLTools;

		if (Function.ReturnType != TEXT("void"))
		{
			OutError = FText::Format(LOCTEXT("ReturnsValue", "The function '{0}' must return void. Use out arguments for the outputs."), FText::FromString(Function.Name));
			return false;
		}

		for (const FShaderFunctionParameter& Parameter : Function.Parameters)
		{
			CustomHLSLNiagara::FPinSpec Pin;
			Pin.Name = *Parameter.Name;
			if (Parameter.Qualifier == EShaderParameterQualifier::InOut)
			{
				OutError = FText::Format(LOCTEXT("InOutArgument", "'{0}' is an inout argument, which a pin cannot represent. Split it into an in and an out argument, or read and write the Niagara variable directly in the body."), FText::FromString(Parameter.Name));
				return false;
			}
			if (!CustomHLSLNiagara::TryGetNiagaraType(Parameter.Type, Pin.Type))
			{
				OutError = FText::Format(LOCTEXT("UnsupportedArgument", "The argument '{0}' has the type '{1}' (supported: float, float2, float3, float4, int, bool). Add other pins, such as data interfaces, to the node by hand."), FText::FromString(Parameter.Name), FText::FromString(Parameter.Type));
				return false;
			}
			Pin.Direction = Parameter.Qualifier == EShaderParameterQualifier::Out ? EGPD_Output : EGPD_Input;
			OutPins.Add(Pin);
		}
		return true;
	}
}

namespace CustomHLSLNiagara
{

bool IsNodeBodySource(const FString& Source)
{
	return Source.Contains(SourceMarker, ESearchCase::CaseSensitive);
}

FString GetSyncedSourcePath(const UObject* Node)
{
	const FString Code = GetCustomHlsl(Node);
	if (!Code.StartsWith(SyncedPrefix))
	{
		return FString();
	}

	int32 LineEnd = INDEX_NONE;
	FString Line = Code.FindChar(TEXT('\n'), LineEnd) ? Code.Left(LineEnd) : Code;
	Line.TrimEndInline();
	if (!Line.EndsWith(SyncedSuffix))
	{
		return FString();
	}

	const int32 PrefixLength = FCString::Strlen(SyncedPrefix);
	return Line.Mid(PrefixLength, Line.Len() - PrefixLength - FCString::Strlen(SyncedSuffix));
}

bool CreateNodeBodyFile(UObject* Node, const FString& RelativeName, FText& OutError)
{
	UNiagaraNodeFunctionCall* FunctionNode = Cast<UNiagaraNodeFunctionCall>(Node);
	if (!FunctionNode || !Cast<UNiagaraNodeCustomHlsl>(Node) || Cast<UNiagaraNodeCustomHlsl>(Node)->ScriptUsage == ENiagaraScriptUsage::DynamicInput)
	{
		OutError = LOCTEXT("CreateBodyUnsupported", "A shader file can only be created for a Custom Hlsl node that is not a dynamic input expression.");
		return false;
	}

	FString Name;
	if (!CustomHLSLTools::NormalizeShaderRelativeName(RelativeName, Name, OutError))
	{
		return false;
	}

	// Pins that cannot be written as an argument, such as data interfaces, are not part of the signature and stay on the node.
	TArray<FPinArgument> Arguments;
	if (!CollectPinArguments(*FunctionNode, true, Arguments, OutError))
	{
		return false;
	}

	TArray<FString> Parameters;
	FString Body;
	for (const FPinArgument& Argument : Arguments)
	{
		Parameters.Add(FString::Printf(TEXT("%s%s %s"), Argument.bOut ? TEXT("out ") : TEXT(""), *Argument.Type, *Argument.Name));
		if (Argument.bOut)
		{
			Body += FString::Printf(TEXT("\t%s = (%s)0;\n"), *Argument.Name, *Argument.Type);
		}
	}

	const FString Source = FString::Printf(
		TEXT("%s\n// The body is copied into the Custom Hlsl node whenever this file is saved. The arguments are the node's pins.\n// Niagara variables (Particles.Velocity, Engine.DeltaTime, ...) and data interface pins can be used as they are in the node.\nvoid %s(%s)\n{\n%s}\n"),
		SourceMarker, *CustomHLSLTools::ToHlslIdentifier(FPaths::GetBaseFilename(Name)), *FString::Join(Parameters, TEXT(", ")), *Body);

	FString VirtualPath;
	if (!CustomHLSLTools::CreateProjectShaderFile(Name, Source, VirtualPath, OutError))
	{
		return false;
	}
	return SyncNodeBody(Node, VirtualPath, OutError);
}

bool SyncNodeBody(UObject* Node, const FString& VirtualPath, FText& OutError)
{
	UNiagaraNodeFunctionCall* FunctionNode = Cast<UNiagaraNodeFunctionCall>(Node);
	const UNiagaraNodeCustomHlsl* CustomHlsl = Cast<UNiagaraNodeCustomHlsl>(Node);
	if (!FunctionNode || !CustomHlsl || CustomHlsl->ScriptUsage == ENiagaraScriptUsage::DynamicInput)
	{
		OutError = LOCTEXT("SyncUnsupported", "A shader file can only be used with a Custom Hlsl node that is not a dynamic input expression.");
		return false;
	}

	// Everything is checked before the node is touched, so a failure leaves it as it was.
	const FString File = CustomHLSLTools::ResolveVirtualShaderPath(VirtualPath, OutError);
	if (File.IsEmpty())
	{
		return false;
	}

	FString Source;
	if (!FFileHelper::LoadFileToString(Source, *File))
	{
		OutError = FText::Format(LOCTEXT("ReadFailed", "Failed to read file: {0}"), FText::FromString(File));
		return false;
	}
	if (!IsNodeBodySource(Source))
	{
		OutError = FText::Format(LOCTEXT("NotBodyFile", "The file does not contain the comment '{0}'."), FText::FromString(SourceMarker));
		return false;
	}

	CustomHLSLTools::FParsedShaderFunction Function;
	TArray<FPinSpec> Pins;
	FString Body;
	int32 BraceLine = 0;
	if (!CustomHLSLTools::ParseShaderFunction(Source, FPaths::GetBaseFilename(File), Function, OutError)
		|| !BuildPinSpecs(Function, Pins, OutError)
		|| !FindFunctionBody(Source, Function.Name, Body, BraceLine, OutError))
	{
		return false;
	}

	// Only the pins an earlier sync created are removed when they leave the signature.
	const TSet<FString> ManagedPins = GetManagedPinKeys(Node);
	ApplyPins(*FunctionNode, Pins, UsesNiagaraVariable(Body), [&ManagedPins](const UEdGraphPin& Pin)
	{
		return ManagedPins.Contains(PinKey(Pin.PinName, Pin.Direction));
	});

	TArray<FString> PinKeys;
	for (const FPinSpec& Pin : Pins)
	{
		PinKeys.Add(PinKey(Pin.Name, Pin.Direction));
	}

	// "#line 0" makes the next line report as line 1, so the line before the body's first line gives the file's own numbering.
	const FString Code = FString::Printf(TEXT("%s%s%s\n%s%s\n#line %d \"%s\"\n%s"),
		SyncedPrefix, *VirtualPath, SyncedSuffix, PinsPrefix, *FString::Join(PinKeys, TEXT(",")), BraceLine - 1, *VirtualPath, *Body);
	SetCustomHlsl(Node, Code);

	// The file is the code of the node, so it must not be included as well.
	TArray<FString> Includes = GetVirtualIncludePaths(Node);
	if (Includes.Remove(VirtualPath) > 0)
	{
		SetVirtualIncludePaths(Node, Includes);
	}

	if (UEdGraph* Graph = FunctionNode->GetGraph())
	{
		Graph->NotifyGraphChanged();
	}
	return true;
}

}

#undef LOCTEXT_NAMESPACE
