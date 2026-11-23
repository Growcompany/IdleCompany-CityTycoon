// 알림 줄 실기 검증 ― 격리 -game 에서 진짜 창을 열고 알림을 띄워, 옆 창이 있어도 알림이 화면 가운데에 뜨는지 잰다.
// 실행: Tools/OverseasDiorama/verify_overseas_game.ps1 -Tests 'CGR.Notification.LaneLive'
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/Element/Notifications/NotificationContainerWidget.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "UI/UIBase.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Enum/NotificationType.h"
#include "Enum/WidgetType.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/PanelWidget.h"
#include "Components/WidgetSwitcher.h"
#include "CommonActivatableWidget.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace CGRNotificationLaneLive
{
	struct FLaneTestBox
	{
		double L = 0.0;
		double R = 0.0;
		double T = 0.0;
		double B = 0.0;
		bool bValid = false;
	};

	static FLaneTestBox ToCanvasBox(const FGeometry& CanvasGeo, const FGeometry& WidgetGeo)
	{
		const FVector2D LocalSize = WidgetGeo.GetLocalSize();
		const FVector2D BoxMin = CanvasGeo.AbsoluteToLocal(WidgetGeo.LocalToAbsolute(FVector2D::ZeroVector));
		const FVector2D BoxMax = CanvasGeo.AbsoluteToLocal(WidgetGeo.LocalToAbsolute(LocalSize));
		return { BoxMin.X, BoxMax.X, BoxMin.Y, BoxMax.Y, LocalSize.X > 1.0 && LocalSize.Y > 1.0 };
	}

	// 컨테이너가 고르는 것과 같은 규칙 ― 보이는 가지만 내려가 처음 만나는 제목 줄
	static UPanelHeaderWidget* FindLaneTestHeader(UWidget* Widget, int32 Depth)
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
			return FindLaneTestHeader(Switcher->GetActiveWidget(), Depth + 1);
		}
		if (UUserWidget* User = Cast<UUserWidget>(Widget))
		{
			return FindLaneTestHeader(User->GetRootWidget(), Depth + 1);
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				if (UPanelHeaderWidget* Found = FindLaneTestHeader(Panel->GetChildAt(Index), Depth + 1))
				{
					return Found;
				}
			}
		}
		return nullptr;
	}

	static UWorld* FindLaneTestWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (EWorldType::Type Wanted : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == Wanted && Context.World() && Context.World()->GetGameInstance())
				{
					return Context.World();
				}
			}
		}
		return nullptr;
	}

	static FString LaneShotDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("NotificationLaneLive"));
	}

	struct FLaneScene
	{
		EWidgetType WindowType = EWidgetType::None;
		bool bPrompt = false;
		const TCHAR* Label = TEXT("");
		const TCHAR* Message = TEXT("");
	};

	class FLaneScenesCommand final : public IAutomationLatentCommand
	{
	public:
		FLaneScenesCommand(FAutomationTestBase* InTest, UWorld* InWorld, UUIBase* InUIBase, TArray<FLaneScene> InScenes)
			: Test(InTest), World(InWorld), UIBase(InUIBase), Scenes(MoveTemp(InScenes))
		{
			PhaseStartedAt = FPlatformTime::Seconds();
		}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			const double Elapsed = Now - PhaseStartedAt;
			UUIBase* Base = UIBase.Get();
			UGameInstance* GI = World.IsValid() ? World->GetGameInstance() : nullptr;
			UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
			UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
			if (!Base || !UIManager || !Tables)
			{
				Test->AddError(TEXT("시험 중 월드·UIBase 가 사라졌습니다"));
				return true;
			}
			if (SceneIndex >= Scenes.Num())
			{
				return true;
			}
			const FLaneScene& Scene = Scenes[SceneIndex];

			switch (Phase)
			{
			case EPhase::Open:
			{
				if (Base->GetPromptStackCount() > 0)
				{
					Test->AddError(FString::Printf(TEXT("[%s] 시작 전 프롬프트 창이 %d개 열려 있습니다"), Scene.Label, Base->GetPromptStackCount()));
					return true;
				}
				BottomCountBefore = Base->GetBottomStackCount();
				const TSubclassOf<UUserWidget> WindowClass = Tables->GetWidgetClass(Scene.WindowType);
				UCommonActivatableWidget* Opened = WindowClass
					? (Scene.bPrompt ? Base->PushPromptClass(WindowClass.Get()) : Base->PushBottomClass(WindowClass.Get()))
					: nullptr;
				if (!Opened)
				{
					Test->AddError(FString::Printf(TEXT("[%s] 창을 열지 못했습니다"), Scene.Label));
					return true;
				}
				Window = Opened;
				Advance(EPhase::ShowToast, Now);
				return false;
			}
			case EPhase::ShowToast:
				// 창 등장 애니가 끝나 제목 줄이 제자리에 온 뒤 띄운다
				if (Elapsed < 0.8)
				{
					return false;
				}
				UIManager->ShowNotification(FText::FromString(Scene.Message), 10.0f, ENotificationType::Normal, false);
				Advance(EPhase::Measure, Now);
				return false;
			case EPhase::Measure:
				// 줄 재검토 주기(0.15초)·알림 등장 애니를 넉넉히 넘긴다
				if (Elapsed < 1.5)
				{
					return false;
				}
				Measure(Scene);
				ShotPath = LaneShotDir() / FString::Printf(TEXT("lane_%s.png"), Scene.Label);
				IFileManager::Get().Delete(*ShotPath, false, true, true);
				FScreenshotRequest::RequestScreenshot(ShotPath, true, false);
				Advance(EPhase::WaitShot, Now);
				return false;
			case EPhase::WaitShot:
				if (Elapsed < 8.0 && (FScreenshotRequest::IsScreenshotRequested() || IFileManager::Get().FileSize(*ShotPath) <= 0))
				{
					return false;
				}
				Test->TestTrue(FString::Printf(TEXT("[%s] 캡처 저장"), Scene.Label), IFileManager::Get().FileSize(*ShotPath) > 0);
				Test->AddInfo(FString::Printf(TEXT("[%s] 캡처 = %s"), Scene.Label, *ShotPath));
				if (UNotificationContainerWidget* Container = FindContainer())
				{
					Container->ClearAllNotifications();
				}
				if (UCommonActivatableWidget* Opened = Window.Get())
				{
					Opened->DeactivateWidget();
				}
				Advance(EPhase::Close, Now);
				return false;
			case EPhase::Close:
				if (Elapsed < 0.6)
				{
					return false;
				}
				if (Base->GetPromptStackCount() > 0 || Base->GetBottomStackCount() > BottomCountBefore)
				{
					if (Elapsed < 3.0)
					{
						return false;
					}
					Test->AddError(FString::Printf(TEXT("[%s] 창이 닫히지 않았습니다"), Scene.Label));
					return true;
				}
				++SceneIndex;
				Advance(EPhase::Open, Now);
				return SceneIndex >= Scenes.Num();
			}
			return true;
		}

	private:
		enum class EPhase : uint8 { Open, ShowToast, Measure, WaitShot, Close };

		void Advance(EPhase Next, double Now)
		{
			Phase = Next;
			PhaseStartedAt = Now;
		}

		UNotificationContainerWidget* FindContainer() const
		{
			TArray<UUserWidget*> Found;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World.Get(), Found, UNotificationContainerWidget::StaticClass(), true);
			return Found.Num() > 0 ? Cast<UNotificationContainerWidget>(Found[0]) : nullptr;
		}

		void Measure(const FLaneScene& Scene)
		{
			UNotificationContainerWidget* Container = FindContainer();
			UWidget* CanvasRoot = Container ? Container->GetRootWidget() : nullptr;
			UWidget* LaneBox = Container ? Container->GetWidgetFromName(TEXT("VBox_Notifications")) : nullptr;
			UPanelHeaderWidget* Header = FindLaneTestHeader(Window.Get(), 0);
			if (!CanvasRoot || !LaneBox || !Header)
			{
				Test->AddError(FString::Printf(TEXT("[%s] 잴 대상 없음 ― 컨테이너 %d, 알림 묶음 %d, 창 제목 줄 %d"),
					Scene.Label, CanvasRoot != nullptr, LaneBox != nullptr, Header != nullptr));
				return;
			}

			const FGeometry& CanvasGeo = CanvasRoot->GetCachedGeometry();
			const double CanvasW = CanvasGeo.GetLocalSize().X;
			const double ScreenMid = CanvasW * 0.5;
			const FLaneTestBox Toast = ToCanvasBox(CanvasGeo, LaneBox->GetCachedGeometry());
			const FLaneTestBox Title = ToCanvasBox(CanvasGeo, Header->GetCachedGeometry());
			const double ToastMid = (Toast.L + Toast.R) * 0.5;
			const bool bMidWindow = Title.L < ScreenMid && Title.R > ScreenMid;

			Test->AddInfo(FString::Printf(TEXT("[%s] 화면 폭 %.0f · 창 제목 줄 %.0f~%.0f(%s) · 알림 %.0f~%.0f 위 %.0f · 알림 가운데 %.0f / 화면 가운데 %.0f"),
				Scene.Label, CanvasW, Title.L, Title.R, bMidWindow ? TEXT("가운데 창") : TEXT("옆 창"), Toast.L, Toast.R, Toast.T, ToastMid, ScreenMid));
			if (!Toast.bValid || !Title.bValid || CanvasW < 1.0)
			{
				Test->AddError(FString::Printf(TEXT("[%s] 배치 전이라 크기가 0 입니다"), Scene.Label));
				return;
			}

			if (bMidWindow)
			{
				Test->TestNearlyEqual(FString::Printf(TEXT("[%s] 가운데 창은 제목 줄 가운데에 겹침"), Scene.Label),
					ToastMid, (Title.L + Title.R) * 0.5, 2.0);
				return;
			}

			Test->TestNearlyEqual(FString::Printf(TEXT("[%s] 옆 창이 열려 있어도 알림은 화면 가운데"), Scene.Label),
				ToastMid, ScreenMid, 2.0);
		}

		FAutomationTestBase* Test = nullptr;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<UUIBase> UIBase;
		TArray<FLaneScene> Scenes;
		TWeakObjectPtr<UCommonActivatableWidget> Window;
		FString ShotPath;
		int32 SceneIndex = 0;
		int32 BottomCountBefore = 0;
		EPhase Phase = EPhase::Open;
		double PhaseStartedAt = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNotificationLaneLiveTest, "CGR.Notification.LaneLive",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNotificationLaneLiveTest::RunTest(const FString& Parameters)
{
	using namespace CGRNotificationLaneLive;
	UWorld* PlayWorld = FindLaneTestWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !UIBase)
	{
		AddError(TEXT("실제 뷰포트와 UIBase 가 있는 -game 세션이 필요합니다."));
		return false;
	}

	TArray<FLaneScene> Scenes;
	Scenes.Add({ EWidgetType::FactoryPanel, false, TEXT("factory"), TEXT("알림 줄 시험 ― 공장 창이 열려 있어도 가운데에 뜹니다") });
	Scenes.Add({ EWidgetType::MenuPanel, true, TEXT("menu"), TEXT("알림 줄 시험 ― 메뉴 창이 열려 있어도 가운데에 뜹니다") });
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FLaneScenesCommand>(this, PlayWorld, UIBase, MoveTemp(Scenes)));
	return true;
}

#endif
