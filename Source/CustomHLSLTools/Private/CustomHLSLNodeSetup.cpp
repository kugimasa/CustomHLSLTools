#include "CustomHLSLNodeSetup.h"

#include "CustomHLSLShaderParser.h"
#include "CustomHLSLShaderUtils.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ShaderCore.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "CustomHLSLTools"

namespace
{
	const TCHAR* const DefaultArgumentType = TEXT("float3");

	/** Runs Mutate between PreEditChange / PostEditChangeProperty so that the graph node and material pick up the change. */
	template <typename FuncType>
	void ModifyProperty(UMaterialExpressionCustom& Expression, FName PropertyName, FuncType&& Mutate)
	{
		FProperty* Property = FindFProperty<FProperty>(UMaterialExpressionCustom::StaticClass(), PropertyName);
		Expression.PreEditChange(Property);
		Mutate();
		FPropertyChangedEvent Event(Property);
		Expression.PostEditChangeProperty(Event);
	}

	/** Returns the HLSL return type for an output type. */
	FString GetReturnType(ECustomMaterialOutputType OutputType)
	{
		switch (OutputType)
		{
		case CMOT_Float1: return TEXT("float");
		case CMOT_Float2: return TEXT("float2");
		case CMOT_Float3: return TEXT("float3");
		case CMOT_Float4: return TEXT("float4");
		case CMOT_MaterialAttributes: return TEXT("FMaterialAttributes");
		default: return TEXT("float4");
		}
	}

	bool TryParseReturnType(const FString& TypeName, ECustomMaterialOutputType& OutType)
	{
		if (TypeName == TEXT("float") || TypeName == TEXT("half")) { OutType = CMOT_Float1; return true; }
		if (TypeName == TEXT("float2") || TypeName == TEXT("half2")) { OutType = CMOT_Float2; return true; }
		if (TypeName == TEXT("float3") || TypeName == TEXT("half3")) { OutType = CMOT_Float3; return true; }
		if (TypeName == TEXT("float4") || TypeName == TEXT("half4")) { OutType = CMOT_Float4; return true; }
		if (TypeName == TEXT("FMaterialAttributes")) { OutType = CMOT_MaterialAttributes; return true; }
		return false;
	}

	FString BuildCall(const FString& FunctionName, const TArray<FCustomInput>& Inputs)
	{
		TArray<FString> Names;
		for (const FCustomInput& Input : Inputs)
		{
			Names.Add(Input.InputName.ToString());
		}
		return FString::Printf(TEXT("return %s(%s);"), *FunctionName, *FString::Join(Names, TEXT(", ")));
	}

	FString BuildShaderSource(const FString& FunctionName, ECustomMaterialOutputType OutputType, const TArray<FCustomInput>& Inputs)
	{
		TArray<FString> Arguments;
		for (const FCustomInput& Input : Inputs)
		{
			Arguments.Add(FString::Printf(TEXT("%s %s"), DefaultArgumentType, *Input.InputName.ToString()));
		}

		const FString ReturnType = GetReturnType(OutputType);
		FString Body;
		if (OutputType == CMOT_MaterialAttributes)
		{
			Body = TEXT("\tFMaterialAttributes Result = (FMaterialAttributes)0;\n\treturn Result;");
		}
		else
		{
			Body = FString::Printf(TEXT("\treturn (%s)0;"), *ReturnType);
		}

		return FString::Printf(TEXT("#pragma once\n\n%s %s(%s)\n{\n%s\n}\n"),
			*ReturnType, *FunctionName, *FString::Join(Arguments, TEXT(", ")), *Body);
	}

	/** A node without inputs gets a single placeholder so that the generated function has something to work with. */
	TArray<FCustomInput> GetInputsForSource(const UMaterialExpressionCustom& Expression)
	{
		TArray<FCustomInput> Inputs = Expression.Inputs;
		Inputs.RemoveAll([](const FCustomInput& Input) { return Input.InputName.IsNone(); });
		if (Inputs.IsEmpty())
		{
			FCustomInput& Input = Inputs.AddDefaulted_GetRef();
			Input.InputName = TEXT("A");
		}
		return Inputs;
	}
}

namespace CustomHLSLTools
{

bool RecreateShaderFile(UMaterialExpressionCustom& Expression, const FString& VirtualPath, FText& OutError)
{
	const FString FilePath = GetAbsoluteShaderPath(VirtualPath);
	if (FilePath.IsEmpty())
	{
		OutError = FText::Format(LOCTEXT("CannotMapRecreate", "Cannot map '{0}' to a shader directory."), FText::FromString(VirtualPath));
		return false;
	}
	if (FPaths::FileExists(FilePath))
	{
		OutError = FText::Format(LOCTEXT("AlreadyExistsRecreate", "File already exists: {0}"), FText::FromString(FilePath));
		return false;
	}

	const FString FunctionName = ToHlslIdentifier(FPaths::GetBaseFilename(FilePath));
	const FString Source = BuildShaderSource(FunctionName, Expression.OutputType, GetInputsForSource(Expression));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	if (!FFileHelper::SaveStringToFile(Source, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FText::Format(LOCTEXT("WriteFailedRecreate", "Failed to write file: {0}"), FText::FromString(FilePath));
		return false;
	}
	FlushShaderFileCache();
	return true;
}

bool RenameShaderFile(UMaterialExpressionCustom& Expression, const FString& VirtualPath, const FString& NewRelativeName, FText& OutError)
{
	FString NewVirtualPath;
	FString OldFunction;
	FString NewFunction;
	if (!RenameProjectShaderFile(VirtualPath, NewRelativeName, NewVirtualPath, OldFunction, NewFunction, OutError))
	{
		return false;
	}
	if (NewVirtualPath == VirtualPath)
	{
		return true;
	}

	Expression.Modify();
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, IncludeFilePaths), [&]()
	{
		for (FString& Path : Expression.IncludeFilePaths)
		{
			if (Path == VirtualPath)
			{
				Path = NewVirtualPath;
			}
		}
	});
	if (OldFunction != NewFunction)
	{
		ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Code), [&]()
		{
			Expression.Code = ReplaceHlslIdentifier(Expression.Code, OldFunction, NewFunction);
		});
		if (Expression.Description == OldFunction)
		{
			ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Description), [&]()
			{
				Expression.Description = NewFunction;
			});
		}
	}

	return true;
}

bool CreateShaderFile(UMaterialExpressionCustom& Expression, const FString& RelativeName, FText& OutError)
{
	FString Name;
	if (!NormalizeShaderRelativeName(RelativeName, Name, OutError))
	{
		return false;
	}

	const FString FunctionName = ToHlslIdentifier(FPaths::GetBaseFilename(Name));
	const TArray<FCustomInput> Inputs = GetInputsForSource(Expression);

	FString VirtualPath;
	if (!CreateProjectShaderFile(Name, BuildShaderSource(FunctionName, Expression.OutputType, Inputs), VirtualPath, OutError))
	{
		return false;
	}

	Expression.Modify();
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Inputs), [&]()
	{
		Expression.Inputs = Inputs;
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, IncludeFilePaths), [&]()
	{
		Expression.IncludeFilePaths.AddUnique(VirtualPath);
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Code), [&]()
	{
		Expression.Code = BuildCall(FunctionName, Inputs);
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Description), [&]()
	{
		Expression.Description = FunctionName;
	});

	return true;
}

bool SetupNodeFromShaderFile(UMaterialExpressionCustom& Expression, const FString& VirtualPath, FText& OutError, const FString& ReplacedVirtualPath)
{
	const FString File = ResolveVirtualShaderPath(VirtualPath, OutError);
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

	FParsedShaderFunction Function;
	if (!ParseShaderFunction(Source, FPaths::GetBaseFilename(File), Function, OutError))
	{
		return false;
	}
	for (const FShaderFunctionParameter& Parameter : Function.Parameters)
	{
		if (Parameter.Qualifier != EShaderParameterQualifier::In)
		{
			OutError = FText::Format(LOCTEXT("OutParameter", "'{0}' has an out/inout parameter, which the Custom node inputs cannot represent."), FText::FromString(Function.Name));
			return false;
		}
	}

	ECustomMaterialOutputType OutputType;
	if (!TryParseReturnType(Function.ReturnType, OutputType))
	{
		OutError = FText::Format(LOCTEXT("UnsupportedReturnType", "Unsupported return type '{0}' (supported: float, float2, float3, float4, FMaterialAttributes)."), FText::FromString(Function.ReturnType));
		return false;
	}

	TArray<FCustomInput> Inputs;
	for (const FShaderFunctionParameter& Parameter : Function.Parameters)
	{
		const FName InputName(*Parameter.Name);
		const FCustomInput* Existing = Expression.Inputs.FindByPredicate([InputName](const FCustomInput& Input) { return Input.InputName == InputName; });
		if (Existing)
		{
			Inputs.Add(*Existing);
		}
		else
		{
			Inputs.AddDefaulted_GetRef().InputName = InputName;
		}
	}

	Expression.Modify();
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Inputs), [&]()
	{
		Expression.Inputs = Inputs;
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, OutputType), [&]()
	{
		Expression.OutputType = OutputType;
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, IncludeFilePaths), [&]()
	{
		const int32 ReplacedIndex = ReplacedVirtualPath.IsEmpty() ? INDEX_NONE : Expression.IncludeFilePaths.Find(ReplacedVirtualPath);
		if (ReplacedIndex != INDEX_NONE && !Expression.IncludeFilePaths.Contains(VirtualPath))
		{
			Expression.IncludeFilePaths[ReplacedIndex] = VirtualPath;
		}
		else
		{
			Expression.IncludeFilePaths.AddUnique(VirtualPath);
		}
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Code), [&]()
	{
		Expression.Code = BuildCall(Function.Name, Inputs);
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Description), [&]()
	{
		Expression.Description = Function.Name;
	});

	return true;
}

}

#undef LOCTEXT_NAMESPACE
