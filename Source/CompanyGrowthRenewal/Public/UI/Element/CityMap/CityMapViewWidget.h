#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CityMapViewWidget.generated.h"

class UCityMapConfig;
class UCityMapSubsystem;
class UFont;
class UMaterialInstanceDynamic;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnMapPicked, FName, int32);

UCLASS()
class COMPANYGROWTHRENEWAL_API UCityMapViewWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CityMap")
	bool bMiniMode = false;

	void SetView(FVector2D WorldCenter, float WorldWidth);
	void PanByScreenDelta(FVector2D Delta);
	void ZoomBy(float Factor);
	void CenterOnCamera();
	void SetSelection(FName PlotId, int32 CompanyKey);
	FOnMapPicked OnPicked;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual FReply NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InGestureEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	const UCityMapConfig* GetMapConfig() const;
	void HandleMapChanged();
	void RefreshCameraFootprint(bool bForce);
	void FinishPointer(const FGeometry& Geometry, const FVector2D& AbsolutePosition);
	FVector2D WorldToLocal(const FVector2D& WorldXY, const FVector2D& Size) const;
	float ViewHeight(const FVector2D& Size) const;
	float MapUnitsToLocal(float Units, const FVector2D& Size, const UCityMapConfig& Config) const;

	FVector2D ViewCenter = FVector2D::ZeroVector;
	FVector2D LastViewSize = FVector2D::ZeroVector;
	FVector2D LastMaskSize = FVector2D::ZeroVector;
	TWeakObjectPtr<UMaterialInstanceDynamic> LastMaskMaterial;
	int32 LastRetainerLayerId = INDEX_NONE;
	float ViewWorldWidth = 0.f;
	FName SelectedPlotId = NAME_None;
	int32 SelectedCompanyKey = 0;
	FVector2D CameraFootprint[4];
	bool bHasFootprint = false;
	bool bHasBuyablePlot = false;
	FVector LastCameraLocation = FVector::ZeroVector;
	FRotator LastCameraRotation = FRotator::ZeroRotator;
	float LastCameraFOV = 0.f;
	FIntPoint LastViewportSize = FIntPoint::ZeroValue;
	bool bHasCameraSample = false;
	bool bPointerDown = false;
	bool bDragging = false;
	bool bTouchPointer = false;
	int32 ActivePointerIndex = INDEX_NONE;
	int32 ActiveUserIndex = INDEX_NONE;
	FVector2D PointerStart = FVector2D::ZeroVector;
	FVector2D PointerLast = FVector2D::ZeroVector;
	float PulseElapsed = 0.f;
	float RepaintThrottleElapsed = 0.f;
	bool bThrottledRepaintPending = false;
	// 부지별 가격 문구 — 깜빡임·드래그로 다시 그릴 때마다 같은 금액을 다시 포맷하지 않도록 금액이 바뀔 때만 만든다
	mutable TMap<FName, TPair<int64, FString>> PlotPriceLabels;
	TWeakObjectPtr<UCityMapSubsystem> MapSubsystem;
	UPROPERTY(Transient)
	TObjectPtr<UFont> LabelFont;
	UPROPERTY(Transient)
	TObjectPtr<UFont> PriceFont;
};
