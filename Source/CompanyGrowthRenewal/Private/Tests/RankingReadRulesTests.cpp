#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/RankingReadRules.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	TSharedPtr<FJsonObject> RankingReadTestParse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	FCitySnapshot RankingReadTestSnapshot()
	{
		FCitySnapshot Snapshot;
		Snapshot.Version = 3;
		Snapshot.HQLevel = 12;
		Snapshot.CompanyTitle = ECompanyTitle::Large;
		Snapshot.ClearedCompanyKeys = {7, 42};
		Snapshot.TotalEmployees = 85;
		Snapshot.TotalRevenueEarned = 123456789012LL;

		FCitySnapshotBuilding First;
		First.LifetimeRevenueEarned = 5000.5;
		First.InteractableName = TEXT("Building_Game_01");
		First.Location = FVector(1200.0, -340.5, 10.0);
		First.Rotation = FRotator(0.0, 90.0, 0.0);
		First.Scale = FVector(1.0, 1.0, 1.25);
		First.Body_Module_Copies = 6;
		First.AppliedSkinID = 101;
		First.CompanyType = ECompanyType::Game;

		FCitySnapshotBuilding Second = First;
		Second.LifetimeRevenueEarned = 0.0;
		Second.InteractableName = TEXT("Building_IT_02");
		Second.Location = FVector(-800.0, 2200.0, 0.0);
		Second.Rotation = FRotator(0.0, -45.0, 0.0);
		Second.Body_Module_Copies = 2;
		Second.AppliedSkinID = 100;
		Second.CompanyType = ECompanyType::IT;

		Snapshot.Buildings = {First, Second};
		return Snapshot;
	}

	TArray<FString> RankingReadTestKeys(const FJsonObject& Object)
	{
		TArray<FString> Keys;
		Object.Values.GetKeys(Keys);
		return Keys;
	}

	// 대소문자까지 같은 집합인가 ― FString == 는 대소문자를 무시해 철자 차이를 못 잡는다
	bool RankingReadTestSameKeys(const TArray<FString>& Actual, const TArray<FString>& Expected)
	{
		if (Actual.Num() != Expected.Num())
		{
			return false;
		}
		for (const FString& Key : Expected)
		{
			if (!Actual.ContainsByPredicate([&Key](const FString& Candidate) { return Candidate.Equals(Key, ESearchCase::CaseSensitive); }))
			{
				return false;
			}
		}
		return true;
	}

	bool RankingReadTestSameBuilding(const FCitySnapshotBuilding& A, const FCitySnapshotBuilding& B)
	{
		return FMath::IsNearlyEqual(A.LifetimeRevenueEarned, B.LifetimeRevenueEarned)
			&& A.InteractableName == B.InteractableName
			&& A.Location.Equals(B.Location, 0.001)
			&& A.Rotation.Equals(B.Rotation, 0.001)
			&& A.Scale.Equals(B.Scale, 0.001)
			&& A.Body_Module_Copies == B.Body_Module_Copies
			&& A.AppliedSkinID == B.AppliedSkinID
			&& A.CompanyType == B.CompanyType;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingReadParseTopTest, "CGR.Ranking.ReadRules.ParseTop",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingReadParseTopTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("시총 탭 이름"), FRankingReadRules::BoardNameFromTab(0), FString(TEXT("marketCap")));
	TestEqual(TEXT("주간 탭 이름"), FRankingReadRules::BoardNameFromTab(1), FString(TEXT("weeklyRevenue")));
	TestTrue(TEXT("범위 밖 탭은 빈 이름"), FRankingReadRules::BoardNameFromTab(2).IsEmpty());
	TestEqual(TEXT("marketCap → 0"), FRankingReadRules::TabFromBoardName(TEXT("marketCap")), 0);
	TestEqual(TEXT("weeklyRevenue → 1"), FRankingReadRules::TabFromBoardName(TEXT("weeklyRevenue")), 1);
	TestEqual(TEXT("대소문자가 다른 board 는 모름"), FRankingReadRules::TabFromBoardName(TEXT("MarketCap")), (int32)INDEX_NONE);
	TestEqual(TEXT("대문자로 시작하는 옛 통계 이름은 모름"), FRankingReadRules::TabFromBoardName(TEXT("WeeklyRevenue")), (int32)INDEX_NONE);
	TestEqual(TEXT("top 경로"), FRankingReadRules::BuildTopPath(1), FString(TEXT("/ranking/top?board=weeklyRevenue")));
	TestEqual(TEXT("around 경로 기본 radius 0"), FRankingReadRules::BuildAroundPath(0), FString(TEXT("/ranking/around?board=marketCap&radius=0")));
	TestEqual(TEXT("around radius 상한 10"), FRankingReadRules::BuildAroundPath(0, 99), FString(TEXT("/ranking/around?board=marketCap&radius=10")));
	TestTrue(TEXT("범위 밖 탭은 경로 없음"), FRankingReadRules::BuildTopPath(-1).IsEmpty());

	// 2^53 + 1 ― 숫자(double)로 받았다면 9007199254740992 로 깎인다
	FRankingTopResult Top;
	FString Error;
	const bool bParsed = FRankingReadRules::ParseTopResult(RankingReadTestParse(TEXT(
		"{\"board\":\"weeklyRevenue\",\"boardKey\":\"weeklyRevenue_2026-11-09\",\"weekKey\":\"2026-11-09\","
		"\"builtAt\":1762650000,\"final\":true,\"unknownTop\":[1,2],"
		"\"entries\":["
		"{\"pid\":\"ABCDEF0123456789\",\"rank\":1,\"score\":\"9007199254740993\",\"dn\":\"Alpha\","
		"\"hq\":7,\"ct\":2,\"bc\":12,\"mt\":5,\"ec\":40,\"pi\":3,\"rev\":\"1\",\"extra\":{\"x\":1}},"
		"{\"pid\":\"P2\",\"rank\":2,\"score\":\"700\",\"dn\":\"\",\"ct\":99},"
		"{\"pid\":\"P3\",\"rank\":3}"
		"]}")), Top, Error);
	TestTrue(TEXT("top 파싱 성공"), bParsed);
	TestTrue(TEXT("오류 없음"), Error.IsEmpty());
	TestEqual(TEXT("응답 board 로 탭 결정"), Top.TabIndex, 1);
	TestEqual(TEXT("boardKey"), Top.BoardKey, FString(TEXT("weeklyRevenue_2026-11-09")));
	TestEqual(TEXT("weekKey"), Top.WeekKey, FString(TEXT("2026-11-09")));
	TestEqual(TEXT("builtAt"), Top.BuiltAt, (int64)1762650000);
	TestTrue(TEXT("final"), Top.bFinal);
	TestEqual(TEXT("행 3개"), Top.Entries.Num(), 3);
	if (Top.Entries.Num() == 3)
	{
		const FRankingEntry& A = Top.Entries[0];
		TestEqual(TEXT("pid → Pid"), A.Pid, FString(TEXT("ABCDEF0123456789")));
		TestEqual(TEXT("표시 이름"), A.DisplayName, FString(TEXT("Alpha")));
		TestEqual(TEXT("순위"), A.Rank, 1);
		TestEqual(TEXT("int64 문자열 점수(2^53 초과)"), A.TotalRevenue, (int64)9007199254740993LL);
		TestEqual(TEXT("hq"), A.HQLevel, 7);
		TestEqual(TEXT("ct"), A.CompanyTitle, ECompanyTitle::Large);
		TestEqual(TEXT("bc"), A.BuildingCount, 12);
		TestEqual(TEXT("mt"), A.MaxTier, 5);
		TestEqual(TEXT("ec"), A.EmployeeCount, 40);
		TestEqual(TEXT("pi"), A.ProfileImageID, 3);

		const FRankingEntry& B = Top.Entries[1];
		TestEqual(TEXT("빈 표시 이름은 ???"), B.DisplayName, FString(TEXT("???")));
		TestEqual(TEXT("빠진 hq 는 기본값"), B.HQLevel, FRankingEntry().HQLevel);
		TestEqual(TEXT("범위 밖 ct 는 기본값"), B.CompanyTitle, ECompanyTitle::Small);
		TestEqual(TEXT("점수 700"), B.TotalRevenue, (int64)700);

		const FRankingEntry& C = Top.Entries[2];
		TestEqual(TEXT("빠진 점수는 0"), C.TotalRevenue, (int64)0);
		TestEqual(TEXT("빠진 이름도 ???"), C.DisplayName, FString(TEXT("???")));
		TestEqual(TEXT("빠진 pi 는 기본값"), C.ProfileImageID, 0);
	}

	FRankingTopResult Empty;
	TestTrue(TEXT("문서 없는 보드 = 빈 목록 성공"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"boardKey\":\"marketCap\",\"builtAt\":0,\"final\":false,\"entries\":[]}")), Empty, Error));
	TestEqual(TEXT("시총 탭"), Empty.TabIndex, 0);
	TestEqual(TEXT("builtAt 0"), Empty.BuiltAt, (int64)0);
	TestEqual(TEXT("빈 목록"), Empty.Entries.Num(), 0);

	// 실패는 Out 을 건드리지 않는다 ― 늦게 온 깨진 응답이 이미 보이는 목록을 비우지 않게
	FRankingTopResult Kept = Top;
	TestFalse(TEXT("모르는 board 거절"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"board\":\"daily\",\"entries\":[]}")), Kept, Error));
	TestFalse(TEXT("오류 문구 있음"), Error.IsEmpty());
	TestEqual(TEXT("실패해도 Out 유지"), Kept.Entries.Num(), 3);
	TestFalse(TEXT("board 없음 거절"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"entries\":[]}")), Kept, Error));
	TestFalse(TEXT("entries 없음 거절"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\"}")), Kept, Error));
	TestFalse(TEXT("숫자 점수 거절(계약 = 십진 문자열)"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"entries\":[{\"pid\":\"P\",\"rank\":1,\"score\":700}]}")), Kept, Error));
	TestTrue(TEXT("오류에 행 경로"), Error.Contains(TEXT("entries[0]")));
	TestFalse(TEXT("깨진 점수 문자열 거절"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"entries\":[{\"pid\":\"P\",\"rank\":1,\"score\":\"12a\"}]}")), Kept, Error));
	TestFalse(TEXT("객체가 아닌 행 거절"), FRankingReadRules::ParseTopResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"entries\":[3]}")), Kept, Error));
	TestFalse(TEXT("result 없음 거절"), FRankingReadRules::ParseTopResult(nullptr, Kept, Error));
	TestEqual(TEXT("여러 번 실패해도 Out 유지"), Kept.TabIndex, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingReadParseAroundTest, "CGR.Ranking.ReadRules.ParseAround",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingReadParseAroundTest::RunTest(const FString& Parameters)
{
	FString Error;

	FRankingAroundResult Unranked;
	TestTrue(TEXT("me:null 파싱 성공"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"board\":\"weeklyRevenue\",\"boardKey\":\"weeklyRevenue_2026-11-09\",\"me\":null,\"above\":[],\"below\":[]}")), Unranked, Error));
	TestEqual(TEXT("주간 탭"), Unranked.TabIndex, 1);
	TestFalse(TEXT("me:null = 순위 없음"), Unranked.bRanked);
	TestEqual(TEXT("순위 0"), Unranked.Rank, 0);
	TestEqual(TEXT("점수 0"), Unranked.Score, (int64)0);

	FRankingAroundResult Missing;
	TestTrue(TEXT("me 키 없음도 순위 없음"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\"}")), Missing, Error));
	TestFalse(TEXT("me 없음 = 순위 없음"), Missing.bRanked);

	FRankingAroundResult Ranked;
	TestTrue(TEXT("me 객체 파싱 성공"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(TEXT(
		"{\"board\":\"marketCap\",\"boardKey\":\"marketCap\",\"me\":{\"rank\":120,\"score\":\"9007199254740993\"},"
		"\"above\":[{\"pid\":\"UP1\",\"rank\":119,\"score\":\"9007199254740999\",\"dn\":\"Up\"}],"
		"\"below\":[{\"pid\":\"DN1\",\"rank\":121,\"score\":\"100\"}],\"extra\":true}")), Ranked, Error));
	TestEqual(TEXT("시총 탭"), Ranked.TabIndex, 0);
	TestTrue(TEXT("순위 있음"), Ranked.bRanked);
	TestEqual(TEXT("100위 밖 순위"), Ranked.Rank, 120);
	TestEqual(TEXT("int64 문자열 점수"), Ranked.Score, (int64)9007199254740993LL);
	TestEqual(TEXT("위 이웃 1"), Ranked.Above.Num(), 1);
	TestEqual(TEXT("아래 이웃 1"), Ranked.Below.Num(), 1);
	if (Ranked.Above.Num() == 1 && Ranked.Below.Num() == 1)
	{
		TestEqual(TEXT("위 이웃 순위"), Ranked.Above[0].Rank, 119);
		TestEqual(TEXT("아래 이웃 이름 없음 → ???"), Ranked.Below[0].DisplayName, FString(TEXT("???")));
	}

	FRankingAroundResult Kept = Ranked;
	TestFalse(TEXT("순위 0 거절"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"me\":{\"rank\":0,\"score\":\"5\"}}")), Kept, Error));
	TestFalse(TEXT("순위 없는 me 거절"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"me\":{\"score\":\"5\"}}")), Kept, Error));
	TestFalse(TEXT("숫자 점수 거절"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"me\":{\"rank\":3,\"score\":5}}")), Kept, Error));
	TestFalse(TEXT("board 없음 거절"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"me\":null}")), Kept, Error));
	TestFalse(TEXT("깨진 이웃 행 거절"), FRankingReadRules::ParseAroundResult(RankingReadTestParse(
		TEXT("{\"board\":\"marketCap\",\"me\":null,\"above\":[\"x\"]}")), Kept, Error));
	TestEqual(TEXT("실패해도 Out 유지"), Kept.Rank, 120);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingCitySnapshotUploadPolicyTest, "CGR.Ranking.CitySnapshotUploadPolicy",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingCitySnapshotUploadPolicyTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("건물 상한 = 서버 상수 1000"), FRankingReadRules::MaxCitySnapshotBuildings, 1000);
	TestEqual(TEXT("외형 변화 간격 300초"), FRankingReadRules::CityChangedUploadIntervalSeconds, 300.0);
	TestEqual(TEXT("같은 서명 갱신 간격 30분"), FRankingReadRules::CityRefreshUploadIntervalSeconds, 1800.0);

	const FCitySnapshot Base = RankingReadTestSnapshot();
	const FString BaseSignature = FRankingReadRules::BuildCitySnapshotVisualSignature(Base);
	TestFalse(TEXT("서명 생성"), BaseSignature.IsEmpty());
	TestEqual(TEXT("같은 입력은 같은 서명"), FRankingReadRules::BuildCitySnapshotVisualSignature(Base), BaseSignature);

	// 운영 중 매초 바뀌는 누적 수익은 서명에 둔감해야 한다
	FCitySnapshot Revenue = Base;
	Revenue.TotalRevenueEarned += 999999;
	Revenue.Buildings[0].LifetimeRevenueEarned += 12345.0;
	Revenue.Buildings[1].LifetimeRevenueEarned = 77.0;
	TestEqual(TEXT("누적 수익 변화는 서명에 둔감"), FRankingReadRules::BuildCitySnapshotVisualSignature(Revenue), BaseSignature);

	auto ExpectChanged = [this, &BaseSignature](const TCHAR* What, const FCitySnapshot& Changed)
	{
		TestNotEqual(What, FRankingReadRules::BuildCitySnapshotVisualSignature(Changed), BaseSignature);
	};
	FCitySnapshot Moved = Base;
	Moved.Buildings[1].Location.X += 100.0;
	ExpectChanged(TEXT("좌표 변화"), Moved);
	FCitySnapshot Rotated = Base;
	Rotated.Buildings[0].Rotation.Yaw += 90.0;
	ExpectChanged(TEXT("회전 변화"), Rotated);
	FCitySnapshot Scaled = Base;
	Scaled.Buildings[0].Scale.Z = 2.0;
	ExpectChanged(TEXT("스케일 변화"), Scaled);
	FCitySnapshot Floors = Base;
	Floors.Buildings[0].Body_Module_Copies += 1;
	ExpectChanged(TEXT("층수 변화"), Floors);
	FCitySnapshot Skin = Base;
	Skin.Buildings[1].AppliedSkinID = 205;
	ExpectChanged(TEXT("스킨 변화"), Skin);
	FCitySnapshot Industry = Base;
	Industry.Buildings[1].CompanyType = ECompanyType::Automobile;
	ExpectChanged(TEXT("업종 변화"), Industry);
	FCitySnapshot Renamed = Base;
	Renamed.Buildings[0].InteractableName = TEXT("Building_Game_02");
	ExpectChanged(TEXT("건물 이름 변화"), Renamed);
	FCitySnapshot Added = Base;
	Added.Buildings.Add(Base.Buildings[0]);
	ExpectChanged(TEXT("건물 추가"), Added);
	FCitySnapshot HQ = Base;
	HQ.HQLevel += 1;
	ExpectChanged(TEXT("hQLevel 변화"), HQ);
	FCitySnapshot Title = Base;
	Title.CompanyTitle = ECompanyTitle::Global;
	ExpectChanged(TEXT("companyTitle 변화"), Title);
	FCitySnapshot Cleared = Base;
	Cleared.ClearedCompanyKeys.Add(99);
	ExpectChanged(TEXT("clearedCompanyKeys 변화"), Cleared);
	FCitySnapshot Staff = Base;
	Staff.TotalEmployees += 1;
	ExpectChanged(TEXT("totalEmployees 변화"), Staff);

	const FString NewSignature = FRankingReadRules::BuildCitySnapshotVisualSignature(Moved);
	auto Decide = [](bool bFirstDone, const FString& Signature, const FString& Accepted, double Elapsed)
	{
		return FRankingReadRules::DecideCitySnapshotUpload(bFirstDone, Signature, Accepted, Elapsed);
	};

	FCitySnapshotUploadVerdict Verdict = Decide(false, BaseSignature, BaseSignature, 0.0);
	TestTrue(TEXT("세션 첫 커밋은 서명과 무관하게 업로드"), Verdict.Decision == ECitySnapshotUploadDecision::Upload);
	TestTrue(TEXT("이유 first"), Verdict.Reason == ECitySnapshotUploadReason::First);

	Verdict = Decide(true, NewSignature, BaseSignature, 299.0);
	TestTrue(TEXT("외형 변화 + 300초 전 = 보류"), Verdict.Decision == ECitySnapshotUploadDecision::Defer);
	TestTrue(TEXT("보류 이유 changed"), Verdict.Reason == ECitySnapshotUploadReason::Changed);
	Verdict = Decide(true, NewSignature, BaseSignature, 300.0);
	TestTrue(TEXT("외형 변화 + 300초 = 업로드"), Verdict.Decision == ECitySnapshotUploadDecision::Upload);
	TestTrue(TEXT("이유 changed"), Verdict.Reason == ECitySnapshotUploadReason::Changed);

	// 첫 시도가 서버에 거절(accepted:false)돼 수락 서명이 비어 있으면 외형 변화 경로가 다시 보낸다
	Verdict = Decide(true, BaseSignature, FString(), 300.0);
	TestTrue(TEXT("수락분 없음 = 변화로 본다"), Verdict.Decision == ECitySnapshotUploadDecision::Upload
		&& Verdict.Reason == ECitySnapshotUploadReason::Changed);

	Verdict = Decide(true, BaseSignature, BaseSignature, 1799.0);
	TestTrue(TEXT("같은 서명 + 30분 전 = 건너뜀"), Verdict.Decision == ECitySnapshotUploadDecision::Skip);
	TestTrue(TEXT("건너뜀 이유 없음"), Verdict.Reason == ECitySnapshotUploadReason::None);
	Verdict = Decide(true, BaseSignature, BaseSignature, 1800.0);
	TestTrue(TEXT("같은 서명 + 30분 = 갱신 업로드"), Verdict.Decision == ECitySnapshotUploadDecision::Upload);
	TestTrue(TEXT("이유 refresh"), Verdict.Reason == ECitySnapshotUploadReason::Refresh);

	const FString RevenueSignature = FRankingReadRules::BuildCitySnapshotVisualSignature(Revenue);
	Verdict = Decide(true, RevenueSignature, BaseSignature, 600.0);
	TestTrue(TEXT("수익만 바뀐 10분 뒤 커밋은 건너뜀"), Verdict.Decision == ECitySnapshotUploadDecision::Skip);

	TestEqual(TEXT("로그 이유 changed"), FString(FRankingReadRules::LexUploadReason(ECitySnapshotUploadReason::Changed)), FString(TEXT("changed")));
	TestEqual(TEXT("로그 이유 refresh"), FString(FRankingReadRules::LexUploadReason(ECitySnapshotUploadReason::Refresh)), FString(TEXT("refresh")));
	TestEqual(TEXT("로그 이유 first"), FString(FRankingReadRules::LexUploadReason(ECitySnapshotUploadReason::First)), FString(TEXT("first")));

	// 압축 본문 ― 기존 UStructToJsonObjectString 은 개행·탭이 들어간 들여쓰기 출력이었다
	FString Body;
	FString Error;
	TestTrue(TEXT("업로드 본문 생성"), FRankingReadRules::BuildCitySnapshotUploadBody(Base, Body, Error));
	TestTrue(TEXT("본문은 snapshot 으로 감싼다"), Body.StartsWith(TEXT("{\"snapshot\":{")));
	TestFalse(TEXT("개행 없음"), Body.Contains(TEXT("\n")));
	TestFalse(TEXT("탭 없음"), Body.Contains(TEXT("\t")));
	const TSharedPtr<FJsonObject> BodyJson = RankingReadTestParse(Body);
	TestTrue(TEXT("본문은 유효한 JSON"), BodyJson.IsValid());
	if (BodyJson.IsValid())
	{
		TestEqual(TEXT("본문 최상위 키는 snapshot 하나"), BodyJson->Values.Num(), 1);
		TestTrue(TEXT("snapshot 객체"), BodyJson->HasTypedField<EJson::Object>(TEXT("snapshot")));
	}

	FCitySnapshot AtCap = Base;
	AtCap.Buildings.SetNum(FRankingReadRules::MaxCitySnapshotBuildings);
	TestTrue(TEXT("건물 1000개는 보낸다"), FRankingReadRules::BuildCitySnapshotUploadBody(AtCap, Body, Error));
	FCitySnapshot OverCap = Base;
	OverCap.Buildings.SetNum(FRankingReadRules::MaxCitySnapshotBuildings + 1);
	TestFalse(TEXT("건물 1001개는 보내지 않는다"), FRankingReadRules::BuildCitySnapshotUploadBody(OverCap, Body, Error));
	TestTrue(TEXT("초과 시 본문 비움"), Body.IsEmpty());
	TestFalse(TEXT("초과 오류 문구"), Error.IsEmpty());

	FCitySnapshotUploadResult Upload;
	TestTrue(TEXT("업로드 결과 파싱"), FRankingReadRules::ParseCitySnapshotUploadResult(RankingReadTestParse(
		TEXT("{\"accepted\":true,\"updatedAt\":1762650000,\"bytes\":560,\"buildingCount\":2}")), Upload, Error));
	TestTrue(TEXT("수락"), Upload.bAccepted);
	TestEqual(TEXT("updatedAt"), Upload.UpdatedAt, (int64)1762650000);
	TestEqual(TEXT("bytes"), Upload.Bytes, 560);
	TestEqual(TEXT("buildingCount"), Upload.BuildingCount, 2);
	TestTrue(TEXT("쓰로틀 결과 파싱"), FRankingReadRules::ParseCitySnapshotUploadResult(RankingReadTestParse(
		TEXT("{\"accepted\":false,\"updatedAt\":1762649990}")), Upload, Error));
	TestFalse(TEXT("accepted:false 는 미수락(실패 아님)"), Upload.bAccepted);
	TestFalse(TEXT("accepted 없음은 읽기 실패"), FRankingReadRules::ParseCitySnapshotUploadResult(RankingReadTestParse(
		TEXT("{\"updatedAt\":1}")), Upload, Error));
	TestFalse(TEXT("읽기 실패는 미수락으로 둔다"), Upload.bAccepted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingCitySnapshotParseTest, "CGR.Ranking.CitySnapshotParse",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingCitySnapshotParseTest::RunTest(const FString& Parameters)
{
	const FCitySnapshot Source = RankingReadTestSnapshot();

	// 서버 정규 키 = UE 실제 내보내기 철자. 다르면 서버 citySnapshot.ts 의 정규 키를 이 출력에 맞춰야 한다
	const TSharedPtr<FJsonObject> Exported = FJsonObjectConverter::UStructToJsonObject(Source);
	TestTrue(TEXT("내보내기 성공"), Exported.IsValid());
	if (Exported.IsValid())
	{
		const TArray<FString> TopKeys = RankingReadTestKeys(*Exported);
		AddInfo(FString::Printf(TEXT("FCitySnapshot keys: %s"), *FString::Join(TopKeys, TEXT(","))));
		TestTrue(TEXT("최상위 키 = 서버 정규 키"), RankingReadTestSameKeys(TopKeys, FRankingReadRules::CitySnapshotCanonicalKeys()));

		const TArray<TSharedPtr<FJsonValue>>* Buildings = nullptr;
		const TSharedPtr<FJsonObject>* FirstBuilding = nullptr;
		if (TestTrue(TEXT("buildings 배열"), Exported->TryGetArrayField(TEXT("buildings"), Buildings) && Buildings && Buildings->Num() == 2)
			&& TestTrue(TEXT("건물 객체"), (*Buildings)[0]->TryGetObject(FirstBuilding) && FirstBuilding && FirstBuilding->IsValid()))
		{
			const TArray<FString> BuildingKeys = RankingReadTestKeys(**FirstBuilding);
			AddInfo(FString::Printf(TEXT("FCitySnapshotBuilding keys: %s"), *FString::Join(BuildingKeys, TEXT(","))));
			TestTrue(TEXT("건물 키 = 서버 정규 키"), RankingReadTestSameKeys(BuildingKeys, FRankingReadRules::CitySnapshotBuildingCanonicalKeys()));

			const TSharedPtr<FJsonObject>* Nested = nullptr;
			if ((*FirstBuilding)->TryGetObjectField(TEXT("location"), Nested) && Nested)
			{
				TestTrue(TEXT("location = {x,y,z}"), RankingReadTestSameKeys(RankingReadTestKeys(**Nested), {TEXT("x"), TEXT("y"), TEXT("z")}));
			}
			else
			{
				AddError(TEXT("location 이 객체가 아님"));
			}
			if ((*FirstBuilding)->TryGetObjectField(TEXT("rotation"), Nested) && Nested)
			{
				TestTrue(TEXT("rotation = {pitch,yaw,roll}"), RankingReadTestSameKeys(RankingReadTestKeys(**Nested), {TEXT("pitch"), TEXT("yaw"), TEXT("roll")}));
			}
			else
			{
				AddError(TEXT("rotation 이 객체가 아님"));
			}
			if ((*FirstBuilding)->TryGetObjectField(TEXT("scale"), Nested) && Nested)
			{
				TestTrue(TEXT("scale = {x,y,z}"), RankingReadTestSameKeys(RankingReadTestKeys(**Nested), {TEXT("x"), TEXT("y"), TEXT("z")}));
			}
			else
			{
				AddError(TEXT("scale 이 객체가 아님"));
			}

			FString EnumText;
			TestTrue(TEXT("업종은 enum 이름 문자열"), (*FirstBuilding)->TryGetStringField(TEXT("companyType"), EnumText) && EnumText == TEXT("Game"));
		}
		FString TitleText;
		TestTrue(TEXT("호칭은 enum 이름 문자열"), Exported->TryGetStringField(TEXT("companyTitle"), TitleText) && TitleText == TEXT("Large"));
	}

	// 서버가 정규화해 돌려주는 모양 그대로의 픽스처
	FString Pid;
	int64 UpdatedAt = 0;
	FCitySnapshot Parsed;
	FString Error;
	const bool bFixture = FRankingReadRules::ParseCitySnapshotResult(RankingReadTestParse(TEXT(
		"{\"pid\":\"ABCDEF0123456789\",\"updatedAt\":1762650000,\"snapshot\":{"
		"\"version\":3,\"hQLevel\":12,\"companyTitle\":\"Large\",\"clearedCompanyKeys\":[7,42],"
		"\"totalEmployees\":85,\"totalRevenueEarned\":123456789012,"
		"\"buildings\":[{\"lifetimeRevenueEarned\":5000.5,\"interactableName\":\"Building_Game_01\","
		"\"location\":{\"x\":1200,\"y\":-340.5,\"z\":10},\"rotation\":{\"pitch\":0,\"yaw\":90,\"roll\":0},"
		"\"scale\":{\"x\":1,\"y\":1,\"z\":1.25},\"body_Module_Copies\":6,\"appliedSkinId\":101,\"companyType\":\"Game\"}]}}")),
		Pid, UpdatedAt, Parsed, Error);
	TestTrue(TEXT("서버 픽스처 파싱"), bFixture);
	TestTrue(TEXT("픽스처 오류 없음"), Error.IsEmpty());
	TestEqual(TEXT("pid"), Pid, FString(TEXT("ABCDEF0123456789")));
	TestEqual(TEXT("updatedAt"), UpdatedAt, (int64)1762650000);
	TestEqual(TEXT("version"), Parsed.Version, 3);
	TestEqual(TEXT("hQLevel"), Parsed.HQLevel, 12);
	TestEqual(TEXT("companyTitle"), Parsed.CompanyTitle, ECompanyTitle::Large);
	TestEqual(TEXT("clearedCompanyKeys"), Parsed.ClearedCompanyKeys, Source.ClearedCompanyKeys);
	TestEqual(TEXT("totalEmployees"), Parsed.TotalEmployees, 85);
	TestEqual(TEXT("totalRevenueEarned"), Parsed.TotalRevenueEarned, (int64)123456789012LL);
	TestEqual(TEXT("건물 1개"), Parsed.Buildings.Num(), 1);
	if (Parsed.Buildings.Num() == 1)
	{
		TestTrue(TEXT("건물 필드 전부 일치"), RankingReadTestSameBuilding(Parsed.Buildings[0], Source.Buildings[0]));
	}

	// UE 가져오기는 키 대소문자를 무시한다 ― 서버 정규화 전 데이터가 와도 값이 빠지지 않는다
	FCitySnapshot CaseInsensitive;
	TestTrue(TEXT("대소문자 다른 키도 파싱"), FRankingReadRules::ParseCitySnapshotResult(RankingReadTestParse(
		TEXT("{\"pid\":\"P1\",\"updatedAt\":1,\"snapshot\":{\"HQLEVEL\":5,\"Buildings\":[{\"APPLIEDSKINID\":300}]}}")),
		Pid, UpdatedAt, CaseInsensitive, Error));
	TestEqual(TEXT("대소문자 무시 hQLevel"), CaseInsensitive.HQLevel, 5);
	TestTrue(TEXT("대소문자 무시 건물 스킨"), CaseInsensitive.Buildings.Num() == 1 && CaseInsensitive.Buildings[0].AppliedSkinID == 300);

	// 왕복: 업로드 본문 → 서버가 돌려줄 result → 스냅샷
	FString Body;
	TestTrue(TEXT("본문 생성"), FRankingReadRules::BuildCitySnapshotUploadBody(Source, Body, Error));
	const TSharedPtr<FJsonObject> BodyJson = RankingReadTestParse(Body);
	const TSharedPtr<FJsonObject>* SnapshotJson = nullptr;
	if (TestTrue(TEXT("본문의 snapshot"), BodyJson.IsValid() && BodyJson->TryGetObjectField(TEXT("snapshot"), SnapshotJson) && SnapshotJson))
	{
		const TSharedRef<FJsonObject> ResultJson = MakeShared<FJsonObject>();
		ResultJson->SetStringField(TEXT("pid"), TEXT("RoundTrip01"));
		ResultJson->SetNumberField(TEXT("updatedAt"), 1762650001.0);
		ResultJson->SetObjectField(TEXT("snapshot"), *SnapshotJson);

		FCitySnapshot RoundTrip;
		TestTrue(TEXT("왕복 파싱"), FRankingReadRules::ParseCitySnapshotResult(ResultJson, Pid, UpdatedAt, RoundTrip, Error));
		TestEqual(TEXT("왕복 pid"), Pid, FString(TEXT("RoundTrip01")));
		TestEqual(TEXT("왕복 version"), RoundTrip.Version, Source.Version);
		TestEqual(TEXT("왕복 hQLevel"), RoundTrip.HQLevel, Source.HQLevel);
		TestEqual(TEXT("왕복 companyTitle"), RoundTrip.CompanyTitle, Source.CompanyTitle);
		TestEqual(TEXT("왕복 clearedCompanyKeys"), RoundTrip.ClearedCompanyKeys, Source.ClearedCompanyKeys);
		TestEqual(TEXT("왕복 totalEmployees"), RoundTrip.TotalEmployees, Source.TotalEmployees);
		TestEqual(TEXT("왕복 totalRevenueEarned"), RoundTrip.TotalRevenueEarned, Source.TotalRevenueEarned);
		TestEqual(TEXT("왕복 건물 수"), RoundTrip.Buildings.Num(), Source.Buildings.Num());
		for (int32 Index = 0; Index < FMath::Min(RoundTrip.Buildings.Num(), Source.Buildings.Num()); ++Index)
		{
			TestTrue(*FString::Printf(TEXT("왕복 건물 %d 일치"), Index), RankingReadTestSameBuilding(RoundTrip.Buildings[Index], Source.Buildings[Index]));
		}
		TestEqual(TEXT("왕복 후 서명 동일"), FRankingReadRules::BuildCitySnapshotVisualSignature(RoundTrip),
			FRankingReadRules::BuildCitySnapshotVisualSignature(Source));
	}

	// 방문 스폰 이중 방어 ― 상한 넘는 스냅샷은 통째로 거절한다(잘라 스폰하지 않는다)
	const TSharedRef<FJsonObject> OverCapSnapshot = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> ManyBuildings;
	for (int32 Index = 0; Index < FRankingReadRules::MaxCitySnapshotBuildings + 1; ++Index)
	{
		ManyBuildings.Add(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()));
	}
	OverCapSnapshot->SetArrayField(TEXT("buildings"), ManyBuildings);
	const TSharedRef<FJsonObject> OverCapResult = MakeShared<FJsonObject>();
	OverCapResult->SetObjectField(TEXT("snapshot"), OverCapSnapshot);
	FCitySnapshot Rejected = Source;
	TestFalse(TEXT("건물 1001개 거절"), FRankingReadRules::ParseCitySnapshotResult(OverCapResult, Pid, UpdatedAt, Rejected, Error));
	TestEqual(TEXT("거절 시 Out 유지"), Rejected.Buildings.Num(), Source.Buildings.Num());

	ManyBuildings.Pop();
	OverCapSnapshot->SetArrayField(TEXT("buildings"), ManyBuildings);
	FCitySnapshot AtCap;
	TestTrue(TEXT("건물 1000개 수락"), FRankingReadRules::ParseCitySnapshotResult(OverCapResult, Pid, UpdatedAt, AtCap, Error));
	TestEqual(TEXT("1000개 그대로"), AtCap.Buildings.Num(), FRankingReadRules::MaxCitySnapshotBuildings);

	TestFalse(TEXT("snapshot 없음 거절"), FRankingReadRules::ParseCitySnapshotResult(RankingReadTestParse(
		TEXT("{\"pid\":\"P1\",\"updatedAt\":1}")), Pid, UpdatedAt, Rejected, Error));
	TestFalse(TEXT("result 없음 거절"), FRankingReadRules::ParseCitySnapshotResult(nullptr, Pid, UpdatedAt, Rejected, Error));

	TestTrue(TEXT("16자리 hex pid"), FRankingReadRules::IsValidCityPid(TEXT("ABCDEF0123456789")));
	TestTrue(TEXT("Firebase uid 형식 pid"), FRankingReadRules::IsValidCityPid(TEXT("aZ09bY18cX27dW36eV45fU54")));
	TestFalse(TEXT("빈 pid"), FRankingReadRules::IsValidCityPid(FString()));
	TestFalse(TEXT("경로 문자 pid"), FRankingReadRules::IsValidCityPid(TEXT("../admin")));
	TestFalse(TEXT("129자 pid"), FRankingReadRules::IsValidCityPid(FString::ChrN(129, TEXT('A'))));
	TestEqual(TEXT("도시 경로"), FRankingReadRules::BuildCityPath(TEXT("ABC123")), FString(TEXT("/city/ABC123")));
	TestTrue(TEXT("잘못된 pid 는 경로 없음"), FRankingReadRules::BuildCityPath(TEXT("a b")).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRankingVisitBuildingClampTest, "CGR.Ranking.ReadRules.VisitBuildingClamp",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FRankingVisitBuildingClampTest::RunTest(const FString& Parameters)
{
	// 서버는 층 1000·스케일 100 까지 받는다 ― 방문 스폰·미리보기는 그보다 좁은 같은 상한으로 자른다
	TestEqual(TEXT("상한 안 층 수는 그대로"), FRankingReadRules::ClampVisitBodyModuleCopies(12), 12);
	TestEqual(TEXT("서버 최대 층 수는 상한으로"), FRankingReadRules::ClampVisitBodyModuleCopies(1000), FRankingReadRules::MaxVisitBodyModuleCopies);
	TestEqual(TEXT("음수 층 수는 0"), FRankingReadRules::ClampVisitBodyModuleCopies(-3), 0);

	TestEqual(TEXT("정상 스케일은 그대로"), FRankingReadRules::ClampVisitBuildingScale(FVector(1., 2., 1.5)), FVector(1., 2., 1.5));
	const FVector Clamped = FRankingReadRules::ClampVisitBuildingScale(FVector(100., -4., 0.));
	TestEqual(TEXT("서버 최대 스케일은 상한으로"), Clamped.X, FRankingReadRules::MaxVisitBuildingScale);
	TestEqual(TEXT("음수 스케일은 절댓값"), Clamped.Y, 4.);
	TestEqual(TEXT("0 스케일은 하한으로"), Clamped.Z, FRankingReadRules::MinVisitBuildingScale);
	return true;
}

#endif
