#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/ItemUnlockRules.h"
#include "Engine/GameInstance.h"
#include "Manager/TableManagerSubsystem.h"
#include "UObject/StrongObjectPtr.h"

struct FShopUnlockTableTestAccessor
{
	static void SetRows(UTableManagerSubsystem& Tables, TMap<FName, FShopItemTable> ShopRows,
		TMap<FName, FMenuUnlockData> UnlockRows)
	{
		Tables.ShopItemMap = MoveTemp(ShopRows);
		Tables.MenuUnlockTable = MoveTemp(UnlockRows);
	}
};

// 상점 진열과 재출시 사용은 같은 해금 판정을 쓴다 ― 해금 행을 전제하는 아이템은 행이 빠지면 둘 다 잠긴다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FItemUnlockRulesTest, "CGR.Shop.ItemUnlockRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FItemUnlockRulesTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("재출시권은 해금 행을 전제한다"), ItemUnlockRules::RequiresUnlockRow(EItemType::RerunTicket));
	TestFalse(TEXT("일반 상품은 해금 행을 전제하지 않는다"), ItemUnlockRules::RequiresUnlockRow(EItemType::RecruitTicketNormal));

	TestFalse(TEXT("재출시권 해금 행이 빠지면 잠긴다"),
		ItemUnlockRules::IsUnlocked(EItemType::RerunTicket, /*bRowFound=*/false, 0, 99));
	TestTrue(TEXT("해금 행이 없는 일반 상품은 계속 열린다"),
		ItemUnlockRules::IsUnlocked(EItemType::RecruitTicketNormal, /*bRowFound=*/false, 0, 1));

	TestFalse(TEXT("해금 레벨 전에는 잠긴다"), ItemUnlockRules::IsUnlocked(EItemType::RerunTicket, true, 4, 3));
	TestTrue(TEXT("해금 레벨에 닿으면 열린다"), ItemUnlockRules::IsUnlocked(EItemType::RerunTicket, true, 4, 4));
	TestTrue(TEXT("레벨 0 행은 늘 열린다"), ItemUnlockRules::IsUnlocked(EItemType::RerunTicket, true, 0, 1));
	TestFalse(TEXT("일반 상품도 행이 있으면 그 레벨을 따른다"),
		ItemUnlockRules::IsUnlocked(EItemType::RecruitTicketNormal, true, 3, 2));
	return true;
}

// 진열은 해금된 행만, 기간 구매 횟수 리셋은 탭의 모든 행을 본다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShopUnlockRowsForTabTest, "CGR.Shop.UnlockRowsForTab",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FShopUnlockRowsForTabTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	FShopItemTable GeneralRow;
	GeneralRow.Tab = EShopTab::Daily;
	GeneralRow.Item = EItemType::RecruitTicketNormal;
	FShopItemTable RerunRow;
	RerunRow.Tab = EShopTab::Daily;
	RerunRow.Item = EItemType::RerunTicket;
	FShopItemTable WeeklyRow;
	WeeklyRow.Tab = EShopTab::Weekly;
	WeeklyRow.Item = EItemType::RecruitTicketAdvanced;
	TMap<FName, FShopItemTable> ShopRows;
	ShopRows.Add(TEXT("Test_General"), GeneralRow);
	ShopRows.Add(TEXT("Test_Rerun"), RerunRow);
	ShopRows.Add(TEXT("Test_Weekly"), WeeklyRow);
	// 해금 표에 RerunTicket 행이 빠진 상태(재임포트 누락)
	FShopUnlockTableTestAccessor::SetRows(*Tables, MoveTemp(ShopRows), TMap<FName, FMenuUnlockData>());

	AddExpectedMessage(TEXT("RerunTicket 해금 행이 없어"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const TArray<FName> DisplayedRows = Tables->GetShopItemRowsForTab(EShopTab::Daily);
	TestEqual(TEXT("해금 행이 빠진 재출시권은 진열하지 않는다"), DisplayedRows.Num(), 1);
	TestTrue(TEXT("해금 행이 없는 일반 상품은 계속 진열한다"), DisplayedRows.Contains(FName(TEXT("Test_General"))));
	TestFalse(TEXT("재출시 사용 판정도 같은 행 누락으로 잠긴다"), Tables->IsItemUnlocked(EItemType::RerunTicket));

	const TArray<FName> ResetRows = Tables->GetAllShopItemRowsForTab(EShopTab::Daily);
	TestEqual(TEXT("리셋 대상은 잠긴 행까지 탭의 모든 행"), ResetRows.Num(), 2);
	TestTrue(TEXT("잠긴 재출시권 행도 리셋 대상"), ResetRows.Contains(FName(TEXT("Test_Rerun"))));
	TestFalse(TEXT("다른 탭의 행은 리셋 대상이 아니다"), ResetRows.Contains(FName(TEXT("Test_Weekly"))));
	return true;
}

// 상점 행 해금 = 대표 아이템 + 묶음 구성품 전부. 진열과 구매 재확인이 같은 판정을 쓰고, 서버도 지급 아이템마다 해금을 본다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShopRowUnlockBundleTest, "CGR.Shop.RowUnlockBundle",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FShopRowUnlockBundleTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UTableManagerSubsystem> Tables(NewObject<UTableManagerSubsystem>(NewObject<UGameInstance>()));
	auto MakeBundle = [](std::initializer_list<EItemType> Items)
	{
		FShopItemTable Row;
		Row.Tab = EShopTab::Daily;
		for (const EItemType Item : Items)
		{
			FShopBundleEntry& Grant = Row.BundleItems.AddDefaulted_GetRef();
			Grant.Item = Item;
			Grant.Quantity = 1;
		}
		return Row;
	};
	FShopItemTable GeneralRow;
	GeneralRow.Tab = EShopTab::Daily;
	GeneralRow.Item = EItemType::RecruitTicketNormal;
	const FShopItemTable OpenBundle = MakeBundle({ EItemType::RecruitTicketNormal, EItemType::SkinTicketNormal });
	const FShopItemTable LockedBundle = MakeBundle({ EItemType::RecruitTicketNormal, EItemType::RerunTicket });
	TMap<FName, FShopItemTable> ShopRows;
	ShopRows.Add(TEXT("Test_General"), GeneralRow);
	ShopRows.Add(TEXT("Test_OpenBundle"), OpenBundle);
	ShopRows.Add(TEXT("Test_LockedBundle"), LockedBundle);
	// 해금 표에 RerunTicket 행이 빠진 상태 ― 행을 전제하는 아이템이라 잠긴다
	FShopUnlockTableTestAccessor::SetRows(*Tables, MoveTemp(ShopRows), TMap<FName, FMenuUnlockData>());

	AddExpectedMessage(TEXT("RerunTicket 해금 행이 없어"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("일반 상품 행은 열림"), Tables->IsShopRowUnlocked(GeneralRow));
	TestTrue(TEXT("구성품이 모두 열린 묶음은 열림"), Tables->IsShopRowUnlocked(OpenBundle));
	TestFalse(TEXT("잠긴 아이템이 든 묶음은 잠김"), Tables->IsShopRowUnlocked(LockedBundle));

	const TArray<FName> DisplayedRows = Tables->GetShopItemRowsForTab(EShopTab::Daily);
	TestEqual(TEXT("잠긴 묶음만 진열에서 빠진다"), DisplayedRows.Num(), 2);
	TestFalse(TEXT("잠긴 묶음은 진열하지 않는다"), DisplayedRows.Contains(FName(TEXT("Test_LockedBundle"))));
	return true;
}

#endif
