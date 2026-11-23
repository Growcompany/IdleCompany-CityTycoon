#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "ProbabilityGradeCellWidget.generated.h"

class UImage;
class UTextBlock;

/** 등급 요약 칸 한 개(UIE_ProbabilityGradeCell) ― 등급 이름 · 큰 % · 아래 한 줄(다음 1회 / 기본 + ▲). */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityGradeCellWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetCell(const FProbabilityGradeCell& Cell);

	// 아래 한 줄 규칙 ― 위젯 없이 시험하려고 분리. OutUp 이 비면 ▲ 를 숨긴다.
	static void BuildSubLine(const FProbabilityGradeCell& Cell, FText& OutSub, FText& OutUp);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> GradeText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PercentText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SubText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> UpText;

	// 칸 아래 가는 빛 줄 ― 등급색이 들어가는 유일한 면. 세기는 WBP RenderOpacity
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> GlowLine;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> GlowBloom;

	// 0% 등급은 칸을 지우지 않고 흐리게 남긴다
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float ZeroGradeAlpha = 0.45f;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor ZeroPercentColor = FLinearColor(FColor(0x5B, 0x65, 0x77));

private:
	FSlateColor PercentColor;
};
