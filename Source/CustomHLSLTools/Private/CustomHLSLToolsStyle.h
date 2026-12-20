#pragma once

#include "CoreMinimal.h"

class ISlateStyle;

namespace CustomHLSLToolsStyle
{
	/** Brush name of the plugin icon (Resources/Icon128.png). */
	extern CUSTOMHLSLTOOLS_API const FName PluginIconName;

	CUSTOMHLSLTOOLS_API void Register();
	CUSTOMHLSLTOOLS_API void Unregister();
	CUSTOMHLSLTOOLS_API const ISlateStyle& Get();
}
