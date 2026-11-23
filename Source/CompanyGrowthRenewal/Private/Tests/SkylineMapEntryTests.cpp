#include "Misc/AutomationTest.h"
#include "UI/Panel/InGameLayerWidget.h"
#include "UI/Panel/OfficeEmployeePanelWidget.h"
#include "UI/Panel/OfficeLayerWidget.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRSkylineCityHudSuppressedTest,
	"CGR.SideContent.Skyline.CityHudSuppressedForEmployeePanel",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRSkylineCityHudSuppressedTest::RunTest(const FString& Parameters)
{
	// 도시에서 열린 직원 패널 = 사무실 레이어가 없다 → 도시 레이어(재화 바·퀘스트)를 접어야 지갑이 두 겹으로 안 보인다
	TStrongObjectPtr<UInGameLayerWidget> City(NewObject<UInGameLayerWidget>(GetTransientPackage()));
	City->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	UOfficeEmployeePanelWidget::SuppressLevelHUD(nullptr, City.Get(), true);
	TestEqual(TEXT("도시 레이어 접힘"), City->GetVisibility(), ESlateVisibility::Collapsed);
	TestTrue(TEXT("접힘 상태 기록"), City->IsSuppressedForEmployeePanel());
	UOfficeEmployeePanelWidget::SuppressLevelHUD(nullptr, City.Get(), true);
	UOfficeEmployeePanelWidget::SuppressLevelHUD(nullptr, City.Get(), false);
	TestEqual(TEXT("두 번 접어도 직전 가시성으로 복원"), City->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("복원 후 기록 해제"), City->IsSuppressedForEmployeePanel());

	City->SetVisibility(ESlateVisibility::Hidden);
	UOfficeEmployeePanelWidget::SuppressLevelHUD(nullptr, City.Get(), true);
	UOfficeEmployeePanelWidget::SuppressLevelHUD(nullptr, City.Get(), false);
	TestEqual(TEXT("원래 숨김이었으면 숨김으로 복원"), City->GetVisibility(), ESlateVisibility::Hidden);

	// 사무실 경로는 그대로 — 사무실 레이어만 있을 때 사무실 레이어를 접는다
	TStrongObjectPtr<UOfficeLayerWidget> Office(NewObject<UOfficeLayerWidget>(GetTransientPackage()));
	Office->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UOfficeEmployeePanelWidget::SuppressLevelHUD(Office.Get(), nullptr, true);
	TestEqual(TEXT("사무실 레이어 접힘"), Office->GetVisibility(), ESlateVisibility::Collapsed);
	UOfficeEmployeePanelWidget::SuppressLevelHUD(Office.Get(), nullptr, false);
	TestEqual(TEXT("사무실 레이어 복원"), Office->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	return true;
}

#endif
