#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/GameSaveData.h"
#include "Engine/GameInstance.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "UI/Element/CityMap/CityMinimapWidget.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMinimapBadgeHiddenAtZeroTest,
	"CGR.CityMap.Minimap.BadgeHiddenAtZero",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCityMinimapBadgeHiddenAtZeroTest::RunTest(const FString& Parameters)
{
	UBorder* Badge = NewObject<UBorder>();
	UTextBlock* Text = NewObject<UTextBlock>();
	UCityMinimapWidget::ApplyBadgeState(*Badge, *Text, 0, 0);
	TestEqual(TEXT("할 일이 없으면 배지를 접는다"), Badge->GetVisibility(), ESlateVisibility::Collapsed);
	TestTrue(TEXT("빈 배지에 숫자를 남기지 않는다"), Text->GetText().IsEmpty());

	UCityMinimapWidget::ApplyBadgeState(*Badge, *Text, 1, 0);
	TestEqual(TEXT("할 일이 생기면 배지를 표시한다"), Badge->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestEqual(TEXT("배지 숫자는 합계다"), Text->GetText().ToString(), FString(TEXT("1")));

	UCityMinimapWidget::ApplyBadgeState(*Badge, *Text, 1, 2);
	TestEqual(TEXT("두 할 일의 합계"), Text->GetText().ToString(), FString(TEXT("3")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityMinimapFoldPersistsTest,
	"CGR.CityMap.Minimap.FoldPersists",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCityMinimapFoldPersistsTest::RunTest(const FString& Parameters)
{
	UGameInstance* Fixture = NewObject<UGameInstance>();
	USettingsManagerSubsystem* Settings = NewObject<USettingsManagerSubsystem>(Fixture);
	TestFalse(TEXT("새 설정의 미니맵은 펼쳐져 있다"), Settings->IsCityMinimapFolded());

	Settings->SetCityMinimapFolded(true);
	FGameSaveData FoldedSnapshot;
	Settings->CollectSaveData(FoldedSnapshot);
	TestTrue(TEXT("접힘 상태가 저장 스냅샷에 포함된다"), FoldedSnapshot.GameSettings.bCityMinimapFolded);

	Settings->SetCityMinimapFolded(false);
	FGameSaveData ExpandedSnapshot;
	Settings->CollectSaveData(ExpandedSnapshot);
	TestFalse(TEXT("펼침 상태도 저장 스냅샷에 반영된다"), ExpandedSnapshot.GameSettings.bCityMinimapFolded);
	return true;
}

#endif
