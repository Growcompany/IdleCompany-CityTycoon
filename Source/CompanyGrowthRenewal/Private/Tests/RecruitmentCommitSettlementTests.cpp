#include "Misc/AutomationTest.h"
#include "Office/OfficeRecruitmentFlowSubsystem.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Data/GachaRecruitmentData.h"
#include "Enum/LootBoxRarity.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RecruitmentCommitSettlementTestUtils
{
	// 뽑기 순서대로 ID·등급을 받은 결제 결과와 그 영수증을 만든다
	void MakePaidPull(EGachaTier Tier, EGachaPullRoute Route, const TArray<ELootBoxRarity>& Rarities,
		const FGachaPityData& PityBefore, TArray<FGachaResultData>& OutResults, FRecruitPullReceipt& OutReceipt)
	{
		OutResults.Reset();
		OutReceipt = FRecruitPullReceipt();
		OutReceipt.Tier = Tier;
		OutReceipt.Route = Route;
		OutReceipt.PityBefore = PityBefore;
		for (int32 RollIndex = 0; RollIndex < Rarities.Num(); ++RollIndex)
		{
			FGachaResultData& Result = OutResults.AddDefaulted_GetRef();
			Result.ResultEmployee.EmployeeID = 9000 + RollIndex;
			Result.PotentialRarity = Rarities[RollIndex];
			Result.UsedTier = Tier;
			OutReceipt.EmployeeIDs.Add(Result.ResultEmployee.EmployeeID);
		}
		OutReceipt.PityAfter = URecruitmentManagerSubsystem::ReplayPity(PityBefore, Rarities);
	}

	FGachaPityData MakePity(int32 PullsSinceLastGuaranteed, int32 TotalPulls)
	{
		FGachaPityData Pity;
		Pity.PullsSinceLastGuaranteed = PullsSinceLastGuaranteed;
		Pity.TotalPulls = TotalPulls;
		return Pity;
	}
}

// 결제 뒤 고용 확정 실패 처리: 시도 상한 → 고용분만 공개 + 미고용분 환급 (RECRUITMENT_SYSTEM.md 「고용 확정 실패 처리」)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRecruitmentCommitFailureSettlementTest,
	"CGR.Recruitment.CommitFailureSettlement",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitmentCommitFailureSettlementTest::RunTest(const FString& Parameters)
{
	using namespace RecruitmentCommitSettlementTestUtils;
	constexpr int32 MaxAttempts = FRecruitCommitRules::MaxAttempts;

	// --- 시도 판정: 무한 재시도 금지 ---
	TestTrue(TEXT("시도 상한은 1회보다 크다(재시도가 한 번은 있다)"), MaxAttempts > 1);
	TestEqual(TEXT("전원 고용·저장이면 확정"),
		FRecruitCommitRules::Decide(5, 5, true, 1), ERecruitCommitStep::Committed);
	TestEqual(TEXT("일부만 고용됐으면 상한 전까지 재시도"),
		FRecruitCommitRules::Decide(5, 4, true, 1), ERecruitCommitStep::Retry);
	TestEqual(TEXT("전원 고용이어도 저장 전이면 재시도"),
		FRecruitCommitRules::Decide(3, 3, false, 1), ERecruitCommitStep::Retry);
	TestEqual(TEXT("상한에 닿으면 일부 고용은 정산"),
		FRecruitCommitRules::Decide(5, 4, true, MaxAttempts), ERecruitCommitStep::Settle);
	TestEqual(TEXT("상한에 닿으면 전원 미고용도 정산(입력막 해제)"),
		FRecruitCommitRules::Decide(5, 0, false, MaxAttempts), ERecruitCommitStep::Settle);
	TestEqual(TEXT("상한을 넘겨도 계속 정산"),
		FRecruitCommitRules::Decide(2, 1, false, MaxAttempts + 4), ERecruitCommitStep::Settle);
	TestEqual(TEXT("상한 시도에서 확정되면 정산하지 않는다"),
		FRecruitCommitRules::Decide(2, 2, true, MaxAttempts), ERecruitCommitStep::Committed);

	// --- 고용 요청 수: 정원 초과 요청은 일괄 전체가 거절되므로 남은 정원만큼 ---
	TestEqual(TEXT("정원이 1 줄었으면 4명만 요청"), FRecruitCommitRules::HireRequestCount(5, 4), 4);
	TestEqual(TEXT("정원이 없으면 요청하지 않는다(인원 가득 토스트 반복 금지)"), FRecruitCommitRules::HireRequestCount(3, 0), 0);
	TestEqual(TEXT("정원이 넉넉하면 미고용분 전부"), FRecruitCommitRules::HireRequestCount(2, 9), 2);
	TestEqual(TEXT("음수 정원은 0"), FRecruitCommitRules::HireRequestCount(2, -1), 0);

	// --- 천장 되감기: 고용된 뽑기만 남긴다 ---
	TestEqual(TEXT("레전드 없으면 고용 수만큼 진행"),
		URecruitmentManagerSubsystem::ReplayPity(MakePity(10, 40), { ELootBoxRarity::Common, ELootBoxRarity::Rare }).PullsSinceLastGuaranteed, 12);
	TestEqual(TEXT("고용된 레전드는 천장을 초기화"),
		URecruitmentManagerSubsystem::ReplayPity(MakePity(10, 40), { ELootBoxRarity::Legendary, ELootBoxRarity::Rare }).PullsSinceLastGuaranteed, 1);

	TArray<FGachaResultData> Results;
	FRecruitPullReceipt Receipt;

	// --- 프리미엄 채용권 5장 중 2명 미고용 ---
	MakePaidPull(EGachaTier::Premium, EGachaPullRoute::Ticket,
		{ ELootBoxRarity::Rare, ELootBoxRarity::Legendary, ELootBoxRarity::Epic, ELootBoxRarity::Unusual, ELootBoxRarity::Rare },
		MakePity(10, 40), Results, Receipt);
	{
		const FRecruitRefundPlan Plan = URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, Results,
			{ true, false, true, true, false }, 50, URecruitmentManagerSubsystem::MileagePerPaidUnit(EGachaTier::Premium));
		TestTrue(TEXT("티켓: 영수증과 결과가 맞는다"), Plan.bValid);
		TestEqual(TEXT("티켓: 미고용 2명분 환급"), Plan.RefundUnits, 2);
		TestEqual(TEXT("티켓: 결제한 티어의 채용권"), Plan.TicketType, EItemType::RecruitTicketPremium);
		TestEqual(TEXT("티켓: 2장 반환"), Plan.TicketCount, 2);
		TestEqual(TEXT("티켓: 다이아는 돌려주지 않는다"), Plan.DiamondAmount, 0);
		TestEqual(TEXT("티켓: 환급분에 딸린 마일리지 회수"), Plan.MileageRevoked, 2);
		TestTrue(TEXT("티켓: 프리미엄 천장 되감기"), Plan.bRestorePity);
		// 미고용 레전드의 초기화를 지우고 고용된 3회만 쌓는다: 10 → 13, 누적 40 → 43
		TestEqual(TEXT("티켓: 천장 진행 = 직전 + 고용 3회"), Plan.PityAfterRefund.PullsSinceLastGuaranteed, 13);
		TestEqual(TEXT("티켓: 누적 뽑기 = 직전 + 고용 3회"), Plan.PityAfterRefund.TotalPulls, 43);
	}
	{
		const FRecruitRefundPlan Plan = URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, Results,
			{ true, true, true, true, true }, 50, URecruitmentManagerSubsystem::MileagePerPaidUnit(EGachaTier::Premium));
		TestTrue(TEXT("전원 고용: 유효"), Plan.bValid);
		TestEqual(TEXT("전원 고용: 환급 없음"), Plan.RefundUnits, 0);
		TestEqual(TEXT("전원 고용: 마일리지 회수 없음"), Plan.MileageRevoked, 0);
	}
	{
		TArray<FGachaResultData> OtherResults = Results;
		OtherResults[2].ResultEmployee.EmployeeID = 1;
		const FRecruitRefundPlan Plan = URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, OtherResults,
			{ true, false, true, true, false }, 50, 1);
		TestFalse(TEXT("다른 뽑기의 결과는 환급하지 않는다"), Plan.bValid);
		TestEqual(TEXT("다른 뽑기: 환급 0"), Plan.TicketCount + Plan.DiamondAmount, 0);
	}
	{
		const FRecruitRefundPlan Plan = URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, Results, { true, false }, 50, 1);
		TestFalse(TEXT("고용 표시 길이가 다르면 무효"), Plan.bValid);
	}

	// --- 고급 다이아 단건 미고용: 다이아 전액, 마일리지 없음 ---
	MakePaidPull(EGachaTier::Advanced, EGachaPullRoute::Diamond, { ELootBoxRarity::Epic }, MakePity(3, 9), Results, Receipt);
	{
		const FRecruitRefundPlan Plan = URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, Results, { false }, 30,
			URecruitmentManagerSubsystem::MileagePerPaidUnit(EGachaTier::Advanced));
		TestTrue(TEXT("다이아: 유효"), Plan.bValid);
		TestEqual(TEXT("다이아: 1회분"), Plan.RefundUnits, 1);
		TestEqual(TEXT("다이아: 단가 그대로 반환"), Plan.DiamondAmount, 30);
		TestEqual(TEXT("다이아: 채용권은 돌려주지 않는다"), Plan.TicketCount, 0);
		TestEqual(TEXT("다이아: 고급은 마일리지가 없다"), Plan.MileageRevoked, 0);
		TestEqual(TEXT("다이아: 천장은 결제 직전으로"), Plan.PityAfterRefund.PullsSinceLastGuaranteed, 3);
	}

	// --- 일반 채용권: 천장이 없다 ---
	MakePaidPull(EGachaTier::Normal, EGachaPullRoute::Ticket, { ELootBoxRarity::Common, ELootBoxRarity::Common }, FGachaPityData(),
		Results, Receipt);
	{
		const FRecruitRefundPlan Plan = URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, Results, { false, false }, 0,
			URecruitmentManagerSubsystem::MileagePerPaidUnit(EGachaTier::Normal));
		TestEqual(TEXT("일반: 일반 채용권 2장"), Plan.TicketCount, 2);
		TestEqual(TEXT("일반: 채용권 종류"), Plan.TicketType, EItemType::RecruitTicketNormal);
		TestFalse(TEXT("일반: 천장 되감기 없음"), Plan.bRestorePity);
	}

	// --- 결제 경로를 모르면 환급하지 않는다 ---
	MakePaidPull(EGachaTier::Premium, EGachaPullRoute::None, { ELootBoxRarity::Rare }, FGachaPityData(), Results, Receipt);
	TestFalse(TEXT("경로 없음: 무효"),
		URecruitmentManagerSubsystem::BuildRefundPlan(Receipt, Results, { false }, 50, 1).bValid);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
