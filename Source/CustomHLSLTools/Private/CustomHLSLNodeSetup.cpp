#include "CustomHLSLNodeSetup.h"

#include "CustomHLSLInputTypes.h"
#include "CustomHLSLShaderUtils.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Materials/Material.h"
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

	bool IsValidIdentifier(const FString& Name)
	{
		if (Name.IsEmpty() || FChar::IsDigit(Name[0]))
		{
			return false;
		}
		for (const TCHAR Char : Name)
		{
			if (!FChar::IsAlnum(Char) && Char != TEXT('_'))
			{
				return false;
			}
		}
		return true;
	}

	FString ToIdentifier(const FString& Name)
	{
		FString Result;
		for (const TCHAR Char : Name)
		{
			Result.AppendChar((FChar::IsAlnum(Char) || Char == TEXT('_')) ? Char : TEXT('_'));
		}
		if (Result.IsEmpty() || FChar::IsDigit(Result[0]))
		{
			Result.InsertAt(0, TEXT('_'));
		}
		return Result;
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

	/** Validates a user supplied path such as "Sub/MyFunc" and returns it with forward slashes and without extension. */
	bool NormalizeRelativeName(const FString& RelativeName, FString& OutName, FText& OutError)
	{
		FString Name = RelativeName.TrimStartAndEnd().Replace(TEXT("\\"), TEXT("/"));
		if (Name.EndsWith(TEXT(".ush"), ESearchCase::IgnoreCase))
		{
			Name.LeftChopInline(4);
		}

		TArray<FString> Parts;
		Name.ParseIntoArray(Parts, TEXT("/"), true);
		if (Parts.IsEmpty())
		{
			OutError = LOCTEXT("EmptyName", "Enter a file name such as MyFunc or Sub/MyFunc.");
			return false;
		}
		for (const FString& Part : Parts)
		{
			if (Part == TEXT("..") || Part == TEXT(".") || Part.Contains(TEXT(":")))
			{
				OutError = LOCTEXT("InvalidName", "The file name must be a relative path inside <Project>/Shaders.");
				return false;
			}
		}

		OutName = FString::Join(Parts, TEXT("/"));
		return true;
	}

	FString BuildCall(const FString& FunctionName, const TArray<FString>& Arguments)
	{
		return FString::Printf(TEXT("return %s(%s);"), *FunctionName, *FString::Join(Arguments, TEXT(", ")));
	}

	/** Removes // and block comments so that the signature regex is not confused by them. */
	FString StripComments(const FString& Source)
	{
		FString Result;
		Result.Reserve(Source.Len());
		const int32 Length = Source.Len();
		for (int32 Index = 0; Index < Length; ++Index)
		{
			if (Source[Index] == TEXT('/') && Index + 1 < Length && Source[Index + 1] == TEXT('/'))
			{
				while (Index < Length && Source[Index] != TEXT('\n'))
				{
					++Index;
				}
				Result.AppendChar(TEXT('\n'));
			}
			else if (Source[Index] == TEXT('/') && Index + 1 < Length && Source[Index + 1] == TEXT('*'))
			{
				Index += 2;
				while (Index + 1 < Length && !(Source[Index] == TEXT('*') && Source[Index + 1] == TEXT('/')))
				{
					++Index;
				}
				++Index;
				Result.AppendChar(TEXT(' '));
			}
			else
			{
				Result.AppendChar(Source[Index]);
			}
		}
		return Result;
	}

	struct FParsedArgument
	{
		FString Type;
		FString Name;
		/** out or inout */
		bool bOutput = false;
	};

	struct FParsedFunction
	{
		FString ReturnType;
		FString Name;
		TArray<FParsedArgument> Arguments;
	};

	bool ParseFunction(const FString& Source, const FString& PreferredName, FParsedFunction& OutFunction, FText& OutError)
	{
		static const TSet<FString> Keywords = { TEXT("if"), TEXT("for"), TEXT("while"), TEXT("switch"), TEXT("else"), TEXT("return") };

		const FString Stripped = StripComments(Source);
		const FRegexPattern Pattern(TEXT("([A-Za-z_]\\w*)\\s+([A-Za-z_]\\w*)\\s*\\(([^)]*)\\)\\s*\\{"));
		FRegexMatcher Matcher(Pattern, Stripped);

		bool bFound = false;
		FString ArgumentList;
		while (Matcher.FindNext())
		{
			const FString ReturnType = Matcher.GetCaptureGroup(1);
			const FString Name = Matcher.GetCaptureGroup(2);
			if (Keywords.Contains(ReturnType))
			{
				continue;
			}

			if (!bFound || Name == PreferredName)
			{
				OutFunction.ReturnType = ReturnType;
				OutFunction.Name = Name;
				ArgumentList = Matcher.GetCaptureGroup(3);
				bFound = true;
			}
			if (Name == PreferredName)
			{
				break;
			}
		}

		if (!bFound)
		{
			OutError = LOCTEXT("NoFunction", "No function definition found in the shader file.");
			return false;
		}

		OutFunction.Arguments.Reset();
		TArray<FString> Arguments;
		ArgumentList.ParseIntoArray(Arguments, TEXT(","), true);
		for (FString Argument : Arguments)
		{
			// Drop default values and semantics, then take the last token as the argument name.
			int32 Cut = INDEX_NONE;
			if (Argument.FindChar(TEXT('='), Cut) || Argument.FindChar(TEXT(':'), Cut))
			{
				Argument.LeftInline(Cut);
			}

			TArray<FString> Tokens;
			Argument.ParseIntoArrayWS(Tokens);
			if (Tokens.IsEmpty())
			{
				continue;
			}
			FString ArgumentName = Tokens.Last();
			ArgumentName.RemoveFromEnd(TEXT("]"));
			if (ArgumentName.FindChar(TEXT('['), Cut))
			{
				ArgumentName.LeftInline(Cut);
			}
			if (!IsValidIdentifier(ArgumentName) || Tokens.Num() < 2)
			{
				OutError = FText::Format(LOCTEXT("BadArgument", "Cannot read the argument '{0}'."), FText::FromString(Argument.TrimStartAndEnd()));
				return false;
			}
			FParsedArgument& Parsed = OutFunction.Arguments.AddDefaulted_GetRef();
			Parsed.Type = Tokens.Last(1);
			Parsed.Name = ArgumentName;
			Parsed.bOutput = Tokens.Contains(TEXT("out")) || Tokens.Contains(TEXT("inout"));
		}

		return true;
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

	/** Replaces whole-word occurrences of an identifier. */
	FString ReplaceIdentifier(const FString& Source, const FString& OldName, const FString& NewName)
	{
		if (OldName.IsEmpty() || OldName == NewName)
		{
			return Source;
		}

		FString Result;
		int32 Index = 0;
		while (Index < Source.Len())
		{
			const int32 Found = Source.Find(OldName, ESearchCase::CaseSensitive, ESearchDir::FromStart, Index);
			if (Found == INDEX_NONE)
			{
				break;
			}

			const int32 End = Found + OldName.Len();
			const bool bStartsWord = Found == 0 || !(FChar::IsAlnum(Source[Found - 1]) || Source[Found - 1] == TEXT('_'));
			const bool bEndsWord = End >= Source.Len() || !(FChar::IsAlnum(Source[End]) || Source[End] == TEXT('_'));

			Result.AppendChars(*Source + Index, Found - Index);
			Result.Append(bStartsWord && bEndsWord ? NewName : OldName);
			Index = End;
		}
		Result.AppendChars(*Source + Index, Source.Len() - Index);
		return Result;
	}

	/** True if the code uses the identifier outside of comments. */
	bool UsesIdentifier(const FString& Code, const FString& Name)
	{
		const FString Stripped = StripComments(Code);
		return !ReplaceIdentifier(Stripped, Name, Name + TEXT("_")).Equals(Stripped, ESearchCase::CaseSensitive);
	}

	/** Returns the HLSL parameter type for a connected value, as the material translator declares it. */
	FString GetArgumentType(EMaterialValueType Type)
	{
		switch (Type)
		{
		case MCT_Float:
		case MCT_Float1:
		case MCT_LWCScalar: return TEXT("float");
		case MCT_Float2:
		case MCT_LWCVector2: return TEXT("float2");
		case MCT_Float3:
		case MCT_LWCVector3: return TEXT("float3");
		case MCT_Float4:
		case MCT_LWCVector4: return TEXT("float4");
		case MCT_Texture2D: return TEXT("Texture2D");
		case MCT_TextureCube: return TEXT("TextureCube");
		case MCT_Texture2DArray: return TEXT("Texture2DArray");
		case MCT_TextureCubeArray: return TEXT("TextureCubeArray");
		case MCT_TextureExternal: return TEXT("TextureExternal");
		case MCT_VolumeTexture: return TEXT("Texture3D");
		case MCT_TextureCollection: return TEXT("FResourceCollection");
		default: return DefaultArgumentType;
		}
	}

	/** True if the node feeds a material output that is evaluated in the vertex shader. */
	bool IsUsedInVertexShader(const UMaterialExpressionCustom& Expression)
	{
		UMaterial* Material = Expression.Material;
		if (!Material)
		{
			return false;
		}

		TArray<UMaterialExpression*> Pending;
		auto AddSource = [&Pending](const FExpressionInput* Input)
		{
			if (Input && Input->Expression)
			{
				Pending.Add(Input->Expression);
			}
		};
		AddSource(Material->GetExpressionInputForProperty(MP_WorldPositionOffset));
		AddSource(Material->GetExpressionInputForProperty(MP_Displacement));
		for (int32 Property = MP_CustomizedUVs0; Property <= MP_LastCustomizedUVs; ++Property)
		{
			AddSource(Material->GetExpressionInputForProperty(static_cast<EMaterialProperty>(Property)));
		}

		TSet<UMaterialExpression*> Visited;
		while (!Pending.IsEmpty())
		{
			UMaterialExpression* Current = Pending.Pop();
			if (Current == &Expression)
			{
				return true;
			}
			bool bAlreadyVisited = false;
			Visited.Add(Current, &bAlreadyVisited);
			if (!bAlreadyVisited)
			{
				for (FExpressionInputIterator It(Current); It; ++It)
				{
					AddSource(It.Input);
				}
			}
		}
		return false;
	}

	/** The parameter list of a function that receives everything Code can refer to inside the Custom node. */
	struct FSignature
	{
		TArray<FString> Parameters;
		TArray<FString> Arguments;

		void Add(const FString& Type, const FString& Name, const TCHAR* Qualifier = TEXT(""))
		{
			Parameters.Add(FString::Printf(TEXT("%s%s %s"), Qualifier, *Type, *Name));
			Arguments.Add(Name);
		}
	};

	FSignature BuildSignature(UMaterialExpressionCustom& Expression, const TArray<FCustomInput>& Inputs, const FString& Code)
	{
		const TArray<EMaterialValueType> Types = CustomHLSLTools::GetInputValueTypes(Expression);

		FSignature Signature;
		if (UsesIdentifier(Code, TEXT("Parameters")))
		{
			Signature.Add(IsUsedInVertexShader(Expression) ? TEXT("FMaterialVertexParameters") : TEXT("FMaterialPixelParameters"), TEXT("Parameters"));
		}

		for (const FCustomInput& Input : Inputs)
		{
			const FString Name = Input.InputName.ToString();
			const int32 Index = Expression.Inputs.IndexOfByPredicate([&Input](const FCustomInput& Other) { return Other.InputName == Input.InputName; });
			EMaterialValueType Type = Types.IsValidIndex(Index) ? Types[Index] : MCT_Unknown;
			const FString SamplerName = Name + TEXT("Sampler");
			// An unconnected input whose sampler is used can only be a texture.
			if (Type == MCT_Unknown && UsesIdentifier(Code, SamplerName))
			{
				Type = MCT_Texture2D;
			}

			Signature.Add(GetArgumentType(Type), Name);
			if (Type == MCT_Texture2D || Type == MCT_TextureCube || Type == MCT_Texture2DArray || Type == MCT_TextureCubeArray
				|| Type == MCT_TextureExternal || Type == MCT_VolumeTexture)
			{
				Signature.Add(TEXT("SamplerState"), SamplerName);
			}

			// Large world coordinate inputs also provide the raw value as LWC<Name>.
			const FString LWCName = TEXT("LWC") + Name;
			if (UsesIdentifier(Code, LWCName))
			{
				const TCHAR* LWCType = Type == MCT_LWCScalar ? TEXT("FWSScalar") : Type == MCT_LWCVector2 ? TEXT("FWSVector2")
					: Type == MCT_LWCVector4 ? TEXT("FWSVector4") : TEXT("FWSVector3");
				Signature.Add(LWCType, LWCName);
			}
		}

		for (const FCustomOutput& Output : Expression.AdditionalOutputs)
		{
			if (!Output.OutputName.IsNone())
			{
				Signature.Add(GetReturnType(Output.OutputType), Output.OutputName.ToString(), TEXT("inout "));
			}
		}
		return Signature;
	}

	/** Turns the Code of a Custom node into a function body, adding "return" the same way the material translator does. */
	FString BuildBodyFromCode(const FString& Code)
	{
		FString Body = Code.Replace(TEXT("\r\n"), TEXT("\n")).TrimStartAndEnd();
		if (!Body.Contains(TEXT("return")))
		{
			// Put "return" after the leading comments, e.g. those of the default code.
			int32 Start = 0;
			while (Start < Body.Len())
			{
				const FStringView Rest = FStringView(Body).RightChop(Start);
				int32 End = INDEX_NONE;
				if (FChar::IsWhitespace(Rest[0]))
				{
					++Start;
				}
				else if (Rest.StartsWith(TEXT("//")) && Rest.FindChar(TEXT('\n'), End))
				{
					Start += End + 1;
				}
				else if (Rest.StartsWith(TEXT("/*")) && (End = Rest.Find(TEXT("*/"), 2)) != INDEX_NONE)
				{
					Start += End + 2;
				}
				else
				{
					break;
				}
			}
			Body.InsertAt(Start, TEXT("return "));

			if (!StripComments(Body).TrimEnd().EndsWith(TEXT(";")))
			{
				// A trailing line comment would swallow the semicolon.
				int32 LastLineStart = INDEX_NONE;
				Body.FindLastChar(TEXT('\n'), LastLineStart);
				Body += Body.Mid(LastLineStart + 1).Contains(TEXT("//")) ? TEXT("\n;") : TEXT(";");
			}
		}

		TArray<FString> Lines;
		Body.ParseIntoArray(Lines, TEXT("\n"), false);
		for (FString& Line : Lines)
		{
			if (!Line.IsEmpty())
			{
				Line.InsertAt(0, TEXT('\t'));
			}
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	FString BuildSkeletonBody(ECustomMaterialOutputType OutputType)
	{
		if (OutputType == CMOT_MaterialAttributes)
		{
			return TEXT("\tFMaterialAttributes Result = (FMaterialAttributes)0;\n\treturn Result;");
		}
		return FString::Printf(TEXT("\treturn (%s)0;"), *GetReturnType(OutputType));
	}

	FString BuildShaderSource(const FString& FunctionName, ECustomMaterialOutputType OutputType, const FSignature& Signature, const FString& Body)
	{
		return FString::Printf(TEXT("#pragma once\n\n%s %s(%s)\n{\n%s\n}\n"),
			*GetReturnType(OutputType), *FunctionName, *FString::Join(Signature.Parameters, TEXT(", ")), *Body);
	}
}

namespace CustomHLSLTools
{

bool GetProjectShaderRelativeName(const FString& VirtualPath, FString& OutName)
{
	const FString Prefix = TEXT("/Project/");
	if (!VirtualPath.StartsWith(Prefix, ESearchCase::IgnoreCase) || !VirtualPath.EndsWith(TEXT(".ush"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	OutName = VirtualPath.Mid(Prefix.Len(), VirtualPath.Len() - Prefix.Len() - 4);
	return !OutName.IsEmpty();
}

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

	const FString FunctionName = ToIdentifier(FPaths::GetBaseFilename(FilePath));
	// Code is left as it is, so the parameters have to match its call: the pins of the node and the extra arguments it passes.
	TArray<FCustomInput> Inputs = Expression.Inputs;
	Inputs.RemoveAll([](const FCustomInput& Input) { return Input.InputName.IsNone(); });
	const FSignature Signature = BuildSignature(Expression, Inputs, Expression.Code);
	const FString Source = BuildShaderSource(FunctionName, Expression.OutputType, Signature, BuildSkeletonBody(Expression.OutputType));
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
	FString OldName;
	if (!GetProjectShaderRelativeName(VirtualPath, OldName))
	{
		OutError = LOCTEXT("RenameProjectOnly", "Only files in <Project>/Shaders (/Project/...) can be renamed here.");
		return false;
	}

	FString NewName;
	if (!NormalizeRelativeName(NewRelativeName, NewName, OutError))
	{
		return false;
	}
	if (NewName == OldName)
	{
		return true;
	}

	const FString OldFile = ResolveVirtualShaderPath(VirtualPath, OutError);
	if (OldFile.IsEmpty())
	{
		return false;
	}

	const FString NewVirtualPath = FString::Printf(TEXT("/Project/%s.ush"), *NewName);
	const FString NewFile = FPaths::Combine(GetProjectShaderDirectory(), NewName + TEXT(".ush"));
	if (FPaths::FileExists(NewFile) && !OldFile.Equals(NewFile, ESearchCase::IgnoreCase))
	{
		OutError = FText::Format(LOCTEXT("RenameTargetExists", "File already exists: {0}"), FText::FromString(NewFile));
		return false;
	}
	if (!EnsureProjectShaderDirectory(OutError))
	{
		return false;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(NewFile), true);
	if (!IFileManager::Get().Move(*NewFile, *OldFile, false))
	{
		OutError = FText::Format(LOCTEXT("RenameFailed", "Failed to rename the file to: {0}"), FText::FromString(NewFile));
		return false;
	}

	// Keep the function name in sync with the file name, which is what the node setup looks for.
	const FString OldFunction = ToIdentifier(FPaths::GetBaseFilename(OldName));
	const FString NewFunction = ToIdentifier(FPaths::GetBaseFilename(NewName));
	FString Source;
	if (OldFunction != NewFunction && FFileHelper::LoadFileToString(Source, *NewFile))
	{
		FFileHelper::SaveStringToFile(ReplaceIdentifier(Source, OldFunction, NewFunction), *NewFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	FlushShaderFileCache();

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
			Expression.Code = ReplaceIdentifier(Expression.Code, OldFunction, NewFunction);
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
	if (!NormalizeRelativeName(RelativeName, Name, OutError))
	{
		return false;
	}

	const FString FunctionName = ToIdentifier(FPaths::GetBaseFilename(Name));
	const FString VirtualPath = FString::Printf(TEXT("/Project/%s.ush"), *Name);
	const FString FilePath = FPaths::Combine(GetProjectShaderDirectory(), Name + TEXT(".ush"));

	if (FPaths::FileExists(FilePath))
	{
		OutError = FText::Format(LOCTEXT("AlreadyExists", "File already exists: {0}"), FText::FromString(FilePath));
		return false;
	}
	if (!EnsureProjectShaderDirectory(OutError))
	{
		return false;
	}

	const ECustomMaterialOutputType OutputType = Expression.OutputType;

	// Existing code moves into the function. The default code cannot return FMaterialAttributes, so it is not kept there.
	const bool bKeepCode = !Expression.Code.TrimStartAndEnd().IsEmpty()
		&& !(OutputType == CMOT_MaterialAttributes && Expression.Code == GetDefault<UMaterialExpressionCustom>()->Code);

	// The kept code compiles with the inputs as they are, so no placeholder input is added for it.
	TArray<FCustomInput> Inputs = bKeepCode ? Expression.Inputs : GetInputsForSource(Expression);
	TArray<FCustomInput> NamedInputs = Inputs;
	NamedInputs.RemoveAll([](const FCustomInput& Input) { return Input.InputName.IsNone(); });

	const FSignature Signature = BuildSignature(Expression, NamedInputs, bKeepCode ? Expression.Code : FString());
	const FString Body = bKeepCode ? BuildBodyFromCode(Expression.Code) : BuildSkeletonBody(OutputType);
	// clip() and discard are searched for in Code only, so record them before they move to the file.
	const bool bDiscardsPixels = bKeepCode && Expression.HasPixelDiscard();

	if (!FFileHelper::SaveStringToFile(BuildShaderSource(FunctionName, OutputType, Signature, Body), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FText::Format(LOCTEXT("WriteFailed", "Failed to write file: {0}"), FText::FromString(FilePath));
		return false;
	}
	FlushShaderFileCache();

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
		Expression.Code = BuildCall(FunctionName, Signature.Arguments);
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Description), [&]()
	{
		Expression.Description = FunctionName;
	});
	if (bDiscardsPixels)
	{
		ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, ContainsClipInstruction), [&]()
		{
			Expression.ContainsClipInstruction = CMCI_Yes;
		});
	}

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

	FParsedFunction Function;
	if (!ParseFunction(Source, FPaths::GetBaseFilename(File), Function, OutError))
	{
		return false;
	}

	ECustomMaterialOutputType OutputType;
	if (!TryParseReturnType(Function.ReturnType, OutputType))
	{
		OutError = FText::Format(LOCTEXT("UnsupportedReturnType", "Unsupported return type '{0}' (supported: float, float2, float3, float4, FMaterialAttributes)."), FText::FromString(Function.ReturnType));
		return false;
	}

	TArray<FCustomInput> Inputs;
	TArray<FString> CallArguments;
	TSet<FString> TextureNames;
	for (const FParsedArgument& Argument : Function.Arguments)
	{
		const FName InputName(*Argument.Name);

		// Parameters that the Custom node provides by itself are passed on instead of becoming input pins.
		if (Argument.Type == TEXT("FMaterialPixelParameters") || Argument.Type == TEXT("FMaterialVertexParameters"))
		{
			CallArguments.Add(TEXT("Parameters"));
			continue;
		}
		CallArguments.Add(Argument.Name);

		if (Argument.bOutput)
		{
			if (!Expression.AdditionalOutputs.ContainsByPredicate([InputName](const FCustomOutput& Output) { return Output.OutputName == InputName; }))
			{
				OutError = FText::Format(LOCTEXT("OutParameter", "'{0}' has the out/inout parameter '{1}'. Add it to 'Additional Outputs' first."),
					FText::FromString(Function.Name), FText::FromString(Argument.Name));
				return false;
			}
			continue;
		}
		if (Argument.Type == TEXT("SamplerState") && Argument.Name.EndsWith(TEXT("Sampler")) && TextureNames.Contains(Argument.Name.LeftChop(7)))
		{
			continue;
		}
		if (Argument.Type.StartsWith(TEXT("FWS")) && Argument.Name.StartsWith(TEXT("LWC"))
			&& Inputs.ContainsByPredicate([Name = FName(*Argument.Name.Mid(3))](const FCustomInput& Input) { return Input.InputName == Name; }))
		{
			continue;
		}
		if (Argument.Type.StartsWith(TEXT("Texture")))
		{
			TextureNames.Add(Argument.Name);
		}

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
		Expression.Code = BuildCall(Function.Name, CallArguments);
	});
	ModifyProperty(Expression, GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Description), [&]()
	{
		Expression.Description = Function.Name;
	});

	return true;
}

}

#undef LOCTEXT_NAMESPACE
