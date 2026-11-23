#pragma once

#include "CoreMinimal.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"

namespace CGRTableSetCell
{
	inline FString DecodeEscapedNewlines(const FString& Value)
	{
		FString Decoded;
		Decoded.Reserve(Value.Len());
		for (int32 Index = 0; Index < Value.Len(); ++Index)
		{
			if (Value[Index] == TEXT('\\') && Index + 1 < Value.Len())
			{
				if (Value[Index + 1] == TEXT('n'))
				{
					Decoded.AppendChar(TEXT('\n'));
					++Index;
					continue;
				}
				if (Value[Index + 1] == TEXT('\\'))
				{
					Decoded.AppendChar(TEXT('\\'));
					++Index;
					continue;
				}
			}
			Decoded.AppendChar(Value[Index]);
		}
		return Decoded;
	}

	inline FText MakeTextValue(const FText& Old, const FString& Value)
	{
		const FString Decoded = DecodeEscapedNewlines(Value);
		const FString Namespace = FTextInspector::GetNamespace(Old).Get(FString());
		const FString Key = FTextInspector::GetKey(Old).Get(FString());
		return Key.IsEmpty() ? FText::FromString(Decoded)
			: FInternationalization::ForUseOnlyByLocMacroAndGraphNodeTextLiterals_CreateText(*Decoded, *Namespace, *Key);
	}
}
