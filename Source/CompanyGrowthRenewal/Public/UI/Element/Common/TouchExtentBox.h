// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ContentWidget.h"
#include "TouchExtentBox.generated.h"

class STouchExtentBox;
class UButton;

/**
 * 면을 직접 그리는 UButton 을 감싸 보이는 크기는 그대로 두고 누르는 범위만 MinTouchSize 까지 넓히는 래퍼.
 * - 넓힌 테두리의 탭은 감싼 UButton 의 OnClicked/OnPressed/OnReleased 로 넘어가 소유 위젯의 기존 바인딩이 그대로 받는다
 * - 원래 칸 안의 탭은 감싼 버튼이 직접 받아 호버·눌림 표현이 그대로 난다
 * - UCommonButtonBase 계열(UButtonWidget)은 래퍼 없이 그 버튼의 TouchMinSize 인스턴스 노브를 쓴다
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UTouchExtentBox : public UContentWidget
{
	GENERATED_BODY()

public:
	UTouchExtentBox();

	// 축별 최소 터치 크기(가상 단위). 0 인 축은 넓히지 않는다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Touch", meta = (ClampMin = "0.0"))
	FVector2D MinTouchSize = FVector2D(141.f, 141.f);

	// 넓힌 만큼을 보낼 방향. -1 = 전부 위(왼쪽), 0 = 양쪽 반씩, +1 = 전부 아래(오른쪽)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Touch", meta = (ClampMin = "-1.0", ClampMax = "1.0"))
	FVector2D TouchBias = FVector2D::ZeroVector;

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void OnSlotAdded(UPanelSlot* InSlot) override;
	virtual void OnSlotRemoved(UPanelSlot* InSlot) override;

private:
	UButton* GetContentButton() const;
	void HandleClicked();
	void HandlePressed();
	void HandleReleased();

	TSharedPtr<STouchExtentBox> MyTouchBox;
};
