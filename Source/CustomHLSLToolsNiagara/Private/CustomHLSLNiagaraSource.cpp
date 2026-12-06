#include "CustomHLSLNiagaraSource.h"

#include "Internationalization/Regex.h"

#define LOCTEXT_NAMESPACE "CustomHLSLToolsNiagara"

namespace
{
	/** The namespaces of Niagara variables. */
	const TCHAR* const NiagaraNamespaces[] =
	{
		TEXT("Particles"), TEXT("Emitter"), TEXT("System"), TEXT("Engine"), TEXT("Module"), TEXT("User"), TEXT("Transient"), TEXT("Local"),
	};
}

namespace CustomHLSLNiagara
{

bool IsIdentifierChar(TCHAR Char)
{
	return FChar::IsAlnum(Char) || Char == TEXT('_');
}

FString BlankCommentsAndStrings(const FString& Source)
{
	FString Result = Source;
	const int32 Length = Source.Len();
	for (int32 Index = 0; Index < Length; ++Index)
	{
		const TCHAR Char = Source[Index];
		const TCHAR Next = Index + 1 < Length ? Source[Index + 1] : TEXT('\0');
		if (Char == TEXT('/') && Next == TEXT('/'))
		{
			for (; Index < Length && Source[Index] != TEXT('\n'); ++Index)
			{
				Result[Index] = TEXT(' ');
			}
		}
		else if (Char == TEXT('/') && Next == TEXT('*'))
		{
			for (; Index < Length && !(Source[Index] == TEXT('*') && Index + 1 < Length && Source[Index + 1] == TEXT('/')); ++Index)
			{
				if (Source[Index] != TEXT('\n'))
				{
					Result[Index] = TEXT(' ');
				}
			}
			if (Index < Length)
			{
				Result[Index] = TEXT(' ');
				if (Index + 1 < Length)
				{
					Result[Index + 1] = TEXT(' ');
				}
				++Index;
			}
		}
		else if (Char == TEXT('"'))
		{
			Result[Index] = TEXT(' ');
			for (++Index; Index < Length && Source[Index] != TEXT('"') && Source[Index] != TEXT('\n'); ++Index)
			{
				if (Source[Index] == TEXT('\\') && Index + 1 < Length)
				{
					Result[Index++] = TEXT(' ');
				}
				Result[Index] = TEXT(' ');
			}
			if (Index < Length && Source[Index] == TEXT('"'))
			{
				Result[Index] = TEXT(' ');
			}
		}
	}
	return Result;
}

bool FindFunctionSpan(const FString& Source, const FString& FunctionName, FFunctionSpan& OutSpan, FText& OutError)
{
	const FString Code = BlankCommentsAndStrings(Source);
	const int32 Length = Code.Len();

	int32 Search = 0;
	int32 NamePos = INDEX_NONE;
	int32 Open = INDEX_NONE;
	while (Open == INDEX_NONE)
	{
		NamePos = Code.Find(FunctionName, ESearchCase::CaseSensitive, ESearchDir::FromStart, Search);
		if (NamePos == INDEX_NONE)
		{
			break;
		}
		Search = NamePos + 1;

		const int32 NameEnd = NamePos + FunctionName.Len();
		if ((NamePos > 0 && IsIdentifierChar(Code[NamePos - 1])) || (NameEnd < Length && IsIdentifierChar(Code[NameEnd])))
		{
			continue;
		}

		// The name must be followed by an argument list and then by the body, not by a semicolon.
		int32 Cursor = NameEnd;
		while (Cursor < Length && FChar::IsWhitespace(Code[Cursor]))
		{
			++Cursor;
		}
		if (Cursor >= Length || Code[Cursor] != TEXT('('))
		{
			continue;
		}
		int32 Depth = 0;
		for (; Cursor < Length; ++Cursor)
		{
			Depth += Code[Cursor] == TEXT('(') ? 1 : Code[Cursor] == TEXT(')') ? -1 : 0;
			if (Depth == 0)
			{
				break;
			}
		}
		for (++Cursor; Cursor < Length && FChar::IsWhitespace(Code[Cursor]); ++Cursor)
		{
		}
		if (Cursor < Length && Code[Cursor] == TEXT('{'))
		{
			Open = Cursor;
		}
	}

	int32 Close = INDEX_NONE;
	int32 Depth = 0;
	for (int32 Index = Open; Open != INDEX_NONE && Index < Length; ++Index)
	{
		Depth += Code[Index] == TEXT('{') ? 1 : Code[Index] == TEXT('}') ? -1 : 0;
		if (Depth == 0)
		{
			Close = Index;
			break;
		}
	}
	if (Open == INDEX_NONE || Close == INDEX_NONE)
	{
		OutError = FText::Format(LOCTEXT("NoBody", "Could not find the body of the function '{0}' in the file."), FText::FromString(FunctionName));
		return false;
	}

	// The return type is the identifier before the name.
	int32 Start = NamePos;
	while (Start > 0 && FChar::IsWhitespace(Code[Start - 1]))
	{
		--Start;
	}
	while (Start > 0 && IsIdentifierChar(Code[Start - 1]))
	{
		--Start;
	}

	OutSpan.Start = Start;
	OutSpan.Open = Open;
	OutSpan.Close = Close;
	return true;
}

int32 CountFunctionDefinitions(const FString& Source)
{
	static const TSet<FString> Keywords = { TEXT("if"), TEXT("for"), TEXT("while"), TEXT("switch"), TEXT("else"), TEXT("return") };

	const FString Code = BlankCommentsAndStrings(Source);
	const FRegexPattern Pattern(TEXT("([A-Za-z_]\\w*)\\s+([A-Za-z_]\\w*)\\s*\\(([^)]*)\\)\\s*\\{"));
	FRegexMatcher Matcher(Pattern, Code);

	int32 Count = 0;
	while (Matcher.FindNext())
	{
		Count += Keywords.Contains(Matcher.GetCaptureGroup(1)) ? 0 : 1;
	}
	return Count;
}

bool IsNiagaraNamespace(const FString& Name)
{
	for (const TCHAR* Candidate : NiagaraNamespaces)
	{
		if (Name == Candidate)
		{
			return true;
		}
	}
	return false;
}

bool UsesNiagaraVariable(const FString& Code)
{
	const FString Blanked = BlankCommentsAndStrings(Code);
	for (const TCHAR* Namespace : NiagaraNamespaces)
	{
		const FString Prefix = FString(Namespace) + TEXT(".");
		int32 Search = 0;
		for (int32 Found = Blanked.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, Search); Found != INDEX_NONE;
			Found = Blanked.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, Search))
		{
			if (Found == 0 || !IsIdentifierChar(Blanked[Found - 1]))
			{
				return true;
			}
			Search = Found + 1;
		}
	}
	return false;
}

bool TryGetBoundVariable(const FString& ParameterName, FString& OutVariable)
{
	int32 Separator = INDEX_NONE;
	if (!ParameterName.FindChar(TEXT('_'), Separator) || Separator == ParameterName.Len() - 1)
	{
		return false;
	}

	const FString Namespace = ParameterName.Left(Separator);
	if (!IsNiagaraNamespace(Namespace))
	{
		return false;
	}

	FString Name = ParameterName.Mid(Separator + 1);
	Name.ReplaceInline(TEXT("__"), TEXT("\x01"), ESearchCase::CaseSensitive);
	Name.ReplaceInline(TEXT("_"), TEXT("."), ESearchCase::CaseSensitive);
	Name.ReplaceInline(TEXT("\x01"), TEXT("_"), ESearchCase::CaseSensitive);
	OutVariable = Namespace + TEXT(".") + Name;
	return true;
}

FString GetBoundParameterName(const FString& Variable)
{
	int32 Separator = INDEX_NONE;
	if (!Variable.FindChar(TEXT('.'), Separator))
	{
		return Variable;
	}

	FString Name = Variable.Mid(Separator + 1);
	Name.ReplaceInline(TEXT("_"), TEXT("__"), ESearchCase::CaseSensitive);
	Name.ReplaceInline(TEXT("."), TEXT("_"), ESearchCase::CaseSensitive);
	return Variable.Left(Separator) + TEXT("_") + Name;
}

}

#undef LOCTEXT_NAMESPACE
