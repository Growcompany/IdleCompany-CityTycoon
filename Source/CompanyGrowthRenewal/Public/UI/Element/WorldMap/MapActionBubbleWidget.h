// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "Enum/CountryType.h"
#include "MapActionBubbleWidget.generated.h"

class UBubbleElementWidget;
class UCommonTextBlock;
class UTexture2D;

UENUM()
enum class EMapActionBubbleKind : uint8
{
	Claim,
	Sell,
	// 광산 창고가 가득 ― 받기가 아니라 서랍을 연다
	MineFull,
};

DECLARE_DELEGATE_TwoParams(FOnMapActionBubbleClicked, EMapActionBubbleKind /*Kind*/, ECountryType /*Country*/);

namespace MapBubbles
{
	// 시안 `.mbs{top:-oy-50}` + 말풍선 높이 56 → 줄 바닥이 미니어처 윗변에서 6px 아래에 걸친다.
	constexpr float kRowOverlapPx = 6.0f;

	/** 앵커 위로 솟은 그림 높이. 미니어처가 있으면 땅 조각 중심까지의 표시 높이, 없으면 원반 반지름. */
	COMPANYGROWTHRENEWAL_API float HeightAboveAnchor(bool bHasMiniature, float MiniaturePivotY, float DiscHeight);

	/** 앵커 기준 말풍선 줄 위치(정렬 (0.5, 1) = 줄 아래 가운데가 이 점). */
	COMPANYGROWTHRENEWAL_API FVector2D RowOffset(float InHeightAboveAnchor);

	COMPANYGROWTHRENEWAL_API FText ClaimLabel(int32 Pending);
	COMPANYGROWTHRENEWAL_API FText SellLabel(int64 Money);
	COMPANYGROWTHRENEWAL_API FText ClaimAllLabel(int32 Pending);
	COMPANYGROWTHRENEWAL_API FText ClaimAllButtonLabel();
	COMPANYGROWTHRENEWAL_API FText ClaimAllCountLabel(int32 Pending);
	// 서랍이 열려 있으면 지도 아래 모두 받기는 서랍 뒤에 묻히므로 접는다.
	COMPANYGROWTHRENEWAL_API bool ShouldShowClaimAll(int32 AllPending, bool bDrawerOpen);
	COMPANYGROWTHRENEWAL_API FText MineFullLabel();
	// 기본 지도에서 광산 나라는 자원 하나라도 가득일 때만 작은 「가득」을 띄운다. 공장 받기가 있으면 받기가 우선.
	COMPANYGROWTHRENEWAL_API bool ShowsMineFull(int32 FactoryPending, bool bAnyMineFull, bool bDrawerOpen);
	COMPANYGROWTHRENEWAL_API float FindBodyOffsetX(const FSlateRect& Body, const TArray<FSlateRect>& Obstacles,
		const FSlateRect& Viewport, float Gap, float MaxOffset = TNumericLimits<float>::Max());
}

/**
 * 메인맵 공용 버블 비주얼을 포함하는 지도 행동 버튼.
 * WBP가 셸·정렬·상태 스타일을 소유하고 코드는 국가 행동과 DT 아이콘을 주입한다.
 */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UMapActionBubbleWidget : public UCommonButtonBase
{
	GENERATED_BODY()

public:
	void SetBubble(EMapActionBubbleKind InKind, ECountryType InCountry, const FText& Label, UTexture2D* InClaimIcon = nullptr);
	void SetBodyOffsetX(float InOffset);
	void UpdateFloatMotion(float DeltaSeconds);
	float GetBodyOffsetX() const { return BodyOffsetX; }
	float GetFloatDistance() const { return FloatDistance; }
	float GetFloatOffsetY() const { return FloatOffsetY; }
	UBubbleElementWidget* GetBubbleVisual() const { return BubbleVisual; }

	EMapActionBubbleKind GetKind() const { return Kind; }
	ECountryType GetCountry() const { return Country; }
	FText GetLabel() const;
	float GetTailBottomOverhang() const;
	FMargin GetDecorationOverflow() const;
	float GetMaxAttachedBodyOffset() const;

	FOnMapActionBubbleClicked OnBubbleClicked;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeOnClicked() override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UBubbleElementWidget> BubbleVisual;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> LabelText;

	UPROPERTY(EditAnywhere, Category = "Bubble")
	FSlateBrush ClaimIconBrush;

	UPROPERTY(EditAnywhere, Category = "Bubble")
	FSlateBrush SellIconBrush;

	UPROPERTY(EditDefaultsOnly, Category = "Bubble|Motion", meta = (ClampMin = "0"))
	float FloatDistance = 0.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Bubble|Motion", meta = (ClampMin = "0.01"))
	float FloatHalfPeriod = 1.0f;

private:
	void ApplyIcon();
	void ApplyTranslation();

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> PendingClaimIcon;
	float FloatElapsed = 0.0f;
	float BodyOffsetX = 0.0f;
	float FloatOffsetY = 0.0f;

	EMapActionBubbleKind Kind = EMapActionBubbleKind::Claim;
	ECountryType Country = ECountryType::None;
};
