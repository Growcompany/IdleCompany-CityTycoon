#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/CloudEconomyData.h"
#include "Data/RewardGrant.h"
#include "Internationalization/Regex.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/EmployeeEquipmentManagerSubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace CloudRewardClaimTestsLocal
{
	// firebase-chat-server/src/lib/rewardSources.ts 의 새 출처 문법(숫자 칸은 정규형, GUID 는 소문자 32자리)
	bool MatchesServerGrammar(const FString& Source, const TCHAR* Pattern)
	{
		const FRegexPattern Grammar(Pattern);
		FRegexMatcher Matcher(Grammar, Source);
		return Matcher.FindNext() && Matcher.GetMatchBeginning() == 0 && Matcher.GetMatchEnding() == Source.Len();
	}
}

// 서버 rewardSources.ts 문법과 바이트 단위로 같아야 한다 ― 어긋나면 서버가 400 으로 거절하고 보상이 사라진다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudRewardSourceKeyTest, "CGR.Cloud.RewardClaim.SourceKeys",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudRewardSourceKeyTest::RunTest(const FString& Parameters)
{
	using namespace CloudRewardClaimTestsLocal;
	TestEqual(TEXT("attendance"), CloudRewardSource::Attendance(), FString(TEXT("attendance")));
	TestEqual(TEXT("mission"), CloudRewardSource::Mission(TEXT("M7_InHouseProject")), FString(TEXT("mission:M7_InHouseProject")));
	TestEqual(TEXT("daily quest"), CloudRewardSource::Quest(TEXT("D_Revenue5"), TEXT("2026-11-08")), FString(TEXT("quest:D_Revenue5:2026-11-08")));
	TestEqual(TEXT("lifetime quest"), CloudRewardSource::Quest(TEXT("A_Launch1"), FString()), FString(TEXT("quest:A_Launch1")));
	TestEqual(TEXT("event"), CloudRewardSource::EventMilestone(TEXT("EV_Welcome7"), 2), FString(TEXT("event:EV_Welcome7:2")));
	TestEqual(TEXT("mail"), CloudRewardSource::Mail(TEXT("GM_Launch")), FString(TEXT("mail:GM_Launch")));

	// 무작위 드랍·기기 판정 출처(rewardLoot.json)
	const FGuid Id(0x01234567, 0x89ABCDEF, 0x01234567, 0x89ABCDEF);
	TestEqual(TEXT("launch"), CloudRewardSource::LaunchLoot(Id), FString(TEXT("launch:0123456789abcdef0123456789abcdef")));
	TestEqual(TEXT("acquire"), CloudRewardSource::Acquisition(7), FString(TEXT("acquire:7")));
	TestEqual(TEXT("hq"), CloudRewardSource::HQLevel(12), FString(TEXT("hq:12")));
	TestEqual(TEXT("capacity"), CloudRewardSource::RecruitCapacity(3, 10), FString(TEXT("capacity:3:10")));
	TestEqual(TEXT("trip"), CloudRewardSource::BusinessTrip(TEXT("Trip_Pangyo_Meetup"), 1789000000, 4),
		FString(TEXT("trip:Trip_Pangyo_Meetup:1789000000:4")));
	TestEqual(TEXT("train"), CloudRewardSource::Training(25, Id), FString(TEXT("train:25:0123456789abcdef0123456789abcdef")));
	TestEqual(TEXT("skyline"), CloudRewardSource::SkylineFloor(TEXT("Game"), 25, TEXT("2026-11-02")),
		FString(TEXT("skyline:Game:25:2026-11-02")));

	// 새로 만든 GUID 도 서버가 받는 모양이어야 한다(대문자·하이픈이면 400)
	TestTrue(TEXT("새 출시 GUID 는 소문자 32자리"),
		MatchesServerGrammar(CloudRewardSource::LaunchLoot(FGuid::NewGuid()), TEXT("launch:[0-9a-f]{32}")));
	TestTrue(TEXT("새 연구소 GUID 는 소문자 32자리"),
		MatchesServerGrammar(CloudRewardSource::Training(1, FGuid::NewGuid()), TEXT("train:(0|[1-9][0-9]*):[0-9a-f]{32}")));
	TestTrue(TEXT("정원 구간은 정규 십진수"),
		MatchesServerGrammar(CloudRewardSource::RecruitCapacity(0, 18), TEXT("capacity:(0|[1-9][0-9]*):(0|[1-9][0-9]*)")));

	// 직원 장비 ― 첫 상자(계정 1회)·분해(등급별 개수 6칸 + 거래 GUID)
	TestEqual(TEXT("equipment starter"), CloudRewardSource::EquipmentStarter(), FString(TEXT("equipmentStarter")));
	TestEqual(TEXT("dismantle"), CloudRewardSource::EquipmentDismantle({ 2, 0, 1, 0, 0, 0 }, Id),
		FString(TEXT("dismantle:2_0_1_0_0_0:0123456789abcdef0123456789abcdef")));
	TArray<int32> GradeCounts;
	GradeCounts.Init(0, int32(EEmployeeEquipmentGrade::Count));
	GradeCounts[0] = 1;
	TestTrue(TEXT("분해 출처는 등급 수만큼 정규 십진수 칸"), MatchesServerGrammar(CloudRewardSource::EquipmentDismantle(GradeCounts, FGuid::NewGuid()),
		TEXT("dismantle:(0|[1-9][0-9]*)(_(0|[1-9][0-9]*)){5}:[0-9a-f]{32}")));
	return true;
}

// 장비 거래의 서버 몫 계약 ― 소모 reason 은 consumeRules.json(export_catalog.py 가 이 함수에서 읽는다)과 같아야 하고,
// 서버 소모가 먼저인 명령(뽑기·코어 강화)만 비동기 경로를 탄다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudEquipmentContractTest, "CGR.Cloud.RewardClaim.EquipmentContract",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudEquipmentContractTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("뽑기 소모 reason"), UEmployeeEquipmentManagerSubsystem::GetPullConsumeReason().ToString(), FString(TEXT("equipment.pull")));
	TestEqual(TEXT("코어 강화 소모 reason"), UEmployeeEquipmentManagerSubsystem::GetEnhanceConsumeReason().ToString(), FString(TEXT("equipment.enhance")));

	FEmployeeEquipmentRequest Request;
	Request.Command = EEquipmentCommand::Pull;
	TestTrue(TEXT("뽑기는 서버 소모가 먼저"), UEmployeeEquipmentManagerSubsystem::NeedsServerConsume(Request));
	Request.Command = EEquipmentCommand::Enhance;
	Request.MaterialMode = EEquipmentMaterialMode::Core;
	TestTrue(TEXT("코어 강화는 서버 소모가 먼저"), UEmployeeEquipmentManagerSubsystem::NeedsServerConsume(Request));
	Request.MaterialMode = EEquipmentMaterialMode::Duplicate;
	TestFalse(TEXT("동일 장비 강화는 서버 몫이 없다"), UEmployeeEquipmentManagerSubsystem::NeedsServerConsume(Request));
	for (const EEquipmentCommand Command : { EEquipmentCommand::Dismantle, EEquipmentCommand::ClaimStarter, EEquipmentCommand::SetSlot,
		EEquipmentCommand::SetLock, EEquipmentCommand::SetAppearance, EEquipmentCommand::RecruitGift })
	{
		Request.Command = Command;
		TestFalse(TEXT("지급·기기 상태 명령은 동기 실행(지급은 커밋 뒤 수령 출처)"), UEmployeeEquipmentManagerSubsystem::NeedsServerConsume(Request));
	}

	FEmployeeEquipmentEconomyRow Economy;
	Economy.StarterTickets = 10;
	const FMissionReward Starter = UEmployeeEquipmentManagerSubsystem::MakeStarterReward(Economy);
	TestEqual(TEXT("첫 상자 = 일반 장비 상자"), Starter.ItemType, EItemType::EmployeeEquipmentTicketNormal);
	TestEqual(TEXT("첫 상자 수량 = StarterTickets"), Starter.ItemAmount, 10);
	TestTrue(TEXT("첫 상자는 서버 몫이다"), FRewardGrant::HasServerShare({ Starter }));
	return true;
}

// 서버로 보내는 롤 결과 = 서버 몫만 종류별 합. 키는 서버 rewardLoot 상한표의 키(EItemType 식별자 · "Diamond")
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudRewardClaimRollTest, "CGR.Cloud.RewardClaim.RolledShare",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudRewardClaimRollTest::RunTest(const FString& Parameters)
{
	FMissionReward Ticket;
	Ticket.ItemType = EItemType::RecruitTicketNormal;
	Ticket.ItemAmount = 1;
	FMissionReward TicketAgain = Ticket;
	TicketAgain.ItemAmount = 2;
	FMissionReward Diamond;
	Diamond.ResourceType = EResourceType::Diamond;
	Diamond.Amount = 25;
	FMissionReward Copper;
	Copper.ResourceType = EResourceType::Copper;
	Copper.Amount = 3;
	FMissionReward Zero;
	Zero.ItemType = EItemType::SkinTicketNormal;
	Zero.ItemAmount = 0;

	const FRewardClaimRoll Roll = FRewardGrant::ToClaimRoll(TEXT("skyline:Game:25:2026-11-02"), { Ticket, Diamond, Copper, TicketAgain, Zero });
	TestEqual(TEXT("출처"), Roll.Source, FString(TEXT("skyline:Game:25:2026-11-02")));
	TestEqual(TEXT("종류 2개(기기 몫·0 수량 제외)"), Roll.Amounts.Num(), 2);
	TestEqual(TEXT("같은 아이템은 합친다"), Roll.Amounts.FindRef(TEXT("RecruitTicketNormal")), 3);
	TestEqual(TEXT("다이아 키 = Diamond"), Roll.Amounts.FindRef(TEXT("Diamond")), 25);
	TestFalse(TEXT("원자재는 서버 몫이 아니다"), Roll.Amounts.Contains(TEXT("Copper")));

	const FRewardClaimRoll DeviceOnly = FRewardGrant::ToClaimRoll(TEXT("trip:Trip_SiliconValley:1789000000:1"), { Copper });
	TestTrue(TEXT("기기 몫만인 롤은 비어 있다(보내지 않는다)"), DeviceOnly.Amounts.IsEmpty());
	return true;
}

// 수령 바디 = {opId, sources[, rolled]} ― 롤이 없으면 rolled 를 싣지 않아 서버 지문이 기존과 같다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudRewardClaimBodyTest, "CGR.Cloud.RewardClaim.Body",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudRewardClaimBodyTest::RunTest(const FString& Parameters)
{
	auto Parse = [this](const FString& Text) -> TSharedPtr<FJsonObject>
	{
		TSharedPtr<FJsonObject> Parsed;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		TestTrue(TEXT("바디는 JSON 객체"), FJsonSerializer::Deserialize(Reader, Parsed) && Parsed.IsValid());
		return Parsed;
	};

	FRewardClaimTransaction Plain;
	Plain.OpId = FCloudEconomyData::MakeOpId();
	Plain.Pid = TEXT("PID");
	Plain.Sources = { CloudRewardSource::Mission(TEXT("M7_InHouseProject")) };
	const TSharedPtr<FJsonObject> PlainBody = Parse(UCloudEconomySubsystem::BuildRewardClaimBody(Plain));
	if (!PlainBody.IsValid()) return false;
	TestEqual(TEXT("롤 없는 바디의 키는 opId·sources 둘뿐"), PlainBody->Values.Num(), 2);
	TestEqual(TEXT("opId"), PlainBody->GetStringField(TEXT("opId")), Plain.OpId);
	TestEqual(TEXT("sources 1개"), PlainBody->GetArrayField(TEXT("sources")).Num(), 1);

	FRewardClaimTransaction Rolled = Plain;
	const FString Hq = CloudRewardSource::HQLevel(3);
	Rolled.Sources = { Hq, CloudRewardSource::Mission(TEXT("M7_InHouseProject")) };
	FRewardClaimRoll& Roll = Rolled.Rolls.AddDefaulted_GetRef();
	Roll.Source = Hq;
	Roll.Amounts.Add(TEXT("RecruitTicketAdvanced"), 2);
	Rolled.Rolls.AddDefaulted_GetRef().Source = TEXT("empty-roll-is-skipped");
	const TSharedPtr<FJsonObject> RolledBody = Parse(UCloudEconomySubsystem::BuildRewardClaimBody(Rolled));
	if (!RolledBody.IsValid()) return false;
	const TSharedPtr<FJsonObject>* RolledObject = nullptr;
	if (!TestTrue(TEXT("rolled 객체가 있다"), RolledBody->TryGetObjectField(TEXT("rolled"), RolledObject) && RolledObject))
	{
		return false;
	}
	TestEqual(TEXT("빈 롤은 싣지 않는다"), (*RolledObject)->Values.Num(), 1);
	const TSharedPtr<FJsonObject>* HqAmounts = nullptr;
	if (TestTrue(TEXT("출처 키 = sources 의 출처"), (*RolledObject)->TryGetObjectField(Hq, HqAmounts) && HqAmounts))
	{
		const TSharedPtr<FJsonValue> Amount = (*HqAmounts)->TryGetField(TEXT("RecruitTicketAdvanced"));
		TestTrue(TEXT("수량은 숫자(문자열이면 서버 400)"), Amount.IsValid() && Amount->Type == EJson::Number);
		TestEqual(TEXT("수량 값"), static_cast<int32>((*HqAmounts)->GetNumberField(TEXT("RecruitTicketAdvanced"))), 2);
	}
	return true;
}

// 서버가 들고 있는 몫(다이아·아이템)만 서버로 간다 ― 벽돌·원자재만인 보상은 서버 출처가 없다
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCloudRewardServerShareTest, "CGR.Cloud.RewardClaim.ServerShare",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCloudRewardServerShareTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Diamond is server-tracked"), FCloudEconomyData::IsServerTrackedResource(EResourceType::Diamond));
	TestFalse(TEXT("Money stays on device"), FCloudEconomyData::IsServerTrackedResource(EResourceType::Money));
	TestFalse(TEXT("Brick stays on device"), FCloudEconomyData::IsServerTrackedResource(EResourceType::Brick));

	FMissionReward Brick;
	Brick.ResourceType = EResourceType::Brick;
	Brick.Amount = 100;
	TestFalse(TEXT("Brick-only reward has no server share"), FRewardGrant::HasServerShare({ Brick }));

	FMissionReward Diamond;
	Diamond.ResourceType = EResourceType::Diamond;
	Diamond.Amount = 10;
	TestTrue(TEXT("Diamond reward has a server share"), FRewardGrant::HasServerShare({ Brick, Diamond }));

	FMissionReward Ticket;
	Ticket.ItemType = EItemType::AccelerationTicket;
	Ticket.ItemAmount = 4;
	TestTrue(TEXT("Item reward has a server share"), FRewardGrant::HasServerShare({ Ticket }));

	FMissionReward ZeroItem;
	ZeroItem.ItemType = EItemType::AccelerationTicket;
	ZeroItem.ItemAmount = 0;
	TestFalse(TEXT("Zero amount is not a share"), FRewardGrant::HasServerShare({ ZeroItem }));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
