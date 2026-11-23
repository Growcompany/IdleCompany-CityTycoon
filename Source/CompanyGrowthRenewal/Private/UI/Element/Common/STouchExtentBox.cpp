// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Common/STouchExtentBox.h"

#include "Layout/ArrangedChildren.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SNullWidget.h"

namespace
{
	// 그리는 것이 없는 버튼 스타일 ― 넓힌 테두리는 보이지 않고 탭만 받는다
	const FButtonStyle& TransparentButtonStyle()
	{
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(FSlateNoResource())
			.SetHovered(FSlateNoResource())
			.SetPressed(FSlateNoResource())
			.SetDisabled(FSlateNoResource())
			.SetNormalPadding(FMargin(0.f))
			.SetPressedPadding(FMargin(0.f));
		return Style;
	}
}

STouchExtentBox::STouchExtentBox()
	: Children(this)
{
	SetCanTick(false);
	bCanSupportFocus = false;
}

void STouchExtentBox::Construct(const FArguments& InArgs)
{
	OnClicked = InArgs._OnClicked;
	OnPressed = InArgs._OnPressed;
	OnReleased = InArgs._OnReleased;
	SetTouchExtent(InArgs._MinTouchSize, InArgs._TouchBias);

	HitButton = SNew(SButton)
		.ButtonStyle(&TransparentButtonStyle())
		.ContentPadding(FMargin(0.f))
		.ClickMethod(InArgs._ClickMethod)
		.TouchMethod(InArgs._TouchMethod)
		.IsFocusable(false)
		.OnClicked(this, &STouchExtentBox::HandleHitClicked)
		.OnPressed(this, &STouchExtentBox::HandleHitPressed)
		.OnReleased(this, &STouchExtentBox::HandleHitReleased);

	Children.Add(HitButton.ToSharedRef());
	Children.Add(InArgs._Content.Widget);
}

void STouchExtentBox::SetContent(const TSharedRef<SWidget>& InContent)
{
	if (Children.Num() > 1)
	{
		Children.RemoveAt(1);
	}
	Children.Add(InContent);
	Invalidate(EInvalidateWidgetReason::ChildOrder);
}

void STouchExtentBox::SetTouchExtent(const FVector2D& InMinTouchSize, const FVector2D& InTouchBias)
{
	MinTouchSize = FVector2f(InMinTouchSize);
	TouchBias = FVector2f(
		FMath::Clamp(static_cast<float>(InTouchBias.X), -1.f, 1.f),
		FMath::Clamp(static_cast<float>(InTouchBias.Y), -1.f, 1.f));
	Invalidate(EInvalidateWidgetReason::Layout);
}

FSlateRect STouchExtentBox::ComputeTouchRect(const FVector2f& LocalSize, const FVector2f& InMinTouchSize, const FVector2f& InTouchBias)
{
	// 모자란 만큼(Extra)을 Bias 비율로 앞/뒤에 나눈다: 앞쪽 몫 = Extra × (1 − Bias) / 2
	const FVector2f Extra(
		FMath::Max(0.f, InMinTouchSize.X - LocalSize.X),
		FMath::Max(0.f, InMinTouchSize.Y - LocalSize.Y));
	const FVector2f Lead(Extra.X * (1.f - InTouchBias.X) * 0.5f, Extra.Y * (1.f - InTouchBias.Y) * 0.5f);
	return FSlateRect(-Lead.X, -Lead.Y, LocalSize.X + Extra.X - Lead.X, LocalSize.Y + Extra.Y - Lead.Y);
}

TSharedRef<SWidget> STouchExtentBox::GetContentWidget() const
{
	return Children.Num() > 1 ? ConstCastSharedRef<SWidget>(Children.GetChildAt(1)) : SNullWidget::NullWidget;
}

void STouchExtentBox::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const FVector2f LocalSize = AllottedGeometry.GetLocalSize();
	const TSharedRef<SWidget> Content = GetContentWidget();
	const EVisibility ContentVisibility = Content->GetVisibility();

	// 내용이 안 보이거나 칸이 0 이면 빈 자리에 투명 히트만 남는 일을 막는다
	if (HitButton.IsValid() && ContentVisibility.IsVisible() && LocalSize.X > 0.f && LocalSize.Y > 0.f)
	{
		const EVisibility HitVisibility = HitButton->GetVisibility();
		if (ArrangedChildren.Accepts(HitVisibility))
		{
			const FSlateRect Touch = ComputeTouchRect(LocalSize, MinTouchSize, TouchBias);
			ArrangedChildren.AddWidget(HitVisibility, AllottedGeometry.MakeChild(
				HitButton.ToSharedRef(), FVector2f(Touch.Left, Touch.Top), FVector2f(Touch.GetSize())));
		}
	}
	if (ArrangedChildren.Accepts(ContentVisibility))
	{
		ArrangedChildren.AddWidget(ContentVisibility, AllottedGeometry.MakeChild(Content, FVector2f::ZeroVector, LocalSize));
	}
}

int32 STouchExtentBox::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	FArrangedChildren Arranged(EVisibility::Visible);
	ArrangeChildren(AllottedGeometry, Arranged);

	// SOverlay 와 같은 순서 규칙 ― 뒤 자식일수록 한 층 위라 원래 칸 안의 탭은 내용이 이긴다
	const FPaintArgs NewArgs = Args.WithNewParent(this);
	const bool bShouldBeEnabled = ShouldBeEnabled(bParentEnabled);
	int32 MaxLayerId = LayerId;
	for (int32 Index = 0; Index < Arranged.Num(); ++Index)
	{
		const FArrangedWidget& Child = Arranged[Index];
		if (Index > 0)
		{
			++MaxLayerId;
		}
		MaxLayerId = FMath::Max(MaxLayerId,
			Child.Widget->Paint(NewArgs, Child.Geometry, MyCullingRect, OutDrawElements, MaxLayerId, InWidgetStyle, bShouldBeEnabled));
	}
	return MaxLayerId;
}

FVector2D STouchExtentBox::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	const TSharedRef<SWidget> Content = GetContentWidget();
	return Content->GetVisibility() != EVisibility::Collapsed ? FVector2D(Content->GetDesiredSize()) : FVector2D::ZeroVector;
}

FReply STouchExtentBox::HandleHitClicked()
{
	OnClicked.ExecuteIfBound();
	return FReply::Handled();
}

void STouchExtentBox::HandleHitPressed()
{
	OnPressed.ExecuteIfBound();
}

void STouchExtentBox::HandleHitReleased()
{
	OnReleased.ExecuteIfBound();
}
