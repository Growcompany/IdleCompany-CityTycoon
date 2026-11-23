#include "Misc/AutomationTest.h"
#include "Data/MailPackageRules.h"
#include "Engine/Texture2D.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMailPackageFlagTest,
	"CGR.Mailbox.Package.Flag", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FMailPackageFlagTest::RunTest(const FString& Parameters)
{
	FMailEntry Entry;
	TestFalse(TEXT("기본 우편은 기존 표시를 사용한다"), FMailPackageRules::IsPackage(Entry));
	Entry.PackageIcon = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Test.Gift")));
	TestFalse(TEXT("그림만 지정하면 패키지로 바꾸지 않는다"), FMailPackageRules::IsPackage(Entry));
	Entry.PackageTitle = FText::FromString(TEXT("신규 오픈 기념 패키지"));
	Entry.PackageIcon.Reset();
	TestTrue(TEXT("제목이 패키지 표시를 선택하며 그림 로드 여부와 무관하다"), FMailPackageRules::IsPackage(Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMailPackageKindCountTest,
	"CGR.Mailbox.Package.RewardKinds", EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FMailPackageKindCountTest::RunTest(const FString& Parameters)
{
	TArray<FMissionReward> Rewards;
	TestEqual(TEXT("빈 우편은 0종"), FMailPackageRules::CountRewardKinds(Rewards), 0);
	FMissionReward Mixed;
	Mixed.ResourceType = EResourceType::Diamond;
	Mixed.Amount = 370;
	Mixed.ItemType = EItemType::RecruitTicketNormal;
	Mixed.ItemAmount = 17;
	Rewards.Add(Mixed);
	TestEqual(TEXT("한 항목에 자원과 아이템이 함께 있으면 2종"), FMailPackageRules::CountRewardKinds(Rewards), 2);
	Rewards.Add(Mixed);
	TestEqual(TEXT("같은 종류는 중복 계산하지 않는다"), FMailPackageRules::CountRewardKinds(Rewards), 2);
	FMissionReward Empty;
	Empty.ResourceType = EResourceType::Brick;
	Empty.ItemType = EItemType::RecruitTicketAdvanced;
	Empty.ItemAmount = -1;
	Rewards.Add(Empty);
	FMissionReward None;
	None.Amount = 100;
	None.ItemAmount = 100;
	Rewards.Add(None);
	TestEqual(TEXT("0·음수·None은 종수에서 제외한다"), FMailPackageRules::CountRewardKinds(Rewards), 2);
	const EItemType OtherTypes[] = { EItemType::RecruitTicketAdvanced, EItemType::BuildingTraitTicketNormal,
		EItemType::BuildingTraitTicketAdvanced, EItemType::SkinTicketNormal, EItemType::SkinTicketAdvanced,
		EItemType::EmployeeEquipmentTicketNormal, EItemType::EmployeeEquipmentTicketAdvanced, EItemType::AccelerationTicket };
	for (const EItemType Type : OtherTypes)
	{
		FMissionReward Item;
		Item.ItemType = Type;
		Item.ItemAmount = 1;
		Rewards.Add(Item);
	}
	TestEqual(TEXT("현재 launch 구성은 10종"), FMailPackageRules::CountRewardKinds(Rewards), 10);
	FMissionReward Extra;
	Extra.ItemType = EItemType::RecruitTicketPremium;
	Extra.ItemAmount = 1;
	Rewards.Add(Extra);
	TestEqual(TEXT("데이터에서 종류를 추가하면 11종"), FMailPackageRules::CountRewardKinds(Rewards), 11);
	TestEqual(TEXT("표시 계산은 원래 수량을 바꾸지 않는다"), Rewards[0].Amount, int64(370));
	return true;
}

#endif
