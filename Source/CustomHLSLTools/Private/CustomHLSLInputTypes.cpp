#include "CustomHLSLInputTypes.h"

#include "MaterialCompiler.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "Materials/MaterialExpressionCustom.h"
#include "RHIGlobals.h"

namespace
{
	/**
	 * The types of Custom node inputs are only known while the material is translated, so translate a throwaway resource of
	 * the material that compiles nothing but the chains connected to the node. Works for nodes that are not connected to the
	 * material outputs, too.
	 */
	class FInputTypeProbe : public FMaterialResource
	{
	public:
		FInputTypeProbe(UMaterialExpressionCustom& InExpression, TArray<EMaterialValueType>& OutTypes)
			: Expression(InExpression)
			, Types(OutTypes)
		{
			SetMaterial(InExpression.Material, nullptr, GMaxRHIShaderPlatform);
		}

		// A preview resource bypasses the translation cache, which would skip the compilation below.
		virtual bool IsPreview() const override { return true; }
		virtual bool IsUsingNewHLSLGenerator() const override { return false; }

	protected:
		virtual int32 CompilePropertyAndSetMaterialProperty(EMaterialProperty Property, FMaterialCompiler* Compiler, EShaderFrequency OverrideShaderFrequency, bool bUsePreviousFrameTime) const override
		{
			Compiler->SetMaterialProperty(Property, OverrideShaderFrequency, bUsePreviousFrameTime);

			if (Property == MP_EmissiveColor && OverrideShaderFrequency == SF_NumFrequencies)
			{
				for (int32 Index = 0; Index < Expression.Inputs.Num(); ++Index)
				{
					FExpressionInput& Input = Expression.Inputs[Index].Input;
					if (Input.GetTracedInput().Expression)
					{
						const int32 Chunk = Input.Compile(Compiler);
						if (Chunk != INDEX_NONE)
						{
							Types[Index] = Compiler->GetParameterType(Chunk);
						}
					}
				}
			}

			if (Property == MP_FrontMaterial)
			{
				return Compiler->SubstrateCreateAndRegisterNullMaterial();
			}
			return FMaterialAttributeDefinitionMap::CompileDefaultExpression(Compiler, Property);
		}

	private:
		UMaterialExpressionCustom& Expression;
		TArray<EMaterialValueType>& Types;
	};
}

namespace CustomHLSLTools
{

TArray<EMaterialValueType> GetInputValueTypes(UMaterialExpressionCustom& Expression)
{
	TArray<EMaterialValueType> Types;
	Types.Init(MCT_Unknown, Expression.Inputs.Num());

	// Material is the preview material while a material function is edited.
	if (Expression.Material)
	{
		FInputTypeProbe* Probe = new FInputTypeProbe(Expression, Types);
		// Only the types recorded on the way matter, so the result and the generated source are ignored.
		FString Source;
		Probe->GetMaterialExpressionSource(Source);
		FMaterial::DeferredDelete(Probe);
	}
	return Types;
}

}
