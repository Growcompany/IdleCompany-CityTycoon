#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "ProbabilityGroupHeaderWidget.generated.h"

class UImage;
class UTextBlock;

/** 품목 목록의 등급 띠 머리(UIE_ProbabilityGroupHeader) ― 등급 이름 · n종 · 「등급 확률」 n%. 「등급 확률」 글자는 WBP 고정. */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityGroupHeaderWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetGroup(const FProbabilityGroup& Group);

protected:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> GradeText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CountText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PercentText;

	// 머리 밑 가는 빛 줄 ― 등급색은 여기에만
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> GlowLine;
};
