// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/HUD/GoogleLinkBannerWidget.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"

#include "Enum/NotificationType.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/MissionTable.h"
#include "UI/AccountUIRules.h"
#include "UI/Element/Buttons/ButtonWidget.h"

void UGoogleLinkBannerWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (LinkButton)
	{
		LinkButton->OnClicked().AddUObject(this, &UGoogleLinkBannerWidget::HandleLinkClicked);
	}
	if (LaterButton)
	{
		LaterButton->OnClicked().AddUObject(this, &UGoogleLinkBannerWidget::HandleLaterClicked);
	}
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFirebaseAuthSubsystem* Auth = GameInstance->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			Auth->OnAuthReady.AddUObject(this, &UGoogleLinkBannerWidget::HandleAuthReady);
			Auth->OnAccountStateChanged.AddUObject(this, &UGoogleLinkBannerWidget::HandleAccountChanged);
			Auth->OnProfileChanged.AddUObject(this, &UGoogleLinkBannerWidget::HandleAccountChanged);
		}
		if (UMissionManagerSubsystem* Missions = GameInstance->GetSubsystem<UMissionManagerSubsystem>())
		{
			Missions->OnMissionCompleted.AddUObject(this, &UGoogleLinkBannerWidget::HandleMissionCompleted);
		}
	}
	Refresh();
}

void UGoogleLinkBannerWidget::NativeDestruct()
{
	if (LinkButton)
	{
		LinkButton->OnClicked().RemoveAll(this);
	}
	if (LaterButton)
	{
		LaterButton->OnClicked().RemoveAll(this);
	}
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UFirebaseAuthSubsystem* Auth = GameInstance->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			Auth->OnAuthReady.RemoveAll(this);
			Auth->OnAccountStateChanged.RemoveAll(this);
			Auth->OnProfileChanged.RemoveAll(this);
		}
		if (UMissionManagerSubsystem* Missions = GameInstance->GetSubsystem<UMissionManagerSubsystem>())
		{
			Missions->OnMissionCompleted.RemoveAll(this);
		}
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	Super::NativeDestruct();
}

void UGoogleLinkBannerWidget::SetOfferedForTest(bool bOffered)
{
	ApplyOffered(bOffered);
}

void UGoogleLinkBannerWidget::Refresh()
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UFirebaseAuthSubsystem* Auth = GameInstance ? GameInstance->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	const UUIManagerSubsystem* UIMgr = GameInstance ? GameInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	const UMissionManagerSubsystem* Missions = GameInstance ? GameInstance->GetSubsystem<UMissionManagerSubsystem>() : nullptr;
	ApplyOffered(FAccountUIRules::ShouldShowLinkBanner(
		Auth && Auth->ShouldOfferGoogleLinkBanner(),
		UIMgr && UIMgr->IsGoogleLinkBannerDismissed(),
		!Missions || Missions->IsTutorialCompleted()));
}

void UGoogleLinkBannerWidget::ApplyOffered(bool bOffered)
{
	SetVisibility(bOffered ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (LinkButton)
	{
		LinkButton->SetIsEnabled(!bLinkInFlight);
	}
}

void UGoogleLinkBannerWidget::HandleAuthReady(bool bReady)
{
	Refresh();
}

void UGoogleLinkBannerWidget::HandleAccountChanged()
{
	Refresh();
}

void UGoogleLinkBannerWidget::HandleMissionCompleted(FName MissionId, const FMissionTable& Row)
{
	// 완료 방송은 튜토리얼 끝 표시보다 먼저 올 수 있다 ― 같은 처리가 끝난 다음 틱에 다시 본다
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UGoogleLinkBannerWidget::Refresh));
	}
}

void UGoogleLinkBannerWidget::HandleLinkClicked()
{
	UGameInstance* GameInstance = GetGameInstance();
	UFirebaseAuthSubsystem* Auth = GameInstance ? GameInstance->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!Auth || bLinkInFlight)
	{
		return;
	}
	bLinkInFlight = true;
	if (LinkButton)
	{
		LinkButton->SetIsEnabled(false);
	}
	TWeakObjectPtr<UGoogleLinkBannerWidget> WeakThis(this);
	Auth->LinkOrSwitchGoogle([WeakThis](EGoogleLinkOutcome Outcome)
	{
		UGoogleLinkBannerWidget* Banner = WeakThis.Get();
		if (!Banner)
		{
			return;
		}
		Banner->bLinkInFlight = false;
		bool bError = false;
		const FText Toast = FAccountUIRules::GoogleLinkToast(Outcome, bError);
		UGameInstance* ResultInstance = Banner->GetGameInstance();
		if (UUIManagerSubsystem* UIMgr = ResultInstance ? ResultInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr; UIMgr && !Toast.IsEmpty())
		{
			UIMgr->ShowNotification(Toast, 3.0f, bError ? ENotificationType::Failed : ENotificationType::Success);
		}
		Banner->Refresh();
	});
}

void UGoogleLinkBannerWidget::HandleLaterClicked()
{
	if (UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr)
	{
		UIMgr->DismissGoogleLinkBannerForSession();
	}
	Refresh();
}
