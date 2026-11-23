// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TapRingWidget.generated.h"

class UCanvasPanel;

// 월드를 누른 지점에 잠깐 퍼지는 링. 붙은 캔버스를 꽉 채우고 입력은 받지 않는다.
// 누른 위치는 Slate 절대좌표로 받아 그릴 때 로컬로 옮긴다 — 월드 앵커가 아니라 포인터 기준이라 슬롯 대신 직접 그린다.
// 디자이너가 손볼 내부가 없는 무인 위젯이라 WBP/DT 등록 없이 StaticClass 로 만든다 (SelectionChevron 선례).
UCLASS()
class COMPANYGROWTHRENEWAL_API UTapRingWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 코인 비행(60·61) 위. 팝업은 UIBase 의 다른 스택이라 항상 이 위에 온다.
	static constexpr int32 HostZOrder = 70;

	// HostCanvas 전체를 덮도록 붙인다. 링이 없는 동안은 접혀 틱·페인트가 돌지 않는다.
	static UTapRingWidget* CreateInCanvas(UUserWidget& OwningWidget, UCanvasPanel& HostCanvas);

	// AbsolutePosition = Slate 절대좌표 (UGlobalUtilFunctions::GetPointerAbsolutePosition 과 같은 공간)
	void SpawnRing(const FVector2D& AbsolutePosition);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	struct FTapRing
	{
		FVector2D AbsPos = FVector2D::ZeroVector;
		float Elapsed = 0.f;
	};
	// 오래된 것부터 앞에 쌓인다 (상한을 넘으면 맨 앞을 버림)
	TArray<FTapRing> ActiveRings;

	// DT_UIVFXTexture "RingGlow" — 빛과 바닥 그림자를 같은 텍스처에 색만 달리 입혀 그린다. 행이 없으면 선만 그린다.
	// UPROPERTY 는 브러시가 쥔 텍스처의 GC 보호용
	UPROPERTY(Transient)
	FSlateBrush GlowBrush;

	// 누른 순간 번쩍이는 작은 원판 (둥근 상자 브러시를 정사각에 그리면 원)
	FSlateBrush PressDotBrush;
};
