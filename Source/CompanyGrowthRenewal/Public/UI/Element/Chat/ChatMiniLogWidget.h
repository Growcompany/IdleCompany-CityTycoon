// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Data/ChatMessageData.h"
#include "ChatMiniLogWidget.generated.h"

class UButton;
class UBorder;
class UTextBlock;
class UChatManagerSubsystem;

/**
 * 채팅 미니로그 위젯
 * - 좌하단에 항상 표시되는 HUD 요소
 * - 채팅 아이콘 + 반투명 배경 + 최근 메시지 1줄
 * - 클릭 시 ChatPanelWidget 열기
 */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UChatMiniLogWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// 채팅 아이콘 버튼 (좌측)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UButton> ChatIconButton = nullptr;

	// 전체 영역 클릭용 투명 버튼
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UButton> ChatBtn = nullptr;

	// 반투명 메시지 배경 (아이콘 오른쪽)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UBorder> MiniLogBorder = nullptr;

	// 최근 메시지 1줄 텍스트
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UTextBlock> LastMessageText = nullptr;

private:
	UPROPERTY()
	UChatManagerSubsystem* ChatMgr = nullptr;

	FDelegateHandle MessagesReceivedHandle;
	FDelegateHandle ConnectionChangedHandle;
	FDelegateHandle LocalEchoRemovedHandle;

	// 보내지 못한 내 메시지가 거둬지면 마지막 줄(또는 상태 안내)을 캐시 기준으로 다시 쓴다
	void HandleLocalEchoRemoved(const FString& LocalEchoId);
	FDelegateHandle PromptCountHandle;
	TWeakObjectPtr<class UUIBase> PromptSource;

	// 가운데 창이 떠 있는 동안은 숨는다 ― 창 테두리에 잘려 두 창이 겹친 것처럼 보이지 않게
	void HandlePromptCountChanged(int32 PromptCount);

	// 채팅 아이콘 클릭 → ChatPanel 열기
	UFUNCTION()
	void OnChatIconClicked();

	// 새 메시지 수신 콜백
	void HandleMessagesReceived(const TArray<FChatMessage>& Messages);

	// 연결 전·끊김엔 메시지 자리에 흐린 상태 안내를 띄운다 (오프라인 모드는 꺼짐 안내)
	void HandleConnectionChanged(bool bConnected);

	// 최근 메시지 1줄 갱신
	void UpdateLastMessage(const FChatMessage& Message);
};
