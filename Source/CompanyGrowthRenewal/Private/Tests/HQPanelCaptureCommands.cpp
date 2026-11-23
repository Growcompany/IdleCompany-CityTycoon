#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

// 본사 3탭 실화면 검수용 — 원격 파이썬의 execute_console_command 로 부른다(Exec 치트는 파이썬에서 안 불린다)
// CGR.HQ.SetState <HQLevel|-1> <Money|-1> [TopTier] : 메모리 상태만 바꾼다(저장 호출 없음). TopTier = 오피스 기록이 있는 첫 빌딩의 단계
// CGR.HQ.Open <TabIndex 0~2>               : 열린 본사 패널이 있으면 닫고, 없으면 열어 탭을 고른다
// CGR.HQ.CaptureTour [OutDir]              : -ExecCmds 용 — 메인 맵이 준비되면 탭·상태별 화면을 남기고 게임을 끝낸다

#include "CommonButtonBase.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/Element/Common/ItemTooltipWidget.h"
#include "UI/Element/HQ/HQRewardSlotWidget.h"
#include "Data/GameSaveData.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Enum/ResourceType.h"
#include "Enum/WidgetType.h"
#include "HAL/IConsoleManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Panel/HQManagePanelWidget.h"
#include "UI/UIBase.h"
#include "UObject/UObjectIterator.h"

namespace CGRHQCapture
{
	static void SetState(const TArray<FString>& Arguments, UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		USaveLoadManager* SaveMgr = GameInstance ? GameInstance->GetSubsystem<USaveLoadManager>() : nullptr;
		UResourceItemManager* ResMgr = GameInstance ? GameInstance->GetSubsystem<UResourceItemManager>() : nullptr;
		USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
		if (!SaveData || !ResMgr || Arguments.Num() < 2)
		{
			UE_LOG(LogTemp, Error, TEXT("[HQCapture] Usage: CGR.HQ.SetState <HQLevel|-1> <Money|-1> (game world required)"));
			return;
		}
		const int32 Level = FCString::Atoi(*Arguments[0]);
		const int64 Money = FCString::Atoi64(*Arguments[1]);
		if (Level >= 1) SaveData->GameData.HQLevel = Level;
		if (Arguments.Num() >= 3)
		{
			const int32 TopTier = FCString::Atoi(*Arguments[2]);
			for (auto& Pair : SaveData->GameData.OfficeDataMap)
			{
				Pair.Value.TierProgress.CurrentTier = FMath::Max(1, TopTier);
				break;
			}
		}
		if (Money >= 0)
		{
			const int64 Current = ResMgr->GetResourceAmount(EResourceType::Money);
			if (Money > Current) ResMgr->StoreResource(EResourceType::Money, Money - Current, false);
			else if (Money < Current) ResMgr->SpendResource(EResourceType::Money, Current - Money, false);
		}
		UE_LOG(LogTemp, Display, TEXT("[HQCapture] state HQLv=%d Money=%lld CanLevelUp=%d"),
			SaveData->GameData.HQLevel, ResMgr->GetResourceAmount(EResourceType::Money), SaveMgr->CanLevelUpHQ() ? 1 : 0);
	}

	static void Open(const TArray<FString>& Arguments, UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		UUIManagerSubsystem* UIMgr = GameInstance ? GameInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		UTableManagerSubsystem* TableMgr = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		UUIBase* UIBase = UIMgr ? UIMgr->GetUIBase() : nullptr;
		if (!UIBase || !TableMgr)
		{
			UE_LOG(LogTemp, Error, TEXT("[HQCapture] UIBase/TableManager missing"));
			return;
		}
		// 열려 있으면: 탭 번호를 주면 그 탭으로 바꾸고(사용자 탭 클릭과 같은 경로), 없으면 닫는다
		UHQManagePanelWidget* Panel = nullptr;
		for (TObjectIterator<UHQManagePanelWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsActivated()) { Panel = *It; break; }
		}
		if (Panel && Arguments.Num() == 0)
		{
			Panel->DeactivateWidget();
			UE_LOG(LogTemp, Display, TEXT("[HQCapture] closed open HQ panel"));
			return;
		}
		const int32 TabIndex = Arguments.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Arguments[0]), 0, 2) : 0;
		if (!Panel)
		{
			Panel = Cast<UHQManagePanelWidget>(UIBase->PushPromptClass(TableMgr->GetWidgetClass(EWidgetType::HQManagePanel).Get()));
			if (!Panel)
			{
				UE_LOG(LogTemp, Error, TEXT("[HQCapture] HQ panel push failed"));
				return;
			}
			if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(World->GetFirstPlayerController()))
			{
				PC->GoToUIMode();
			}
			UE_LOG(LogTemp, Display, TEXT("[HQCapture] HQ panel opened (tab 0); call again with a tab index to switch"));
			return;
		}
		static const TCHAR* TabNames[] = { TEXT("HQTab"), TEXT("OperationsTab"), TEXT("BuildingListTab") };
		if (FObjectProperty* TabProperty = FindFProperty<FObjectProperty>(UHQManagePanelWidget::StaticClass(), TabNames[TabIndex]))
		{
			if (UCommonButtonBase* Tab = Cast<UCommonButtonBase>(TabProperty->GetObjectPropertyValue_InContainer(Panel)))
			{
				Tab->SetIsSelected(true, false);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[HQCapture] HQ panel opened on tab %d"), TabIndex);
	}

	static UWorld* FindMainMapWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (!World || (Context.WorldType != EWorldType::Game && Context.WorldType != EWorldType::PIE)) continue;
			if (Cast<AMainMapPlayerController>(World->GetFirstPlayerController())) return World;
		}
		return nullptr;
	}

	// 성장 탭 보상 칸을 화면 순서(위→아래, 왼→오) SlotIndex 번째로 실제 입력 경로(히트 테스트 → 칸)로 눌러 툴팁이 뜨는지 남긴다
	static void TapRewardSlot(UWorld* World, int32 SlotIndex)
	{
		TArray<UHQRewardSlotWidget*> Slots;
		for (TObjectIterator<UHQRewardSlotWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->GetCachedWidget().IsValid() && It->IsVisible()) Slots.Add(*It);
		}
		Slots.Sort([](const UHQRewardSlotWidget& Left, const UHQRewardSlotWidget& Right)
		{
			const FVector2D PosL = Left.GetCachedGeometry().GetAbsolutePosition();
			const FVector2D PosR = Right.GetCachedGeometry().GetAbsolutePosition();
			return FMath::Abs(PosL.Y - PosR.Y) > 1.0 ? PosL.Y < PosR.Y : PosL.X < PosR.X;
		});
		if (!Slots.IsValidIndex(SlotIndex))
		{
			UE_LOG(LogTemp, Warning, TEXT("[HQCapture] reward tap: slot %d missing (visible %d)"), SlotIndex, Slots.Num());
			return;
		}
		const FGeometry& SlotGeometry = Slots[SlotIndex]->GetCachedGeometry();
		const FVector2D Point = SlotGeometry.LocalToAbsolute(FVector2D(SlotGeometry.GetLocalSize()) * 0.5);
		// FPointerEvent 는 눌린 버튼 집합을 포인터로 든다 ― 집합을 이벤트보다 먼저 만들어 오래 살린다
		const TSet<FKey> Held = { EKeys::LeftMouseButton };
		const TSet<FKey> Released;
		const FPointerEvent Down(FSlateApplicationBase::CursorPointerIndex, Point, Point, Held, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
		const FPointerEvent Up(FSlateApplicationBase::CursorPointerIndex, Point, Point, Released, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
		FSlateApplication& App = FSlateApplication::Get();
		App.ProcessMouseButtonDownEvent(nullptr, Down);
		App.ProcessMouseButtonUpEvent(Up);

		int32 OpenTips = 0;
		for (TObjectIterator<UItemTooltipWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsInViewport() && It->IsVisible()) ++OpenTips;
		}
		UE_LOG(LogTemp, Display, TEXT("[HQCapture] reward tap slot %d/%d at (%.0f,%.0f) size (%.0f,%.0f) -> open tooltips %d"), SlotIndex, Slots.Num(),
			Point.X, Point.Y, SlotGeometry.GetLocalSize().X, SlotGeometry.GetLocalSize().Y, OpenTips);
	}

	// CGR.HQ.CaptureTour [OutDir] — -ExecCmds 로 띄운 -game 에서 메인 맵·세이브·UI 가 준비될 때까지 기다렸다가
	// 본사 창을 지금 상태(3탭) → 조건 미달(Lv.2, 자금 55만) → 레벨업 가능(Lv.1) → 만렙(40) 순서로 열어 UI 포함 화면을 남기고 게임을 끝낸다.
	// 상태 변경은 메모리만이지만 게임이 자동 저장할 수 있으니 세이브 사본으로 격리해 띄울 것
	static void CaptureTour(const TArray<FString>& Arguments, UWorld* /*CommandWorld*/)
	{
		const FString OutDir = Arguments.Num() > 0 ? Arguments[0] : FPaths::ProjectSavedDir() / TEXT("HQCaptureTour");
		IFileManager::Get().MakeDirectory(*OutDir, true);

		struct FStep { float Wait; TFunction<void(UWorld*)> Action; };
		auto MakeShot = [OutDir](const TCHAR* Name)
		{
			const FString Path = OutDir / FString(Name) + TEXT(".png");
			return [Path](UWorld*) { FScreenshotRequest::RequestScreenshot(Path, true, false); UE_LOG(LogTemp, Display, TEXT("[HQCapture] shot %s"), *Path); };
		};
		auto MakeOpenTab = [](const TCHAR* Tab) { return [Args = TArray<FString>{ FString(Tab) }](UWorld* World) { Open(Args, World); }; };
		auto CloseHQ = [](UWorld* World) { Open({}, World); };
		auto MakeState = [](const TCHAR* Level, const TCHAR* Money) { return [Args = TArray<FString>{ FString(Level), FString(Money) }](UWorld* World) { SetState(Args, World); }; };

		TSharedRef<TArray<FStep>> TourSteps = MakeShared<TArray<FStep>>(TArray<FStep>{
			{ 6.f, [](UWorld* World) { Open({}, World); } }, { 2.5f, MakeShot(TEXT("01_growth_current")) },
			{ 0.5f, MakeOpenTab(TEXT("1")) }, { 2.f, MakeShot(TEXT("02_operations")) },
			{ 0.5f, MakeOpenTab(TEXT("2")) }, { 2.f, MakeShot(TEXT("03_buildings")) },
			{ 0.5f, CloseHQ }, { 0.5f, MakeState(TEXT("2"), TEXT("551000")) }, { 0.5f, [](UWorld* World) { Open({}, World); } }, { 2.5f, MakeShot(TEXT("04_growth_need")) },
			{ 0.5f, [](UWorld* World) { TapRewardSlot(World, 2); } }, { 1.f, MakeShot(TEXT("04b_reward_tooltip")) },
			{ 0.5f, CloseHQ }, { 0.5f, MakeState(TEXT("1"), TEXT("-1")) }, { 0.5f, [](UWorld* World) { Open({}, World); } }, { 2.5f, MakeShot(TEXT("05_growth_ready")) },
			{ 0.5f, CloseHQ }, { 0.5f, MakeState(TEXT("40"), TEXT("-1")) }, { 0.5f, [](UWorld* World) { Open({}, World); } }, { 2.5f, MakeShot(TEXT("06_growth_max")) },
			{ 2.f, [](UWorld*) { UE_LOG(LogTemp, Display, TEXT("[HQCapture] tour done")); FPlatformMisc::RequestExit(false); } },
		});

		TSharedRef<int32> TourIndex = MakeShared<int32>(-1);
		TSharedRef<float> TourTimer = MakeShared<float>(0.f);
		TSharedRef<float> TourWaited = MakeShared<float>(0.f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([TourSteps, TourIndex, TourTimer, TourWaited](float DeltaSeconds)
		{
			UWorld* World = FindMainMapWorld();
			if (*TourIndex < 0)
			{
				// -ExecCmds 는 로딩 맵 단계에서 발사된다 — 메인 맵·세이브·UI 기반이 생길 때까지 기다린다
				*TourWaited += DeltaSeconds;
				UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
				USaveLoadManager* SaveMgr = GameInstance ? GameInstance->GetSubsystem<USaveLoadManager>() : nullptr;
				UUIManagerSubsystem* UIMgr = GameInstance ? GameInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr;
				if (!SaveMgr || !SaveMgr->GetCurrentSaveData() || !UIMgr || !UIMgr->GetUIBase())
				{
					if (*TourWaited < 180.f) return true;
					UE_LOG(LogTemp, Error, TEXT("[HQCapture] main map not ready after %.0fs"), *TourWaited);
					FPlatformMisc::RequestExit(false);
					return false;
				}
				*TourIndex = 0;
				*TourTimer = 0.f;
				return true;
			}
			if (!World) return true;
			*TourTimer += DeltaSeconds;
			if (*TourTimer < (*TourSteps)[*TourIndex].Wait) return true;
			(*TourSteps)[*TourIndex].Action(World);
			*TourTimer = 0.f;
			return ++(*TourIndex) < TourSteps->Num();
		}));
		UE_LOG(LogTemp, Display, TEXT("[HQCapture] tour armed -> %s"), *OutDir);
	}

	static FAutoConsoleCommandWithWorldAndArgs CaptureTourCommand(TEXT("CGR.HQ.CaptureTour"),
		TEXT("Wait for the main map, then capture the HQ panel (3 tabs, need/ready/max) with UI and quit. Memory-only state; run on a save copy."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CaptureTour));

	static FAutoConsoleCommandWithWorldAndArgs SetStateCommand(TEXT("CGR.HQ.SetState"),
		TEXT("Set HQ level and money in memory for HQ panel capture"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetState));
	static FAutoConsoleCommandWithWorldAndArgs OpenCommand(TEXT("CGR.HQ.Open"),
		TEXT("Toggle the HQ panel and select a tab for capture"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Open));
}

#endif
