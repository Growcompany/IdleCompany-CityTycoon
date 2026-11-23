// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/Element/HQ/HQPanelTypes.h"
#include "HQRewardSlotWidget.generated.h"

class UBorder;
class UCommonTextBlock;
class UImage;
class UItemTooltipWidget;
class USizeBox;

/**
 * 본사 레벨업 보상 카드의 보상 칸 한 개 — 아이콘 타일 + 수량 배지. 이름·설명은 칸을 누르면 공용 툴팁(UIE_ItemTooltip)으로 보인다
 * (WBP = UIE_HQRewardSlot, 런타임 생성 = EWidgetType::HQRewardSlot). 칸 크기는 카드 안 보상 수로 정한다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UHQRewardSlotWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetReward(const FHQRewardSlot& Reward, int32 RewardCountInCard);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<USizeBox> TileSize;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> TileGlow;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> TileLip;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> TileFace;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> TileSheen;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> PhotoImage;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> CountBadge;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> CountText;

	// 칸 한 변 — 보상 1개 / 2~3개 / 4개 이상. 4개 이상은 칸 + 터치 여백(141) 네 개가 카드 안쪽 폭 564 한 줄을 채운다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float SingleTileSize = 210.f;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float FewTileSize = 160.f;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float ManyTileSize = 101.f;

	// 누르는 범위 하한(폰 터치 141) — 이보다 작은 칸은 둘레에 투명 여백을 둘러 맞춘다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float MinTouchSize = 141.f;

	// 칸 아래 립 두께 (칸 높이 = 한 변 + 립)
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float LipHeight = 5.f;

	// 툴팁이 떠 있는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float TooltipDuration = 2.5f;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float IconFill = 0.72f;

	// 메뉴 글리프(흰 채움 + 검정 테)는 어두운 칸에서 조금 작게
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float MenuIconFill = 0.62f;

	// 업종·빌딩·아이템 칸 공통 — 남색 보상 카드 위 흰 칸 (업종도 같은 칸, 업종색 테를 따로 두지 않는다)
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor PlainFace = FLinearColor(FColor(0xEE, 0xF2, 0xF6));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor PlainSheen = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor PlainRim = FLinearColor(FColor(0xD8, 0xDF, 0xE8));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor PlainLip = FLinearColor(FColor(0xA9, 0xB4, 0xC3));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float PlainRimWidth = 3.f;

	// 기능 해금(공장·세계지도) = 하늘색 테 + 후광
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor FeatureRim = FLinearColor(FColor(0x8C, 0xCB, 0xFF));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor FeatureLip = FLinearColor(FColor(0x4B, 0x9B, 0xE0));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	float FeatureRimWidth = 4.f;

	// 메뉴 글리프(흰 채움 + 검정 테)는 밝은 칸에서 사라져 남청 칸에 둔다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor MenuFace = FLinearColor(FColor(0x34, 0x47, 0x6B));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor MenuSheen = FLinearColor(FColor(0x3F, 0x55, 0x80));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor MenuRim = FLinearColor(FColor(0x5A, 0x6E, 0x96));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|RewardSlot")
	FLinearColor MenuLip = FLinearColor(FColor(0x0B, 0x11, 0x1D));

private:
	void ApplyTileBrushes(const FLinearColor& Face, const FLinearColor& Sheen, const FLinearColor& Rim, float RimWidth, const FLinearColor& Lip);
	void ApplyIcon(UObject* Icon, float BoxSize);
	void ShowTooltip();

	FText TooltipName;
	FText TooltipDesc;

	UPROPERTY(Transient)
	TObjectPtr<UObject> TooltipIcon;

	UPROPERTY(Transient)
	TObjectPtr<UItemTooltipWidget> ActiveTooltip;
};
