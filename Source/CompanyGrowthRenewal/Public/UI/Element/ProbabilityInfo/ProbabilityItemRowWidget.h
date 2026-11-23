#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "ProbabilityItemRowWidget.generated.h"

class UImage;
class UTextBlock;
class UWidget;

/**
 * 품목 한 줄. 같은 C++ 를 WBP 두 벌이 쓴다:
 * UIE_ProbabilityItemRow(뽑기 2열 칸: 이름 · 부위 태그 · %) / UIE_ProbabilityRewardRow(출시 보상 줄: 아이콘 · 이름 · 장수 · % 또는 잠금 글).
 * 한 벌에만 있는 칸은 Optional 이고, 데이터가 왔는데 칸이 없으면 Warning 으로 드러낸다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UProbabilityItemRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetItem(const FProbabilityItem& Item, FLinearColor GroupColor);

	static FText BuildNameText(const FProbabilityItem& Item);
	// 잠금 행은 % 대신 LockedText 를 쓰므로 여기서는 다루지 않는다
	static FText BuildPercentText(const FProbabilityItem& Item);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PercentText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TagText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AmountText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LockedText;

	// 보통 행 판 / 잠금 행 판(투명 + 얇은 테) ― 둘 중 하나만 보인다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> NormalPlate;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> LockedPlate;

	// 등급색을 받는 빛 이미지가 있으면 GroupColor 를 넣는다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> GlowImage;

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor MoreNameColor = FLinearColor(FColor(0x8E, 0x9A, 0xAD));

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	FLinearColor LockedNameColor = FLinearColor(FColor(0x7D, 0x88, 0x9A));

	UPROPERTY(EditAnywhere, Category = "ProbabilityInfo")
	float LockedIconOpacity = 0.35f;

private:
	FSlateColor NameColor;
};
