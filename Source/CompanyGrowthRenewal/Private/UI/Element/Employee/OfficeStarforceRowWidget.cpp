#include "UI/Element/Employee/OfficeStarforceRowWidget.h"

#include "Components/TextBlock.h"
#include "Data/EmployeeTypes.h"
#include "Manager/EmployeeManager.h"
#include "UI/Element/Buttons/ButtonWidget.h"

void UOfficeStarforceRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UGameInstance* GI = GetGameInstance())
	{
		EmployeeManager = GI->GetSubsystem<UEmployeeManager>();
	}
	Refresh();
}

void UOfficeStarforceRowWidget::Configure(int32 InEmployeeId)
{
	EmployeeId = InEmployeeId;
	Refresh();
}

void UOfficeStarforceRowWidget::Refresh()
{
	const FEmployeeInstance* Employee = (EmployeeManager && EmployeeId != INDEX_NONE)
		? EmployeeManager->FindEmployee(EmployeeId) : nullptr;
	if (!Employee)
	{
		if (StarLevelText) StarLevelText->SetText(FText::GetEmpty());
		if (BonusCurrentText) BonusCurrentText->SetText(FText::GetEmpty());
		if (BonusArrowText) BonusArrowText->SetVisibility(ESlateVisibility::Collapsed);
		if (BonusNextText) BonusNextText->SetVisibility(ESlateVisibility::Collapsed);
		if (EnhanceButton) EnhanceButton->SetIsEnabled(false);
		return;
	}

	const int32 Level = Employee->EnhancementLevel;
	const bool bMaxed = Level >= UEmployeeManager::MaxEnhancementLevel;
	if (StarLevelText)
	{
		StarLevelText->SetText(FText::Format(NSLOCTEXT("OfficeEmployeePanel", "StarforceLevel", "★{0}/{1}"),
			FText::AsNumber(Level), FText::AsNumber(UEmployeeManager::MaxEnhancementLevel)));
	}
	// 보너스는 강화 카드의 「전 능력치 +N」 과 같은 단일 출처
	if (BonusCurrentText)
	{
		BonusCurrentText->SetText(FText::Format(NSLOCTEXT("OfficeEmployeePanel", "StarforceBonusNow", "모든 능력치 +{0}"),
			FText::AsNumber(UEmployeeTypeHelper::GetEnhanceStatBonus(Level))));
	}
	const ESlateVisibility NextVisibility = bMaxed ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
	if (BonusArrowText)
	{
		BonusArrowText->SetVisibility(NextVisibility);
	}
	if (BonusNextText)
	{
		if (!bMaxed)
		{
			BonusNextText->SetText(FText::Format(NSLOCTEXT("OfficeEmployeePanel", "StarforceBonusNext", "+{0}"),
				FText::AsNumber(UEmployeeTypeHelper::GetEnhanceStatBonus(Level + 1))));
		}
		BonusNextText->SetVisibility(NextVisibility);
	}
	if (EnhanceButton)
	{
		EnhanceButton->SetIsEnabled(!bMaxed);
	}
}
