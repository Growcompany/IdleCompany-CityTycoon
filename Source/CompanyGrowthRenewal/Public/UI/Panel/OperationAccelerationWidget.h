#pragma once

#include "CoreMinimal.h"
#include "Data/OperationAccelerationQuote.h"
#include "UI/AnimatedActivatableWidget.h"
#include "OperationAccelerationWidget.generated.h"

class UButtonWidget;
class UCommonTextBlock;
class UImage;
class UModalFrameWidget;
class UProjectOperationManager;
class UTexture2D;

UCLASS()
class COMPANYGROWTHRENEWAL_API UOperationAccelerationWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	void Configure(int32 InBuildingID, UTexture2D* InProjectIcon = nullptr);
	void Dismiss();
	// 음수는 광고 공급자 미연결, 0은 오늘 이용 횟수 소진이다.
	void SetVideoAvailability(int32 ViewsRemaining);

	DECLARE_EVENT(UOperationAccelerationWidget, FVideoRequestedEvent);
	FVideoRequestedEvent& OnVideoRequested() { return VideoRequestedEvent; }

	DECLARE_EVENT(UOperationAccelerationWidget, FCancelledEvent);
	FCancelledEvent& OnCancelled() { return CancelledEvent; }

	// 튜토리얼이 짚는 사용 버튼 — 끝까지 가속할 수 있으면 [모두 사용], 아니면 [1장 사용], 둘 다 못 쓰면 nullptr
	UWidget* GetTutorialUseTargetWidget() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UModalFrameWidget> ModalFrame;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> ProjectIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> ProjectName;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> RemainingText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> WalletText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> VideoDescription;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> VideoButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> OneDescription;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> AllDescription;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> AllCostText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> FeedbackText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> OneButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButtonWidget> AllButton;

private:
	void RefreshQuotes();
	void UpdateButtons();
	void TryUse(bool bAllRemaining);
	void HandleOneClicked();
	void HandleAllClicked();
	void HandleVideoClicked();
	UFUNCTION() void HandleFrameCloseClicked();

	UProjectOperationManager* GetOperationManager() const;
	// bOmitZeroUnits = 0인 분·초를 생략한다(「1분 0초」 → 「1분」). 매초 바뀌는 남은 시간은 글자 폭이 흔들리지 않게 생략하지 않는다
	static FText DurationText(double Seconds, bool bOmitZeroUnits = false);

	FCancelledEvent CancelledEvent;
	FVideoRequestedEvent VideoRequestedEvent;
	FOperationAccelerationQuote OneQuote;
	FOperationAccelerationQuote AllQuote;
	FGuid InitialOperationId;
	FText TransactionFeedback;
	FTimerHandle RefreshTimer;
	int32 BuildingID = INDEX_NONE;
	int32 RemainingVideoViews = INDEX_NONE;
	bool bConfigured = false;
	bool bTransactionPending = false;
	bool bVideoRequestPending = false;
	bool bDismissed = false;
	bool bShowingSuccessFeedback = false;
};
