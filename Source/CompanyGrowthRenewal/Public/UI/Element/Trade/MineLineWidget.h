// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Enum/CountryType.h"
#include "Enum/ResourceType.h"
#include "Manager/MineManager.h"
#include "MineLineWidget.generated.h"

class UImage;
class UCommonTextBlock;
class UProgressBar;
class UWidgetSwitcher;
class UCostActionButtonWidget;
class UTextBlock;
class UTexture2D;
class UWidget;

/**
 * 원자재 창고의 입고 상태.
 *  - Producing: 한도 미만이라 계속 들어온다.
 *  - Saturated: 창고가 한도에 닿아 채광이 멈췄다.
 */
UENUM(BlueprintType)
enum class EMineLineState : uint8
{
	Producing UMETA(DisplayName = "Producing"),
	Saturated UMETA(DisplayName = "Saturated"),
};

/**
 * UMineLineWidget — UIE_MineLine.
 * 광산 라인 1줄. 캔 자원은 원자재 창고로 바로 들어가므로 받기 버튼이 없고,
 * 막대는 그 자원의 창고 보유량 / 한도를 보여 준다. 매니저 입고 상태를 짧은 주기로 읽어 갱신한다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UMineLineWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMineInstantFinishRequested, UMineLineWidget*, Line);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMineQuantityChanged, UMineLineWidget*, Line);

	UPROPERTY(BlueprintAssignable, Category = "MineLine|Events")
	FOnMineInstantFinishRequested OnInstantFinishRequested;

	// 보유량 또는 가득 상태가 바뀌었을 때(요약 카드 갱신용)
	UPROPERTY(BlueprintAssignable, Category = "MineLine|Events")
	FOnMineQuantityChanged OnQuantityChanged;

	// 초기 1회 세팅. 매니저가 없을 때(저작 미리보기)는 State.CurrentQty / TargetQty 를 보유량 / 한도로 보여 준다.
	UFUNCTION(BlueprintCallable, Category = "MineLine")
	void SetLineState(ECountryType Country, const FMineLineState& State, int64 TargetQty,
		int32 RateLevel, float EffectiveRatePerMinute);

	UFUNCTION(BlueprintCallable, Category = "MineLine")
	void ApplyIntakeState(const FMineIntakeState& State);

	// 매니저 OnUpgradeChanged 응답
	UFUNCTION(BlueprintCallable, Category = "MineLine")
	void UpdateRate(int32 RateLevel, float EffectiveRatePerMinute);

	UFUNCTION(BlueprintPure, Category = "MineLine")
	EResourceType GetResource() const { return CachedResource; }
	int32 GetLineIndex() const { return CachedLineIndex; }

	void SetLineNumber(int32 InNumber);

	UFUNCTION(BlueprintPure, Category = "MineLine")
	EMineLineState GetState() const
	{
		return LastState.bFull ? EMineLineState::Saturated : EMineLineState::Producing;
	}

	const FMineIntakeState& GetIntakeState() const { return LastState; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// ── BindWidget — UIE_MineLine 변수와 매칭 ──

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> ProductText;

	// 그림 칸 왼쪽 위 라인 번호 원(공장 줄과 같은 문법)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> LineNumberText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> LevelText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> ProgressBar;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> CurrentStatValueText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> StatValueText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> RemainingTimeText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> ProductionRateText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> BtnSwitcher;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCostActionButtonWidget> InstantFinishButton;

	// 막대 안 가운데 `보유 / 한도개`
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> BarText;

	// 1행 오른쪽 정보 — `가득까지 6시간 20분` / `창고 가득 · 채광 멈춤`
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> StatusText;

	// 막대 위 흐르는 빗금 — 입고 중일 때만 보인다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> FlowStripe;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Visual")
	FLinearColor GaugeColorNormal = FLinearColor(0.263f, 0.788f, 0.369f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Visual")
	FLinearColor GaugeColorSaturated = FLinearColor(FColor(0xF0, 0xA2, 0x3A));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Visual")
	FSlateColor StatusInk = FSlateColor(FLinearColor(FColor(0xA8, 0xB4, 0xC2)));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Visual")
	FSlateColor StatusDoneInk = FSlateColor(FLinearColor(FColor(0xF0, 0xA2, 0x3A)));

	// 잠긴 버튼(회색 판) 위 라벨. 열린 버튼은 버튼 인스턴스의 저작 잉크(BtnTextColor)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Visual")
	FSlateColor DisabledLabelInk = FSlateColor(FLinearColor(FColor(0x1B, 0x23, 0x30)));

	// 입고 중 막대 위를 흐르는 빗금(시안 rgba(126,200,80,.28), 52px 주기, 26px 띠, 1.4초에 112px)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Flow")
	FLinearColor FlowColor = FLinearColor(FColor(0x7E, 0xC8, 0x50, 0x47));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Flow")
	float FlowPeriod = 52.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Flow")
	float FlowBand = 26.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MineLine|Flow")
	float FlowSpeed = 80.0f;

	virtual void NativePreConstruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	float FlowOffset = 0.0f;

	bool bInstantFinishLocked = false;
	// 잠긴 ≫ 위 라벨 잉크. 열린 버튼은 버튼 인스턴스의 저작 잉크
	void ApplyButtonLabelInk();

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InstantFinishLabel;

	ECountryType CachedCountry = ECountryType::None;
	EResourceType CachedResource = EResourceType::None;
	int32 CachedLineIndex = INDEX_NONE;
	int32 CachedRateLevel = 0;
	float CachedRatePerMinute = 0.0f;

	FMineIntakeState LastState;
	bool bHasState = false;
	int64 LastShownEtaSeconds = -1;

	double LastPullTime = -1.0e9;
	void PullFromManager();
	void RefreshInstantFinishCost();

	void ApplyResourceMeta(EResourceType Resource);
	void ApplyLevelText();
	void ApplyRateText();

	UFUNCTION()
	void HandleInstantFinishClicked();
};
