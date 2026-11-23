#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "ProbabilityTabButtonWidget.generated.h"

class UTextBlock;

/** 공용 확률 창의 뽑기 종류 탭 한 칸(UIE_ProbabilityTabButton). 선택 판·링은 버튼 스타일이 그린다. */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityTabButtonWidget : public UCommonButtonBase
{
	GENERATED_BODY()

public:
	void SetLabels(FText Label, FText SubLabel);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeOnSelected(bool bBroadcast) override;
	virtual void NativeOnDeselected(bool bBroadcast) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;

	// 출시 보상 「23점 이하」 같은 둘째 줄 ― 비면 접는다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SubLabelText;

	// 선택 상태에 따라 글자 잉크만 바뀐다(글꼴·크기는 WBP)
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor LabelColor = FLinearColor(FColor(0x9A, 0xA6, 0xB8));

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor SelectedLabelColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor SubLabelColor = FLinearColor(FColor(0x87, 0x92, 0xA4));

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor SelectedSubLabelColor = FLinearColor(FColor(0xC9, 0xD3, 0xE0));

private:
	void ApplySelectionInk();
};
