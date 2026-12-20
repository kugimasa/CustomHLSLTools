#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

/** Adds the Custom HLSL Tools rows to the details of a Niagara Custom Hlsl node. */
class FCustomHLSLNiagaraCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};
