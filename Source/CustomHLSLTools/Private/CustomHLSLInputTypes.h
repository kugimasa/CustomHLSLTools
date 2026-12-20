#pragma once

#include "CoreMinimal.h"
#include "MaterialValueType.h"

class UMaterialExpressionCustom;

namespace CustomHLSLTools
{
	/**
	 * Returns the type of the value connected to each input of the node, in the order of Inputs, as the material compiler sees it.
	 * MCT_Unknown is returned for inputs that are unconnected or cannot be compiled.
	 */
	TArray<EMaterialValueType> GetInputValueTypes(UMaterialExpressionCustom& Expression);
}
