// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Chat/ChatMiniLogWidget.h"
#include "Manager/ChatManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "UI/UIBase.h"
#include "Enum/WidgetType.h"
#include "Components/Button.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Player/MainMapPlayerController.h"
#include "Global/CGDevSettings.h"

namespace
{
	// 상태 안내는 대화보다 한 톤 흐리게 ― 메시지로 오인하지 않게
	constexpr float StatusTextOpacity = 0.6f;
}

void UChatMiniLogWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UGameInstance* GI = GetGameInstance())
	{
		ChatMgr = GI->GetSubsystem<UChatManagerSubsystem>();
	}

	if (ChatIconButton)
	{
		ChatIconButton->OnClicked.AddDynamic(this, &UChatMiniLogWidget::OnChatIconClicked);
	}

	if (ChatBtn)
	{
		ChatBtn->OnClicked.AddDynamic(this, &UChatMiniLogWidget::OnChatIconClicked);
	}

	// 채팅 메시지 수신 구독
	if (ChatMgr)
	{
		MessagesReceivedHandle = ChatMgr->OnMessagesReceived.AddUObject(this, &UChatMiniLogWidget::HandleMessagesReceived);
		ConnectionChangedHandle = ChatMgr->OnChatConnectionChanged.AddUObject(this, &UChatMiniLogWidget::HandleConnectionChanged);
		LocalEchoRemovedHandle = ChatMgr->OnLocalEchoRemoved.AddUObject(this, &UChatMiniLogWidget::HandleLocalEchoRemoved);

		// 폴링 시작 (미니로그용, 채팅 패널 안 열어도 새 메시지 표시) — 간격은 ini PollIntervalSeconds
		ChatMgr->StartPolling();
	}

	// 캐시에 메시지가 있으면 최근 1개 표시, 없으면 빈 텍스트
	if (ChatMgr && ChatMgr->GetCachedMessages().Num() > 0)
	{
		UpdateLastMessage(ChatMgr->GetCachedMessages().Last());
	}
	else if (LastMessageText)
	{
		LastMessageText->SetText(FText::GetEmpty());
	}

	// 늦게 생성됐거나 스택이 재사용한 인스턴스는 바뀐 순간의 방송을 못 받았다 ― 지금 상태를 한 번 반영
	if (ChatMgr)
	{
		HandleConnectionChanged(ChatMgr->IsConnectionHealthy());
	}

	const UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	if (UUIBase* UIBase = UIMgr ? UIMgr->GetUIBase() : nullptr)
	{
		PromptSource = UIBase;
		PromptCountHandle = UIBase->OnPromptCountChanged.AddUObject(this, &UChatMiniLogWidget::HandlePromptCountChanged);
		HandlePromptCountChanged(UIBase->GetPromptStackCount());
	}
}

void UChatMiniLogWidget::HandlePromptCountChanged(int32 PromptCount)
{
	SetRenderOpacity(PromptCount > 0 ? 0.f : 1.f);
}

void UChatMiniLogWidget::NativeDestruct()
{
	if (ChatIconButton)
	{
		ChatIconButton->OnClicked.RemoveDynamic(this, &UChatMiniLogWidget::OnChatIconClicked);
	}

	if (ChatBtn)
	{
		ChatBtn->OnClicked.RemoveDynamic(this, &UChatMiniLogWidget::OnChatIconClicked);
	}

	if (ChatMgr)
	{
		ChatMgr->OnMessagesReceived.Remove(MessagesReceivedHandle);
		ChatMgr->OnChatConnectionChanged.Remove(ConnectionChangedHandle);
		ChatMgr->OnLocalEchoRemoved.Remove(LocalEchoRemovedHandle);
	}
	if (UUIBase* UIBase = PromptSource.Get())
	{
		UIBase->OnPromptCountChanged.Remove(PromptCountHandle);
	}
	PromptSource.Reset();

	Super::NativeDestruct();
}

void UChatMiniLogWidget::OnChatIconClicked()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		UUIManagerSubsystem* UIMgr = GI->GetSubsystem<UUIManagerSubsystem>();
		UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();

		if (UIMgr && UIMgr->UIBaseInstance && TableMgr)
		{
			// PromptStack에 이미 위젯이 있으면 중복 push 방지
			if (UIMgr->UIBaseInstance->GetPromptStackCount() > 0) return;

			TSubclassOf<UUserWidget> PanelClass = TableMgr->GetWidgetClass(EWidgetType::ChatPanel);
			if (PanelClass)
			{
				if (!UIMgr->UIBaseInstance->PushPromptClass(TSubclassOf<UCommonActivatableWidget>(PanelClass))) return;

				// UI 모드 전환
				AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetWorld()->GetFirstPlayerController());
				if (PC)
				{
					PC->GoToUIMode();
				}
			}
		}
	}
}

void UChatMiniLogWidget::HandleMessagesReceived(const TArray<FChatMessage>& Messages)
{
	if (Messages.Num() > 0)
	{
		UpdateLastMessage(Messages.Last());
	}
}

void UChatMiniLogWidget::HandleLocalEchoRemoved(const FString& LocalEchoId)
{
	if (ChatMgr)
	{
		HandleConnectionChanged(ChatMgr->IsConnectionHealthy());
	}
}

void UChatMiniLogWidget::HandleConnectionChanged(bool bConnected)
{
	if (!LastMessageText)
	{
		return;
	}

	if (!bConnected)
	{
		// 띠는 숨기지 않는다 ― 도시 지도 위 자리가 비면 채팅 자체가 없어진 것처럼 보인다
		LastMessageText->SetText(FText::FromString(UCGDevSettings::IsOfflineMode()
			? TEXT("오프라인 모드라 채팅이 꺼져 있습니다")
			: TEXT("채팅 서버에 연결하는 중입니다")));
		LastMessageText->SetRenderOpacity(StatusTextOpacity);
		return;
	}

	// 복구 시 마지막 메시지를 되살린다 — 한산한 채널이면 다음 메시지가 안 와서 빈 채로 남는다
	if (ChatMgr && ChatMgr->GetCachedMessages().Num() > 0)
	{
		UpdateLastMessage(ChatMgr->GetCachedMessages().Last());
		return;
	}

	LastMessageText->SetText(FText::GetEmpty());
	LastMessageText->SetRenderOpacity(1.0f);
}

void UChatMiniLogWidget::UpdateLastMessage(const FChatMessage& Message)
{
	if (!LastMessageText || !MiniLogBorder)
	{
		return;
	}

	// "닉네임: 메시지" 형식으로 1줄 표시 (최대 30자, 초과 시 ... 처리)
	FString DisplayText = FString::Printf(TEXT("%s: %s"), *Message.SenderName, *Message.Content);
	constexpr int32 MaxDisplayLength = 30;
	if (DisplayText.Len() > MaxDisplayLength)
	{
		DisplayText = DisplayText.Left(MaxDisplayLength) + TEXT("...");
	}
	LastMessageText->SetText(FText::FromString(DisplayText));

	LastMessageText->SetRenderOpacity(1.0f);
}
