#include "CustomHLSLNiagaraSetup.h"

#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraNodeBody.h"
#include "CustomHLSLNiagaraPins.h"
#include "CustomHLSLShaderParser.h"
#include "CustomHLSLShaderUtils.h"
#include "EdGraphSchema_Niagara.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	using CustomHLSLNiagara::FPinArgument;
	using CustomHLSLNiagara::FPinSpec;

	FString BuildShaderSource(const FString& FunctionName, const TArray<FPinArgument>& Arguments)
	{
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

		return FString::Printf(TEXT("#pragma once\n\nvoid %s(%s)\n{\n%s}\n"), *FunctionName, *FString::Join(Parameters, TEXT(", ")), *Body);
	}

	FString BuildCall(const FString& FunctionName, const TArray<FPinArgument>& Arguments)
	{
		TArray<FString> Names;
		for (const FPinArgument& Argument : Arguments)
		{
			Names.Add(Argument.Name);
		}
		return FString::Printf(TEXT("%s(%s);"), *FunctionName, *FString::Join(Names, TEXT(", ")));
	}

	/** The Niagara namespaces whose variables can be bound by naming an argument after them. */
	const TCHAR* const BindableNamespaces[] =
	{
		TEXT("Particles"), TEXT("Emitter"), TEXT("System"), TEXT("Engine"), TEXT("Module"), TEXT("User"), TEXT("Transient"), TEXT("Local"),
	};

	/** Maps "Particles_Velocity" to "Particles.Velocity". A double underscore stands for one underscore of the variable's name. */
	bool TryGetBoundVariable(const FString& ParameterName, FString& OutVariable)
	{
		int32 Separator = INDEX_NONE;
		if (!ParameterName.FindChar(TEXT('_'), Separator) || Separator == ParameterName.Len() - 1)
		{
			return false;
		}

		const FString Namespace = ParameterName.Left(Separator);
		bool bIsNamespace = false;
		for (const TCHAR* Candidate : BindableNamespaces)
		{
			bIsNamespace |= Namespace == Candidate;
		}
		if (!bIsNamespace)
		{
			return false;
		}

		FString Name = ParameterName.Mid(Separator + 1);
		Name.ReplaceInline(TEXT("__"), TEXT("\x01"), ESearchCase::CaseSensitive);
		Name.ReplaceInline(TEXT("_"), TEXT("."), ESearchCase::CaseSensitive);
		Name.ReplaceInline(TEXT("\x01"), TEXT("_"), ESearchCase::CaseSensitive);
		OutVariable = Namespace + TEXT(".") + Name;
		return true;
	}

	/** What the node has to look like to call a function: its pins, whether it needs the Parameter Map, and its code. */
	struct FSetupPlan
	{
		TArray<FPinSpec> Pins;
		bool bNeedsMap = false;
		FString Code;
	};

	bool BuildSetupPlan(const CustomHLSLTools::FParsedShaderFunction& Function, FSetupPlan& OutPlan, FText& OutError)
	{
		using namespace CustomHLSLTools;

		TArray<FString> Declarations;
		TArray<FString> Arguments;
		TArray<FString> WriteBacks;
		TSet<FString> UsedNames;

		for (const FShaderFunctionParameter& Parameter : Function.Parameters)
		{
			UsedNames.Add(Parameter.Name);

			FString Variable;
			if (TryGetBoundVariable(Parameter.Name, Variable))
			{
				OutPlan.bNeedsMap = true;
				if (Parameter.Qualifier == EShaderParameterQualifier::In)
				{
					Arguments.Add(Variable);
					continue;
				}

				// The variable cannot be passed as an out argument directly, so go through a local that is written back.
				const FString Local = TEXT("Arg_") + Parameter.Name;
				Declarations.Add(Parameter.Qualifier == EShaderParameterQualifier::InOut
					? FString::Printf(TEXT("%s %s = %s;"), *Parameter.Type, *Local, *Variable)
					: FString::Printf(TEXT("%s %s;"), *Parameter.Type, *Local));
				WriteBacks.Add(FString::Printf(TEXT("%s = %s;"), *Variable, *Local));
				Arguments.Add(Local);
				continue;
			}

			FPinSpec Pin;
			Pin.Name = *Parameter.Name;
			if (Parameter.Qualifier == EShaderParameterQualifier::InOut)
			{
				OutError = FText::Format(LOCTEXT("InOutPin", "'{0}' is an inout argument, which a pin cannot represent. Name it after a Niagara variable such as Particles_Velocity, or split it into in and out arguments."), FText::FromString(Parameter.Name));
				return false;
			}
			if (!CustomHLSLNiagara::TryGetNiagaraType(Parameter.Type, Pin.Type))
			{
				OutError = FText::Format(LOCTEXT("UnsupportedArgumentType", "The argument '{0}' has the type '{1}' (supported: float, float2, float3, float4, int, bool)."), FText::FromString(Parameter.Name), FText::FromString(Parameter.Type));
				return false;
			}
			Pin.Direction = Parameter.Qualifier == EShaderParameterQualifier::Out ? EGPD_Output : EGPD_Input;
			OutPlan.Pins.Add(Pin);
			Arguments.Add(Parameter.Name);
		}

		FString Call = FString::Printf(TEXT("%s(%s);"), *Function.Name, *FString::Join(Arguments, TEXT(", ")));
		if (Function.ReturnType != TEXT("void"))
		{
			FPinSpec Result;
			if (!CustomHLSLNiagara::TryGetNiagaraType(Function.ReturnType, Result.Type))
			{
				OutError = FText::Format(LOCTEXT("UnsupportedReturnType", "The return type '{0}' is not supported (supported: void, float, float2, float3, float4, int, bool)."), FText::FromString(Function.ReturnType));
				return false;
			}

			FString ResultName = TEXT("Result");
			while (UsedNames.Contains(ResultName))
			{
				ResultName += TEXT("_");
			}
			Result.Name = *ResultName;
			Result.Direction = EGPD_Output;
			OutPlan.Pins.Add(Result);
			Call = ResultName + TEXT(" = ") + Call;
		}

		TArray<FString> Lines = Declarations;
		Lines.Add(Call);
		Lines.Append(WriteBacks);
		OutPlan.Code = FString::Join(Lines, TEXT("\n"));
		return true;
	}

}

namespace CustomHLSLNiagara
{

bool SupportsShaderFiles(const UObject* Node)
{
	const UNiagaraNodeCustomHlsl* CustomHlsl = Cast<UNiagaraNodeCustomHlsl>(Node);
	return CustomHlsl && CustomHlsl->ScriptUsage != ENiagaraScriptUsage::DynamicInput;
}

bool CreateShaderFile(UObject* Node, const FString& RelativeName, FText& OutError)
{
	UNiagaraNodeCustomHlsl* CustomHlsl = Cast<UNiagaraNodeCustomHlsl>(Node);
	if (!SupportsShaderFiles(Node))
	{
		OutError = LOCTEXT("CreateUnsupported", "Shader files can only be created for a Custom Hlsl node that is not a dynamic input expression.");
		return false;
	}

	FString Name;
	if (!CustomHLSLTools::NormalizeShaderRelativeName(RelativeName, Name, OutError))
	{
		return false;
	}

	const FString FunctionName = CustomHLSLTools::ToHlslIdentifier(FPaths::GetBaseFilename(Name));
	TArray<FPinArgument> Arguments;
	if (!CollectPinArguments(*CustomHlsl, false, Arguments, OutError))
	{
		return false;
	}

	FString VirtualPath;
	if (!CustomHLSLTools::CreateProjectShaderFile(Name, BuildShaderSource(FunctionName, Arguments), VirtualPath, OutError))
	{
		return false;
	}

	TArray<FString> Paths = GetVirtualIncludePaths(Node);
	Paths.AddUnique(VirtualPath);
	SetVirtualIncludePaths(Node, Paths);
	SetCustomHlsl(Node, BuildCall(FunctionName, Arguments));
	return true;
}

bool RenameShaderFile(UObject* Node, const FString& VirtualPath, const FString& NewRelativeName, FText& OutError)
{
	FString NewVirtualPath;
	FString OldFunction;
	FString NewFunction;
	if (!CustomHLSLTools::RenameProjectShaderFile(VirtualPath, NewRelativeName, NewVirtualPath, OldFunction, NewFunction, OutError))
	{
		return false;
	}
	if (NewVirtualPath == VirtualPath)
	{
		return true;
	}

	// The code of a node synced from a node body file is a copy of the file, so it is copied again from the renamed file.
	if (GetSyncedSourcePath(Node) == VirtualPath)
	{
		return SyncNodeBody(Node, NewVirtualPath, OutError);
	}

	TArray<FString> Paths = GetVirtualIncludePaths(Node);
	for (FString& Path : Paths)
	{
		if (Path == VirtualPath)
		{
			Path = NewVirtualPath;
		}
	}
	SetVirtualIncludePaths(Node, Paths);

	if (OldFunction != NewFunction)
	{
		SetCustomHlsl(Node, CustomHLSLTools::ReplaceHlslIdentifier(GetCustomHlsl(Node), OldFunction, NewFunction));
	}
	return true;
}

bool SetUpFromShaderFile(UObject* Node, const FString& VirtualPath, const FString& ReplacedVirtualPath, FText& OutError)
{
	UNiagaraNodeFunctionCall* FunctionNode = Cast<UNiagaraNodeFunctionCall>(Node);
	if (!SupportsShaderFiles(Node) || !FunctionNode)
	{
		OutError = LOCTEXT("SetUpUnsupported", "A shader file can only be used with a Custom Hlsl node that is not a dynamic input expression.");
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

	if (IsNodeBodySource(Source))
	{
		if (!SyncNodeBody(Node, VirtualPath, OutError))
		{
			return false;
		}

		// The file was a function that the node included before.
		TArray<FString> Includes = GetVirtualIncludePaths(Node);
		if (!ReplacedVirtualPath.IsEmpty() && Includes.Remove(ReplacedVirtualPath) > 0)
		{
			SetVirtualIncludePaths(Node, Includes);
		}
		return true;
	}

	CustomHLSLTools::FParsedShaderFunction Function;
	FSetupPlan Plan;
	if (!CustomHLSLTools::ParseShaderFunction(Source, FPaths::GetBaseFilename(File), Function, OutError) || !BuildSetupPlan(Function, Plan, OutError))
	{
		return false;
	}

	ApplyPins(*FunctionNode, Plan.Pins, Plan.bNeedsMap, [](const UEdGraphPin&) { return true; });

	TArray<FString> Paths = GetVirtualIncludePaths(Node);
	const int32 Index = ReplacedVirtualPath.IsEmpty() ? INDEX_NONE : Paths.Find(ReplacedVirtualPath);
	if (Index != INDEX_NONE && !Paths.Contains(VirtualPath))
	{
		Paths[Index] = VirtualPath;
	}
	else
	{
		Paths.AddUnique(VirtualPath);
	}
	SetVirtualIncludePaths(Node, Paths);
	SetCustomHlsl(Node, Plan.Code);

	if (UEdGraph* Graph = FunctionNode->GetGraph())
	{
		Graph->NotifyGraphChanged();
	}
	return true;
}

}

#undef LOCTEXT_NAMESPACE
