// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Notifications/NotificationContainerWidget.h"
#include "UI/Element/Notifications/NotificationElementWidget.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "UI/UIBase.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Blueprint/GameViewportSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/PanelWidget.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/World.h"
#include "TimerManager.h"

UNotificationContainerWidget::UNotificationContainerWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UNotificationContainerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);

	if (UGameViewportSubsystem* ViewportSubsystem = UGameViewportSubsystem::Get())
	{
		ViewportAddedHandle = ViewportSubsystem->OnWidgetAdded.AddUObject(this, &UNotificationContainerWidget::HandleViewportWidgetAdded);
		ViewportRemovedHandle = ViewportSubsystem->OnWidgetRemoved.AddUObject(this, &UNotificationContainerWidget::HandleViewportWidgetRemoved);
	}
	// 꺼져 있던 동안의 추가·제거는 듣지 못했다 ― 다음 확인 때 후보를 새로 모은다
	++ViewportWidgetsVersion;
}

void UNotificationContainerWidget::NativeDestruct()
{
	StopLaneWatch();
	if (UGameViewportSubsystem* ViewportSubsystem = UGameViewportSubsystem::Get())
	{
		ViewportSubsystem->OnWidgetAdded.Remove(ViewportAddedHandle);
		ViewportSubsystem->OnWidgetRemoved.Remove(ViewportRemovedHandle);
	}
	ViewportAddedHandle.Reset();
	ViewportRemovedHandle.Reset();
	OverlayCandidates.Reset();
	CachedHeader.Reset();
	CachedHeaderWindow.Reset();
	Super::NativeDestruct();
}

void UNotificationContainerWidget::HandleViewportWidgetAdded(UWidget* Widget, ULocalPlayer* /*Player*/)
{
	if (Widget && Widget != this && Widget->GetWorld() == GetWorld())
	{
		++ViewportWidgetsVersion;
	}
}

void UNotificationContainerWidget::HandleViewportWidgetRemoved(UWidget* Widget)
{
	if (Widget && Widget != this && Widget->GetWorld() == GetWorld())
	{
		++ViewportWidgetsVersion;
	}
}

namespace
{
	// 이 시간 안에 같은 문구가 다시 오면 중복으로 보고 새 줄을 만들지 않는다
	constexpr double DuplicateNotificationWindow = 1.5;

	// 창 등장 애니 중 제목 줄이 조금씩 움직여도 알림이 따라 떨지 않게 이만큼 벗어날 때만 옮긴다
	constexpr float LaneMoveThreshold = 6.0f;

	// 찾아 둔 제목 줄도 이 간격마다는 처음부터 다시 고른다 ― 이미 떠 있던 팝업의 닫기 X 가 뒤늦게 나타나 맨 위 창이 되는 경우를 놓치지 않게
	constexpr double HeaderRecheckSeconds = 1.0;

	// 제목 줄이 창 안에서 지금도 보이는가 ― FindVisibleHeader 가 내려간 조건(가시성·불투명도·스위처 활성 칸)을 위로 거슬러 확인한다
	bool IsShownWithin(const UWidget* Widget, const UWidget* Window)
	{
		if (!Window)
		{
			return false;
		}
		for (const UWidget* Node = Widget; Node;)
		{
			if (!Node->IsVisible() || Node->GetRenderOpacity() <= 0.01f)
			{
				return false;
			}
			if (Node == Window)
			{
				return true;
			}
			const UPanelWidget* Parent = Node->GetParent();
			if (const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Parent); Switcher && Switcher->GetActiveWidget() != Node)
			{
				return false;
			}
			Node = Parent ? static_cast<const UWidget*>(Parent) : Node->GetTypedOuter<UUserWidget>();
		}
		return false;
	}

	// 보이는 가지만 내려간다 ― 먼저 만나는 제목(바깥 창 자신의 것)이 그 창의 제목 줄
	UPanelHeaderWidget* FindVisibleHeader(UWidget* Widget, int32 Depth)
	{
		if (!Widget || Depth > 64 || !Widget->IsVisible() || Widget->GetRenderOpacity() <= 0.01f)
		{
			return nullptr;
		}
		if (UPanelHeaderWidget* Header = Cast<UPanelHeaderWidget>(Widget))
		{
			return Header;
		}
		if (UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Widget))
		{
			return FindVisibleHeader(Switcher->GetActiveWidget(), Depth + 1);
		}
		if (UUserWidget* User = Cast<UUserWidget>(Widget))
		{
			return FindVisibleHeader(User->GetRootWidget(), Depth + 1);
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				if (UPanelHeaderWidget* Found = FindVisibleHeader(Panel->GetChildAt(Index), Depth + 1))
				{
					return Found;
				}
			}
		}
		return nullptr;
	}
}

void UNotificationContainerWidget::AddNotification(const FText& Message, float Duration, FLinearColor TextColor, UTexture2D* Icon)
{
	AddNotificationInternal(Message, Icon, Duration, TextColor, EWidgetType::NotificationElement);
}

void UNotificationContainerWidget::AddIconNotification(
	const FText& Message,
	UTexture2D* Icon,
	float Duration,
	FLinearColor TextColor)
{
	AddNotificationInternal(Message, Icon, Duration, TextColor, EWidgetType::FundsToast);
}

void UNotificationContainerWidget::AddNotificationInternal(
	const FText& Message,
	UTexture2D* Icon,
	float Duration,
	FLinearColor TextColor,
	EWidgetType WidgetType)
{
	if (!VBox_Notifications)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();

	// 직전 알림과 같은 문구면 그 엘리먼트의 표시 시간만 되돌려 스택이 쌓이는 것을 막는다
	UNotificationElementWidget* LastWidget = LastNotificationWidget.Get();
	if (IsValid(LastWidget) && ActiveNotifications.Contains(LastWidget)
		&& LastNotificationMessage.EqualTo(Message)
		&& LastNotificationWidgetType == WidgetType
		&& LastNotificationIcon.Get() == Icon
		&& (Now - LastNotificationTime) < DuplicateNotificationWindow)
	{
		LastNotificationTime = Now;
		LastWidget->RefreshDisplay(Duration, TextColor);
		return;
	}

	// TableManager에서 NotificationElement 클래스 가져오기
	UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("NotificationContainerWidget: TableManagerSubsystem not found!"));
		return;
	}

	TSubclassOf<UUserWidget> ElementClass = TableMgr->GetWidgetClass(WidgetType);
	if (!ElementClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("NotificationContainerWidget: Widget type %d not found in DataTable!"),
			static_cast<int32>(WidgetType));
		return;
	}

	// 새 알림 위젯 생성
	UNotificationElementWidget* NewNotification = CreateWidget<UNotificationElementWidget>(this, ElementClass);
	if (!NewNotification)
	{
		UE_LOG(LogTemp, Warning, TEXT("NotificationContainerWidget: Failed to create notification widget!"));
		return;
	}

	// 종료 콜백 바인딩
	NewNotification->OnNotificationFinished.BindUObject(this, &UNotificationContainerWidget::OnNotificationFinished);

	// 새 줄을 넣기 전에 정한다 ― 이미 떠 있는 알림이 있는지로 옮긴 줄을 유지할지 판단한다
	RefreshLane();

	// VBox 상단(인덱스 0)에 삽입하여 새 알림이 위에 표시되도록
	TArray<UWidget*> ExistingChildren;
	for (int32 i = 0; i < VBox_Notifications->GetChildrenCount(); i++)
	{
		ExistingChildren.Add(VBox_Notifications->GetChildAt(i));
	}
	VBox_Notifications->ClearChildren();
	VBox_Notifications->AddChild(NewNotification);
	for (UWidget* Child : ExistingChildren)
	{
		VBox_Notifications->AddChild(Child);
	}

	// 슬롯 설정 (간격 적용)
	if (UVerticalBoxSlot* VBoxSlot = Cast<UVerticalBoxSlot>(NewNotification->Slot))
	{
		VBoxSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, NotificationSpacing));
	}

	// 활성 알림 목록에 추가 (맨 앞에 추가하여 순서 유지)
	ActiveNotifications.Insert(NewNotification, 0);

	// 최대 개수 초과 시 오래된 알림 제거
	RemoveOldestNotifications();

	// 기준은 위젯 타입이 아니라 아이콘 유무 — NotificationElement 도 아이콘을 받는다
	if (Icon)
	{
		NewNotification->ShowIconMessage(Message, Icon, Duration, TextColor);
	}
	else
	{
		NewNotification->ShowMessage(Message, Duration, TextColor);
	}

	LastNotificationMessage = Message;
	LastNotificationTime = Now;
	LastNotificationWidget = NewNotification;
	LastNotificationWidgetType = WidgetType;
	LastNotificationIcon = Icon;

	StartLaneWatch();
}

void UNotificationContainerWidget::ClearAllNotifications()
{
	// 모든 활성 알림에 대해 ForceHide 호출
	for (UNotificationElementWidget* Notification : ActiveNotifications)
	{
		if (Notification && Notification->IsValidLowLevel())
		{
			Notification->OnNotificationFinished.Unbind();
			Notification->ForceHide();
			Notification->RemoveFromParent();
		}
	}

	ActiveNotifications.Empty();
	LastNotificationMessage = FText::GetEmpty();
	LastNotificationTime = 0.0;
	LastNotificationWidget = nullptr;
	LastNotificationWidgetType = EWidgetType::None;
	LastNotificationIcon = nullptr;

	StopLaneWatch();
	bLaneOnWindow = false;
}

void UNotificationContainerWidget::ShowGuideNotification(const FText& Message, FLinearColor TextColor)
{
	if (!VBox_Notifications)
	{
		return;
	}

	// 같은 문구 재호출 = 유지 (폴링 리프레시가 매번 슬라이드-인을 재생하지 않도록)
	if (GuideNotification && GuideMessageCache.EqualTo(Message))
	{
		return;
	}

	if (!GuideNotification)
	{
		UTableManagerSubsystem* TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
		TSubclassOf<UUserWidget> ElementClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::NotificationElement) : nullptr;
		if (!ElementClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("NotificationContainerWidget: NotificationElement 클래스 없음 — 가이드 알림 생략"));
			return;
		}

		GuideNotification = CreateWidget<UNotificationElementWidget>(this, ElementClass);
		if (!GuideNotification)
		{
			return;
		}
		GuideNotification->OnNotificationFinished.BindUObject(this, &UNotificationContainerWidget::OnGuideNotificationFinished);

		VBox_Notifications->AddChild(GuideNotification);
		if (UVerticalBoxSlot* VBoxSlot = Cast<UVerticalBoxSlot>(GuideNotification->Slot))
		{
			VBoxSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, NotificationSpacing));
		}
	}

	GuideMessageCache = Message;
	// 사실상 무한 지속 — ClearGuideNotification 의 ForceHide 가 닫을 때까지 유지
	GuideNotification->ShowMessage(Message, 1.0e9f, TextColor);
}

void UNotificationContainerWidget::ClearGuideNotification()
{
	GuideMessageCache = FText::GetEmpty();
	if (GuideNotification)
	{
		// HidingOut 애니 후 OnGuideNotificationFinished 에서 제거/정리
		GuideNotification->ForceHide();
	}
}

void UNotificationContainerWidget::OnGuideNotificationFinished(UNotificationElementWidget* FinishedWidget)
{
	if (FinishedWidget)
	{
		FinishedWidget->OnNotificationFinished.Unbind();
		FinishedWidget->RemoveFromParent();
	}
	if (GuideNotification == FinishedWidget)
	{
		GuideNotification = nullptr;
		GuideMessageCache = FText::GetEmpty();
	}
}

void UNotificationContainerWidget::OnNotificationFinished(UNotificationElementWidget* FinishedWidget)
{
	if (!FinishedWidget)
	{
		return;
	}

	// 델리게이트 언바인딩
	FinishedWidget->OnNotificationFinished.Unbind();

	// 활성 목록에서 제거
	ActiveNotifications.Remove(FinishedWidget);

	// 이 엘리먼트가 dedup 기준이었다면 문구도 함께 비워야 다음 같은 문구가 새 알림으로 뜬다
	if (LastNotificationWidget.Get() == FinishedWidget)
	{
		LastNotificationWidget = nullptr;
		LastNotificationMessage = FText::GetEmpty();
		LastNotificationWidgetType = EWidgetType::None;
		LastNotificationIcon = nullptr;
	}

	// 위젯 제거
	FinishedWidget->RemoveFromParent();
}

void UNotificationContainerWidget::RemoveOldestNotifications()
{
	// 최대 개수를 초과하는 경우 오래된 알림부터 제거
	while (ActiveNotifications.Num() > MaxVisibleNotifications)
	{
		// 가장 오래된 알림은 배열의 마지막 (가장 먼저 추가된 것)
		int32 LastIndex = ActiveNotifications.Num() - 1;
		UNotificationElementWidget* OldestNotification = ActiveNotifications[LastIndex];

		if (OldestNotification && OldestNotification->IsValidLowLevel())
		{
			// 콜백 언바인딩 후 강제 숨기기
			OldestNotification->OnNotificationFinished.Unbind();
			OldestNotification->ForceHide();

			// 배열에서 제거 (ForceHide 후 RemoveFromParent는 해당 위젯 내부에서 처리됨)
			// 하지만 이 경우 콜백이 언바인딩되었으므로 여기서 직접 제거
			OldestNotification->RemoveFromParent();
		}

		ActiveNotifications.RemoveAt(LastIndex);
	}
}

void UNotificationContainerWidget::RefreshLane()
{
	UCanvasPanelSlot* LaneSlot = VBox_Notifications ? Cast<UCanvasPanelSlot>(VBox_Notifications->Slot) : nullptr;
	if (!LaneSlot)
	{
		return;
	}
	if (!bAuthoredLaneCached)
	{
		AuthoredLane = LaneSlot->GetLayout();
		bAuthoredLaneCached = true;
	}

	FAnchorData Target;
	if (ComputeWindowLane(Target))
	{
		bLaneOnWindow = true;
	}
	else if (bLaneOnWindow && ActiveNotifications.Num() > 0)
	{
		return;
	}
	else
	{
		bLaneOnWindow = false;
		Target = AuthoredLane;
	}

	const FAnchorData Current = LaneSlot->GetLayout();
	const bool bSameFrame = Current.Anchors.Minimum.Equals(Target.Anchors.Minimum)
		&& Current.Anchors.Maximum.Equals(Target.Anchors.Maximum)
		&& Current.Alignment.Equals(Target.Alignment);
	if (bSameFrame
		&& FMath::Abs(Current.Offsets.Left - Target.Offsets.Left) < LaneMoveThreshold
		&& FMath::Abs(Current.Offsets.Top - Target.Offsets.Top) < LaneMoveThreshold)
	{
		return;
	}
	LaneSlot->SetLayout(Target);
}

bool UNotificationContainerWidget::ComputeWindowLane(FAnchorData& OutLane)
{
	UWidget* Root = GetRootWidget();
	UPanelHeaderWidget* Header = Root ? FindWindowHeader() : nullptr;
	if (!Header)
	{
		return false;
	}

	const FGeometry& CanvasGeo = Root->GetCachedGeometry();
	const FGeometry& HeaderGeo = Header->GetCachedGeometry();
	const FVector2D CanvasSize = CanvasGeo.GetLocalSize();
	const FVector2D HeaderSize = HeaderGeo.GetLocalSize();
	// 방금 열려 아직 한 번도 그려지지 않은 창은 다음 확인 때 맞춘다
	if (CanvasSize.X < 1.0 || CanvasSize.Y < 1.0 || HeaderSize.X < 1.0 || HeaderSize.Y < 1.0)
	{
		return false;
	}

	const FVector2D HeaderMin = CanvasGeo.AbsoluteToLocal(HeaderGeo.LocalToAbsolute(FVector2D::ZeroVector));
	const FVector2D HeaderMax = CanvasGeo.AbsoluteToLocal(HeaderGeo.LocalToAbsolute(HeaderSize));
	const double ScreenCenterX = CanvasSize.X * 0.5;

	FVector2D LaneTop;
	if (HeaderMin.X < ScreenCenterX && HeaderMax.X > ScreenCenterX)
	{
		// 가운데 창은 제목 줄에 겹친다 ― 창 이름은 이미 아는 정보라 본문 첫 줄보다 가려도 되는 자리
		LaneTop.X = (HeaderMin.X + HeaderMax.X) * 0.5;
		LaneTop.Y = (HeaderMin.Y + HeaderMax.Y) * 0.5 - GetToastHeight() * 0.5;
	}
	else
	{
		// 한쪽을 차지한 창은 제목 줄이 재화 바 높이라 재화 바 바로 아래로 내린다 ― 가로는 창 끝을 덮더라도 화면 가운데(잠깐 떴다 사라지는 알림이라 자리 일관성이 우선)
		LaneTop.X = ScreenCenterX;
		LaneTop.Y = SideLaneTop;
	}

	// 긴 문구가 화면 밖으로 잘리지 않게 묶음 폭만큼 안으로 당긴다(막 넣은 첫 틱은 폭을 몰라 다음 확인 때 맞춘다)
	const double HalfWidth = VBox_Notifications->GetDesiredSize().X * 0.5;
	if (HalfWidth > 1.0 && HalfWidth * 2.0 < CanvasSize.X)
	{
		LaneTop.X = FMath::Clamp(LaneTop.X, HalfWidth, CanvasSize.X - HalfWidth);
	}

	OutLane = AuthoredLane;
	OutLane.Anchors = FAnchors(0.0f, 0.0f);
	OutLane.Alignment = FVector2D(0.5, 0.0);
	OutLane.Offsets.Left = static_cast<float>(LaneTop.X);
	OutLane.Offsets.Top = static_cast<float>(FMath::Max(0.0, LaneTop.Y));
	return true;
}

UPanelHeaderWidget* UNotificationContainerWidget::FindWindowHeader()
{
	UGameInstance* GI = GetGameInstance();
	const UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* RootUI = UIMgr ? UIMgr->GetUIBase() : nullptr;
	UWidget* const Prompt = RootUI ? RootUI->GetActivePromptWidget() : nullptr;
	UWidget* const Sheet = RootUI && RootUI->GetBottomStackCount() > 1 ? RootUI->GetActiveBottomWidget() : nullptr;
	const double Now = FPlatformTime::Seconds();

	// 화면 위젯·가운데 창·아래 시트가 그대로이고 찾아 둔 제목이 그 창 안에서 계속 보이면 맨 위 창도 그대로다
	if (UPanelHeaderWidget* Cached = CachedHeader.Get())
	{
		if (CachedHeaderVersion == ViewportWidgetsVersion
			&& CachedHeaderPrompt.Get() == Prompt && CachedHeaderSheet.Get() == Sheet
			&& Now - CachedHeaderTime < HeaderRecheckSeconds
			&& IsShownWithin(Cached, CachedHeaderWindow.Get()))
		{
			return Cached;
		}
	}

	UWidget* Window = nullptr;
	UPanelHeaderWidget* Header = FindWindowHeaderUncached(RootUI, Window);
	// 못 찾은 결과는 담지 않는다 ― 막 열린 창은 등장 애니로 제목이 투명했다가 다음 확인 때 보인다
	CachedHeader = Header;
	CachedHeaderWindow = Header ? Window : nullptr;
	CachedHeaderPrompt = Prompt;
	CachedHeaderSheet = Sheet;
	CachedHeaderVersion = ViewportWidgetsVersion;
	CachedHeaderTime = Now;
	return Header;
}

UPanelHeaderWidget* UNotificationContainerWidget::FindWindowHeaderUncached(UUIBase* RootUI, UWidget*& OutWindow)
{
	OutWindow = nullptr;
	UWorld* MyWorld = GetWorld();

	// 맨 위 창 고르기는 CGBackNav::FindTopWindow 와 같은 순서 ― 단 이 알림보다 위에 그려지는 창(확인 창 등)은 비켜도 못 덮으므로 뺀다
	if (UGameViewportSubsystem* ViewportSubsystem = MyWorld ? UGameViewportSubsystem::Get(MyWorld) : nullptr)
	{
		if (OverlayCandidatesVersion != ViewportWidgetsVersion)
		{
			OverlayCandidatesVersion = ViewportWidgetsVersion;
			OverlayCandidates.Reset();
			TArray<UUserWidget*> TopLevel;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, TopLevel, UUserWidget::StaticClass(), true);
			for (UUserWidget* Candidate : TopLevel)
			{
				if (Candidate && Candidate != this)
				{
					OverlayCandidates.Add(Candidate);
				}
			}
		}

		const int32 MyZ = ViewportSubsystem->IsWidgetAdded(this) ? ViewportSubsystem->GetWidgetSlot(this).ZOrder : MAX_int32;
		UUserWidget* TopOverlay = nullptr;
		int32 TopZ = 0;
		for (const TWeakObjectPtr<UUserWidget>& WeakCandidate : OverlayCandidates)
		{
			UUserWidget* Candidate = WeakCandidate.Get();
			if (!Candidate || Candidate == RootUI || !ViewportSubsystem->IsWidgetAdded(Candidate))
			{
				continue;
			}
			const int32 Z = ViewportSubsystem->GetWidgetSlot(Candidate).ZOrder;
			if (Z >= MyZ || (TopOverlay && Z < TopZ) || !CGBackNav::FindDismissControl(*Candidate))
			{
				continue;
			}
			TopOverlay = Candidate;
			TopZ = Z;
		}
		if (TopOverlay)
		{
			OutWindow = TopOverlay;
			return FindVisibleHeader(TopOverlay, 0);
		}
	}

	if (!RootUI)
	{
		return nullptr;
	}
	if (UCommonActivatableWidget* Prompt = RootUI->GetActivePromptWidget())
	{
		OutWindow = Prompt;
		return FindVisibleHeader(Prompt, 0);
	}
	// 아래 스택 맨 밑은 기본 도크 ― 그 위에 쌓인 시트만 창이다
	UCommonActivatableWidget* Sheet = RootUI->GetBottomStackCount() > 1 ? RootUI->GetActiveBottomWidget() : nullptr;
	OutWindow = Sheet;
	return Sheet ? FindVisibleHeader(Sheet, 0) : nullptr;
}

float UNotificationContainerWidget::GetToastHeight() const
{
	const UWidget* Newest = VBox_Notifications && VBox_Notifications->GetChildrenCount() > 0 ? VBox_Notifications->GetChildAt(0) : nullptr;
	const float Measured = Newest ? static_cast<float>(Newest->GetDesiredSize().Y) : 0.0f;
	return Measured > 1.0f ? Measured : LaneBandHeight;
}

void UNotificationContainerWidget::StartLaneWatch()
{
	UWorld* MyWorld = GetWorld();
	if (!MyWorld || MyWorld->GetTimerManager().IsTimerActive(LaneWatchTimer))
	{
		return;
	}
	// 첫 확인은 바로 다음 틱 ― 방금 만든 컨테이너·방금 열린 창은 아직 배치 전이라 위치를 못 잰다
	MyWorld->GetTimerManager().SetTimer(LaneWatchTimer, this, &UNotificationContainerWidget::HandleLaneWatch,
		FMath::Max(0.05f, LaneRefreshInterval), true, 0.0f);
}

void UNotificationContainerWidget::StopLaneWatch()
{
	if (UWorld* MyWorld = GetWorld())
	{
		MyWorld->GetTimerManager().ClearTimer(LaneWatchTimer);
	}
}

void UNotificationContainerWidget::HandleLaneWatch()
{
	if (ActiveNotifications.Num() == 0)
	{
		StopLaneWatch();
		bLaneOnWindow = false;
		return;
	}
	RefreshLane();
}
