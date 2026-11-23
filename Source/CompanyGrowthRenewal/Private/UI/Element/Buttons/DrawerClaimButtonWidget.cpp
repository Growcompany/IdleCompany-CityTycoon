#include "UI/Element/Buttons/DrawerClaimButtonWidget.h"
#include "CommonTextBlock.h"

void UDrawerClaimButtonWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (IsDesignTime())
	{
		SetCost(DefaultCost, DefaultResourceType, false);
	}
	else
	{
		RefreshQuantity();
	}
}

void UDrawerClaimButtonWidget::SetCost(int64 Cost, EResourceType ResourceType, bool bCheckAfford)
{
	// 수령량은 지불 금액이 아니므로 재화 보유량으로 입력을 막지 않는다.
	Super::SetCost(FMath::Max<int64>(Cost, 0), ResourceType, false);
	RefreshQuantity();
}

void UDrawerClaimButtonWidget::SetCostVisible(bool bVisible)
{
	bQuantityVisible = bVisible;
	RefreshQuantity();
}

void UDrawerClaimButtonWidget::RefreshQuantity()
{
	if (QuantityText)
	{
		QuantityText->SetText(FText::Format(NSLOCTEXT("DrawerClaim", "Quantity", "+{0}개"),
			FText::AsNumber(GetCurrentCost())));
		QuantityText->SetVisibility(bQuantityVisible && GetCurrentCost() > 0
			? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}
