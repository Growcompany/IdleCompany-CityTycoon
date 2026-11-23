#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "ProbabilityMatrixCellWidget.generated.h"

class USizeBox;
class UTextBlock;
class UWidget;

/**
 * 잠재 명함 「현재 등급 × 명함」 표의 한 칸(UIE_ProbabilityMatrixCell).
 * 칸 종류마다 글자 모양이 달라 종류별 글자 칸을 따로 두고, 세터가 그 종류 칸만 보이게 한다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityMatrixCellWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetCorner(const FText& Text);
	void SetHeader(const FText& Title, const FText& Caption, FLinearColor CaptionColor, bool bSelected);
	void SetRowLabel(const FText& GradeName, FLinearColor GradeColor, bool bCurrent);
	// 음수 = 이 명함으로는 더 오르지 않는 「상한」 칸
	void SetValue(float Percent, bool bCurrentRow, bool bHit);
	void SetSpan(const FText& Text, bool bCurrentRow);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> CellSize;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> HeaderBg;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> CurrentRowBg;

	// 고른 명함 열 머리 · 지금 등급 줄의 고른 칸에 두르는 링
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> SelectRing;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CaptionText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> GradeText;

	// 「지금」 배지 ― 글자는 WBP 고정
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> NowTag;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ValueText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CapText;

	// 모서리 「현재 등급」 · 합친 칸 「최고 등급 · 더 오르지 않습니다」
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> MutedText;

	// 머리 줄만 키가 크다 ― 같은 WBP 한 벌로 두 줄 높이를 쓴다
	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float HeaderHeight = 104.f;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float BodyHeight = 84.f;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor HitValueColor = FLinearColor::White;

private:
	void ResetParts(bool bHeaderRow);

	FSlateColor ValueColor;
};
