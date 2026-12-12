#include "CustomHLSLNiagaraInline.h"

#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraPins.h"
#include "CustomHLSLNiagaraSource.h"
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
	const TCHAR* const SyncedPrefix = TEXT("// CustomHLSLTools: synced from ");
	const TCHAR* const SyncedSuffix = TEXT(" (do not edit)");
	const TCHAR* const PinsPrefix = TEXT("// CustomHLSLTools: pins ");

	/** Finds the body of the function, without the braces. OutBraceLine is the 1-based line of the opening brace. */
	bool FindFunctionBody(const FString& Source, const FString& FunctionName, FString& OutBody, int32& OutBraceLine, FText& OutError)
	{
		CustomHLSLNiagara::FFunctionSpan Span;
		if (!CustomHLSLNiagara::FindFunctionSpan(Source, FunctionName, Span, OutError))
		{
			return false;
		}

		OutBody = Source.Mid(Span.Open + 1, Span.Close - Span.Open - 1).Replace(TEXT("\r\n"), TEXT("\n"));
		OutBraceLine = 1;
		for (int32 Index = 0; Index < Span.Open; ++Index)
		{
			OutBraceLine += Source[Index] == TEXT('\n') ? 1 : 0;
		}
		return true;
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

bool IsInlineSource(const FString& Source)
{
	return CustomHLSLTools::IsNiagaraInlineSource(Source);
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

bool CreateInlineFile(UObject* Node, const FString& RelativeName, FText& OutError)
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

	const FString Source = FString::Printf(TEXT("%s\n%svoid %s(%s)\n{\n%s}\n"),
		InlineMarker, InlineHelp, *CustomHLSLTools::ToHlslIdentifier(FPaths::GetBaseFilename(Name)), *FString::Join(Parameters, TEXT(", ")), *Body);

	FString VirtualPath;
	if (!CustomHLSLTools::CreateProjectShaderFile(Name, Source, VirtualPath, OutError))
	{
		return false;
	}
	if (!SyncInline(Node, VirtualPath, OutError))
	{
		return false;
	}
	SetNodeName(Node, CustomHLSLTools::ToHlslIdentifier(FPaths::GetBaseFilename(Name)));
	return true;
}

bool SyncInline(UObject* Node, const FString& VirtualPath, FText& OutError)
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
	if (!IsInlineSource(Source))
	{
		OutError = FText::Format(LOCTEXT("NotBodyFile", "The file does not contain the comment '{0}'."), FText::FromString(InlineMarker));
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
