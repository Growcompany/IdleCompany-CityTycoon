#include "Data/CloudCommerceRules.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Class.h"
#include "UObject/ReflectedTypeAccessors.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	FString CommerceSerializeCondensed(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	TSharedRef<FJsonObject> CommerceRankingProfileObject(const FRankingProfileFields& Profile)
	{
		// 서버 parseProfile 은 음수 정수를 400 으로 거절한다 ― 세이브 값이 잘못돼도 보고 전체가 막히지 않게 0 으로 올린다
		const TSharedRef<FJsonObject> ProfileObject = MakeShared<FJsonObject>();
		ProfileObject->SetNumberField(TEXT("hq"), FMath::Max(0, Profile.HQLevel));
		ProfileObject->SetNumberField(TEXT("ct"), FMath::Max(0, Profile.CompanyTitle));
		ProfileObject->SetNumberField(TEXT("bc"), FMath::Max(0, Profile.BuildingCount));
		ProfileObject->SetNumberField(TEXT("mt"), FMath::Max(0, Profile.MaxTier));
		ProfileObject->SetNumberField(TEXT("ec"), FMath::Max(0, Profile.EmployeeCount));
		ProfileObject->SetNumberField(TEXT("pi"), FMath::Max(0, Profile.ProfileImageID));
		// rev 는 int64 라 문자열이다 ― 나머지 프로필 필드(숫자)와 달리 JSON 숫자로는 정밀도를 잃는다
		ProfileObject->SetStringField(TEXT("rev"), FCloudEconomyData::Int64ToString(FMath::Max<int64>(0, Profile.TotalRevenue)));
		return ProfileObject;
	}

	int32 CommerceClampToInt32(double Raw)
	{
		return static_cast<int32>(FMath::Clamp(Raw, static_cast<double>(MIN_int32), static_cast<double>(MAX_int32)));
	}
}

ECloudOpResolution FCloudCommerceRules::Classify(const FCloudOpResult& Result)
{
	if (Result.bOk)
	{
		return ECloudOpResolution::Succeeded;
	}

	// 응답을 못 받았거나(0) 서버가 일시적으로 거절한 상태 코드 ― 기존 보상·가속 저널과 같은 집합이다
	const int32 Status = Result.HttpStatus;
	if (Status == 0 || Status == 401 || Status == 403 || Status == 408 || Status == 429 || Status >= 500)
	{
		return ECloudOpResolution::Unresolved;
	}
	return ECloudOpResolution::Rejected;
}

float FCloudCommerceRules::RetryDelaySeconds(int32 Attempt)
{
	return Attempt <= 1 ? 5.0f : Attempt == 2 ? 10.0f : Attempt == 3 ? 30.0f : 60.0f;
}

// ===== 상점 =====

FString FCloudCommerceRules::BuildShopPurchaseBody(const FShopPurchaseTransaction& Transaction)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), Transaction.OpId);
	Body->SetStringField(TEXT("rowName"), Transaction.RowName.ToString());
	return CommerceSerializeCondensed(Body);
}

bool FCloudCommerceRules::ParseShopPurchaseResult(const TSharedPtr<FJsonObject>& Result, FShopPurchaseServerResult& Out, FString& OutError)
{
	OutError.Reset();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	FShopPurchaseServerResult Parsed;

	FString RowName;
	if (Result->TryGetStringField(TEXT("rowName"), RowName) && !RowName.IsEmpty())
	{
		Parsed.RowName = FName(*RowName);
	}

	const TSharedPtr<FJsonObject>* SpentObject = nullptr;
	if (!Result->TryGetObjectField(TEXT("spent"), SpentObject) || !SpentObject || !SpentObject->IsValid())
	{
		OutError = TEXT("result.spent 없음");
		return false;
	}

	FString Currency;
	if (!(*SpentObject)->TryGetStringField(TEXT("currency"), Currency) || Currency.IsEmpty())
	{
		OutError = TEXT("result.spent.currency 없음");
		return false;
	}
	Parsed.SpentCurrency = FName(*Currency);

	// 가격은 int64 십진 문자열 ― 실패를 0 으로 삼키면 Money 행이 공짜로 팔린다
	FString Amount;
	if (!(*SpentObject)->TryGetStringField(TEXT("amount"), Amount) ||
		!FCloudEconomyData::ParseInt64(Amount, Parsed.SpentAmount) || Parsed.SpentAmount < 0)
	{
		OutError = FString::Printf(TEXT("result.spent.amount 파싱 실패 ('%s')"), *Amount);
		return false;
	}

	const TSharedPtr<FJsonObject>* GrantedObject = nullptr;
	if (Result->TryGetObjectField(TEXT("granted"), GrantedObject) && GrantedObject && GrantedObject->IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*GrantedObject)->Values)
		{
			if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Number)
			{
				OutError = FString::Printf(TEXT("result.granted.%s 가 숫자가 아님"), *Pair.Key);
				return false;
			}
			Parsed.Granted.Add(FName(*Pair.Key), CommerceClampToInt32(Pair.Value->AsNumber()));
		}
	}

	double Remaining = -1.0;
	if (Result->TryGetNumberField(TEXT("remainingCount"), Remaining))
	{
		Parsed.RemainingCount = CommerceClampToInt32(Remaining);
	}
	Result->TryGetBoolField(TEXT("moneyTrusted"), Parsed.bMoneyTrusted);

	Out = MoveTemp(Parsed);
	return true;
}

int64 FCloudCommerceRules::MoneyToDeduct(const FShopPurchaseServerResult& Result)
{
	return Result.SpentCurrency == FName(TEXT("Money")) ? FMath::Max<int64>(0, Result.SpentAmount) : 0;
}

int64 FCloudCommerceRules::ClampDeduction(int64 Balance, int64 Amount)
{
	return FMath::Min(FMath::Max<int64>(0, Balance), FMath::Max<int64>(0, Amount));
}

EShopJournalStep FCloudCommerceRules::ResolveShopJournal(
	TArray<FShopPurchaseTransaction>& Pending,
	const FString& OpId,
	const FCloudOpResult& Result,
	FShopPurchaseServerResult& OutResult,
	bool& bOutUsedQuote)
{
	OutResult = FShopPurchaseServerResult();
	bOutUsedQuote = false;

	const int32 Index = Pending.IndexOfByPredicate(
		[&OpId](const FShopPurchaseTransaction& Entry) { return Entry.OpId == OpId; });
	if (Index == INDEX_NONE)
	{
		return EShopJournalStep::Missing;
	}

	switch (Classify(Result))
	{
	case ECloudOpResolution::Unresolved:
		return EShopJournalStep::Retry;
	case ECloudOpResolution::Rejected:
		Pending.RemoveAt(Index);
		return EShopJournalStep::Rejected;
	default:
		break;
	}

	const FShopPurchaseTransaction Journal = Pending[Index];
	FString ParseError;
	if (!ParseShopPurchaseResult(Result.Result, OutResult, ParseError))
	{
		// 서버는 구매를 확정했다 ― 응답을 못 읽었다고 Money 를 안 빼면 무료 구매가 된다. 요청 때 견적으로 뺀다
		OutResult = FShopPurchaseServerResult();
		OutResult.RowName = Journal.RowName;
		const UEnum* CurrencyEnum = StaticEnum<EShopCurrency>();
		OutResult.SpentCurrency = CurrencyEnum
			? FName(*CurrencyEnum->GetNameStringByValue(static_cast<int64>(Journal.QuotedCurrency)))
			: NAME_None;
		OutResult.SpentAmount = Journal.QuotedPrice;
		bOutUsedQuote = true;
	}

	Pending.RemoveAt(Index);
	return EShopJournalStep::Applied;
}

// ===== 쿠폰 =====

bool FCloudCommerceRules::NormalizeCouponCode(const FString& Raw, FString& OutCode)
{
	// 서버 RAW_CODE_MAX_LENGTH(64) · CODE_RE(^[A-Z0-9]{6,16}$) 와 같은 경계
	if (Raw.IsEmpty() || Raw.Len() > 64)
	{
		return false;
	}

	FString Stripped;
	Stripped.Reserve(Raw.Len());
	for (const TCHAR Character : Raw)
	{
		if (FChar::IsWhitespace(Character) || Character == TEXT('-'))
		{
			continue;
		}
		// 대문자화 전에 ASCII 만 통과시킨다 ― 대문자화로 글자 수가 바뀌는 문자가 다른 코드로 새지 않게(서버와 같은 이유)
		const bool bAsciiAlnum = (Character >= TEXT('0') && Character <= TEXT('9'))
			|| (Character >= TEXT('A') && Character <= TEXT('Z'))
			|| (Character >= TEXT('a') && Character <= TEXT('z'));
		if (!bAsciiAlnum)
		{
			return false;
		}
		Stripped.AppendChar(FChar::ToUpper(Character));
	}

	if (Stripped.Len() < 6 || Stripped.Len() > 16)
	{
		return false;
	}

	OutCode = MoveTemp(Stripped);
	return true;
}

FString FCloudCommerceRules::BuildCouponBody(const FString& OpId, const FString& Code)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), OpId);
	Body->SetStringField(TEXT("code"), Code);
	return CommerceSerializeCondensed(Body);
}

bool FCloudCommerceRules::ParseCouponResult(const TSharedPtr<FJsonObject>& Result, FString& OutCampaign,
	TArray<FCouponReward>& OutRewards, FString& OutError)
{
	OutError.Reset();
	OutCampaign.Reset();
	OutRewards.Reset();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	Result->TryGetStringField(TEXT("campaign"), OutCampaign);

	const TArray<TSharedPtr<FJsonValue>>* RewardValues = nullptr;
	if (!Result->TryGetArrayField(TEXT("rewards"), RewardValues) || !RewardValues)
	{
		OutError = TEXT("result.rewards 배열 없음");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *RewardValues)
	{
		const TSharedPtr<FJsonObject>* RewardObject = nullptr;
		FCouponReward Reward;
		if (!Value.IsValid() || !Value->TryGetObject(RewardObject) || !RewardObject || !RewardObject->IsValid())
		{
			OutRewards.Add(Reward);
			continue;
		}

		FString Type;
		FString Key;
		double Amount = 0.0;
		(*RewardObject)->TryGetStringField(TEXT("type"), Type);
		(*RewardObject)->TryGetStringField(TEXT("key"), Key);
		(*RewardObject)->TryGetNumberField(TEXT("amount"), Amount);
		Reward.Key = Key.IsEmpty() ? NAME_None : FName(*Key);
		Reward.Amount = CommerceClampToInt32(Amount);

		if (Reward.Amount > 0)
		{
			if (Type == TEXT("resource") && Key == TEXT("Diamond"))
			{
				Reward.Kind = FCouponReward::EKind::Diamond;
			}
			else if (Type == TEXT("resource") && Key == TEXT("Mileage"))
			{
				Reward.Kind = FCouponReward::EKind::Mileage;
			}
			else if (Type == TEXT("item") && FCloudEconomyData::ItemTypeFromName(Reward.Key, Reward.Item))
			{
				Reward.Kind = FCouponReward::EKind::Item;
			}
		}
		OutRewards.Add(Reward);
	}

	return true;
}

bool FCloudCommerceRules::ShouldReuseCouponOpId(const FCloudOpResult& Result)
{
	return !Result.bOk
		&& Classify(Result) == ECloudOpResolution::Unresolved
		&& Result.HttpStatus != 429
		&& Result.Code != CloudErr::CouponRateLimited;
}

// ===== 랭킹 =====

FString FCloudCommerceRules::BuildRankingProfileSignature(const FRankingProfileFields& Profile)
{
	return CommerceSerializeCondensed(CommerceRankingProfileObject(Profile));
}

FString FCloudCommerceRules::BuildRankingReportBody(const FString& OpId, int64 MarketCap, int64 WeeklyDelta, const FRankingProfileFields& Profile)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("opId"), OpId);
	Body->SetStringField(TEXT("marketCap"), FCloudEconomyData::Int64ToString(FMath::Max<int64>(0, MarketCap)));
	Body->SetStringField(TEXT("weeklyRevenueDelta"), FCloudEconomyData::Int64ToString(FMath::Max<int64>(0, WeeklyDelta)));
	Body->SetObjectField(TEXT("profile"), CommerceRankingProfileObject(Profile));
	return CommerceSerializeCondensed(Body);
}

int64 FCloudCommerceRules::AddWeeklyRevenue(int64 Buffer, int64 Delta)
{
	const int64 Base = FMath::Max<int64>(0, Buffer);
	if (Delta <= 0)
	{
		return Base;
	}
	return Delta > MAX_int64 - Base ? MAX_int64 : Base + Delta;
}

ERankingReportStep FCloudCommerceRules::ApplyRankingOutcome(int64& InOutUnreportedWeekly, const FRankingReportTransaction& Journal, const FCloudOpResult& Result)
{
	switch (Classify(Result))
	{
	case ECloudOpResolution::Unresolved:
		// 같은 opId·같은 바디로 다시 보낸다 ― 저널 몫은 저널에 남는다
		return ERankingReportStep::Retry;
	case ECloudOpResolution::Rejected:
		// 서버에 쌓이지 않았다 ― 저널 몫을 누산분으로 돌려 다음 보고가 새 opId 로 싣는다
		InOutUnreportedWeekly = AddWeeklyRevenue(InOutUnreportedWeekly, Journal.WeeklyDelta);
		return ERankingReportStep::Rejected;
	default:
		break;
	}

	// 계약상 항상 온다 ― 못 읽으면 집계된 쪽으로 본다(같은 증분을 다시 보내 두 번 쌓는 것보다 덜 나쁘다)
	bool bAccepted = true;
	if (Result.Result.IsValid())
	{
		Result.Result->TryGetBoolField(TEXT("accepted"), bAccepted);
	}
	if (!bAccepted)
	{
		// 서버 60초 가드 ― 영수증이 없으므로 저널 몫은 누산분으로 돌아간다
		InOutUnreportedWeekly = AddWeeklyRevenue(InOutUnreportedWeekly, Journal.WeeklyDelta);
		return ERankingReportStep::Throttled;
	}

	// 수락(리플레이 포함) ― 저널 몫은 서버 누계에 들어갔다. 보고가 나가 있던 동안 쌓인 누산분은 그대로 남는다
	return ERankingReportStep::Accepted;
}
