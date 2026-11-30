#include "CustomHLSLNiagaraSetup.h"

#include "CustomHLSLNiagaraNode.h"
#include "CustomHLSLNiagaraPins.h"
#include "CustomHLSLShaderParser.h"
#include "CustomHLSLShaderUtils.h"
#include "EdGraphSchema_Niagara.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraTypes.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	struct FArgument
	{
		FString Name;
		FString Type;
		bool bOut = false;
	};

	bool TryGetHlslType(const FNiagaraTypeDefinition& Type, FString& OutType)
	{
		if (Type == FNiagaraTypeDefinition::GetFloatDef()) { OutType = TEXT("float"); return true; }
		if (Type == FNiagaraTypeDefinition::GetVec2Def()) { OutType = TEXT("float2"); return true; }
		if (Type == FNiagaraTypeDefinition::GetVec3Def()) { OutType = TEXT("float3"); return true; }
		if (Type == FNiagaraTypeDefinition::GetVec4Def() || Type == FNiagaraTypeDefinition::GetColorDef() || Type == FNiagaraTypeDefinition::GetQuatDef()) { OutType = TEXT("float4"); return true; }
		if (Type == FNiagaraTypeDefinition::GetIntDef()) { OutType = TEXT("int"); return true; }
		if (Type == FNiagaraTypeDefinition::GetBoolDef()) { OutType = TEXT("bool"); return true; }
		return false;
	}

	/** Collects the inputs, then the outputs, of the node's signature as function arguments. */
	bool CollectArguments(const UNiagaraNodeFunctionCall& Node, TArray<FArgument>& OutArguments, FText& OutError)
	{
		const auto Add = [&](const FNiagaraVariableBase& Variable, bool bOut)
		{
			if (Variable.GetType() == FNiagaraTypeDefinition::GetParameterMapDef())
			{
				return true;
			}

			FArgument Argument;
			Argument.Name = Variable.GetName().ToString();
			Argument.bOut = bOut;
			if (!TryGetHlslType(Variable.GetType(), Argument.Type))
			{
				OutError = FText::Format(
					LOCTEXT("UnsupportedPinType", "The pin '{0}' has the type '{1}', which cannot be an argument of the generated function (supported: float, vectors, color, quat, int, bool)."),
					FText::FromString(Argument.Name), Variable.GetType().GetNameText());
				return false;
			}
			OutArguments.Add(Argument);
			return true;
		};

		for (const FNiagaraVariable& Input : Node.Signature.Inputs)
		{
			if (!Add(Input, false))
			{
				return false;
			}
		}
		for (const FNiagaraVariableBase& Output : Node.Signature.Outputs)
		{
			if (!Add(Output, true))
			{
				return false;
			}
		}
		return true;
	}

	FString BuildShaderSource(const FString& FunctionName, const TArray<FArgument>& Arguments)
	{
		TArray<FString> Parameters;
		FString Body;
		for (const FArgument& Argument : Arguments)
		{
			Parameters.Add(FString::Printf(TEXT("%s%s %s"), Argument.bOut ? TEXT("out ") : TEXT(""), *Argument.Type, *Argument.Name));
			if (Argument.bOut)
			{
				Body += FString::Printf(TEXT("\t%s = (%s)0;\n"), *Argument.Name, *Argument.Type);
			}
		}

		return FString::Printf(TEXT("#pragma once\n\nvoid %s(%s)\n{\n%s}\n"), *FunctionName, *FString::Join(Parameters, TEXT(", ")), *Body);
	}

	FString BuildCall(const FString& FunctionName, const TArray<FArgument>& Arguments)
	{
		TArray<FString> Names;
		for (const FArgument& Argument : Arguments)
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

	bool TryGetNiagaraType(const FString& HlslType, FNiagaraTypeDefinition& OutType)
	{
		if (HlslType == TEXT("float") || HlslType == TEXT("half")) { OutType = FNiagaraTypeDefinition::GetFloatDef(); return true; }
		if (HlslType == TEXT("float2") || HlslType == TEXT("half2")) { OutType = FNiagaraTypeDefinition::GetVec2Def(); return true; }
		if (HlslType == TEXT("float3") || HlslType == TEXT("half3")) { OutType = FNiagaraTypeDefinition::GetVec3Def(); return true; }
		if (HlslType == TEXT("float4") || HlslType == TEXT("half4")) { OutType = FNiagaraTypeDefinition::GetVec4Def(); return true; }
		if (HlslType == TEXT("int")) { OutType = FNiagaraTypeDefinition::GetIntDef(); return true; }
		if (HlslType == TEXT("bool")) { OutType = FNiagaraTypeDefinition::GetBoolDef(); return true; }
		return false;
	}

	struct FPinSpec
	{
		FName Name;
		FNiagaraTypeDefinition Type;
		EEdGraphPinDirection Direction = EGPD_Input;
	};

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
			if (!TryGetNiagaraType(Parameter.Type, Pin.Type))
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
			if (!TryGetNiagaraType(Function.ReturnType, Result.Type))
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

	/** Makes the pins match the plan. Pins that already fit are kept, so that their links stay. Parameter Map pins are kept as they are. */
	void ApplyPins(UNiagaraNodeFunctionCall& Node, const FSetupPlan& Plan)
	{
		const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
		const FNiagaraTypeDefinition MapType = FNiagaraTypeDefinition::GetParameterMapDef();

		TArray<UEdGraphPin*> ToRemove;
		for (UEdGraphPin* Pin : Node.Pins)
		{
			if (CustomHLSLNiagara::IsAddPin(Pin))
			{
				continue;
			}

			const FNiagaraTypeDefinition Type = Schema->PinToTypeDefinition(Pin);
			const bool bKeep = Type == MapType || Plan.Pins.ContainsByPredicate([&](const FPinSpec& Spec)
			{
				return Spec.Name == Pin->PinName && Spec.Direction == Pin->Direction && Spec.Type == Type;
			});
			if (!bKeep)
			{
				ToRemove.Add(Pin);
			}
		}
		for (UEdGraphPin* Pin : ToRemove)
		{
			CustomHLSLNiagara::RemoveTypedPin(&Node, Pin);
		}

		if (Plan.bNeedsMap)
		{
			if (!CustomHLSLNiagara::FindTypedPin(&Node, EGPD_Input, MapType, NAME_None))
			{
				CustomHLSLNiagara::AddTypedPin(&Node, EGPD_Input, MapType, TEXT("Map"));
			}
			if (!CustomHLSLNiagara::FindTypedPin(&Node, EGPD_Output, MapType, NAME_None))
			{
				CustomHLSLNiagara::AddTypedPin(&Node, EGPD_Output, MapType, TEXT("MapOut"));
			}
		}
		for (const FPinSpec& Spec : Plan.Pins)
		{
			if (!CustomHLSLNiagara::FindTypedPin(&Node, Spec.Direction, Spec.Type, Spec.Name))
			{
				CustomHLSLNiagara::AddTypedPin(&Node, Spec.Direction, Spec.Type, Spec.Name);
			}
		}

		CustomHLSLNiagara::RebuildSignatureFromPins(&Node);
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
	TArray<FArgument> Arguments;
	if (!CollectArguments(*CustomHlsl, Arguments, OutError))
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

	CustomHLSLTools::FParsedShaderFunction Function;
	FSetupPlan Plan;
	if (!CustomHLSLTools::ParseShaderFunction(Source, FPaths::GetBaseFilename(File), Function, OutError) || !BuildSetupPlan(Function, Plan, OutError))
	{
		return false;
	}

	ApplyPins(*FunctionNode, Plan);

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
