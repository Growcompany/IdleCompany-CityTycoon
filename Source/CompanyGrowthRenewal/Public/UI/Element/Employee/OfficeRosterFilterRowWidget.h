#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "OfficeRosterFilterRowWidget.generated.h"

class UButton;
class UTextBlock;

/**
 * 사무실 직원 패널 목록 거르기 드롭다운의 한 줄 (UIE_OfficeRosterFilterRow).
 * 모드 3종 = 선택 행(이름 + 오른쪽 인원 수, 행 전체가 터치 영역) · 묶음 머리 · 구분선. 모드마다 묶음 하나만 보인다.
 */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UOfficeRosterFilterRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnFilterRowPicked, int32 /*OptionIndex*/);
	FOnFilterRowPicked OnFilterRowPicked;

	void ConfigureOption(int32 InOptionIndex, const FText& Label, int32 Count, bool bSelected);
	void ConfigureHeader(const FText& Label);
	void ConfigureDivider();

	int32 GetOptionIndex() const { return OptionIndex; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// 선택 행 묶음 (면·선택 테·글자·인원 수·터치 버튼)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> OptionGroup;

	// 행 전체를 덮는 투명 버튼
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> RowButton;

	// 고른 행의 옅은 파란 면 + 안쪽 테
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> SelectedFace;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> CountText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> HeaderGroup;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> HeaderText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> DividerGroup;

	// 흰 판 위 글자 = 스타일 슬롯 없이 잉크 직접 (선택 여부만 런타임에 바뀐다)
	UPROPERTY(EditDefaultsOnly, Category = "Filter Row")
	FLinearColor LabelInk = FLinearColor::FromSRGBColor(FColor(0x2B, 0x3A, 0x4E));

	UPROPERTY(EditDefaultsOnly, Category = "Filter Row")
	FLinearColor SelectedLabelInk = FLinearColor::FromSRGBColor(FColor(0x1F, 0x4E, 0x91));

	// 인원 수 = 평소 흐린 잉크, 고른 행은 라벨과 같은 진한 파랑
	UPROPERTY(EditDefaultsOnly, Category = "Filter Row")
	FLinearColor CountInk = FLinearColor::FromSRGBColor(FColor(0x5A, 0x6B, 0x7D));

private:
	int32 OptionIndex = INDEX_NONE;

	void ShowOnly(UWidget* Group);

	UFUNCTION()
	void HandleRowClicked();
};
