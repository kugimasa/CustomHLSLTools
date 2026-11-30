#include "CustomHLSLNiagaraPins.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraTypes.h"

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

}
