#include "Misc/AutomationTest.h"
#include "Global/GlobalUtilFunctions.h"
#include "Math/RandomStream.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbbreviateNumberExactTest,
	"CGR.Number.Abbreviate.Exact",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace AbbreviateNumberExactTests
{
	// 정수 자릿수 문자열만으로 만든 참조 — 앞 3자리를 남기고 버린 자리로 내림/올림/반올림, 단위는 반올림된 값의 자릿수로 고른다
	FString Reference(int64 Value, bool bKorean, ENumberRoundMode Mode)
	{
		const uint64 Abs = (Value < 0) ? (~static_cast<uint64>(Value) + 1ull) : static_cast<uint64>(Value);
		if (Abs < (bKorean ? 10000ull : 1000ull))
		{
			return FText::AsNumber(Value).ToString();
		}

		const FString Digits = FString::Printf(TEXT("%llu"), Abs);
		const FString Dropped = Digits.Mid(3);
		int32 Kept = FCString::Atoi(*Digits.Left(3));
		bool bDroppedNonZero = false;
		for (const TCHAR Ch : Dropped) bDroppedNonZero |= Ch != TEXT('0');
		if (Mode == ENumberRoundMode::Ceil && bDroppedNonZero) ++Kept;
		if (Mode == ENumberRoundMode::Round && Dropped.Len() > 0 && Dropped[0] >= TEXT('5')) ++Kept;

		int32 Exp = Dropped.Len();
		if (Kept == 1000)
		{
			Kept = 100;
			++Exp;
		}
		const int32 Group = bKorean ? 4 : 3;
		static const TCHAR* const KoreanUnits[] = { TEXT(""), TEXT("만"), TEXT("억"), TEXT("조"), TEXT("경") };
		static const TCHAR* const WesternUnits[] = { TEXT(""), TEXT("K"), TEXT("M"), TEXT("B"), TEXT("T"), TEXT("Qa"), TEXT("Qi") };
		const int32 MaxUnit = static_cast<int32>(bKorean ? UE_ARRAY_COUNT(KoreanUnits) : UE_ARRAY_COUNT(WesternUnits)) - 1;
		const int32 TotalDigits = FString::FromInt(Kept).Len() + Exp;
		const int32 UnitIdx = FMath::Min((TotalDigits - 1) / Group, MaxUnit);

		// 가수 = Kept × 10^(Exp - Group×UnitIdx), 소수점은 문자열로 찍는다
		FString Mantissa = FString::FromInt(Kept);
		const int32 Shift = Exp - Group * UnitIdx;
		if (Shift >= 0)
		{
			Mantissa += FString::ChrN(Shift, TEXT('0'));
		}
		else
		{
			while (Mantissa.Len() <= -Shift) Mantissa.InsertAt(0, TEXT('0'));
			Mantissa.InsertAt(Mantissa.Len() + Shift, TEXT('.'));
			while (Mantissa.EndsWith(TEXT("0"))) Mantissa.LeftChopInline(1);
			if (Mantissa.EndsWith(TEXT("."))) Mantissa.LeftChopInline(1);
		}
		return FString(Value < 0 ? TEXT("-") : TEXT("")) + Mantissa + (bKorean ? KoreanUnits : WesternUnits)[UnitIdx];
	}

	const TCHAR* ModeName(ENumberRoundMode Mode)
	{
		return Mode == ENumberRoundMode::Floor ? TEXT("내림") : Mode == ENumberRoundMode::Ceil ? TEXT("올림") : TEXT("반올림");
	}
}

bool FAbbreviateNumberExactTest::RunTest(const FString& Parameters)
{
	using namespace AbbreviateNumberExactTests;
	const ENumberRoundMode Modes[] = { ENumberRoundMode::Floor, ENumberRoundMode::Ceil, ENumberRoundMode::Round };
	auto Shown = [](int64 Value, bool bKorean, ENumberRoundMode Mode)
	{
		return UGlobalUtilFunctions::AbbreviateNumber(Value, bKorean ? ENumberAbbrevStyle::KoreanUnit : ENumberAbbrevStyle::WesternSuffix, Mode).ToString();
	};

	// 고정 기대값 — 옛 double 경로가 틀리던 자리 포함(1,100 올림 1.11K · 4,350,000 내림 4.34M · 99,999,999 내림 9900만/99M)
	struct FCase { int64 Value; bool bKorean; ENumberRoundMode Mode; const TCHAR* Expected; };
	const FCase Cases[] = {
		{ 1000, false, ENumberRoundMode::Floor, TEXT("1K") }, { 1000, false, ENumberRoundMode::Ceil, TEXT("1K") }, { 1000, false, ENumberRoundMode::Round, TEXT("1K") },
		{ 1100, false, ENumberRoundMode::Floor, TEXT("1.1K") }, { 1100, false, ENumberRoundMode::Ceil, TEXT("1.1K") }, { 1100, false, ENumberRoundMode::Round, TEXT("1.1K") },
		{ 4350000, false, ENumberRoundMode::Floor, TEXT("4.35M") }, { 4350000, false, ENumberRoundMode::Ceil, TEXT("4.35M") }, { 4350000, false, ENumberRoundMode::Round, TEXT("4.35M") },
		{ 4350000, true, ENumberRoundMode::Floor, TEXT("435만") }, { 4350000, true, ENumberRoundMode::Ceil, TEXT("435만") }, { 4350000, true, ENumberRoundMode::Round, TEXT("435만") },
		{ 999999, false, ENumberRoundMode::Floor, TEXT("999K") }, { 999999, false, ENumberRoundMode::Ceil, TEXT("1M") }, { 999999, false, ENumberRoundMode::Round, TEXT("1M") },
		{ 999999, true, ENumberRoundMode::Floor, TEXT("99.9만") }, { 999999, true, ENumberRoundMode::Ceil, TEXT("100만") }, { 999999, true, ENumberRoundMode::Round, TEXT("100만") },
		{ 1000000, false, ENumberRoundMode::Floor, TEXT("1M") }, { 1000000, false, ENumberRoundMode::Ceil, TEXT("1M") }, { 1000000, false, ENumberRoundMode::Round, TEXT("1M") },
		{ 1000000, true, ENumberRoundMode::Floor, TEXT("100만") }, { 1000000, true, ENumberRoundMode::Ceil, TEXT("100만") }, { 1000000, true, ENumberRoundMode::Round, TEXT("100만") },
		{ 1000000000, false, ENumberRoundMode::Floor, TEXT("1B") }, { 1000000000, false, ENumberRoundMode::Ceil, TEXT("1B") }, { 1000000000, false, ENumberRoundMode::Round, TEXT("1B") },
		{ 1000000000, true, ENumberRoundMode::Floor, TEXT("10억") }, { 1000000000, true, ENumberRoundMode::Ceil, TEXT("10억") }, { 1000000000, true, ENumberRoundMode::Round, TEXT("10억") },
		{ 99999999, false, ENumberRoundMode::Floor, TEXT("99.9M") }, { 99999999, false, ENumberRoundMode::Ceil, TEXT("100M") },
		{ 99999999, true, ENumberRoundMode::Floor, TEXT("9990만") }, { 99999999, true, ENumberRoundMode::Ceil, TEXT("1억") },
		{ -4350000, false, ENumberRoundMode::Floor, TEXT("-4.35M") }, { 12400, true, ENumberRoundMode::Floor, TEXT("1.24만") },
	};
	for (const FCase& Case : Cases)
	{
		TestEqual(*FString::Printf(TEXT("%lld %s %s"), Case.Value, Case.bKorean ? TEXT("한국식") : TEXT("서양식"), ModeName(Case.Mode)),
			Shown(Case.Value, Case.bKorean, Case.Mode), FString(Case.Expected));
	}

	// 문턱 아래 = 콤마 원본(컬처 그대로)
	for (const int64 Small : { 999ll, 1000ll, 1100ll, 9999ll })
	{
		for (const ENumberRoundMode Mode : Modes)
		{
			TestEqual(*FString::Printf(TEXT("%lld 한국식 %s = 원본"), Small, ModeName(Mode)), Shown(Small, true, Mode), FText::AsNumber(Small).ToString());
		}
	}
	for (const ENumberRoundMode Mode : Modes)
	{
		TestEqual(*FString::Printf(TEXT("999 서양식 %s = 원본"), ModeName(Mode)), Shown(999, false, Mode), FText::AsNumber(999).ToString());
	}

	// 정수 참조와 교차 확인 — 10의 거듭제곱·그 ±1·자릿수마다 무작위·int64 끝값
	TArray<int64> Values = { MAX_int64, MIN_int64 };
	FRandomStream Rng(20261028);
	for (int32 Exp = 3; Exp <= 18; ++Exp)
	{
		int64 Power = 1;
		for (int32 Step = 0; Step < Exp; ++Step) Power *= 10;
		Values.Append({ Power - 1, Power, Power + 1, Power + Power / 10, -Power });
		// 10^18 자리는 int64 상한(9.22e18) 아래로만
		const float MaxFraction = Exp == 18 ? 9.2f : 9.999f;
		for (int32 Index = 0; Index < 40; ++Index)
		{
			Values.Add(static_cast<int64>(static_cast<double>(Power) * static_cast<double>(Rng.FRandRange(1.0f, MaxFraction))));
		}
	}
	int32 Mismatches = 0;
	FString FirstMismatch;
	for (const int64 Value : Values)
	{
		for (const bool bKorean : { true, false })
		{
			for (const ENumberRoundMode Mode : Modes)
			{
				const FString Actual = Shown(Value, bKorean, Mode);
				const FString Expected = Reference(Value, bKorean, Mode);
				if (Actual != Expected && Mismatches++ == 0)
				{
					FirstMismatch = FString::Printf(TEXT("%lld %s %s: %s ≠ %s"), Value, bKorean ? TEXT("한국식") : TEXT("서양식"), ModeName(Mode), *Actual, *Expected);
				}
			}
		}
	}
	TestTrue(*FString::Printf(TEXT("교차 표본 수 %d"), Values.Num()), Values.Num() > 600);
	TestEqual(*FString::Printf(TEXT("정수 참조와 어긋난 수 (첫 사례: %s)"), *FirstMismatch), Mismatches, 0);
	return true;
}

#endif
