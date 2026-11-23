// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Panel/CouponRedeemPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "TimerManager.h"

#include "Data/CloudCommerceRules.h"
#include "Enum/ItemType.h"
#include "Enum/WidgetType.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/MissionTable.h"
#include "Table/ResourceInfo.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Cards/ItemCardSlotWidget.h"
#include "UI/Element/Common/RewardChipUtils.h"

namespace
{
	struct FCouponRewardLine
	{
		UObject* Icon = nullptr;
		FText Name;
		FText Description;
		FText Amount;
	};

	// 표시 원천: 아이템 이름 = GetItemTypeDisplayName, 아이템 아이콘 = 아이템 아이콘 표, 다이아 = DT_Resource
	bool ResolveCouponRewardLine(UGameInstance* GameInstance, const FCouponReward& Reward, FCouponRewardLine& Out)
	{
		const UTableManagerSubsystem* TableMgr = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		switch (Reward.Kind)
		{
		case FCouponReward::EKind::Diamond:
		{
			CGRewardChip::FDisplayEntry Entry;
			Entry.ResourceType = EResourceType::Diamond;
			Entry.Quantity = Reward.Amount;
			bool bFound = false;
			const FResourceInfo Info = TableMgr ? TableMgr->GetResourceInfo(EResourceType::Diamond, bFound) : FResourceInfo();
			Out.Icon = bFound && !Info.Icon.IsNull() ? Info.Icon.LoadSynchronous() : nullptr;
			Out.Name = bFound ? Info.DisplayName : FText::GetEmpty();
			Out.Description = bFound ? Info.Description : FText::GetEmpty();
			Out.Amount = CGRewardChip::FormatQuantity(Entry);
			return true;
		}
		case FCouponReward::EKind::Item:
		{
			CGRewardChip::FDisplayEntry Entry;
			Entry.ItemType = Reward.Item;
			Entry.Quantity = Reward.Amount;
			bool bFound = false;
			UObject* Icon = TableMgr ? TableMgr->GetItemIconResource(Reward.Item, bFound) : nullptr;
			Out.Icon = bFound ? Icon : nullptr;
			Out.Name = GetItemTypeDisplayName(Reward.Item);
			Out.Amount = CGRewardChip::FormatQuantity(Entry);
			return true;
		}
		case FCouponReward::EKind::Mileage:
			// 채용 마일리지는 표·아이콘 원천이 없다 ― 이름과 P 단위만 보인다
			Out.Name = NSLOCTEXT("Coupon", "MileageReward", "채용 마일리지");
			Out.Amount = FText::Format(NSLOCTEXT("Coupon", "MileageAmount", "{0}P"), FText::AsNumber(Reward.Amount));
			return true;
		default:
			return false;
		}
	}

	// 우편·출석 수령과 같은 보상 띠 ― 마일리지는 띠의 보상 형식에 없어 창 안 목록에만 남는다
	void CelebrateCouponRewards(UGameInstance* GameInstance, const TArray<FCouponReward>& Rewards)
	{
		UUIManagerSubsystem* UIMgr = GameInstance ? GameInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		if (!UIMgr)
		{
			return;
		}
		TArray<FMissionReward> ToastRewards;
		for (const FCouponReward& Reward : Rewards)
		{
			if (Reward.Kind == FCouponReward::EKind::Diamond && Reward.Amount > 0)
			{
				FMissionReward& Entry = ToastRewards.AddDefaulted_GetRef();
				Entry.ResourceType = EResourceType::Diamond;
				Entry.Amount = Reward.Amount;
			}
			else if (Reward.Kind == FCouponReward::EKind::Item && Reward.Item != EItemType::None && Reward.Amount > 0)
			{
				FMissionReward& Entry = ToastRewards.AddDefaulted_GetRef();
				Entry.ItemType = Reward.Item;
				Entry.ItemAmount = Reward.Amount;
			}
		}
		if (!ToastRewards.IsEmpty())
		{
			UIMgr->ShowRewardToast(ToastRewards, NSLOCTEXT("Coupon", "RewardToastTitle", "쿠폰 보상"), true);
		}
	}
}

UCouponRedeemPanelWidget::UCouponRedeemPanelWidget()
{
	// 버튼이 스스로 창을 지우지 않는다 ― 확인은 요청을 보내고, 닫기는 ClosePanel 이 뗀다
	bAutoRemove = false;
}

void UCouponRedeemPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	OnConfirm.AddUObject(this, &UCouponRedeemPanelWidget::HandleConfirm);
	OnCancel.AddUObject(this, &UCouponRedeemPanelWidget::HandleCancel);
	if (CodeInput)
	{
		CodeInput->OnTextChanged.AddDynamic(this, &UCouponRedeemPanelWidget::HandleCodeChanged);
		CodeInput->OnTextCommitted.AddDynamic(this, &UCouponRedeemPanelWidget::HandleCodeCommitted);
	}

	CacheRewardSample();
	if (RewardList)
	{
		RewardList->ClearChildren();
	}
	HideStatus();

	if (IsAnyCouponRequestInFlight())
	{
		WaitForOtherRequest();
	}
	else
	{
		SetPhase(EPhase::Idle);
	}
}

void UCouponRedeemPanelWidget::NativeDestruct()
{
	OnConfirm.RemoveAll(this);
	OnCancel.RemoveAll(this);
	if (CodeInput)
	{
		CodeInput->OnTextChanged.RemoveDynamic(this, &UCouponRedeemPanelWidget::HandleCodeChanged);
		CodeInput->OnTextCommitted.RemoveDynamic(this, &UCouponRedeemPanelWidget::HandleCodeCommitted);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OtherRequestPoll);
	}
	Super::NativeDestruct();
}

void UCouponRedeemPanelWidget::ClosePanel()
{
	RemoveFromParent();
}

void UCouponRedeemPanelWidget::HandleConfirm()
{
	SubmitCode();
}

void UCouponRedeemPanelWidget::HandleCancel()
{
	ClosePanel();
}

void UCouponRedeemPanelWidget::HandleCodeChanged(const FText& Text)
{
	if (!CodeInput)
	{
		return;
	}
	const FString Typed = Text.ToString();
	if (Typed.Len() > MaxTypedLength)
	{
		// SetText 가 이 처리기를 한 번 더 부르지만 그때는 상한 이내다
		CodeInput->SetText(FText::FromString(Typed.Left(MaxTypedLength)));
		return;
	}
	if (Phase == EPhase::Idle)
	{
		SetPhase(EPhase::Idle);
	}
}

void UCouponRedeemPanelWidget::HandleCodeCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		SubmitCode();
	}
}

void UCouponRedeemPanelWidget::SubmitCode()
{
	if (Phase != EPhase::Idle || !CodeInput || CodeInput->GetText().ToString().TrimStartAndEnd().IsEmpty())
	{
		return;
	}
	UCloudEconomySubsystem* Cloud = GetCloud();
	if (!Cloud)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CouponRedeem] CloudEconomySubsystem 없음 — 요청을 보내지 않는다"));
		return;
	}
	if (Cloud->IsActionPending(UCloudEconomySubsystem::CouponActionKey()))
	{
		WaitForOtherRequest();
		return;
	}

	SetPhase(EPhase::Pending);
	ShowStatus(NSLOCTEXT("Coupon", "Busy", "쿠폰을 확인하고 있습니다."), PendingInk);

	// 응답 전에 창이 닫혀도 지급 연출은 남긴다 ― 결과 표시만 창 수명에 묶는다
	TWeakObjectPtr<UCouponRedeemPanelWidget> WeakPanel(this);
	TWeakObjectPtr<UGameInstance> WeakGameInstance(GetGameInstance());
	Cloud->RequestCouponRedeem(CodeInput->GetText().ToString(), UCloudEconomySubsystem::FOnCouponRedeemed::CreateLambda(
		[WeakPanel, WeakGameInstance](const FCouponRedeemOutcome& Outcome)
		{
			if (Outcome.bOk)
			{
				CelebrateCouponRewards(WeakGameInstance.Get(), Outcome.Rewards);
			}
			if (UCouponRedeemPanelWidget* Panel = WeakPanel.Get())
			{
				Panel->ApplyRedeemOutcome(Outcome);
			}
		}));
}

void UCouponRedeemPanelWidget::ApplyRedeemOutcome(const FCouponRedeemOutcome& Outcome)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OtherRequestPoll);
	}

	if (Outcome.bOk)
	{
		SetPhase(EPhase::Redeemed);
		ShowStatus(Outcome.Message, SuccessInk);
		RebuildRewardList(Outcome.Rewards);
		return;
	}

	// 중복 입력 거절 = 앞 요청이 아직 진행 중이다 ― 실패가 아니라 대기로 보인다
	if (Outcome.Code.IsNone() && IsAnyCouponRequestInFlight())
	{
		WaitForOtherRequest();
		return;
	}

	// 오타를 고칠 수 있게 입력한 코드는 그대로 둔다
	SetPhase(EPhase::Idle);
	ShowStatus(Outcome.Message, FailureInk);
}

void UCouponRedeemPanelWidget::SetPhase(EPhase NewPhase)
{
	Phase = NewPhase;
	const bool bHasCode = CodeInput && !CodeInput->GetText().ToString().TrimStartAndEnd().IsEmpty();

	if (CodeInput)
	{
		CodeInput->SetIsReadOnly(NewPhase != EPhase::Idle);
	}
	SetCancelOnly(NewPhase == EPhase::Redeemed);
	if (ConfirmButton)
	{
		ConfirmButton->SetButtonText(NewPhase == EPhase::Pending
			? NSLOCTEXT("Coupon", "Checking", "확인 중…")
			: DefaultConfirmText);
		ConfirmButton->SetIsEnabled(NewPhase == EPhase::Idle && bHasCode);
	}
	if (RewardSection && NewPhase != EPhase::Redeemed)
	{
		RewardSection->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UCouponRedeemPanelWidget::ShowStatus(const FText& Message, const FLinearColor& Ink)
{
	if (!StatusText)
	{
		return;
	}
	StatusText->SetText(Message);
	StatusText->SetColorAndOpacity(FSlateColor(Ink));
	StatusText->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UCouponRedeemPanelWidget::HideStatus()
{
	if (StatusText)
	{
		StatusText->SetText(FText::GetEmpty());
		StatusText->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UCouponRedeemPanelWidget::CacheRewardSample()
{
	if (bRewardSampleCached || !RewardSampleName)
	{
		return;
	}
	RewardNameFont = RewardSampleName->GetFont();
	RewardNameInk = RewardSampleName->GetColorAndOpacity();
	if (const USizeBox* NameBox = Cast<USizeBox>(RewardSampleName->GetParent()))
	{
		const float AuthoredWidth = NameBox->GetWidthOverride();
		if (AuthoredWidth > 0.0f)
		{
			RewardNameWidth = AuthoredWidth;
		}
	}
	bRewardSampleCached = true;
}

void UCouponRedeemPanelWidget::RebuildRewardList(const TArray<FCouponReward>& Rewards)
{
	if (!RewardList || !WidgetTree)
	{
		return;
	}
	RewardList->ClearChildren();

	UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const TSubclassOf<UUserWidget> CardClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::ItemCardQtyBelow) : nullptr;
	if (!CardClass || !CardClass->IsChildOf(UItemCardSlotWidget::StaticClass()))
	{
		UE_LOG(LogTemp, Warning, TEXT("[CouponRedeem] ItemCardQtyBelow 위젯 클래스 없음 — DT_WidgetClass 확인"));
	}

	int32 Shown = 0;
	for (const FCouponReward& Reward : Rewards)
	{
		FCouponRewardLine Line;
		if (!ResolveCouponRewardLine(GameInstance, Reward, Line))
		{
			UE_LOG(LogTemp, Warning, TEXT("[CouponRedeem] 이 빌드가 모르는 보상 키 %s x%d — 목록에서 뺀다"),
				*Reward.Key.ToString(), Reward.Amount);
			continue;
		}
		if (Line.Name.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("[CouponRedeem] 보상 표시명 없음 kind=%d item=%d — 표 확인"),
				static_cast<int32>(Reward.Kind), static_cast<int32>(Reward.Item));
		}

		UVerticalBox* EntryBox = WidgetTree->ConstructWidget<UVerticalBox>();
		if (CardClass && CardClass->IsChildOf(UItemCardSlotWidget::StaticClass()))
		{
			if (UItemCardSlotWidget* Card = CreateWidget<UItemCardSlotWidget>(this, CardClass))
			{
				Card->SetIconResource(Line.Icon);
				if (!Line.Icon)
				{
					// 아이콘 원천이 없는 보상은 카드의 저작 기본 그림을 내보이지 않는다
					Card->SetIconTint(FLinearColor::Transparent);
				}
				Card->SetLabel(Line.Amount);
				Card->SetTooltipInfo(Line.Name, Line.Description, Line.Icon, 0, ViewportZOrder + 1);
				if (UVerticalBoxSlot* CardSlot = EntryBox->AddChildToVerticalBox(Card))
				{
					CardSlot->SetHorizontalAlignment(HAlign_Center);
				}
			}
		}

		UTextBlock* NameText = WidgetTree->ConstructWidget<UTextBlock>();
		NameText->SetText(Line.Name);
		NameText->SetAutoWrapText(true);
		NameText->SetJustification(ETextJustify::Center);
		if (bRewardSampleCached)
		{
			NameText->SetFont(RewardNameFont);
			NameText->SetColorAndOpacity(RewardNameInk);
		}
		USizeBox* NameBox = WidgetTree->ConstructWidget<USizeBox>();
		NameBox->SetWidthOverride(RewardNameWidth);
		NameBox->AddChild(NameText);
		if (UVerticalBoxSlot* NameSlot = EntryBox->AddChildToVerticalBox(NameBox))
		{
			NameSlot->SetHorizontalAlignment(HAlign_Center);
			NameSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));
		}

		if (UHorizontalBoxSlot* EntrySlot = RewardList->AddChildToHorizontalBox(EntryBox))
		{
			EntrySlot->SetVerticalAlignment(VAlign_Top);
			EntrySlot->SetPadding(FMargin(Shown > 0 ? 16.0f : 0.0f, 0.0f, 0.0f, 0.0f));
		}
		++Shown;
	}

	if (RewardSection)
	{
		RewardSection->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

bool UCouponRedeemPanelWidget::IsAnyCouponRequestInFlight() const
{
	const UCloudEconomySubsystem* Cloud = GetCloud();
	return Cloud && Cloud->IsActionPending(UCloudEconomySubsystem::CouponActionKey());
}

void UCouponRedeemPanelWidget::WaitForOtherRequest()
{
	SetPhase(EPhase::Pending);
	ShowStatus(NSLOCTEXT("Coupon", "Busy", "쿠폰을 확인하고 있습니다."), PendingInk);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(OtherRequestPoll, this, &UCouponRedeemPanelWidget::PollOtherRequest, 0.25f, true);
	}
}

void UCouponRedeemPanelWidget::PollOtherRequest()
{
	if (IsAnyCouponRequestInFlight())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OtherRequestPoll);
	}
	// 그 요청의 결과는 그것을 보낸 창 몫이다 ― 여기서는 다시 입력할 수 있게만 한다
	HideStatus();
	SetPhase(EPhase::Idle);
}

UCloudEconomySubsystem* UCouponRedeemPanelWidget::GetCloud() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
}
