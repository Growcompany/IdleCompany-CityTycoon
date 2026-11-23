// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/WorldMap/MapActionBubbleWidget.h"
#include "Global/GlobalUtilFunctions.h"
#include "Components/Image.h"
#include "Components/OverlaySlot.h"
#include "Engine/Texture2D.h"
#include "UI/Element/Chat/BubbleElementWidget.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"

namespace MapBubbles
{
	float HeightAboveAnchor(bool bHasMiniature, float MiniaturePivotY, float DiscHeight)
	{
		return bHasMiniature ? FMath::Max(0.0f, MiniaturePivotY) : FMath::Max(0.0f, DiscHeight) * 0.5f;
	}

	FVector2D RowOffset(float InHeightAboveAnchor)
	{
		return FVector2D(0.0, -static_cast<double>(InHeightAboveAnchor) + kRowOverlapPx);
	}

	FText ClaimLabel(int32)
	{
		return NSLOCTEXT("WorldMap", "MapBubbleClaimAction", "받기");
	}

	FText SellLabel(int64 Money)
	{
		return FText::Format(NSLOCTEXT("WorldMap", "MapBubbleSell", "판매 {0}"),
			UGlobalUtilFunctions::AbbreviateNumber(FMath::Max<int64>(0, Money)));
	}

	FText ClaimAllLabel(int32 Pending)
	{
		return FText::Format(NSLOCTEXT("WorldMap", "MapClaimAll", "모두 받기 {0}"), FText::AsNumber(FMath::Max(0, Pending)));
	}

	FText ClaimAllButtonLabel()
	{
		return NSLOCTEXT("WorldMap", "MapClaimAllButton", "모두 받기");
	}

	FText ClaimAllCountLabel(int32 Pending)
	{
		return FText::AsNumber(FMath::Max(0, Pending));
	}

	bool ShouldShowClaimAll(int32 AllPending, bool bDrawerOpen)
	{
		return AllPending > 0 && !bDrawerOpen;
	}

	FText MineFullLabel()
	{
		return NSLOCTEXT("WorldMap", "MapBubbleMineFull", "가득");
	}

	bool ShowsMineFull(int32 FactoryPending, bool bAnyMineFull, bool bDrawerOpen)
	{
		return bAnyMineFull && FactoryPending <= 0 && !bDrawerOpen;
	}

	float FindBodyOffsetX(const FSlateRect& Body, const TArray<FSlateRect>& Obstacles, const FSlateRect& Viewport, float Gap, float MaxOffset)
	{
		TArray<float> Candidates{ 0.0f, Viewport.Left - Body.Left, Viewport.Right - Body.Right };
		for (const FSlateRect& Obstacle : Obstacles)
		{
			if (Body.Bottom + Gap <= Obstacle.Top || Body.Top - Gap >= Obstacle.Bottom) { continue; }
			Candidates.Add(Obstacle.Left - Gap - Body.Right);
			Candidates.Add(Obstacle.Right + Gap - Body.Left);
		}
		Candidates.Sort([](float A, float B) { return FMath::Abs(A) == FMath::Abs(B) ? A > B : FMath::Abs(A) < FMath::Abs(B); });
		for (const float Candidate : Candidates)
		{
			if (FMath::Abs(Candidate) > MaxOffset) { continue; }
			const float Left = Body.Left + Candidate, Right = Body.Right + Candidate;
			if (Left < Viewport.Left || Right > Viewport.Right) { continue; }
			bool bClear = true;
			for (const FSlateRect& Obstacle : Obstacles)
			{
				if (Left < Obstacle.Right + Gap && Right > Obstacle.Left - Gap
					&& Body.Top < Obstacle.Bottom + Gap && Body.Bottom > Obstacle.Top - Gap)
				{
					bClear = false;
					break;
				}
			}
			if (bClear) { return Candidate; }
		}
		return 0.0f;
	}
}

void UMapActionBubbleWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (!BubbleVisual || !LabelText)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MapActionBubble] 필수 공용 버블/상태 라벨 바인딩이 없습니다."));
	}
	ApplyIcon();
	ApplyTranslation();
}

void UMapActionBubbleWidget::SetBubble(EMapActionBubbleKind InKind, ECountryType InCountry, const FText& Label, UTexture2D* InClaimIcon)
{
	Kind = InKind;
	Country = InCountry;
	PendingClaimIcon = InClaimIcon;
	if (LabelText && !LabelText->GetText().EqualTo(Label))
	{
		LabelText->SetText(Label);
	}
	ApplyIcon();
}

void UMapActionBubbleWidget::ApplyIcon()
{
	FSlateBrush IconBrush = Kind == EMapActionBubbleKind::Sell ? SellIconBrush : ClaimIconBrush;
	if (Kind != EMapActionBubbleKind::Sell) { IconBrush.SetResourceObject(PendingClaimIcon); }
	if (BubbleVisual) { BubbleVisual->SetIconBrush(IconBrush); }
	if (LabelText)
	{
		LabelText->SetVisibility(IconBrush.GetResourceObject()
			? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UMapActionBubbleWidget::SetBodyOffsetX(float InOffset)
{
	BodyOffsetX = FMath::Clamp(InOffset, -GetMaxAttachedBodyOffset(), GetMaxAttachedBodyOffset());
	ApplyTranslation();
}

void UMapActionBubbleWidget::UpdateFloatMotion(float DeltaSeconds)
{
	const float Period = FMath::Max(FloatHalfPeriod * 2.0f, UE_SMALL_NUMBER);
	FloatElapsed = FMath::Fmod(FloatElapsed + FMath::Max(DeltaSeconds, 0.0f), Period);
	FloatOffsetY = -FloatDistance * (0.5f - 0.5f * FMath::Cos(2.0f * PI * FloatElapsed / Period));
	ApplyTranslation();
}

void UMapActionBubbleWidget::ApplyTranslation()
{
	SetRenderTranslation(FVector2D(BodyOffsetX, 0.0));
	if (BubbleVisual) { BubbleVisual->ApplyIdleBounce(FloatOffsetY); }
	if (LabelText) { LabelText->SetRenderTranslation(FVector2D(0.0, FloatOffsetY)); }
}

FText UMapActionBubbleWidget::GetLabel() const
{
	return LabelText ? LabelText->GetText() : FText::GetEmpty();
}

float UMapActionBubbleWidget::GetTailBottomOverhang() const
{
	// 공용 셸의 꼬리는 TouchBox 안에 포함된다.
	return 0.0f;
}

float UMapActionBubbleWidget::GetMaxAttachedBodyOffset() const
{
	// 공용 셸과 꼬리는 한 이미지이므로 국가 앵커에서 가로로 분리하지 않는다.
	return 0.0f;
}

FMargin UMapActionBubbleWidget::GetDecorationOverflow() const
{
	const UImage* Shadow = BubbleVisual ? Cast<UImage>(BubbleVisual->GetWidgetFromName(TEXT("ShadowImg"))) : nullptr;
	const UOverlaySlot* ShadowSlot = Shadow ? Cast<UOverlaySlot>(Shadow->Slot) : nullptr;
	if (!ShadowSlot || ShadowSlot->GetVerticalAlignment() != VAlign_Bottom) { return FMargin(); }
	return FMargin(0.0f, 0.0f, 0.0f,
		FMath::Max(0.0f, static_cast<float>(Shadow->GetRenderTransform().Translation.Y) - ShadowSlot->GetPadding().Bottom));
}

void UMapActionBubbleWidget::NativeOnClicked()
{
	Super::NativeOnClicked();
	OnBubbleClicked.ExecuteIfBound(Kind, Country);
}
