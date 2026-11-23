#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "ProbabilityPityRowWidget.generated.h"

class UProgressBar;
class UTextBlock;

/** 보장 막대 한 개(UIE_ProbabilityPityRow) ― 라벨 · n / m회 · 막대 · 규칙 한 줄. */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityPityRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetPity(const FProbabilityPity& Pity);

	static float GetFillFraction(const FProbabilityPity& Pity);

protected:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CountText;

	// 「/ 60회」 ― 숫자보다 작은 글자라 칸을 나눈다
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> MaxText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Bar;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> RuleText;
};
