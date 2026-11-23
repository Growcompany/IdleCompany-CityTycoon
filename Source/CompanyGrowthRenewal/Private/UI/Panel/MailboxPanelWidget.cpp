// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Panel/MailboxPanelWidget.h"

#include "CommonTextBlock.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/GameViewportSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "UI/UIBase.h"
#include "Enum/WidgetType.h"
#include "UI/Element/Common/GestureHintWidget.h"
#include "Components/ListView.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/MailboxSubsystem.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Common/ListEntryUtils.h"
#include "UI/Element/LiveOps/MailRowWidget.h"

void UMailboxPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (ClaimAllButton)
	{
		ClaimAllButton->OnClicked().AddUObject(this, &UMailboxPanelWidget::HandleClaimAll);
	}
	// 엔트리는 풀에서 재사용된다 — 생성 방송마다 전체를 다시 건다 (공용 헬퍼)
	if (MailList)
	{
		MailList->OnEntryWidgetGenerated().AddUObject(this, &UMailboxPanelWidget::HandleEntryGenerated);
	}
}

void UMailboxPanelWidget::NativeDestruct()
{
	ClearLaunchGiftGuide();
	if (ClaimAllButton)
	{
		ClaimAllButton->OnClicked().RemoveAll(this);
	}
	if (MailList)
	{
		MailList->OnEntryWidgetGenerated().RemoveAll(this);
	}

	Super::NativeDestruct();
}

void UMailboxPanelWidget::NativeOnActivated()
{
	if (UMailboxSubsystem* Mailbox = GetMailbox())
	{
		// 만료 정리는 우편함을 열 때 한다 — 구독보다 먼저라 정리 방송이 헛돌지 않는다
		Mailbox->PurgeExpiredNow();
		Mailbox->OnMailboxChanged.AddUObject(this, &UMailboxPanelWidget::HandleMailboxChanged);
	}

	Super::NativeOnActivated();   // → RefreshAll
}

void UMailboxPanelWidget::NativeOnDeactivated()
{
	ClearLaunchGiftGuide();
	if (UMailboxSubsystem* Mailbox = GetMailbox())
	{
		Mailbox->OnMailboxChanged.RemoveAll(this);
	}

	// 패널은 풀에서 재사용된다 — 펼침을 남기면 다시 연 창이 지난 세션의 아코디언을 펼친 채 뜬다 (재오픈 = 접힘)
	ExpandedIds.Reset();
	// 아이템 풀도 재사용되고 RefreshAll 이 그 플래그로 ExpandedIds 를 되살리므로 여기서 같이 끈다
	for (const TObjectPtr<UMailRowItem>& Item : Items)
	{
		if (Item)
		{
			Item->bExpanded = false;
		}
	}

	// 입력 모드 복원은 베이스(ULiveOpsModalWidget)가 한다
	Super::NativeOnDeactivated();
}

void UMailboxPanelWidget::RefreshAll()
{
	UMailboxSubsystem* Mailbox = GetMailbox();
	if (!Mailbox)
	{
		return;
	}

	TArray<FMailEntry> Entries = Mailbox->GetMails();
	// 최근 받은 우편이 위 (원장은 도착 순으로 쌓는다)
	Entries.Sort([this](const FMailEntry& A, const FMailEntry& B)
	{
		if (bGuideLaunchGift && (A.SourceKey == TEXT("GM_Launch")) != (B.SourceKey == TEXT("GM_Launch")))
			return A.SourceKey == TEXT("GM_Launch");
		return A.ReceivedUnix > B.ReceivedUnix;
	});
	if (bGuideLaunchGift && !Entries.ContainsByPredicate([](const FMailEntry& Mail) { return Mail.SourceKey == TEXT("GM_Launch"); }))
	{
		ClearLaunchGiftGuide();
	}

	UGameInstance* GameInst = GetGameInstance();
	const UGameClockSubsystem* Clock = GameInst ? GameInst->GetSubsystem<UGameClockSubsystem>() : nullptr;
	const int64 NowUnix = Clock ? Clock->GetServerNowUnix() : 0;
	const bool bServerTimeValid = IsServerTimeValidNow();

	// 행이 스스로 토글한 아코디언 상태를 먼저 Id 로 걷어 둔다 — 수령으로 목록이 밀려도 남은 우편은 펼침을 유지한다
	for (const TObjectPtr<UMailRowItem>& Previous : Items)
	{
		if (!Previous)
		{
			continue;
		}
		if (Previous->bExpanded)
		{
			ExpandedIds.Add(Previous->Entry.Id);
		}
		else
		{
			ExpandedIds.Remove(Previous->Entry.Id);
		}
	}

	TSet<FGuid> LiveIds;
	LiveIds.Reserve(Entries.Num());
	CGListEntry::SyncItems<UMailRowItem>(Items, Entries.Num(), this, MailList);
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		Items[Index]->Entry = Entries[Index];
		Items[Index]->NowUnix = NowUnix;
		Items[Index]->bServerTimeValid = bServerTimeValid;
		Items[Index]->bExpanded = ExpandedIds.Contains(Entries[Index].Id)
			|| (bGuideLaunchGift && Entries[Index].SourceKey == TEXT("GM_Launch"));
		LiveIds.Add(Entries[Index].Id);
	}
	// 수령·만료로 사라진 우편의 상태는 들고 있지 않는다
	ExpandedIds = ExpandedIds.Intersect(LiveIds);

	// 아이템 객체가 재사용돼 ListView 가 "같은 아이템" 으로 보고 넘어가는 경우가 있어 표시를 강제한다
	if (MailList)
	{
		MailList->RegenerateAllEntries();
	}

	const int32 Unclaimed = Mailbox->GetUnclaimedCount();
	if (MailCountNumText)
	{
		MailCountNumText->SetText(FText::AsNumber(Unclaimed));
	}
	if (EmptyState)
	{
		EmptyState->SetVisibility(Entries.Num() == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (ClaimAllButton)
	{
		ClaimAllButton->SetIsEnabled(Unclaimed > 0 && bServerTimeValid);
	}
}

void UMailboxPanelWidget::GuideLaunchGift()
{
	ClearLaunchGiftGuide();
	bGuideLaunchGift = true;
	RefreshAll();
	if (!bGuideLaunchGift) return;
	if (MailList) MailList->ScrollToTop();
	UTableManagerSubsystem* Tables = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	const TSubclassOf<UUserWidget> HintClass = Tables ? Tables->GetWidgetClass(EWidgetType::GestureHint) : nullptr;
	LaunchGiftHint = HintClass ? CreateWidget<UGestureHintWidget>(GetOwningPlayer(), HintClass) : nullptr;
	if (!LaunchGiftHint)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Mailbox] 선물 안내 GestureHint 클래스가 없습니다"));
		return;
	}
	LaunchGiftHint->SetGesture(EGestureHintKind::Tap);
	LaunchGiftHint->SetLabel(FText::GetEmpty());
	LaunchGiftHint->SetVisibility(ESlateVisibility::Collapsed);
	LaunchGiftHint->AddToViewport(9000);
	LaunchGiftHint->SetAlignmentInViewport(FVector2D(0.5f, 0.5f));
	LaunchGiftHint->SetDesiredSizeInViewport(FVector2D(UGestureHintWidget::BoxSize, UGestureHintWidget::BoxSize));
}

void UMailboxPanelWidget::ClearLaunchGiftGuide()
{
	bGuideLaunchGift = false;
	if (LaunchGiftHint) LaunchGiftHint->RemoveFromParent();
	LaunchGiftHint = nullptr;
}

void UMailboxPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!LaunchGiftHint) return;
	UUIManagerSubsystem* UIMgr = GetGameInstance()->GetSubsystem<UUIManagerSubsystem>();
	const UUIBase* Base = UIMgr ? UIMgr->GetUIBase() : nullptr;
	const bool bShowHint = IsActivated() && !IsCloseRequested() && ClaimAllButton && ClaimAllButton->GetIsEnabled()
		&& Base && Base->GetActivePromptWidget() == this && !UIMgr->IsRewardToastShown();
	const FGeometry TargetGeometry = ClaimAllButton ? ClaimAllButton->GetCachedGeometry() : FGeometry();
	if (!bShowHint || TargetGeometry.GetLocalSize().IsNearlyZero())
	{
		LaunchGiftHint->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const FVector2D AbsoluteCenter = TargetGeometry.LocalToAbsolute(TargetGeometry.GetLocalSize() * 0.5f);
	const FGeometry ViewportGeometry = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this);
	const FVector2D HintPosition = ViewportGeometry.AbsoluteToLocal(AbsoluteCenter);
	// 뷰포트 슬롯은 같은 값을 다시 써도 레이아웃을 무효화한다 — 자리가 그대로면 쓰지 않는다.
	const UGameViewportSubsystem* ViewportSubsystem = UGameViewportSubsystem::Get(GetWorld());
	const FGameViewportWidgetSlot HintSlot = ViewportSubsystem
		? ViewportSubsystem->GetWidgetSlot(LaunchGiftHint) : FGameViewportWidgetSlot();
	const bool bSamePosition = ViewportSubsystem && HintSlot.Anchors == FAnchors(0.f, 0.f)
		&& HintSlot.Offsets.Left == static_cast<float>(HintPosition.X)
		&& HintSlot.Offsets.Top == static_cast<float>(HintPosition.Y);
	if (!bSamePosition)
	{
		LaunchGiftHint->SetPositionInViewport(HintPosition, false);
	}
	LaunchGiftHint->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UMailboxPanelWidget::HandleMailboxChanged()
{
	RefreshAll();
}

void UMailboxPanelWidget::HandleEntryGenerated(UUserWidget& /*Entry*/)
{
	CGListEntry::RebindGeneratedEntries<UMailRowWidget>(MailList, [this](UMailRowWidget& Row)
	{
		Row.OnClaimRequested.RemoveAll(this);
		Row.OnClaimRequested.AddUObject(this, &UMailboxPanelWidget::HandleRowClaim);
	});
}

void UMailboxPanelWidget::HandleRowClaim(UMailRowItem* RowItem)
{
	if (!RowItem)
	{
		return;
	}

	if (UMailboxSubsystem* Mailbox = GetMailbox())
	{
		// 거절 토스트·보상 토스트는 매니저가 낸다. 수령 방송이 RefreshAll 을 부른다
		Mailbox->ClaimMail(RowItem->Entry.Id);
	}
}

void UMailboxPanelWidget::HandleClaimAll()
{
	if (UMailboxSubsystem* Mailbox = GetMailbox())
	{
		Mailbox->ClaimAll();
	}
}

UMailboxSubsystem* UMailboxPanelWidget::GetMailbox() const
{
	UGameInstance* GameInst = GetGameInstance();
	return GameInst ? GameInst->GetSubsystem<UMailboxSubsystem>() : nullptr;
}
