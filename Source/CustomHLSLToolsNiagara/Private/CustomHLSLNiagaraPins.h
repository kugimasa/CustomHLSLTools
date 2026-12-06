#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"
#include "NiagaraTypes.h"

class UEdGraphPin;
class UNiagaraNodeFunctionCall;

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

	/** A pin the node should have. */
	struct FPinSpec
	{
		FName Name;
		FNiagaraTypeDefinition Type;
		EEdGraphPinDirection Direction = EGPD_Input;
	};

	/** A pin of the node seen as an argument of a function. */
	struct FPinArgument
	{
		FString Name;
		FString Type;
		bool bOut = false;
	};

	/** Maps an HLSL type (float, float3, int, ...) to the Niagara type of a pin. */
	bool TryGetNiagaraType(const FString& HlslType, FNiagaraTypeDefinition& OutType);

	/** Maps the Niagara type of a pin to an HLSL type. Color, vector 4 and quat are all float4. */
	bool TryGetHlslType(const FNiagaraTypeDefinition& Type, FString& OutType);

	/**
	 * Collects the inputs, then the outputs, of the node's signature as function arguments. Parameter Map pins are left out.
	 * A pin with a type that has no HLSL type is skipped if bSkipUnsupported is set, and fails the call otherwise.
	 */
	bool CollectPinArguments(const UNiagaraNodeFunctionCall& Node, bool bSkipUnsupported, TArray<FPinArgument>& OutArguments, FText& OutError);

	/**
	 * Makes the pins match the list. Pins that already fit are kept, so that their links stay. Parameter Map pins are kept as they are,
	 * and are created if bNeedsMap is set and there are none. A pin that is not in the list is removed if CanRemove says so.
	 */
	void ApplyPins(UNiagaraNodeFunctionCall& Node, const TArray<FPinSpec>& Pins, bool bNeedsMap, TFunctionRef<bool(const UEdGraphPin&)> CanRemove);
}
