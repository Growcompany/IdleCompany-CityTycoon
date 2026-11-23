// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TabButtonWidget.generated.h"

class UButtonWidget;
class UCommonButtonBase;
class UImage;
class UTexture2D;

/**
 * 탭 전용 합성 래퍼 위젯
 * Overlay(ClipToBounds) + 음수 Padding 마스킹과 디자인 기본값을 한 곳에 캡슐화.
 * 외부에서는 GetButton() 으로 내부 버튼을 꺼내 ButtonGroup 에 등록한다.
 */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UTabButtonWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Tab")
	UCommonButtonBase* GetButton() const;

	UFUNCTION(BlueprintCallable, Category = "Tab")
	void SetTabText(const FText& NewText);

protected:
	// WBP 안에서 정확히 "TabButton" 이름으로 배치된 ButtonWidget 인스턴스
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	UButtonWidget* TabButton;

	// 라벨 왼쪽 글리프. 트리에 없거나 IconTexture 가 비면 Collapsed — 기존 탭 WBP 들은 그대로 동작한다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UImage* TabIcon;

	UPROPERTY(EditAnywhere, Category = "Tab|Icon")
	TSoftObjectPtr<UTexture2D> IconTexture;

	UPROPERTY(EditAnywhere, Category = "Tab|Icon", meta = (ClampMin = "0"))
	float IconSize = 42.0f;

	// 아이콘이 라벨 왼쪽에 겹쳐 놓이므로 라벨을 이만큼 밀어 자리를 비운다.
	// 아이콘이 없으면 0 이 들어간다 — 안 걷으면 빈 자리만큼 라벨이 오른쪽으로 치우친다.
	// ⚠ 건드리는 건 Left 뿐이다. 세로 패딩은 탭이 아래 내용판과 붙는 마감이라 그대로 둔다.
	UPROPERTY(EditAnywhere, Category = "Tab|Icon", meta = (ClampMin = "0"))
	float IconLabelInset = 50.0f;

	UPROPERTY(EditAnywhere, Category = "Tab")
	FText Text;

	// #2F2F2F (선택 = 다크 글씨, 밝은 선택 탭 #E4E7EC 위)
	UPROPERTY(EditAnywhere, Category = "Tab")
	FSlateColor SelectedTextColor = FSlateColor(FLinearColor(0.028426f, 0.028426f, 0.028426f, 1.0f));

	// #8B92A0 (미선택 = 뮤트 쿨그레이)
	UPROPERTY(EditAnywhere, Category = "Tab")
	FSlateColor NormalTextColor = FSlateColor(FLinearColor(0.258183f, 0.287441f, 0.351533f, 1.0f));

	// 자식 버튼 최소 크기 — 인스턴스마다 패널 사이즈에 맞춰 오버라이드 가능
	UPROPERTY(EditAnywhere, Category = "Tab|Size", meta = (ClampMin = "0"))
	int32 MinWidth = 200;

	UPROPERTY(EditAnywhere, Category = "Tab|Size", meta = (ClampMin = "0"))
	int32 MinHeight = 150;

	// 보이는 탭은 그대로 두고 누르는 범위만 넓힌다(가상 단위, 0 인 축은 끔) ― UButtonWidget 의 같은 이름 노브와 같은 문법.
	// 내부 버튼은 마스킹 Overlay 클립 안이라 거기서 넓히면 잘린다 → 클립 바깥인 이 위젯 루트에서 넓힌다
	UPROPERTY(EditAnywhere, Category = "Tab|Touch", meta = (ClampMin = "0.0"))
	FVector2D TouchMinSize = FVector2D::ZeroVector;

	// 넓힌 만큼을 보낼 방향. 폴더 탭은 아래가 내용판에 붙어 있으므로 보통 -1(전부 위)
	UPROPERTY(EditAnywhere, Category = "Tab|Touch", meta = (ClampMin = "-1.0", ClampMax = "1.0"))
	FVector2D TouchBias = FVector2D::ZeroVector;

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION()
	void HandleSelectedChanged(bool bIsSelected);

private:
	void HandleTouchExtentClicked();
	void ApplySelectedColor(bool bIsSelected);
	void ApplyIcon();
};
