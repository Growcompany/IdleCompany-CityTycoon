#include "UI/Panel/InstantFinishConfirmWidget.h"
#include "UI/Panel/CountryDrawerModel.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "Manager/ResourceItemManager.h"
#include "Engine/GameInstance.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Engine/Texture2D.h"

void UInstantFinishConfirmWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.AddDynamic(this, &UInstantFinishConfirmWidget::HandleFrameCloseClicked);
	}
	if (ConfirmButton)
	{
		ConfirmButton->OnClicked().AddUObject(this, &UInstantFinishConfirmWidget::HandleConfirmClicked);
	}
	if (VideoButton)
	{
		VideoButton->OnClicked().AddUObject(this, &UInstantFinishConfirmWidget::HandleVideoClicked);
	}
	if (TicketButton)
	{
		TicketButton->OnClicked().AddUObject(this, &UInstantFinishConfirmWidget::HandleTicketClicked);
	}
}

void UInstantFinishConfirmWidget::NativeDestruct()
{
	if (UCloseButtonWidget* FrameClose = ModalFrame ? ModalFrame->GetCloseButton() : nullptr)
	{
		FrameClose->OnCloseClicked.RemoveDynamic(this, &UInstantFinishConfirmWidget::HandleFrameCloseClicked);
	}
	if (ConfirmButton)
	{
		ConfirmButton->OnClicked().RemoveAll(this);
	}
	if (VideoButton) { VideoButton->OnClicked().RemoveAll(this); }
	if (TicketButton) { TicketButton->OnClicked().RemoveAll(this); }
	Super::NativeDestruct();
}

void UInstantFinishConfirmWidget::Configure(UTexture2D* Icon, const FText& Name, const FText& FacilityContext, int64 Current, int64 Target, double Unit01,
	const FTimespan& Remaining, int32 Diamonds, bool bMine)
{
	bResolved = false;

	if (ModalFrame)
	{
		ModalFrame->SetTitle(CountryDrawer::InstantFinishTitle());
	}
	if (ProductIcon)
	{
		CGIconBrush::ApplyResource(ProductIcon, Icon);
		ProductIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (ProductName)
	{
		ProductName->SetText(Name);
	}
	if (FacilityContextText)
	{
		FacilityContextText->SetText(FacilityContext);
	}
	if (ConfirmButton)
	{
		ConfirmButton->SetButtonText(FText::GetEmpty());
	}
	SetMethodAvailability(INDEX_NONE, INDEX_NONE);
	RefreshPresentation(Current, Target, Unit01, Remaining, Diamonds, bMine);
}

void UInstantFinishConfirmWidget::RefreshPresentation(int64 Current, int64 Target, double Unit01,
	const FTimespan& Remaining, int32 Diamonds, bool bMine)
{
	if (bResolved) return;
	if (StatusText)
	{
		StatusText->SetText(bMine ? CountryDrawer::MineFullEtaLabel(Remaining) : CountryDrawer::FactoryRemainingLabel(Remaining));
	}
	if (ProgressBar)
	{
		ProgressBar->SetPercent(CountryDrawer::LineProgress01(Current, Target, Unit01));
	}
	if (BarText)
	{
		BarText->SetText(CountryDrawer::BarCountLabel(Current, Target));
	}
	if (MessageText)
	{
		MessageText->SetText(CountryDrawer::InstantFinishMessage(FMath::Max<int64>(Target - Current, 0), bMine));
	}
	if (WalletText)
	{
		const UGameInstance* GI = GetGameInstance();
		const UResourceItemManager* Resources = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
		WalletText->SetText(Resources ? FText::Format(NSLOCTEXT("CountryDrawer", "AccelerationWallet", "보유 보석 {0}"),
			FText::AsNumber(Resources->GetResourceAmount(EResourceType::Diamond))) : FText::GetEmpty());
	}
	if (ConfirmButton)
	{
		// 가격은 부족하면 빨갛게 보이되, 누름은 구매 경로로 보낸다 ― 부족 안내가 두 번 뜨지 않게
		ConfirmButton->SetCost(Diamonds, EResourceType::Diamond);
		ConfirmButton->SetEnabled(!bMethodRequestPending);
	}
}

void UInstantFinishConfirmWidget::Dismiss()
{
	bResolved = true;
	RemoveFromParent();
}

void UInstantFinishConfirmWidget::HandleConfirmClicked()
{
	if (bResolved || bMethodRequestPending) return;
	bResolved = true;
	ConfirmedEvent.Broadcast();
	RemoveFromParent();
}

void UInstantFinishConfirmWidget::HandleCancelClicked()
{
	if (bResolved) return;
	bResolved = true;
	CancelledEvent.Broadcast();
	RemoveFromParent();
}

void UInstantFinishConfirmWidget::HandleFrameCloseClicked()
{
	HandleCancelClicked();
}

void UInstantFinishConfirmWidget::SetMethodAvailability(int32 VideoViewsRemaining, int32 TicketCount)
{
	RemainingVideoViews = FMath::Max<int32>(INDEX_NONE, VideoViewsRemaining);
	AvailableTickets = FMath::Max<int32>(INDEX_NONE, TicketCount);
	bMethodRequestPending = false;
	if (VideoMethodDescription)
	{
		VideoMethodDescription->SetText(RemainingVideoViews < 0
			? NSLOCTEXT("CountryDrawer", "AccelerationVideoPreparing", "동영상 가속을 준비 중입니다")
			: FText::Format(NSLOCTEXT("CountryDrawer", "AccelerationVideosLeft", "오늘 {0}번 남았습니다"),
				FText::AsNumber(RemainingVideoViews)));
	}
	if (TicketMethodDescription)
	{
		TicketMethodDescription->SetText(AvailableTickets < 0
			? NSLOCTEXT("CountryDrawer", "AccelerationTicketPreparing", "가속권 사용을 준비 중입니다")
			: FText::Format(NSLOCTEXT("CountryDrawer", "AccelerationTicketsHeld", "1장에 1분 줄어듭니다 · 보유 {0}장"),
				FText::AsNumber(AvailableTickets)));
	}
	UpdateMethodButtons();
}

void UInstantFinishConfirmWidget::UpdateMethodButtons()
{
	if (VideoButton)
	{
		VideoButton->SetButtonText(RemainingVideoViews == 0
			? NSLOCTEXT("CountryDrawer", "AccelerationVideoExhausted", "내일 다시")
			: NSLOCTEXT("CountryDrawer", "AccelerationVideoWatch", "보기"));
		VideoButton->SetIsEnabled(!bResolved && !bMethodRequestPending && RemainingVideoViews != 0);
	}
	if (TicketButton)
	{
		TicketButton->SetButtonText(AvailableTickets == 0
			? NSLOCTEXT("CountryDrawer", "AccelerationTicketsEmpty", "없음")
			: NSLOCTEXT("CountryDrawer", "AccelerationTicketUse", "사용"));
		TicketButton->SetIsEnabled(!bResolved && !bMethodRequestPending && AvailableTickets != 0);
	}
	if (ConfirmButton)
	{
		ConfirmButton->SetEnabled(!bResolved && !bMethodRequestPending);
	}
}

void UInstantFinishConfirmWidget::RequestOptionalMethod(FInstantFinishConfirmEvent& Request, UCommonTextBlock* Description, const FText& UnavailableMessage)
{
	if (bResolved || bMethodRequestPending) return;
	if (Request.IsBound())
	{
		// 요청 결과를 받은 소유자가 최신 수량을 전달할 때까지 다른 방법도 중복 요청하지 않는다.
		bMethodRequestPending = true;
		UpdateMethodButtons();
		Request.Broadcast();
		return;
	}
	if (Description)
	{
		Description->SetText(UnavailableMessage);
	}
}

void UInstantFinishConfirmWidget::HandleVideoClicked()
{
	if (RemainingVideoViews == 0) return;
	RequestOptionalMethod(VideoRequestedEvent, VideoMethodDescription,
		NSLOCTEXT("CountryDrawer", "AccelerationVideoNotConnected", "동영상 가속은 아직 이용할 수 없습니다."));
}

void UInstantFinishConfirmWidget::HandleTicketClicked()
{
	if (AvailableTickets == 0) return;
	RequestOptionalMethod(TicketRequestedEvent, TicketMethodDescription,
		NSLOCTEXT("CountryDrawer", "AccelerationTicketNotConnected", "가속권은 아직 사용할 수 없습니다."));
}
