#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "InstantFinishConfirmWidget.generated.h"

class UModalFrameWidget;
class UImage;
class UCommonTextBlock;
class UProgressBar;
class UCostActionButtonWidget;
class UTexture2D;
class UButtonWidget;

/**
 * UI_InstantFinishConfirm
 * 국가 서랍 공장·광산 라인의 가속 창. 서랍이 AddToViewport 로 띄우고 결과 이벤트를 받아 닫는다.
 * 다이아 부족 판정·안내는 구매 경로(클라우드 경제) 한 곳이 한다 ― 확인 버튼의 비용 게이트는 꺼 둔다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UInstantFinishConfirmWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	void Configure(UTexture2D* Icon, const FText& Name, const FText& FacilityContext, int64 Current, int64 Target, double Unit01,
		const FTimespan& Remaining, int32 Diamonds, bool bMine);
	void RefreshPresentation(int64 Current, int64 Target, double Unit01,
		const FTimespan& Remaining, int32 Diamonds, bool bMine);

	// 음수는 아직 연결되지 않아 잔여 횟수/보유 수량을 모르는 상태다.
	void SetMethodAvailability(int32 VideoViewsRemaining, int32 TicketCount);

	DECLARE_EVENT(UInstantFinishConfirmWidget, FInstantFinishConfirmEvent);
	FInstantFinishConfirmEvent& OnConfirmed() { return ConfirmedEvent; }
	FInstantFinishConfirmEvent& OnCancelled() { return CancelledEvent; }
	FInstantFinishConfirmEvent& OnVideoRequested() { return VideoRequestedEvent; }
	FInstantFinishConfirmEvent& OnTicketRequested() { return TicketRequestedEvent; }

	// 결과 이벤트 없이 닫는다(서랍 닫힘·국가 변경·자연 완료)
	void Dismiss();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UModalFrameWidget> ModalFrame;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> ProductIcon;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ProductName;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> FacilityContextText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> StatusText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> ProgressBar;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BarText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> MessageText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> WalletText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCostActionButtonWidget> ConfirmButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButtonWidget> VideoButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButtonWidget> TicketButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> VideoMethodDescription;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TicketMethodDescription;

private:
	FInstantFinishConfirmEvent ConfirmedEvent;
	FInstantFinishConfirmEvent CancelledEvent;
	FInstantFinishConfirmEvent VideoRequestedEvent;
	FInstantFinishConfirmEvent TicketRequestedEvent;
	int32 RemainingVideoViews = INDEX_NONE;
	int32 AvailableTickets = INDEX_NONE;
	bool bMethodRequestPending = false;

	// 한 번 고르면 끝 ― 닫히기 전 연타·뒤로가기가 두 번째 결과를 내지 않게
	bool bResolved = false;

	void HandleConfirmClicked();
	void HandleCancelClicked();
	void HandleVideoClicked();
	void HandleTicketClicked();
	void UpdateMethodButtons();
	void RequestOptionalMethod(FInstantFinishConfirmEvent& Request, UCommonTextBlock* Description, const FText& UnavailableMessage);

	UFUNCTION()
	void HandleFrameCloseClicked();
};
