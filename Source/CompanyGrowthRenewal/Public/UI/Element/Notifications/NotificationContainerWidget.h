// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Enum/WidgetType.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/TimerHandle.h"
#include "NotificationContainerWidget.generated.h"

class UVerticalBox;
class UNotificationElementWidget;
class UPanelHeaderWidget;
class UTexture2D;
class ULocalPlayer;
class UUIBase;

/**
 * 알림 컨테이너 위젯
 * - 여러 개의 NotificationElementWidget을 관리하는 컨테이너
 * - 새로운 알림은 상단에 추가되고, 최대 개수 초과 시 오래된 알림 제거
 */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UNotificationContainerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UNotificationContainerWidget(const FObjectInitializer& ObjectInitializer);

	// 새로운 알림 추가
	UFUNCTION(BlueprintCallable, Category = "Notification")
	void AddNotification(const FText& Message, float Duration = 3.0f, FLinearColor TextColor = FLinearColor(1.0f, 0.867f, 0.478f, 1.0f), UTexture2D* Icon = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Notification")
	void AddIconNotification(const FText& Message, UTexture2D* Icon, float Duration = 3.0f, FLinearColor TextColor = FLinearColor(1.0f, 0.867f, 0.478f, 1.0f));

	// 모든 알림 제거
	UFUNCTION(BlueprintCallable, Category = "Notification")
	void ClearAllNotifications();

	// 가이드(미션) 상주 알림 — 일반 알림과 별개 1개 슬롯, 시간 만료 없이 Clear 호출까지 유지.
	// 같은 문구로 재호출하면 무시(재슬라이드 방지), 문구가 바뀌면 슬라이드-인 재생.
	UFUNCTION(BlueprintCallable, Category = "Notification")
	void ShowGuideNotification(const FText& Message, FLinearColor TextColor = FLinearColor(1.0f, 0.867f, 0.478f, 1.0f));

	UFUNCTION(BlueprintCallable, Category = "Notification")
	void ClearGuideNotification();

	// 시간이 지나면 사라지는 알림만 센다 ― 상주하는 가이드 알림은 제외
	bool HasActiveNotifications() const { return ActiveNotifications.Num() > 0; }

protected:
	// BindWidget 멤버
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UVerticalBox* VBox_Notifications;

	// 동시에 표시할 수 있는 최대 알림 수
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Notification")
	int32 MaxVisibleNotifications = 5;

	// 알림 간 간격
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Notification")
	float NotificationSpacing = 5.0f;

	// 창 제목 줄에 세로 가운데로 겹칠 때 쓰는 알림 높이 ― 아직 배치 전이라 실제 높이를 못 잴 때만 쓴다
	UPROPERTY(EditAnywhere, Category = "Notification|Lane", meta = (ClampMin = "0"))
	float LaneBandHeight = 78.0f;

	// 화면 한쪽을 차지한 창 옆으로 비킬 때 알림 위끝 ― 위 재화 바 바로 아래
	UPROPERTY(EditAnywhere, Category = "Notification|Lane", meta = (ClampMin = "0"))
	float SideLaneTop = 128.0f;

	// 한쪽 창 가장자리와 알림 사이 간격
	UPROPERTY(EditAnywhere, Category = "Notification|Lane", meta = (ClampMin = "0"))
	float SideLaneGap = 24.0f;

	// 알림이 떠 있는 동안 창이 열리거나 바뀌었는지 다시 보는 간격(초)
	UPROPERTY(EditAnywhere, Category = "Notification|Lane", meta = (ClampMin = "0.05"))
	float LaneRefreshInterval = 0.15f;

	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	// 현재 활성화된 알림 위젯 목록
	UPROPERTY()
	TArray<UNotificationElementWidget*> ActiveNotifications;

	// 알림 종료 콜백 (알림이 숨겨진 후 호출)
	void OnNotificationFinished(UNotificationElementWidget* FinishedWidget);

	// 오래된 알림 제거 (최대 개수 초과 시)
	void RemoveOldestNotifications();

	// 가이드 상주 알림 엘리먼트 (ActiveNotifications 와 별도 관리 — 최대 개수/자동 만료 미적용)
	UPROPERTY()
	UNotificationElementWidget* GuideNotification = nullptr;

	// 현재 표시 중인 가이드 문구 (동일 문구 재호출 무시용)
	FText GuideMessageCache;

	// 직전 발행 문구/시각 — 짧은 간격의 같은 문구 재발행을 새 엘리먼트 대신 시간 리셋으로 흡수
	FText LastNotificationMessage;
	double LastNotificationTime = 0.0;

	// 그 문구를 실제로 띄운 엘리먼트. 짧은 알림이 먼저 끝나면 인덱스 0 이 다른 알림으로 바뀌므로 위젯을 직접 잡는다
	TWeakObjectPtr<UNotificationElementWidget> LastNotificationWidget;
	EWidgetType LastNotificationWidgetType = EWidgetType::None;
	TWeakObjectPtr<UTexture2D> LastNotificationIcon;

	void AddNotificationInternal(const FText& Message, UTexture2D* Icon, float Duration, FLinearColor TextColor, EWidgetType WidgetType);
	void OnGuideNotificationFinished(UNotificationElementWidget* FinishedWidget);

	// 알림 줄 = 창이 없으면 WBP 에 저작한 자리, 창이 열려 있으면 그 창 제목 줄(한쪽 창이면 재화 바 아래 화면 가운데)
	void RefreshLane();
	bool ComputeWindowLane(FAnchorData& OutLane);
	UPanelHeaderWidget* FindWindowHeader();
	UPanelHeaderWidget* FindWindowHeaderUncached(UUIBase* RootUI, UWidget*& OutWindow);
	float GetToastHeight() const;
	void StartLaneWatch();
	void StopLaneWatch();
	void HandleLaneWatch();

	// 화면에 바로 올린 위젯 목록이 바뀌는 순간만 후보를 다시 모은다 ― 0.15초마다 전체 위젯 순회(TObjectIterator)를 하지 않게
	void HandleViewportWidgetAdded(UWidget* Widget, ULocalPlayer* AddedForPlayer);
	void HandleViewportWidgetRemoved(UWidget* Widget);
	FDelegateHandle ViewportAddedHandle;
	FDelegateHandle ViewportRemovedHandle;
	uint32 ViewportWidgetsVersion = 0;
	uint32 OverlayCandidatesVersion = MAX_uint32;
	TArray<TWeakObjectPtr<UUserWidget>> OverlayCandidates;

	// 찾은 창 제목 줄 ― 창 구성(화면 위젯·가운데 창·아래 시트)이 그대로이고 제목이 계속 보이면 다시 찾지 않는다
	TWeakObjectPtr<UPanelHeaderWidget> CachedHeader;
	TWeakObjectPtr<UWidget> CachedHeaderWindow;
	TWeakObjectPtr<UWidget> CachedHeaderPrompt;
	TWeakObjectPtr<UWidget> CachedHeaderSheet;
	uint32 CachedHeaderVersion = MAX_uint32;
	double CachedHeaderTime = 0.0;

	FAnchorData AuthoredLane;
	bool bAuthoredLaneCached = false;

	// 한 번 창 쪽으로 옮긴 줄은 떠 있는 알림이 다 사라질 때까지 유지한다 ― 창이 닫힐 때마다 알림이 오르내리지 않게
	bool bLaneOnWindow = false;

	FTimerHandle LaneWatchTimer;
};
