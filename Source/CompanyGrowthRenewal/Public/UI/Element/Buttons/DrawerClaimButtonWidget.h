#pragma once

#include "CoreMinimal.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "DrawerClaimButtonWidget.generated.h"

class UCommonTextBlock;

/** 서랍 수령 버튼. 공통 행동 버튼의 입력을 재사용하고 받을 수량을 직접 표시한다. */
UCLASS()
class COMPANYGROWTHRENEWAL_API UDrawerClaimButtonWidget : public UCostActionButtonWidget
{
	GENERATED_BODY()

public:
	virtual void SetCost(int64 Cost, EResourceType ResourceType, bool bCheckAfford = true) override;
	virtual void SetCostVisible(bool bVisible) override;

protected:
	virtual void NativePreConstruct() override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> QuantityText;

private:
	void RefreshQuantity();

	bool bQuantityVisible = true;
};
