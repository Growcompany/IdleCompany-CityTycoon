#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/Element/HQ/HQPanelTypes.h"
#include "HQCelebrationRewardCardWidget.generated.h"

class UCommonTextBlock;
class UImage;

/**
 * 본사 레벨업 축하 창의 보상 카드 한 장 — 아이콘 왼쪽 + 두 줄 글자 오른쪽 (WBP = UIE_HQCelebrationRewardCard)
 * 해금 판(파란 판)과 아이템 판(어두운 판) 중 하나만 보인다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UHQCelebrationRewardCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetRewardSlot(const FHQRewardSlot& Reward);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> UnlockPlate;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ItemPlate;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> SmallText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> LargeText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> AccentLine;

	// 글자 위젯은 한 벌이라 판 종류에 따라 바뀌는 잉크·크기만 여기서 고른다 (서체·그림자 등 나머지는 WBP 저작값)
	// 작은 줄 잉크·큰 줄 크기는 이 기본값이 원본 — 카드를 채울 때마다 글자 위젯 값을 덮어쓴다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|CelebrationCard")
	FLinearColor UnlockSmallInk = FLinearColor(FColor(0x9F, 0xD3, 0xFF));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|CelebrationCard")
	FLinearColor ItemSmallInk = FLinearColor(FColor(0xAF, 0xC0, 0xD2));

	// Slate pt — 해금 카드 큰 줄은 이름이 길어 한 단계 작다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|CelebrationCard")
	float UnlockLargeFontSize = 25.5f;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|CelebrationCard")
	float ItemLargeFontSize = 30.f;

	// 업종색은 테두리 위 가는 선으로만 — 면을 칠하지 않는다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|CelebrationCard")
	float AccentLineOpacity = 0.55f;

private:
	// WBP 아이콘 칸 크기 — 아이콘마다 비율로 줄인 ImageSize 가 다음 카드의 기준이 되지 않게 처음 값을 둔다
	FVector2D IconBoxSize = FVector2D(96.f, 96.f);
};
