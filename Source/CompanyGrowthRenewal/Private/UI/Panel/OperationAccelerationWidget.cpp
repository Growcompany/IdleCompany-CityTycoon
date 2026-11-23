#include "UI/Panel/OperationAccelerationWidget.h"

#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/ProjectOperationManager.h"
#include "TimerManager.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/UIBase.h"

void UOperationAccelerationWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.AddDynamic(this, &UOperationAccelerationWidget::HandleFrameCloseClicked);
	}
	if (OneButton) { OneButton->OnClicked().AddUObject(this, &UOperationAccelerationWidget::HandleOneClicked); }
	if (AllButton) { AllButton->OnClicked().AddUObject(this, &UOperationAccelerationWidget::HandleAllClicked); }
	if (VideoButton) { VideoButton->OnClicked().AddUObject(this, &UOperationAccelerationWidget::HandleVideoClicked); }
	if (bConfigured && !bDismissed)
	{
		RefreshQuotes();
		if (GetWorld() && !bDismissed)
		{
			GetWorld()->GetTimerManager().SetTimer(RefreshTimer, this, &UOperationAccelerationWidget::RefreshQuotes, 1.0f, true);
		}
	}
}

void UOperationAccelerationWidget::NativeDestruct()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(RefreshTimer); }
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.RemoveDynamic(this, &UOperationAccelerationWidget::HandleFrameCloseClicked);
	}
	if (OneButton) { OneButton->OnClicked().RemoveAll(this); }
	if (AllButton) { AllButton->OnClicked().RemoveAll(this); }
	if (VideoButton) { VideoButton->OnClicked().RemoveAll(this); }
	Super::NativeDestruct();
}

bool UOperationAccelerationWidget::NativeOnHandleBackAction()
{
	if (!CGBackNav::IsCloseBlockedByGuide(*this))
	{
		HandleFrameCloseClicked();
	}
	return true;
}

void UOperationAccelerationWidget::Configure(int32 InBuildingID, UTexture2D* InProjectIcon)
{
	BuildingID = InBuildingID;
	bConfigured = true;
	bDismissed = false;
	bTransactionPending = false;
	bShowingSuccessFeedback = false;
	TransactionFeedback = FText::GetEmpty();
	InitialOperationId.Invalidate();
	if (ModalFrame) { ModalFrame->SetTitle(NSLOCTEXT("OperationAcceleration", "Title", "운영 가속")); }
	if (ProjectIcon)
	{
		if (InProjectIcon)
		{
			CGIconBrush::ApplyResource(ProjectIcon, InProjectIcon,
				FVector2D(InProjectIcon->GetSizeX(), InProjectIcon->GetSizeY()));
		}
		ProjectIcon->SetVisibility(InProjectIcon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (OneButton) { OneButton->SetButtonText(NSLOCTEXT("OperationAcceleration", "UseOne", "1장 사용")); }
	if (AllButton) { AllButton->SetButtonText(NSLOCTEXT("OperationAcceleration", "UseAll", "모두 사용")); }
	if (FeedbackText) { FeedbackText->SetText(TransactionFeedback); }
	SetVideoAvailability(INDEX_NONE);
	RefreshQuotes();
	if (GetWorld() && !bDismissed)
	{
		GetWorld()->GetTimerManager().SetTimer(RefreshTimer, this, &UOperationAccelerationWidget::RefreshQuotes, 1.0f, true);
	}
}

UProjectOperationManager* UOperationAccelerationWidget::GetOperationManager() const
{
	UGameInstance* Instance = GetGameInstance();
	return Instance ? Instance->GetSubsystem<UProjectOperationManager>() : nullptr;
}

FText UOperationAccelerationWidget::DurationText(double Seconds, bool bOmitZeroUnits)
{
	const int64 WholeSeconds = FMath::Max<int64>(0, FMath::CeilToInt64(Seconds));
	const int64 Hours = WholeSeconds / 3600;
	const int64 Minutes = (WholeSeconds % 3600) / 60;
	const int64 Remainder = WholeSeconds % 60;
	if (bOmitZeroUnits && WholeSeconds > 0)
	{
		TArray<FText> Parts;
		if (Hours > 0) { Parts.Add(FText::Format(NSLOCTEXT("OperationAcceleration", "HoursUnit", "{0}시간"), FText::AsNumber(Hours))); }
		if (Minutes > 0) { Parts.Add(FText::Format(NSLOCTEXT("OperationAcceleration", "MinutesUnit", "{0}분"), FText::AsNumber(Minutes))); }
		if (Remainder > 0) { Parts.Add(FText::Format(NSLOCTEXT("OperationAcceleration", "SecondsUnit", "{0}초"), FText::AsNumber(Remainder))); }
		return FText::Join(FText::FromString(TEXT(" ")), Parts);
	}
	if (Hours > 0)
	{
		return FText::Format(NSLOCTEXT("OperationAcceleration", "HoursMinutesSeconds", "{0}시간 {1}분 {2}초"),
			FText::AsNumber(Hours), FText::AsNumber(Minutes), FText::AsNumber(Remainder));
	}
	if (Minutes > 0)
	{
		return FText::Format(NSLOCTEXT("OperationAcceleration", "MinutesSeconds", "{0}분 {1}초"), FText::AsNumber(Minutes), FText::AsNumber(Remainder));
	}
	return FText::Format(NSLOCTEXT("OperationAcceleration", "Seconds", "{0}초"), FText::AsNumber(Remainder));
}

void UOperationAccelerationWidget::RefreshQuotes()
{
	if (!bConfigured || bDismissed || bTransactionPending) return;
	UProjectOperationManager* Manager = GetOperationManager();
	if (!Manager) { Dismiss(); return; }
	const FOperationAccelerationQuote NewOne = Manager->GetAccelerationQuote(BuildingID, false);
	const FOperationAccelerationQuote NewAll = Manager->GetAccelerationQuote(BuildingID, true);
	if (!NewOne.OperationId.IsValid() || !NewAll.OperationId.IsValid() || NewOne.OperationId != NewAll.OperationId ||
		(InitialOperationId.IsValid() && InitialOperationId != NewOne.OperationId) || NewOne.RemainingSeconds <= 0.0)
	{
		Dismiss();
		return;
	}
	if (!InitialOperationId.IsValid()) { InitialOperationId = NewOne.OperationId; }
	OneQuote = NewOne;
	AllQuote = NewAll;
	if (ProjectName) { ProjectName->SetText(OneQuote.ProjectName); }
	if (RemainingText)
	{
		RemainingText->SetText(FText::Format(NSLOCTEXT("OperationAcceleration", "Remaining", "남은 시간 {0}"), DurationText(OneQuote.RemainingSeconds)));
	}
	if (WalletText)
	{
		WalletText->SetText(FText::Format(NSLOCTEXT("OperationAcceleration", "Wallet", "보유 {0} {1}장"),
			OneQuote.TicketName, FText::AsNumber(OneQuote.TicketsOwned)));
	}
	if (OneDescription)
	{
		OneDescription->SetText(FText::Format(NSLOCTEXT("OperationAcceleration", "OneDescription", "{0} 단축 · 예상 수익 {1}"),
			DurationText(OneQuote.SecondsToAdvance, true), UGlobalUtilFunctions::FormatFundsAmount(OneQuote.Payout)));
	}
	if (AllDescription)
	{
		AllDescription->SetText(FText::Format(NSLOCTEXT("OperationAcceleration", "AllDescription", "{0} 단축 · 예상 수익 {1}"),
			DurationText(AllQuote.SecondsToAdvance, true), UGlobalUtilFunctions::FormatFundsAmount(AllQuote.Payout)));
	}
	// 한 장 행은 제목 「가속권 1장」·버튼 「1장 사용」이 장수를 이미 말하므로 필요 장수 줄은 전체 행에만 둔다
	if (AllCostText)
	{
		AllCostText->SetText(FText::Format(NSLOCTEXT("OperationAcceleration", "AllCost", "{0}장 필요"), FText::AsNumber(AllQuote.TicketsRequired)));
	}
	if (FeedbackText)
	{
		FText Message = TransactionFeedback;
		if (!bShowingSuccessFeedback && !OneQuote.bCanUse && !AllQuote.bCanUse)
		{
			if (!OneQuote.Error.IsEmpty()) { Message = OneQuote.Error; }
			else if (!AllQuote.Error.IsEmpty()) { Message = AllQuote.Error; }
		}
		FeedbackText->SetText(Message);
	}
	UpdateButtons();
}

void UOperationAccelerationWidget::UpdateButtons()
{
	const bool bReady = !bDismissed && !bTransactionPending && !bVideoRequestPending;
	if (OneButton) { OneButton->SetIsEnabled(bReady && OneQuote.bCanUse); }
	if (AllButton) { AllButton->SetIsEnabled(bReady && AllQuote.bCanUse); }
	if (VideoButton)
	{
		VideoButton->SetButtonText(RemainingVideoViews == 0
			? NSLOCTEXT("CountryDrawer", "AccelerationVideoExhausted", "내일 다시")
			: NSLOCTEXT("CountryDrawer", "AccelerationVideoWatch", "보기"));
		VideoButton->SetIsEnabled(bReady && RemainingVideoViews != 0);
	}
}

void UOperationAccelerationWidget::SetVideoAvailability(int32 ViewsRemaining)
{
	RemainingVideoViews = FMath::Max<int32>(INDEX_NONE, ViewsRemaining);
	bVideoRequestPending = false;
	if (VideoDescription)
	{
		VideoDescription->SetText(RemainingVideoViews < 0
			? NSLOCTEXT("CountryDrawer", "AccelerationVideoPreparing", "동영상 가속을 준비 중입니다")
			: FText::Format(NSLOCTEXT("CountryDrawer", "AccelerationVideosLeft", "오늘 {0}번 남았습니다"),
				FText::AsNumber(RemainingVideoViews)));
	}
	UpdateButtons();
}

void UOperationAccelerationWidget::HandleVideoClicked()
{
	if (bDismissed || bTransactionPending || bVideoRequestPending || RemainingVideoViews == 0) return;
	if (VideoRequestedEvent.IsBound())
	{
		// 공급자가 완료/실패 후 최신 횟수를 전달할 때까지 중복 사용을 막는다.
		bVideoRequestPending = true;
		UpdateButtons();
		VideoRequestedEvent.Broadcast();
		return;
	}
	if (VideoDescription)
	{
		VideoDescription->SetText(NSLOCTEXT("CountryDrawer", "AccelerationVideoNotConnected", "동영상 가속은 아직 이용할 수 없습니다."));
	}
}

void UOperationAccelerationWidget::TryUse(bool bAllRemaining)
{
	if (bDismissed || bTransactionPending || bVideoRequestPending) return;
	const FOperationAccelerationQuote PresentedQuote = bAllRemaining ? AllQuote : OneQuote;
	if (!PresentedQuote.bCanUse || PresentedQuote.OperationId != InitialOperationId) return;
	UProjectOperationManager* Manager = GetOperationManager();
	if (!Manager) { Dismiss(); return; }
	bTransactionPending = true;
	UpdateButtons();
	FText Error;
	int64 ActualPayout = 0;
	const bool bSucceeded = Manager->TryAccelerateOperation(PresentedQuote, bAllRemaining, Error, &ActualPayout);
	if (bSucceeded)
	{
		TransactionFeedback = FText::Format(NSLOCTEXT("OperationAcceleration", "Received", "{0} 받았습니다."),
			UGlobalUtilFunctions::FormatFundsAmount(ActualPayout));
		bShowingSuccessFeedback = true;
		if (PresentedQuote.bCompletesOperation) { Dismiss(); return; }
	}
	else
	{
		TransactionFeedback = Error.IsEmpty() ? NSLOCTEXT("OperationAcceleration", "Retry", "다시 시도해 주세요.") : Error;
		bShowingSuccessFeedback = false;
	}
	bTransactionPending = false;
	RefreshQuotes();
}

UWidget* UOperationAccelerationWidget::GetTutorialUseTargetWidget() const
{
	if (AllButton && AllButton->GetIsEnabled()) return AllButton;
	if (OneButton && OneButton->GetIsEnabled()) return OneButton;
	return nullptr;
}

void UOperationAccelerationWidget::HandleOneClicked() { TryUse(false); }
void UOperationAccelerationWidget::HandleAllClicked() { TryUse(true); }

void UOperationAccelerationWidget::HandleFrameCloseClicked()
{
	if (bDismissed || bTransactionPending || bVideoRequestPending) return;
	CancelledEvent.Broadcast();
	Dismiss();
}

void UOperationAccelerationWidget::Dismiss()
{
	if (bDismissed) return;
	bDismissed = true;
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(RefreshTimer); }
	UpdateButtons();
	RemoveFromParent();
}
