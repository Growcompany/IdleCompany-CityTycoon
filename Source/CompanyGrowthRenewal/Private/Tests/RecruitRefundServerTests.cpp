#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/CloudEconomyData.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/RecruitmentManagerSubsystem.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// 서버 채용 환급 계약(BACKEND_ARCHITECTURE §4.1g): 바디 키·결제 opId 운반·인자 거절. 서버 쪽 검사는 firebase-chat-server src/test/recruit.test.ts
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRRecruitRefundServerContractTest, "CGR.Cloud.RecruitRefundContract",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRecruitRefundServerContractTest::RunTest(const FString& Parameters)
{
	// --- 요청 바디: 키 3개, units 는 숫자(문자열이면 서버 400) ---
	const FString OpId = FCloudEconomyData::MakeOpId();
	const FString PaymentOpId = FCloudEconomyData::MakeOpId();
	const FString Body = UCloudEconomySubsystem::BuildRecruitRefundBody(OpId, PaymentOpId, 3);
	TSharedPtr<FJsonObject> Parsed;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	TestTrue(TEXT("바디는 JSON 객체"), FJsonSerializer::Deserialize(Reader, Parsed) && Parsed.IsValid());
	if (!Parsed.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("키는 opId·paymentOpId·units 셋뿐"), Parsed->Values.Num(), 3);
	TestEqual(TEXT("opId"), Parsed->GetStringField(TEXT("opId")), OpId);
	TestEqual(TEXT("paymentOpId"), Parsed->GetStringField(TEXT("paymentOpId")), PaymentOpId);
	const TSharedPtr<FJsonValue> UnitsValue = Parsed->TryGetField(TEXT("units"));
	TestTrue(TEXT("units 는 숫자"), UnitsValue.IsValid() && UnitsValue->Type == EJson::Number);
	TestEqual(TEXT("units 값"), static_cast<int32>(Parsed->GetNumberField(TEXT("units"))), 3);

	// --- 결제 opId 운반: 기본값은 빈 값(로컬 경제·요청 전 거절은 결제를 가리키지 않는다) ---
	const FCloudOpResult EmptyResult;
	TestTrue(TEXT("FCloudOpResult.OpId 기본값은 빈 값"), EmptyResult.OpId.IsEmpty());
	const FRecruitPullReceipt EmptyReceipt;
	TestTrue(TEXT("영수증 PaymentOpId 기본값은 빈 값 ― 서버 환급을 만들지 않는다"), EmptyReceipt.PaymentOpId.IsEmpty());

	// --- 인자 오류는 저널을 만들지 않고 Done 도 부르지 않는다(경제 모드와 무관하게 같은 결과) ---
	UGameInstance* TestInstance = NewObject<UGameInstance>();
	UCloudEconomySubsystem* Cloud = NewObject<UCloudEconomySubsystem>(TestInstance);
	bool bDoneCalled = false;
	const auto MakeDone = [&bDoneCalled]()
	{
		return UCloudEconomySubsystem::FOnCloudOp::CreateLambda([&bDoneCalled](const FCloudOpResult&) { bDoneCalled = true; });
	};
	TestFalse(TEXT("결제 opId 없음"), Cloud->RequestRecruitRefund(FString(), 1, MakeDone()));
	TestFalse(TEXT("단위 0"), Cloud->RequestRecruitRefund(PaymentOpId, 0, MakeDone()));
	TestFalse(TEXT("단위 음수"), Cloud->RequestRecruitRefund(PaymentOpId, -2, MakeDone()));
	TestFalse(TEXT("거절된 요청은 Done 을 부르지 않는다"), bDoneCalled);
	TestEqual(TEXT("거절된 요청은 저널이 없다"), Cloud->GetPendingRecruitRefundCount(), 0);

	// --- ALREADY_CLAIMED 는 "이미 환급됨" 이다(앞선 요청의 응답 유실) ― 거절로 다루지 않는다 ---
	TestTrue(TEXT("ALREADY_CLAIMED 는 무해"), UCloudEconomySubsystem::IsClaimBenign(CloudErr::AlreadyClaimed));
	TestFalse(TEXT("NOT_CLAIMABLE 은 거절"), UCloudEconomySubsystem::IsClaimBenign(CloudErr::NotClaimable));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
