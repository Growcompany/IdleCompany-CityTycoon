#include "Data/RankingReadRules.h"

#include "Data/CloudEconomyData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Misc/SecureHash.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	const TCHAR* const RankingReadMarketCapBoard = TEXT("marketCap");
	const TCHAR* const RankingReadWeeklyBoard = TEXT("weeklyRevenue");

	// 서버 `/ranking/around` 의 radius 허용 범위
	constexpr int32 RankingReadMaxAroundRadius = 10;

	FString RankingReadSerializeCondensed(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	bool RankingReadParseBoard(const TSharedPtr<FJsonObject>& Result, FString& OutBoard, int32& OutTab, FString& OutError)
	{
		if (!Result->TryGetStringField(TEXT("board"), OutBoard))
		{
			OutError = TEXT("result.board 없음");
			return false;
		}
		OutTab = FRankingReadRules::TabFromBoardName(OutBoard);
		if (OutTab == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("result.board 를 모름 ('%s')"), *OutBoard);
			return false;
		}
		return true;
	}

	// 빠진 점수는 기본값(0), 있는데 십진 문자열이 아니면 실패 ― 시총이 조용히 0 으로 보이는 걸 막는다
	bool RankingReadParseScore(const FJsonObject& Object, const FString& Path, int64& OutScore, FString& OutError)
	{
		const TSharedPtr<FJsonValue> Value = Object.TryGetField(TEXT("score"));
		if (!Value.IsValid() || Value->IsNull())
		{
			return true;
		}

		FString Text;
		int64 Parsed = 0;
		if (Value->Type != EJson::String || !Value->TryGetString(Text) || !FCloudEconomyData::ParseInt64(Text, Parsed))
		{
			OutError = FString::Printf(TEXT("%s.score 가 int64 십진 문자열이 아님"), *Path);
			return false;
		}
		OutScore = Parsed;
		return true;
	}

	bool RankingReadParseEntry(const TSharedPtr<FJsonValue>& Value, const FString& Path, FRankingEntry& Out, FString& OutError)
	{
		const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(ObjectPtr) || !ObjectPtr || !ObjectPtr->IsValid())
		{
			OutError = FString::Printf(TEXT("%s 가 객체가 아님"), *Path);
			return false;
		}
		const FJsonObject& Object = **ObjectPtr;

		FRankingEntry Entry;
		Object.TryGetStringField(TEXT("pid"), Entry.Pid);
		Object.TryGetNumberField(TEXT("rank"), Entry.Rank);
		if (!RankingReadParseScore(Object, Path, Entry.TotalRevenue, OutError))
		{
			return false;
		}

		// 서버는 위생 처리 후 비면 "" 를 보낸다 ― 이름 없는 행은 "???" 로 표시한다
		Object.TryGetStringField(TEXT("dn"), Entry.DisplayName);
		if (Entry.DisplayName.IsEmpty())
		{
			Entry.DisplayName = TEXT("???");
		}

		Object.TryGetNumberField(TEXT("hq"), Entry.HQLevel);
		Object.TryGetNumberField(TEXT("bc"), Entry.BuildingCount);
		Object.TryGetNumberField(TEXT("mt"), Entry.MaxTier);
		Object.TryGetNumberField(TEXT("ec"), Entry.EmployeeCount);
		Object.TryGetNumberField(TEXT("pi"), Entry.ProfileImageID);

		// 서버가 이 빌드보다 앞선 호칭을 보내도 범위 밖 enum 값을 만들지 않는다
		int32 TitleValue = 0;
		const UEnum* TitleEnum = StaticEnum<ECompanyTitle>();
		if (Object.TryGetNumberField(TEXT("ct"), TitleValue) && TitleEnum && TitleEnum->IsValidEnumValue(TitleValue))
		{
			Entry.CompanyTitle = static_cast<ECompanyTitle>(TitleValue);
		}

		Out = MoveTemp(Entry);
		return true;
	}

	bool RankingReadParseEntries(const TSharedPtr<FJsonObject>& Result, const TCHAR* FieldName, bool bRequired,
		TArray<FRankingEntry>& Out, FString& OutError)
	{
		Out.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Result->TryGetArrayField(FieldName, Values) || !Values)
		{
			if (bRequired)
			{
				OutError = FString::Printf(TEXT("result.%s 배열 없음"), FieldName);
				return false;
			}
			return true;
		}

		Out.Reserve(Values->Num());
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			FRankingEntry Entry;
			if (!RankingReadParseEntry((*Values)[Index], FString::Printf(TEXT("result.%s[%d]"), FieldName, Index), Entry, OutError))
			{
				return false;
			}
			Out.Add(MoveTemp(Entry));
		}
		return true;
	}

	bool RankingReadToSnapshotJson(const FCitySnapshot& Snapshot, TSharedRef<FJsonObject>& OutJson)
	{
		return FJsonObjectConverter::UStructToJsonObject(FCitySnapshot::StaticStruct(), &Snapshot, OutJson);
	}
}

// ===== 보드 =====

FString FRankingReadRules::BoardNameFromTab(int32 TabIndex)
{
	switch (TabIndex)
	{
	case MarketCapTab:
		return RankingReadMarketCapBoard;
	case WeeklyRevenueTab:
		return RankingReadWeeklyBoard;
	default:
		return FString();
	}
}

int32 FRankingReadRules::TabFromBoardName(const FString& BoardName)
{
	if (BoardName.Equals(RankingReadMarketCapBoard, ESearchCase::CaseSensitive))
	{
		return MarketCapTab;
	}
	if (BoardName.Equals(RankingReadWeeklyBoard, ESearchCase::CaseSensitive))
	{
		return WeeklyRevenueTab;
	}
	return INDEX_NONE;
}

FString FRankingReadRules::BuildTopPath(int32 TabIndex)
{
	const FString Board = BoardNameFromTab(TabIndex);
	return Board.IsEmpty() ? FString() : FString::Printf(TEXT("/ranking/top?board=%s"), *Board);
}

FString FRankingReadRules::BuildAroundPath(int32 TabIndex, int32 Radius)
{
	const FString Board = BoardNameFromTab(TabIndex);
	return Board.IsEmpty()
		? FString()
		: FString::Printf(TEXT("/ranking/around?board=%s&radius=%d"), *Board, FMath::Clamp(Radius, 0, RankingReadMaxAroundRadius));
}

bool FRankingReadRules::ParseTopResult(const TSharedPtr<FJsonObject>& Result, FRankingTopResult& Out, FString& OutError)
{
	OutError.Reset();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	FRankingTopResult Parsed;
	if (!RankingReadParseBoard(Result, Parsed.Board, Parsed.TabIndex, OutError))
	{
		return false;
	}
	Result->TryGetStringField(TEXT("boardKey"), Parsed.BoardKey);
	Result->TryGetStringField(TEXT("weekKey"), Parsed.WeekKey);
	Result->TryGetNumberField(TEXT("builtAt"), Parsed.BuiltAt);
	Result->TryGetBoolField(TEXT("final"), Parsed.bFinal);

	if (!RankingReadParseEntries(Result, TEXT("entries"), /*bRequired=*/true, Parsed.Entries, OutError))
	{
		return false;
	}

	Out = MoveTemp(Parsed);
	return true;
}

bool FRankingReadRules::ParseAroundResult(const TSharedPtr<FJsonObject>& Result, FRankingAroundResult& Out, FString& OutError)
{
	OutError.Reset();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	FRankingAroundResult Parsed;
	if (!RankingReadParseBoard(Result, Parsed.Board, Parsed.TabIndex, OutError))
	{
		return false;
	}
	Result->TryGetStringField(TEXT("boardKey"), Parsed.BoardKey);

	const TSharedPtr<FJsonObject>* MeObject = nullptr;
	if (Result->TryGetObjectField(TEXT("me"), MeObject) && MeObject && MeObject->IsValid())
	{
		// 순위가 없는 `me` 객체는 계약 위반 ― 내 카드에 0위를 띄우지 않는다
		if (!(*MeObject)->TryGetNumberField(TEXT("rank"), Parsed.Rank) || Parsed.Rank <= 0)
		{
			OutError = TEXT("result.me.rank 가 양의 정수가 아님");
			return false;
		}
		if (!RankingReadParseScore(**MeObject, TEXT("result.me"), Parsed.Score, OutError))
		{
			return false;
		}
		Parsed.bRanked = true;
	}

	if (!RankingReadParseEntries(Result, TEXT("above"), /*bRequired=*/false, Parsed.Above, OutError) ||
		!RankingReadParseEntries(Result, TEXT("below"), /*bRequired=*/false, Parsed.Below, OutError))
	{
		return false;
	}

	Out = MoveTemp(Parsed);
	return true;
}

// ===== 도시 스냅샷 =====

const TArray<FString>& FRankingReadRules::CitySnapshotCanonicalKeys()
{
	static const TArray<FString> Keys = {
		TEXT("version"),
		TEXT("hQLevel"),
		TEXT("companyTitle"),
		TEXT("buildings"),
		TEXT("clearedCompanyKeys"),
		TEXT("totalEmployees"),
		TEXT("totalRevenueEarned"),
	};
	return Keys;
}

const TArray<FString>& FRankingReadRules::CitySnapshotBuildingCanonicalKeys()
{
	static const TArray<FString> Keys = {
		TEXT("lifetimeRevenueEarned"),
		TEXT("interactableName"),
		TEXT("location"),
		TEXT("rotation"),
		TEXT("scale"),
		TEXT("body_Module_Copies"),
		TEXT("appliedSkinId"),
		TEXT("companyType"),
	};
	return Keys;
}

FString FRankingReadRules::BuildCitySnapshotVisualSignature(const FCitySnapshot& Snapshot)
{
	FCitySnapshot Visual = Snapshot;
	Visual.TotalRevenueEarned = 0;
	for (FCitySnapshotBuilding& Building : Visual.Buildings)
	{
		Building.LifetimeRevenueEarned = 0.0;
	}

	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!RankingReadToSnapshotJson(Visual, Json))
	{
		return FString();
	}

	// 건물 1000개면 원문이 수백 KB 다 ― 비교·보관은 해시로 한다
	const FTCHARToUTF8 Utf8(*RankingReadSerializeCondensed(Json));
	return FSHA1::HashBuffer(Utf8.Get(), Utf8.Length()).ToString();
}

FCitySnapshotUploadVerdict FRankingReadRules::DecideCitySnapshotUpload(
	bool bFirstUploadDone,
	const FString& Signature,
	const FString& LastAcceptedSignature,
	double SecondsSinceLastUpload)
{
	FCitySnapshotUploadVerdict Verdict;

	// 앱을 오래 끈 뒤에도 누적 수익 필드가 한 번은 갱신되게 서명과 무관하게 보낸다
	if (!bFirstUploadDone)
	{
		Verdict.Decision = ECitySnapshotUploadDecision::Upload;
		Verdict.Reason = ECitySnapshotUploadReason::First;
		return Verdict;
	}

	const double Elapsed = FMath::Max(0.0, SecondsSinceLastUpload);
	if (!Signature.Equals(LastAcceptedSignature, ESearchCase::CaseSensitive))
	{
		Verdict.Reason = ECitySnapshotUploadReason::Changed;
		Verdict.Decision = Elapsed >= CityChangedUploadIntervalSeconds
			? ECitySnapshotUploadDecision::Upload
			: ECitySnapshotUploadDecision::Defer;
		return Verdict;
	}

	if (Elapsed >= CityRefreshUploadIntervalSeconds)
	{
		Verdict.Decision = ECitySnapshotUploadDecision::Upload;
		Verdict.Reason = ECitySnapshotUploadReason::Refresh;
	}
	return Verdict;
}

const TCHAR* FRankingReadRules::LexUploadReason(ECitySnapshotUploadReason Reason)
{
	switch (Reason)
	{
	case ECitySnapshotUploadReason::Changed:
		return TEXT("changed");
	case ECitySnapshotUploadReason::Refresh:
		return TEXT("refresh");
	case ECitySnapshotUploadReason::First:
		return TEXT("first");
	default:
		return TEXT("none");
	}
}

bool FRankingReadRules::BuildCitySnapshotUploadBody(const FCitySnapshot& Snapshot, FString& OutBody, FString& OutError)
{
	OutBody.Reset();
	OutError.Reset();

	if (Snapshot.Buildings.Num() > MaxCitySnapshotBuildings)
	{
		OutError = FString::Printf(TEXT("buildings %d > %d"), Snapshot.Buildings.Num(), MaxCitySnapshotBuildings);
		return false;
	}

	TSharedRef<FJsonObject> SnapshotJson = MakeShared<FJsonObject>();
	if (!RankingReadToSnapshotJson(Snapshot, SnapshotJson))
	{
		OutError = TEXT("FCitySnapshot JSON 변환 실패");
		return false;
	}

	// 기존 UStructToJsonObjectString 은 들여쓰기 출력이라 본문이 커진다 ― 압축 정책으로 직접 쓴다
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("snapshot"), SnapshotJson);
	OutBody = RankingReadSerializeCondensed(Body);
	return true;
}

bool FRankingReadRules::ParseCitySnapshotUploadResult(const TSharedPtr<FJsonObject>& Result, FCitySnapshotUploadResult& Out, FString& OutError)
{
	OutError.Reset();
	Out = FCitySnapshotUploadResult();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	// 못 읽으면 수락되지 않은 쪽으로 둔다 ― 다음 판정에서 다시 보내는 편이 외형이 안 올라간 채 남는 것보다 낫다
	if (!Result->TryGetBoolField(TEXT("accepted"), Out.bAccepted))
	{
		OutError = TEXT("result.accepted 없음");
		return false;
	}
	Result->TryGetNumberField(TEXT("updatedAt"), Out.UpdatedAt);
	Result->TryGetNumberField(TEXT("bytes"), Out.Bytes);
	Result->TryGetNumberField(TEXT("buildingCount"), Out.BuildingCount);
	return true;
}

int32 FRankingReadRules::ClampVisitBodyModuleCopies(int32 Copies)
{
	return FMath::Clamp(Copies, 0, MaxVisitBodyModuleCopies);
}

FVector FRankingReadRules::ClampVisitBuildingScale(const FVector& Scale)
{
	return FVector(
		FMath::Clamp(FMath::Abs(Scale.X), MinVisitBuildingScale, MaxVisitBuildingScale),
		FMath::Clamp(FMath::Abs(Scale.Y), MinVisitBuildingScale, MaxVisitBuildingScale),
		FMath::Clamp(FMath::Abs(Scale.Z), MinVisitBuildingScale, MaxVisitBuildingScale));
}

bool FRankingReadRules::IsValidCityPid(const FString& Pid)
{
	if (Pid.IsEmpty() || Pid.Len() > 128)
	{
		return false;
	}
	for (const TCHAR Character : Pid)
	{
		const bool bAsciiAlnum = (Character >= TEXT('0') && Character <= TEXT('9'))
			|| (Character >= TEXT('A') && Character <= TEXT('Z'))
			|| (Character >= TEXT('a') && Character <= TEXT('z'));
		if (!bAsciiAlnum)
		{
			return false;
		}
	}
	return true;
}

FString FRankingReadRules::BuildCityPath(const FString& Pid)
{
	return IsValidCityPid(Pid) ? FString::Printf(TEXT("/city/%s"), *Pid) : FString();
}

bool FRankingReadRules::ParseCitySnapshotResult(const TSharedPtr<FJsonObject>& Result, FString& OutPid, int64& OutUpdatedAt,
	FCitySnapshot& OutSnapshot, FString& OutError)
{
	OutError.Reset();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	const TSharedPtr<FJsonObject>* SnapshotObject = nullptr;
	if (!Result->TryGetObjectField(TEXT("snapshot"), SnapshotObject) || !SnapshotObject || !SnapshotObject->IsValid())
	{
		OutError = TEXT("result.snapshot 없음");
		return false;
	}

	// 변환 전에 센다 ― 상한 넘는 배열을 구조체로 펼치는 비용부터 막는다
	const TArray<TSharedPtr<FJsonValue>>* BuildingValues = nullptr;
	if ((*SnapshotObject)->TryGetArrayField(TEXT("buildings"), BuildingValues) && BuildingValues &&
		BuildingValues->Num() > MaxCitySnapshotBuildings)
	{
		OutError = FString::Printf(TEXT("result.snapshot.buildings %d > %d"), BuildingValues->Num(), MaxCitySnapshotBuildings);
		return false;
	}

	FCitySnapshot Parsed;
	FText FailReason;
	if (!FJsonObjectConverter::JsonObjectToUStruct(SnapshotObject->ToSharedRef(), &Parsed, 0, 0, false, &FailReason))
	{
		OutError = FString::Printf(TEXT("result.snapshot 변환 실패 (%s)"), *FailReason.ToString());
		return false;
	}

	FString Pid;
	int64 UpdatedAt = 0;
	Result->TryGetStringField(TEXT("pid"), Pid);
	Result->TryGetNumberField(TEXT("updatedAt"), UpdatedAt);

	OutPid = MoveTemp(Pid);
	OutUpdatedAt = UpdatedAt;
	OutSnapshot = MoveTemp(Parsed);
	return true;
}
