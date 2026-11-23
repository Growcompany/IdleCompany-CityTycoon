// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HQLevelStepWidget.generated.h"

class UCommonTextBlock;
class UBorder;

/**
 * 최고 레벨에서 성장 탭 본문을 채우는 레벨별 해금 기록 한 칸
 * (WBP = UIE_HQLevelStep, 런타임 생성 = EWidgetType::HQLevelStep). 문구는 DT_HQLevel.UnlockDescription.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UHQLevelStepWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStep(int32 Level, const FText& Unlock, bool bCurrent);

protected:
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> CardLip;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> CardFace;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> LevelTile;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> LevelPrefixText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> LevelText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> UnlockText;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor RimColor = FLinearColor(FColor(0xE3, 0xE8, 0xEF));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor LipColor = FLinearColor(FColor(0x9F, 0xAA, 0xBA));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor TileColor = FLinearColor(FColor(0x1E, 0x2C, 0x46));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor TileInk = FLinearColor::White;

	// 지금 레벨 칸 = 하늘색 강조
	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor CurrentRimColor = FLinearColor(FColor(0x8C, 0xCB, 0xFF));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor CurrentLipColor = FLinearColor(FColor(0x2A, 0x78, 0xC2));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor CurrentTileColor = FLinearColor(FColor(0x3D, 0x9B, 0xE0));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|LevelStep")
	FLinearColor CurrentTileInk = FLinearColor::White;
};
