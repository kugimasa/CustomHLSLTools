#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"

class UEdGraphPin;
class UNiagaraNodeFunctionCall;
struct FNiagaraTypeDefinition;

/**
 * Pin edits of a Niagara node with dynamic pins. The editor's own functions for this are not exported from the NiagaraEditor
 * module, so they are rebuilt from public pieces: the add pin becomes the typed pin, and a new add pin is created.
 */
namespace CustomHLSLNiagara
{
	bool IsAddPin(const UEdGraphPin* Pin);

	/** Finds a pin that is not an add pin. Pass NAME_None to accept any name. */
	UEdGraphPin* FindTypedPin(UEdGraphNode* Node, EEdGraphPinDirection Direction, const FNiagaraTypeDefinition& Type, FName Name);

	/** Turns the add pin of the given direction into a pin of the given type and name, and returns it. Returns null if there is no add pin. */
	UEdGraphPin* AddTypedPin(UNiagaraNodeFunctionCall* Node, EEdGraphPinDirection Direction, const FNiagaraTypeDefinition& Type, FName Name);

	/** Breaks the links of a pin and removes it from the node. */
	void RemoveTypedPin(UNiagaraNodeFunctionCall* Node, UEdGraphPin* Pin);

	/** Rebuilds the node's signature from its pins, in pin order, without the add pins. */
	void RebuildSignatureFromPins(UNiagaraNodeFunctionCall* Node);
}
