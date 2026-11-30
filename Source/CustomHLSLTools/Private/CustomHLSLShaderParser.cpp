#include "CustomHLSLShaderParser.h"

#include "Internationalization/Regex.h"

#define LOCTEXT_NAMESPACE "CustomHLSLTools"

namespace
{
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
}

namespace CustomHLSLTools
{

bool ParseShaderFunction(const FString& Source, const FString& PreferredName, FParsedShaderFunction& OutFunction, FText& OutError)
{
	static const TSet<FString> Keywords = { TEXT("if"), TEXT("for"), TEXT("while"), TEXT("switch"), TEXT("else"), TEXT("return") };
	static const TSet<FString> Modifiers = { TEXT("in"), TEXT("out"), TEXT("inout"), TEXT("uniform"), TEXT("const"), TEXT("static"), TEXT("precise"), TEXT("volatile") };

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

	OutFunction.Parameters.Reset();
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

		FShaderFunctionParameter Parameter;
		Parameter.Name = Tokens.Last();
		Parameter.Name.RemoveFromEnd(TEXT("]"));
		if (Parameter.Name.FindChar(TEXT('['), Cut))
		{
			Parameter.Name.LeftInline(Cut);
		}
		Tokens.Pop();

		if (Tokens.Contains(TEXT("inout")))
		{
			Parameter.Qualifier = EShaderParameterQualifier::InOut;
		}
		else if (Tokens.Contains(TEXT("out")))
		{
			Parameter.Qualifier = EShaderParameterQualifier::Out;
		}

		TArray<FString> TypeTokens;
		for (const FString& Token : Tokens)
		{
			if (!Modifiers.Contains(Token))
			{
				TypeTokens.Add(Token);
			}
		}
		Parameter.Type = FString::Join(TypeTokens, TEXT(" "));

		if (!IsValidIdentifier(Parameter.Name) || Parameter.Type.IsEmpty())
		{
			OutError = FText::Format(LOCTEXT("BadArgument", "Cannot read the argument '{0}'."), FText::FromString(Argument.TrimStartAndEnd()));
			return false;
		}
		OutFunction.Parameters.Add(Parameter);
	}

	return true;
}

}

#undef LOCTEXT_NAMESPACE
