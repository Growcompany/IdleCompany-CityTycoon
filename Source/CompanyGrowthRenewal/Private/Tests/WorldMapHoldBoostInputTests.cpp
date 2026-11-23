#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/Panel/WorldMapPanelWidget.h"
#include "UI/Panel/BuildOpenWidget.h"
#include "UI/Element/Trade/CountryNameWidget.h"
#include "Manager/MineManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Utils/OverseasHoldBoostRules.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Manager/SaveLoadManager.h"
#include "Data/GameSaveData.h"
#include "Misc/CommandLine.h"
#include "Utils/CF1CaptureSavePolicy.h"
#include "Misc/Paths.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Input/Events.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Components/Image.h"
#include "Widgets/SWindow.h"
#include "UnrealClient.h"
#include "HAL/FileManager.h"

namespace CGRWorldMapHoldInput
{
	static FString HoldCapturePath(const TCHAR* FileName)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("WorldMapHold") / FileName);
	}

	static void RequestHoldViewport(const TCHAR* FileName)
	{
		const FString Directory = FPaths::GetPath(HoldCapturePath(FileName));
		IFileManager::Get().MakeDirectory(*Directory, true);
		FScreenshotRequest::RequestScreenshot(HoldCapturePath(FileName), true, false);
	}

	static bool IsHoldViewportSaved(const TCHAR* FileName)
	{
		return !FScreenshotRequest::IsScreenshotRequested() && IFileManager::Get().FileSize(*HoldCapturePath(FileName)) > 0;
	}

	static UWorld* FindPlayWorld()
	{
		if (!GEngine) { return nullptr; }
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) &&
				Context.World() && Context.World()->GetGameInstance())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	static TSharedPtr<FGenericWindow> GetNativeWindow(UWorld* World)
	{
		UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
		if (!Viewport) { return TSharedPtr<FGenericWindow>(); }
		const TSharedPtr<SWindow> Window = Viewport->GetWindow();
		return Window.IsValid() ? Window->GetNativeWindow() : TSharedPtr<FGenericWindow>();
	}

	static bool HasRunningLine(UGameInstance* GI, ECountryType Country)
	{
		const UMineManager* Mines = GI->GetSubsystem<UMineManager>();
		const UWorldFactoryManager* Factories = GI->GetSubsystem<UWorldFactoryManager>();
		if (Mines)
		{
			for (const FMineLineState& Line : Mines->GetMineLines(Country))
			{
				FMineIntakeState Intake;
				if (Mines->GetIntakeState(Country, Line.Resource, Intake) && !Intake.bFull && Intake.RatePerMinute > 0.0f)
				{
					return true;
				}
			}
		}
		if (Factories)
		{
			for (const FWorldFactoryLineState& Line : Factories->GetActiveLines(Country))
			{
				FWorldFactoryLineState Live;
				if (Factories->GetLineState(Country, Line.LineId, Live) && !Live.bCompleted && Live.RatePerSecond > 0.0f)
				{
					return true;
				}
			}
		}
		return false;
	}

	class FTouchHoldCommand : public IAutomationLatentCommand
	{
	public:
		FTouchHoldCommand(FAutomationTestBase* InTest, UWorldMapPanelWidget* InPanel,
			UCountryNameWidget* InPin, ECountryType InCountry, UGameInstance* InGI)
			: Test(InTest), Panel(InPanel), Pin(InPin), Country(InCountry), GI(InGI) {}

		virtual bool Update() override
		{
			if (!Panel.IsValid() || !Pin.IsValid() || !GI.IsValid() || !Panel->IsActivated())
			{
				Test->AddError(TEXT("홀드 도중 월드맵이 닫혔습니다."));
				return true;
			}
			FSlateApplication& App = FSlateApplication::Get();
			const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
			const FVector2D At = Pin->GetCachedGeometry().LocalToAbsolute(Pin->GetCachedGeometry().GetLocalSize() * 0.5);
			const double Now = FPlatformTime::Seconds();
			auto BoostIs = [&](float Expected)
			{
				const UMineManager* Mines = GI->GetSubsystem<UMineManager>();
				const UWorldFactoryManager* Factories = GI->GetSubsystem<UWorldFactoryManager>();
				return Mines && Factories && Mines->GetHoldBoostMultiplier(Country) == Expected &&
					Factories->GetHoldBoostMultiplier(Country) == Expected;
			};
			switch (Step)
			{
			case 0:
				if (At.IsNearlyZero() || Pin->GetCachedGeometry().GetLocalSize().IsNearlyZero())
				{
					Test->AddError(TEXT("메달리온의 실제 화면 지오메트리가 없습니다."));
					return true;
				}
				App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, At, At, 1.f, true));
				if (!Pin->IsHoldPointerDown())
				{
					Test->AddError(TEXT("실제 Slate 터치 누름이 메달리온에 도달하지 않았습니다."));
					App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, At, At, 1.f, false));
					return true;
				}
				Start = Now;
				Step = 1;
				return false;
			case 1:
				if (Now - Start < 0.1) { return false; }
				Test->TestTrue(TEXT("짧은 누름 동안 기본 배율"), BoostIs(1.0f));
				Step = 2;
				return false;
			case 2:
				if (Now - Start < OverseasHoldBoost::ActivationDelaySeconds + 0.12) { return false; }
				Test->TestTrue(TEXT("실제 터치 유지 뒤 두 매니저 2배"), BoostIs(OverseasHoldBoost::Multiplier));
				App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, At, At, 1.f, false));
				Test->TestTrue(TEXT("터치 해제 즉시 기본 배율"), BoostIs(1.0f));
				Test->TestFalse(TEXT("홀드 해제로 국가 상세가 열리지 않음"), Panel->IsDrawerOpen());
				Step = 3;
				Start = Now;
				return false;
			case 3:
				if (Now - Start < 0.1) { return false; }
				App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, At, At, 1.f, true));
				App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, At, At, 1.f, false));
				Step = 4;
				Start = Now;
				return false;
			case 4:
				if (!Panel->IsDrawerOpen() && Now - Start < 1.0) { return false; }
				Test->TestTrue(TEXT("짧은 실제 Slate 터치는 기존 상세를 연다"), Panel->IsDrawerOpen());
				if (!Panel->IsDrawerOpen()) { return true; }
				Step = 5;
				Start = Now;
				return false;
			case 5:
			{
				if (Now - Start < 0.65) { return false; }
				UImage* DioramaImage = Cast<UImage>(Panel->GetWidgetFromName(TEXT("DioramaView")));
				if ((!DioramaImage || DioramaImage->GetCachedGeometry().GetLocalSize().IsNearlyZero()) && Now - Start < 2.0)
				{
					return false;
				}
				if (!DioramaImage || DioramaImage->GetCachedGeometry().GetLocalSize().IsNearlyZero())
				{
					Test->AddError(TEXT("열린 상세의 라이브 DioramaView 지오메트리가 없습니다."));
					return true;
				}
				LiveAt = DioramaImage->GetCachedGeometry().LocalToAbsolute(
					DioramaImage->GetCachedGeometry().GetLocalSize() * 0.5);
				RequestHoldViewport(TEXT("detail_normal.png"));
				Step = 9;
				Start = Now;
				return false;
			}
			case 9:
				if (!IsHoldViewportSaved(TEXT("detail_normal.png")))
				{
					if (Now - Start < 10.0) { return false; }
					Test->AddError(TEXT("normal viewport screenshot timed out")); return true;
				}
				App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, LiveAt, LiveAt, 1.f, true));
				Step = 6;
				Start = Now;
				return false;
			case 6:
				if (Now - Start < OverseasHoldBoost::ActivationDelaySeconds + 0.12) { return false; }
				Test->TestTrue(TEXT("상세 라이브 이미지 홀드도 두 매니저 2배"), BoostIs(OverseasHoldBoost::Multiplier));
				RequestHoldViewport(TEXT("detail_held.png"));
				Step = 10;
				Start = Now;
				return false;
			case 10:
				if (!IsHoldViewportSaved(TEXT("detail_held.png")))
				{
					if (Now - Start < 10.0) { return false; }
					Test->AddError(TEXT("held viewport screenshot timed out")); return true;
				}
				App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, LiveAt, LiveAt, 1.f, false));
				Test->TestTrue(TEXT("상세 라이브 이미지 해제 즉시 기본 배율"), BoostIs(1.0f));
				Start = Now;
				Step = 7;
				return false;
			case 7:
				if (Now - Start < 0.1) { return false; }
				App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, LiveAt, LiveAt, 1.f, true));
				Start = Now;
				Step = 8;
				return false;
			case 8:
			{
				if (Now - Start < OverseasHoldBoost::ActivationDelaySeconds + 0.12) { return false; }
				Test->TestTrue(TEXT("live interruption starts from active hold"), BoostIs(OverseasHoldBoost::Multiplier));
				const TSharedPtr<FSlateUser> SlateUser = App.GetUser(User);
				Test->TestTrue(TEXT("live image owns pointer capture"), SlateUser.IsValid() &&
					SlateUser->GetPointerCaptor(Finger) == Panel->GetCachedWidget());
				FCoreDelegates::ApplicationWillDeactivateDelegate.Broadcast();
				Test->TestTrue(TEXT("live interruption immediately clears speed"), BoostIs(1.0f));
				Test->TestTrue(TEXT("live interruption releases its pointer capture"), SlateUser.IsValid() &&
					!SlateUser->GetPointerCaptor(Finger).IsValid());
				App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, LiveAt, LiveAt, 1.f, false));
				if (UCommonActivatableWidget* Drawer = Panel->GetActiveDrawerWidget()) { Drawer->DeactivateWidget(); }
				return true;
			}
			default: return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		TWeakObjectPtr<UWorldMapPanelWidget> Panel;
		TWeakObjectPtr<UCountryNameWidget> Pin;
		ECountryType Country;
		TWeakObjectPtr<UGameInstance> GI;
		int32 Step = 0;
		double Start = 0.0;
		FVector2D LiveAt = FVector2D::ZeroVector;
		static constexpr uint32 Finger = 1;
	};

	class FCancelPathsCommand : public IAutomationLatentCommand
	{
	public:
		FCancelPathsCommand(FAutomationTestBase* InTest, UWorldMapPanelWidget* InPanel,
			UCountryNameWidget* InPin, ECountryType InCountry, UGameInstance* InGI)
			: Test(InTest), Panel(InPanel), Pin(InPin), Country(InCountry), GI(InGI) {}

		virtual bool Update() override
		{
			if (!Panel.IsValid() || !Pin.IsValid() || !GI.IsValid() || !Panel->IsActivated())
			{
				Test->AddError(TEXT("취소 경로 테스트 도중 월드맵이 닫혔습니다."));
				return true;
			}
			FSlateApplication& App = FSlateApplication::Get();
			const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
			const FVector2D At = Pin->GetCachedGeometry().LocalToAbsolute(Pin->GetCachedGeometry().GetLocalSize() * 0.5);
			const double Now = FPlatformTime::Seconds();
			auto TouchDown = [&](uint32 Finger, const FVector2D& Point)
			{
				App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, Point, Point, 1.f, true));
			};
			auto TouchUp = [&](uint32 Finger, const FVector2D& Point)
			{
				App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, Point, Point, 1.f, false));
			};
			auto BoostIs = [&](float Expected)
			{
				const UMineManager* Mines = GI->GetSubsystem<UMineManager>();
				const UWorldFactoryManager* Factories = GI->GetSubsystem<UWorldFactoryManager>();
				return Mines && Factories && Mines->GetHoldBoostMultiplier(Country) == Expected &&
					Factories->GetHoldBoostMultiplier(Country) == Expected;
			};
			auto MouseEvent = [&](const FVector2D& Point, const FVector2D& Previous, bool bPressed, FKey Effect)
			{
				TSet<FKey> Buttons;
				if (bPressed) { Buttons.Add(EKeys::LeftMouseButton); }
				return FPointerEvent(FSlateApplicationBase::CursorUserIndex, FSlateApplicationBase::CursorPointerIndex,
					Point, Previous, Buttons, Effect, 0.f, FModifierKeysState());
			};
			switch (Step)
			{
			case 0:
				TouchDown(FingerA, At);
				if (!Pin->IsHoldPointerDown()) { Test->AddError(TEXT("두 번째 포인터 검증의 첫 터치가 버튼에 도달하지 않았습니다.")); TouchUp(FingerA, At); return true; }
				Start = Now; Step = 1; return false;
			case 1:
				if (Now - Start < 0.36) { return false; }
				Test->TestTrue(TEXT("두 번째 손가락 전 홀드 활성"), BoostIs(OverseasHoldBoost::Multiplier));
				ExtraAt = Panel->GetCachedGeometry().LocalToAbsolute(
					FVector2D(20.0, UWorldMapPanelWidget::MapTopBarHeight + 20.0));
				TouchDown(FingerB, ExtraAt);
				Test->TestTrue(TEXT("추가 터치 즉시 홀드 취소"), BoostIs(1.0f));
				TouchUp(FingerB, ExtraAt);
				TouchUp(FingerA, At);
				Start = Now; Step = 2; return false;
			case 2:
				if (Now - Start < 0.1) { return false; }
				TouchDown(FingerA, At);
				Start = Now; Step = 3; return false;
			case 3:
				if (Now - Start < 0.36) { return false; }
				Test->TestTrue(TEXT("앱 비활성 전 홀드 활성"), BoostIs(OverseasHoldBoost::Multiplier));
				FCoreDelegates::ApplicationWillDeactivateDelegate.Broadcast();
				Test->TestTrue(TEXT("앱 비활성 즉시 홀드 취소"), BoostIs(1.0f));
				TouchUp(FingerA, At);
				Start = Now; Step = 4; return false;
			case 4:
				if (Now - Start < 0.1) { return false; }
				App.SetCursorPos(At);
				App.ProcessMouseMoveEvent(MouseEvent(At, At, false, EKeys::Invalid));
				Start = Now; Step = 11; return false;
			case 11:
				if (Now - Start < 0.1) { return false; }
				App.ProcessMouseButtonDownEvent(GetNativeWindow(Panel->GetWorld()), MouseEvent(At, At, true, EKeys::LeftMouseButton));
				if (!Pin->IsHoldPointerDown()) { Test->AddError(TEXT("실제 Slate 마우스 누름이 버튼에 도달하지 않았습니다.")); return true; }
				Start = Now; Step = 5; return false;
			case 5:
				if (Now - Start < 0.36) { return false; }
				if (!BoostIs(OverseasHoldBoost::Multiplier))
				{
					Test->AddInfo(FString::Printf(TEXT("mouse hold: cursor=%s pin=%s pressed=%d hovered=%d"),
						*App.GetCursorPos().ToString(), *At.ToString(), Pin->IsPressed(), Pin->IsHovered()));
				}
				Test->TestTrue(TEXT("마우스 이동 전 홀드 활성"), BoostIs(OverseasHoldBoost::Multiplier));
				App.ProcessMouseMoveEvent(MouseEvent(At + FVector2D(45.0, 0.0), At, true, EKeys::Invalid));
				Test->TestTrue(TEXT("마우스 드래그 즉시 홀드 취소"), BoostIs(1.0f));
				App.ProcessMouseButtonUpEvent(MouseEvent(At + FVector2D(45.0, 0.0), At, false, EKeys::LeftMouseButton));
				Start = Now; Step = 6; return false;
			case 6:
				if (Now - Start < 0.1) { return false; }
				App.SetCursorPos(At);
				App.ProcessMouseButtonDownEvent(GetNativeWindow(Panel->GetWorld()), MouseEvent(At, At, true, EKeys::LeftMouseButton));
				Start = Now; Step = 7; return false;
			case 7:
				if (Now - Start < 0.36) { return false; }
				Test->TestTrue(TEXT("캡처 상실 전 홀드 활성"), BoostIs(OverseasHoldBoost::Multiplier));
				App.ReleaseAllPointerCapture();
				Start = Now; Step = 8; return false;
			case 8:
				if (Now - Start < 0.08) { return false; }
				Test->TestTrue(TEXT("캡처 상실 뒤 홀드 취소"), BoostIs(1.0f));
				App.ProcessMouseButtonUpEvent(MouseEvent(At, At, false, EKeys::LeftMouseButton));
				Start = Now; Step = 9; return false;
			case 9:
				if (Now - Start < 0.1) { return false; }
				TouchDown(FingerA, At);
				Start = Now; Step = 10; return false;
			default:
				if (Now - Start < 0.36) { return false; }
				Test->TestTrue(TEXT("뒤로가기 전 홀드 활성"), BoostIs(OverseasHoldBoost::Multiplier));
				const bool bBackHandled = Panel->NativeOnHandleBackAction();
				Test->TestTrue(TEXT("월드맵 뒤로가기 처리"), bBackHandled);
				Test->TestTrue(TEXT("뒤로가기/화면 비활성 즉시 홀드 취소"), BoostIs(1.0f));
				if (!bBackHandled) { Panel->DeactivateWidget(); }
				TouchUp(FingerA, At);
				return true;
			}
		}

	private:
		FAutomationTestBase* Test;
		TWeakObjectPtr<UWorldMapPanelWidget> Panel;
		TWeakObjectPtr<UCountryNameWidget> Pin;
		ECountryType Country;
		TWeakObjectPtr<UGameInstance> GI;
		int32 Step = 0;
		double Start = 0.0;
		FVector2D ExtraAt = FVector2D::ZeroVector;
		static constexpr uint32 FingerA = 2;
		static constexpr uint32 FingerB = 3;
	};

	struct FIsolatedFixture
	{
		TWeakObjectPtr<UGameInstance> GI;
		TWeakObjectPtr<USaveGame_GameData> SaveData;
		TMap<ECountryType, FCountryFactoryData> FactoryBackup;
		int32 HQLevelBackup = 1;
		bool bPrepared = false;
		bool bRestored = false;

		bool Prepare(UGameInstance* InGI)
		{
			GI = InGI;
			USaveLoadManager* Save = InGI ? InGI->GetSubsystem<USaveLoadManager>() : nullptr;
			UWorldFactoryManager* Factory = InGI ? InGI->GetSubsystem<UWorldFactoryManager>() : nullptr;
			SaveData = Save ? Save->GetCurrentSaveData() : nullptr;
			if (!Save || !Factory || !SaveData.IsValid()) { return false; }

			Save->SuppressSaving();
			HQLevelBackup = SaveData->GameData.HQLevel;
			Factory->SerializeForSave(FactoryBackup);
			bPrepared = true;
			SaveData->GameData.HQLevel = FMath::Max(HQLevelBackup, WorldMapConstants::WorldMapRequiredHQLevel);
			TMap<ECountryType, FCountryFactoryData> FixtureFactories = FactoryBackup;
			FixtureFactories.Remove(ECountryType::Korea);
			Factory->LoadFromSave(FixtureFactories);
			const TSoftObjectPtr<UTexture2D> NoIcon;
			const int32 LineId = Factory->StartProduction(ECountryType::Korea, ECompanyType::None, 1,
				FText::FromString(TEXT("Hold input fixture")), NoIcon, 0.01f, 9999);
			return LineId > 0;
		}

		void Restore()
		{
			if (!bPrepared || bRestored) { return; }
			bRestored = true;
			if (UGameInstance* Instance = GI.Get())
			{
				if (UWorldFactoryManager* Factory = Instance->GetSubsystem<UWorldFactoryManager>())
				{
					Factory->ClearHoldBoost();
					Factory->LoadFromSave(FactoryBackup);
				}
				if (UMineManager* Mines = Instance->GetSubsystem<UMineManager>()) { Mines->ClearHoldBoost(); }
			}
			if (SaveData.IsValid()) { SaveData->GameData.HQLevel = HQLevelBackup; }
		}
	};

	class FIsolatedCleanupCommand : public IAutomationLatentCommand
	{
	public:
		explicit FIsolatedCleanupCommand(TSharedRef<FIsolatedFixture> InFixture) : Fixture(InFixture) {}
		virtual bool Update() override { Fixture->Restore(); return true; }
	private:
		TSharedRef<FIsolatedFixture> Fixture;
	};

	class FWaitAfterLiveCommand : public IAutomationLatentCommand
	{
	public:
		FWaitAfterLiveCommand(FAutomationTestBase* InTest, TSharedRef<FIsolatedFixture> InFixture,
			UWorldMapPanelWidget* InPanel, UCountryNameWidget* InPin, UGameInstance* InGI)
			: Test(InTest), Fixture(InFixture), Panel(InPanel), Pin(InPin), GI(InGI) {}
		virtual bool Update() override
		{
			if (Start < 0.0) { Start = FPlatformTime::Seconds(); }
			if (Panel.IsValid() && Panel->IsActivated() && !Panel->IsDrawerOpen() && !Panel->IsFocusAnimating())
			{
				FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCancelPathsCommand>(
					Test, Panel.Get(), Pin.Get(), ECountryType::Korea, GI.Get()));
				FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FIsolatedCleanupCommand>(Fixture));
				return true;
			}
			if (FPlatformTime::Seconds() - Start > 5.0)
			{
				Test->AddError(TEXT("라이브 이미지 테스트 뒤 서랍이 닫히지 않아 후속 취소 경로를 실행할 수 없습니다."));
				Fixture->Restore();
				return true;
			}
			return false;
		}
	private:
		FAutomationTestBase* Test;
		TSharedRef<FIsolatedFixture> Fixture;
		TWeakObjectPtr<UWorldMapPanelWidget> Panel;
		TWeakObjectPtr<UCountryNameWidget> Pin;
		TWeakObjectPtr<UGameInstance> GI;
		double Start = -1.0;
	};

	class FIsolatedFlowCommand : public IAutomationLatentCommand
	{
	public:
		FIsolatedFlowCommand(FAutomationTestBase* InTest, UWorld* InWorld,
			TSharedRef<FIsolatedFixture> InFixture)
			: Test(InTest), World(InWorld), Fixture(InFixture) {}
		virtual bool Update() override
		{
			if (!World.IsValid() || !World->GetGameInstance())
			{
				Test->AddError(TEXT("격리 실행 중 게임 월드를 잃었습니다."));
				Fixture->Restore();
				return true;
			}
			if (Start < 0.0) { Start = FPlatformTime::Seconds(); }
			UGameInstance* GI = World->GetGameInstance();
			TArray<UUserWidget*> Found;
			if (Phase == 0)
			{
				UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World.Get(), Found, UBuildOpenWidget::StaticClass(), false);
				for (UUserWidget* Widget : Found)
				{
					UBuildOpenWidget* Dock = Cast<UBuildOpenWidget>(Widget);
					UWidget* Button = Dock ? Dock->GetWorldMapButtonWidget() : nullptr;
					if (!Dock || !Dock->IsActivated() || !Button || Button->GetCachedGeometry().GetLocalSize().IsNearlyZero()) { continue; }
					if (!Fixture->Prepare(GI))
					{
						Test->AddError(TEXT("저장 차단/한국 공장 가동 fixture 준비에 실패했습니다."));
						Fixture->Restore();
						return true;
					}
					const FVector2D At = Button->GetCachedGeometry().LocalToAbsolute(Button->GetCachedGeometry().GetLocalSize() * 0.5);
					FSlateApplication& App = FSlateApplication::Get();
					const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
					App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, 7, At, At, 1.f, true));
					App.ProcessTouchEndedEvent(FPointerEvent(User, 7, At, At, 1.f, false));
					Phase = 1;
					Start = FPlatformTime::Seconds();
					return false;
				}
			}
			else
			{
				UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World.Get(), Found, UWorldMapPanelWidget::StaticClass(), false);
				for (UUserWidget* Widget : Found)
				{
					UWorldMapPanelWidget* Panel = Cast<UWorldMapPanelWidget>(Widget);
					UCountryNameWidget* Pin = Panel ? Panel->GetMedallions().FindRef(ECountryType::Korea) : nullptr;
					if (!Panel || !Panel->IsActivated() || !Pin || !Pin->IsHoldEligible() ||
						Pin->GetCachedGeometry().GetLocalSize().IsNearlyZero()) { continue; }
					FAutomationTestFramework::Get().EnqueueLatentCommand(
						MakeShared<FTouchHoldCommand>(Test, Panel, Pin, ECountryType::Korea, GI));
					FAutomationTestFramework::Get().EnqueueLatentCommand(
						MakeShared<FWaitAfterLiveCommand>(Test, Fixture, Panel, Pin, GI));
					return true;
				}
			}
			if (FPlatformTime::Seconds() - Start > 8.0)
			{
				Test->AddError(Phase == 0 ? TEXT("실제 하단 BuildOpen 월드맵 버튼을 찾지 못했습니다.")
					: TEXT("실제 Slate 도크 터치 뒤 월드맵/한국 가동 핀이 열리지 않았습니다."));
				Fixture->Restore();
				return true;
			}
			return false;
		}
	private:
		FAutomationTestBase* Test;
		TWeakObjectPtr<UWorld> World;
		TSharedRef<FIsolatedFixture> Fixture;
		int32 Phase = 0;
		double Start = -1.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldMapHoldBoostLiveTouchTest,
	"CGR.WorldMap.HoldBoost.LiveTouch",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FWorldMapHoldBoostLiveTouchTest::RunTest(const FString& Parameters)
{
	using namespace CGRWorldMapHoldInput;
	UWorld* World = FindPlayWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (!FApp::CanEverRender() || !GI || !FSlateApplication::IsInitialized())
	{
		AddError(TEXT("실제 뷰포트를 가진 PIE/-game 월드가 필요합니다."));
		return false;
	}
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Found, UWorldMapPanelWidget::StaticClass(), false);
	UWorldMapPanelWidget* Panel = nullptr;
	for (UUserWidget* Widget : Found)
	{
		UWorldMapPanelWidget* Candidate = Cast<UWorldMapPanelWidget>(Widget);
		if (Candidate && Candidate->IsActivated() && !Candidate->IsDrawerOpen()) { Panel = Candidate; break; }
	}
	if (!Panel)
	{
		AddError(TEXT("실제 진입 경로로 월드맵을 열고 서랍을 닫은 뒤 실행해야 합니다."));
		return false;
	}
	for (const auto& Pair : Panel->GetMedallions())
	{
		UCountryNameWidget* Pin = Pair.Value;
		if (Pin && Pin->IsHoldEligible() && HasRunningLine(GI, Pair.Key))
		{
			FAutomationTestFramework::Get().EnqueueLatentCommand(
				MakeShared<FTouchHoldCommand>(this, Panel, Pin, Pair.Key, GI));
			return true;
		}
	}
	AddError(TEXT("열린 월드맵에 실제 가동 중인 해금 국가 라인이 필요합니다. 테스트는 생산값을 만들거나 저장하지 않습니다."));
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldMapHoldBoostCancelPathsTest,
	"CGR.WorldMap.HoldBoost.CancelPaths",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FWorldMapHoldBoostCancelPathsTest::RunTest(const FString& Parameters)
{
	using namespace CGRWorldMapHoldInput;
	UWorld* World = FindPlayWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (!FApp::CanEverRender() || !GI || !FSlateApplication::IsInitialized())
	{
		AddError(TEXT("실제 뷰포트를 가진 PIE/-game 월드가 필요합니다."));
		return false;
	}
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Found, UWorldMapPanelWidget::StaticClass(), false);
	for (UUserWidget* Widget : Found)
	{
		UWorldMapPanelWidget* Panel = Cast<UWorldMapPanelWidget>(Widget);
		if (!Panel || !Panel->IsActivated() || Panel->IsDrawerOpen()) { continue; }
		for (const auto& Pair : Panel->GetMedallions())
		{
			UCountryNameWidget* Pin = Pair.Value;
			if (Pin && Pin->IsHoldEligible() && HasRunningLine(GI, Pair.Key))
			{
				FAutomationTestFramework::Get().EnqueueLatentCommand(
					MakeShared<FCancelPathsCommand>(this, Panel, Pin, Pair.Key, GI));
				return true;
			}
		}
	}
	AddError(TEXT("열린 월드맵에 가동 중인 해금 국가 라인이 필요합니다."));
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldMapHoldBoostIsolatedFlowTest,
	"CGR.WorldMap.HoldBoost.IsolatedFlow",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FWorldMapHoldBoostIsolatedFlowTest::RunTest(const FString& Parameters)
{
	using namespace CGRWorldMapHoldInput;
	if (!CGR::CF1CaptureSavePolicy::ShouldSuppressSaveWrites(
		FCommandLine::Get(), FPaths::ProjectSavedDir()))
	{
		AddError(TEXT("CF1CaptureSavePolicy가 저장 쓰기를 차단하는 격리 -game 실행에서만 허용합니다."));
		return false;
	}
	UWorld* World = FindPlayWorld();
	if (!FApp::CanEverRender() || !World || !FSlateApplication::IsInitialized())
	{
		AddError(TEXT("실제 뷰포트를 가진 격리 -game 월드가 필요합니다."));
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(
		MakeShared<FIsolatedFlowCommand>(this, World, MakeShared<FIsolatedFixture>()));
	return true;
}

#endif
