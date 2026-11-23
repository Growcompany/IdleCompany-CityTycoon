#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "OfficeStarforceRowWidget.generated.h"

class UTextBlock;
class UButtonWidget;
class UEmployeeManager;

/**
 * 사무실 직원 패널 성장 탭의 「스타포스 강화」 줄 (UIE_OfficeStarforceRow).
 * 능력치 행(UIE_OfficeEmployeeStatRow)과 같은 판·「지금 > 다음」 문법 — 「★N/15」 배지 · 모든 능력치 +지금 > +다음 · 금색 강화 버튼.
 * 성공 확률·비용·하락 위험은 버튼이 여는 강화 카드에서만 보인다 — 줄에서 같은 숫자를 두 번 보이지 않는다.
 */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UOfficeStarforceRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void Configure(int32 InEmployeeId);
	void Refresh();

	UButtonWidget* GetEnhanceButton() const { return EnhanceButton; }

protected:
	virtual void NativeConstruct() override;

	// 「★N/15」
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> StarLevelText;

	// 「모든 능력치 +N」 — 지금 별의 보너스
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> BonusCurrentText;

	// 「>」 — 최대 강화면 다음 값과 함께 접힌다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> BonusArrowText;

	// 「+N」 — 별 하나 더 올렸을 때의 보너스
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> BonusNextText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButtonWidget> EnhanceButton;

private:
	UPROPERTY()
	TObjectPtr<UEmployeeManager> EmployeeManager;

	int32 EmployeeId = INDEX_NONE;
};
