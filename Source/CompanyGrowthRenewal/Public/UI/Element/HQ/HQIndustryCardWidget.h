// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/Element/HQ/HQPanelTypes.h"
#include "HQIndustryCardWidget.generated.h"

class UCommonTextBlock;
class UImage;
class UBorder;
class UMaterialInterface;
class UTexture2D;
struct FCompanyInfoTable;

/**
 * 본사 운영 현황 탭의 업종 카드 (WBP = UIE_HQIndustryCard, 런타임 생성 = EWidgetType::HQIndustryCard).
 * 이름·분류·특징·색·아이콘은 DT_CompanyInfo 행, 수치는 패널 집계를 받는다.
 */
UCLASS(meta = (DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UHQIndustryCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetIndustry(const FCompanyInfoTable& Info, EHQIndustryState State, const FHQIndustryMetrics& Metrics);

protected:
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> RibbonBorder;

	// 리본 위쪽 색 — 흰→투명 세로 그라데이션 텍스처에 틴트해 리본 아래쪽 색 위에 겹친다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> RibbonSheen;

	// 리본 아래 얇은 업종색 띠
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> RibbonAccent;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> NameText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> NotchRing;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> LockBadge;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> CategoryText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> MetricsBox;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BuildingsValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> EmployeesValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TierValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> IncomeValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> FeatureBox;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> FeatureTitleText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> FeatureDescText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> FeatureSubText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> StatusStrip;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> StatusText;

	// 리본은 업종과 관계없이 패널 남색 — 업종색은 리본 아래 띠와 아이콘 테에만 쓴다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor RibbonColor = FLinearColor(FColor(0x18, 0x23, 0x3B));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor RibbonSheenColor = FLinearColor(FColor(0x22, 0x31, 0x4F));

	// 잠긴 업종의 띠·아이콘 테
	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor LockedAccent = FLinearColor(FColor(0x5D, 0x66, 0x76));

	// 운영 중 상태 띠 = 달성과 같은 초록 의미색
	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor OperatingStripColor = FLinearColor(FColor(0xE2, 0xF1, 0xE6));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor OperatingStripInk = FLinearColor(FColor(0x2D, 0x7A, 0x49));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor NeutralStripColor = FLinearColor(FColor(0xF1, 0xF4, 0xF8));

	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	FLinearColor NeutralStripInk = FLinearColor(FColor(0x5D, 0x66, 0x76));

	// 잠김 아이콘 흑백 — 텍스처 파라미터 "Icon". 비면 불투명도만 낮춘다
	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	TObjectPtr<UMaterialInterface> LockedIconMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "HQ|Industry")
	float LockedIconOpacity = 0.55f;

private:
	void ApplyIcon(UTexture2D* Texture, bool bLocked);
};
