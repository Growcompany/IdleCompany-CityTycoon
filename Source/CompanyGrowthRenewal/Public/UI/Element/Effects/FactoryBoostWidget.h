// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FactoryBoostWidget.generated.h"

class UCanvasPanel;
class UCommonTextBlock;
class UImage;

/** 홀드 배수 배지. 붙은 캔버스 안에서 최초 누름점 위에 스스로 자리를 잡는다. */
UCLASS()
class COMPANYGROWTHRENEWAL_API UFactoryBoostWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** DT_WidgetClass 의 FactoryBoost 클래스로 만들어 HostCanvas 에 붙인다. 미등록이면 nullptr. */
	static UFactoryBoostWidget* CreateInCanvas(UUserWidget& OwningWidget, UCanvasPanel& HostCanvas, int32 ZOrder);

	void BeginBoost(float Multiplier, const FVector2D& PressAbsolutePosition);
	void EndBoost();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	UCanvasPanel* BadgeRoot = nullptr;

	UPROPERTY(meta = (BindWidget))
	UCommonTextBlock* Txt_Multiplier = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UImage* Img_PressArrow = nullptr;

	UPROPERTY(EditAnywhere, Category = "Boost", meta = (ClampMin = "0.01"))
	float EntranceDuration = 0.33f;

	UPROPERTY(EditAnywhere, Category = "Boost", meta = (ClampMin = "0.0"))
	float EntranceRise = 36.f;

	UPROPERTY(EditAnywhere, Category = "Boost|PressFeedback", meta = (ClampMin = "0.01"))
	float PressFeedbackPeriod = 0.72f;

	UPROPERTY(EditAnywhere, Category = "Boost|PressFeedback", meta = (ClampMin = "0.0"))
	float PressFeedbackRise = 18.f;

	UPROPERTY(EditAnywhere, Category = "Boost|PressFeedback", meta = (ClampMin = "0.0"))
	float PressFeedbackGap = 10.f;

	UPROPERTY(EditAnywhere, Category = "Boost|PressFeedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PressFeedbackOpacity = 0.32f;

private:
	void ApplyEntrance(float TranslationY, float Scale, float Opacity);
	void UpdatePressFeedback(const FGeometry& MyGeometry, float InDeltaTime);
	// 부모 캔버스 크기가 바뀔 때만 최초 누름점의 비율로 위치·화면 맞춤 배율을 다시 잡는다.
	void UpdatePlacement();

	TWeakObjectPtr<UCanvasPanel> CachedBadgeRoot;
	FWidgetTransform AuthoredBadgeTransform;
	float AuthoredBadgeOpacity = 1.f;
	float EntranceElapsed = 0.f;
	bool bEntrancePlaying = false;
	FVector2D PressAnchorAbsolute = FVector2D::ZeroVector;
	FVector2D PressAnchorNormalized = FVector2D::ZeroVector;
	FVector2D LastHostCanvasSize = FVector2D::ZeroVector;
	bool bPressAnchorResolved = false;
	float PressFeedbackElapsed = 0.f;
	bool bBoostActive = false;
};
