// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Input/Reply.h"
#include "Layout/Children.h"
#include "Types/SlateEnums.h"
#include "Widgets/SPanel.h"

class SButton;

/**
 * 보이는 내용은 받은 칸 그대로 그리고, 그 뒤에 투명 버튼을 MinTouchSize 까지 넓혀 까는 패널.
 * - 부모가 보는 desired size 는 내용의 것 그대로라 레이아웃이 변하지 않는다
 * - 내용이 위에 그려지므로 원래 칸 안의 탭은 내용(실제 버튼)이 받아 눌림 표현이 그대로 나고,
 *   넓힌 테두리의 탭만 투명 버튼이 받아 OnClicked/OnPressed/OnReleased 로 넘긴다
 * - 넓힌 히트는 받은 칸 밖으로 나가므로 조상에 ClipToBounds 가 있으면 그 경계에서 잘린다
 * - 칸이 이미 MinTouchSize 이상인 축은 넓히지 않는다
 */
class COMPANYGROWTHRENEWAL_API STouchExtentBox : public SPanel
{
public:
	SLATE_BEGIN_ARGS(STouchExtentBox)
		: _MinTouchSize(FVector2D(141.f, 141.f))
		, _TouchBias(FVector2D::ZeroVector)
		, _ClickMethod(EButtonClickMethod::DownAndUp)
		, _TouchMethod(EButtonTouchMethod::DownAndUp)
	{
		_Visibility = EVisibility::SelfHitTestInvisible;
	}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		// 축별 최소 터치 크기(가상 단위). 0 이하인 축은 넓히지 않는다
		SLATE_ARGUMENT(FVector2D, MinTouchSize)
		// 넓힌 만큼을 보낼 방향. -1 = 전부 위(왼쪽), 0 = 양쪽 반씩, +1 = 전부 아래(오른쪽)
		SLATE_ARGUMENT(FVector2D, TouchBias)
		SLATE_ARGUMENT(EButtonClickMethod::Type, ClickMethod)
		SLATE_ARGUMENT(EButtonTouchMethod::Type, TouchMethod)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
		SLATE_EVENT(FSimpleDelegate, OnPressed)
		SLATE_EVENT(FSimpleDelegate, OnReleased)
	SLATE_END_ARGS()

	STouchExtentBox();
	void Construct(const FArguments& InArgs);

	void SetContent(const TSharedRef<SWidget>& InContent);
	void SetTouchExtent(const FVector2D& InMinTouchSize, const FVector2D& InTouchBias);

	// 칸 크기 LocalSize 에 대해 넓힌 히트 사각형(이 패널 로컬 좌표). 배치와 테스트가 같은 식을 쓴다
	static FSlateRect ComputeTouchRect(const FVector2f& LocalSize, const FVector2f& MinTouchSize, const FVector2f& TouchBias);

	// 넓힌 테두리를 받는 투명 버튼 ― 측정 도구가 "이 탭이 어느 버튼으로 갔나"를 판정할 때 쓴다
	TSharedPtr<SButton> GetHitButton() const { return HitButton; }

	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FChildren* GetChildren() override { return &Children; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

protected:
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	FReply HandleHitClicked();
	void HandleHitPressed();
	void HandleHitReleased();
	TSharedRef<SWidget> GetContentWidget() const;

	// [0] 투명 히트 버튼 · [1] 내용 ― 내용이 나중에 그려져 위에 온다
	TSlotlessChildren<SWidget> Children;
	TSharedPtr<SButton> HitButton;
	FVector2f MinTouchSize = FVector2f(141.f, 141.f);
	FVector2f TouchBias = FVector2f::ZeroVector;
	FSimpleDelegate OnClicked;
	FSimpleDelegate OnPressed;
	FSimpleDelegate OnReleased;
};
