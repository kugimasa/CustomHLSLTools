#include "CustomHLSLNiagaraPins.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraNodeFunctionCall.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	const FName AddPinSubCategory(TEXT("DynamicAddPin"));
}

namespace CustomHLSLNiagara
{

bool IsAddPin(const UEdGraphPin* Pin)
{
	return Pin->PinType.PinCategory == UEdGraphSchema_Niagara::PinCategoryMisc && Pin->PinType.PinSubCategory == AddPinSubCategory;
}

UEdGraphPin* FindTypedPin(UEdGraphNode* Node, EEdGraphPinDirection Direction, const FNiagaraTypeDefinition& Type, FName Name)
{
	const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == Direction && !IsAddPin(Pin) && (Name.IsNone() || Pin->PinName == Name) && Schema->PinToTypeDefinition(Pin) == Type)
		{
			return Pin;
		}
	}
	return nullptr;
}

UEdGraphPin* AddTypedPin(UNiagaraNodeFunctionCall* Node, EEdGraphPinDirection Direction, const FNiagaraTypeDefinition& Type, FName Name)
{
	UEdGraphPin* AddPin = nullptr;
	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == Direction && IsAddPin(Pin))
		{
			AddPin = Pin;
			break;
		}
	}
	if (!AddPin)
	{
		return nullptr;
	}

	Node->Modify();
	AddPin->Modify();
	AddPin->PinType = UEdGraphSchema_Niagara::TypeDefinitionToPinType(Type);
	AddPin->PinName = Name;
	Node->CreatePin(Direction, FEdGraphPinType(UEdGraphSchema_Niagara::PinCategoryMisc, AddPinSubCategory, nullptr, EPinContainerType::None, false, FEdGraphTerminalType()), TEXT("Add"));
	return AddPin;
}

void RemoveTypedPin(UNiagaraNodeFunctionCall* Node, UEdGraphPin* Pin)
{
	Node->Modify();
	Pin->Modify();
	Pin->BreakAllPinLinks();
	Node->RemovePin(Pin);
}

void RebuildSignatureFromPins(UNiagaraNodeFunctionCall* Node)
{
	Node->Modify();
	FNiagaraFunctionSignature Signature = Node->Signature;
	Signature.Inputs.Empty();
	Signature.Outputs.Empty();

	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (IsAddPin(Pin))
		{
			continue;
		}
		if (Pin->Direction == EGPD_Input)
		{
			Signature.Inputs.Add(UEdGraphSchema_Niagara::PinToNiagaraVariable(Pin, true));
		}
		else
		{
			Signature.Outputs.Add(UEdGraphSchema_Niagara::PinToNiagaraVariable(Pin, false));
		}
	}
	Node->Signature = Signature;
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

bool TryGetHlslType(const FNiagaraTypeDefinition& Type, FString& OutType)
{
	if (Type == FNiagaraTypeDefinition::GetFloatDef()) { OutType = TEXT("float"); return true; }
	if (Type == FNiagaraTypeDefinition::GetVec2Def()) { OutType = TEXT("float2"); return true; }
	if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef()) { OutType = TEXT("float3"); return true; }
	if (Type == FNiagaraTypeDefinition::GetVec4Def() || Type == FNiagaraTypeDefinition::GetColorDef() || Type == FNiagaraTypeDefinition::GetQuatDef()) { OutType = TEXT("float4"); return true; }
	if (Type == FNiagaraTypeDefinition::GetIntDef()) { OutType = TEXT("int"); return true; }
	if (Type == FNiagaraTypeDefinition::GetBoolDef()) { OutType = TEXT("bool"); return true; }
	return false;
}

bool CollectPinArguments(const UNiagaraNodeFunctionCall& Node, bool bSkipUnsupported, TArray<FPinArgument>& OutArguments, FText& OutError)
{
	const auto Add = [&](const FNiagaraVariableBase& Variable, bool bOut)
	{
		if (Variable.GetType() == FNiagaraTypeDefinition::GetParameterMapDef())
		{
			return true;
		}

		FPinArgument Argument;
		Argument.Name = Variable.GetName().ToString();
		Argument.bOut = bOut;
		if (!TryGetHlslType(Variable.GetType(), Argument.Type))
		{
			if (bSkipUnsupported)
			{
				return true;
			}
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

void ApplyPins(UNiagaraNodeFunctionCall& Node, const TArray<FPinSpec>& Pins, bool bNeedsMap, TFunctionRef<bool(const UEdGraphPin&)> CanRemove)
{
	const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
	const FNiagaraTypeDefinition MapType = FNiagaraTypeDefinition::GetParameterMapDef();

	TArray<UEdGraphPin*> ToRemove;
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (IsAddPin(Pin))
		{
			continue;
		}

		const FNiagaraTypeDefinition Type = Schema->PinToTypeDefinition(Pin);
		const bool bFits = Type == MapType || Pins.ContainsByPredicate([&](const FPinSpec& Spec)
		{
			return Spec.Name == Pin->PinName && Spec.Direction == Pin->Direction && Spec.Type == Type;
		});
		if (!bFits && CanRemove(*Pin))
		{
			ToRemove.Add(Pin);
		}
	}
	for (UEdGraphPin* Pin : ToRemove)
	{
		RemoveTypedPin(&Node, Pin);
	}

	if (bNeedsMap)
	{
		if (!FindTypedPin(&Node, EGPD_Input, MapType, NAME_None))
		{
			AddTypedPin(&Node, EGPD_Input, MapType, TEXT("Map"));
		}
		if (!FindTypedPin(&Node, EGPD_Output, MapType, NAME_None))
		{
			AddTypedPin(&Node, EGPD_Output, MapType, TEXT("MapOut"));
		}
	}
	for (const FPinSpec& Spec : Pins)
	{
		if (!FindTypedPin(&Node, Spec.Direction, Spec.Type, Spec.Name))
		{
			AddTypedPin(&Node, Spec.Direction, Spec.Type, Spec.Name);
		}
	}

	RebuildSignatureFromPins(&Node);
}

}

#undef LOCTEXT_NAMESPACE
