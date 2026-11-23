#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

// 메인 맵 패널 실화면 검수용 촬영 투어 — -ExecCmds 로 띄운 격리 -game 에서 쓴다
// CGR.UI.PanelTour <OutDir> <항목+항목+...>   (-ExecCmds 가 쉼표로 명령을 나누므로 항목 구분은 +)
//   -ExecCmds 로 부를 때는 값이 첫 공백에서 잘리므로 인자 없이 부르고 -PanelTourOut=<폴더> -PanelTourEntries=<목록> 스위치로 넘긴다
//   항목 = 종류[:탭속성]
//     종류 = Building(첫 보유 빌딩의 관리 창) | Factory(공장 창) | EWidgetType 이름(프롬프트 스택에 연다, 예: ShopPanel)
//     탭속성 = 연 창의 위젯 속성 이름(예: TraitTab). 주면 그 위젯 가운데를 실제 입력 경로로 눌러 바꾼 뒤 찍는다
//   항목마다 새로 열고 → (탭) → 찍고 → 닫는다. 끝나면 게임을 끝낸다. 상태는 바꾸지 않지만 게임이 자동 저장할 수 있으니 세이브 사본으로 띄울 것

#include "CommonActivatableWidget.h"
#include "CommonButtonBase.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "EngineUtils.h"
#include "Enum/WidgetType.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Element/Buttons/TabButtonWidget.h"
#include "UI/Panel/BuildingManagePanelWidget.h"
#include "UI/UIBase.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

namespace CGRPanelTour
{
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

	static UUIBase* GetUIBase(UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		UUIManagerSubsystem* UIMgr = GameInstance ? GameInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		return UIMgr ? UIMgr->GetUIBase() : nullptr;
	}

	// 위젯 가운데를 사용자 탭과 같은 경로(히트 테스트 → 버튼)로 누른다
	static bool TapWidgetCenter(UWidget* Widget)
	{
		if (!Widget || !Widget->GetCachedWidget().IsValid()) return false;
		const FGeometry& Geometry = Widget->GetCachedGeometry();
		const FVector2D Point = Geometry.LocalToAbsolute(FVector2D(Geometry.GetLocalSize()) * 0.5);
		// FPointerEvent 는 눌린 버튼 집합을 포인터로 든다 ― 집합을 이벤트보다 먼저 만들어 오래 살린다
		const TSet<FKey> Held = { EKeys::LeftMouseButton };
		const TSet<FKey> Released;
		const FPointerEvent Down(FSlateApplicationBase::CursorPointerIndex, Point, Point, Held, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
		const FPointerEvent Up(FSlateApplicationBase::CursorPointerIndex, Point, Point, Released, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
		// 공용 버튼(SButton)은 뗄 때 커서가 버튼 위(호버)여야 클릭으로 친다 — 누르기 전에 그 자리로 커서를 옮긴다
		const FPointerEvent Move(FSlateApplicationBase::CursorPointerIndex, Point, Point - FVector2D(2.0, 0.0), Released, EKeys::Invalid, 0.f, FModifierKeysState());
		FSlateApplication& App = FSlateApplication::Get();
		App.ProcessMouseMoveEvent(Move);
		App.ProcessMouseButtonDownEvent(nullptr, Down);
		App.ProcessMouseButtonUpEvent(Up);
		return true;
	}

	// 건물 관리 창은 카메라가 건물로 간 뒤에 열린다 — 연 직후가 아니라 찍을 때 찾는다
	static UCommonActivatableWidget* FindActiveBuildingPanel(UWorld* World)
	{
		for (TObjectIterator<UBuildingManagePanelWidget> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsActivated()) return *It;
		}
		return nullptr;
	}

	struct FTourState
	{
		FString OutDir;
		TArray<FString> Entries;
		int32 Index = -1;
		int32 Phase = 0;
		float Timer = 0.f;
		float Waited = 0.f;
		TWeakObjectPtr<UCommonActivatableWidget> Opened;
	};

	static UCommonActivatableWidget* OpenEntry(UWorld* World, const FString& Kind)
	{
		UUIBase* UIBase = GetUIBase(World);
		UTableManagerSubsystem* TableMgr = World->GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
		AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(World->GetFirstPlayerController());
		if (!UIBase || !TableMgr || !PC) return nullptr;

		if (Kind.Equals(TEXT("Building"), ESearchCase::IgnoreCase))
		{
			// 이전 항목이 남긴 관리 창이 있으면 먼저 닫는다 — 열린 창 위에 또 열면 뒤에 남는다
			for (TObjectIterator<UBuildingManagePanelWidget> It; It; ++It)
			{
				if (It->GetWorld() == World && It->IsActivated()) It->DeactivateWidget();
			}
			for (TActorIterator<ABuildingBaseActor> It(World); It; ++It)
			{
				It->OpenBuildingUI(PC);
				UE_LOG(LogTemp, Display, TEXT("[PanelTour] building panel requested for %s"), *It->GetName());
				return FindActiveBuildingPanel(World);
			}
			UE_LOG(LogTemp, Warning, TEXT("[PanelTour] no building actor"));
			return nullptr;
		}
		if (Kind.Equals(TEXT("Factory"), ESearchCase::IgnoreCase))
		{
			const TSubclassOf<UUserWidget> FactoryClass = TableMgr->GetWidgetClass(EWidgetType::FactoryPanel);
			return FactoryClass ? UIBase->PushBottomClass(FactoryClass.Get()) : nullptr;
		}

		const UEnum* TypeEnum = StaticEnum<EWidgetType>();
		const int64 Value = TypeEnum ? TypeEnum->GetValueByNameString(Kind) : INDEX_NONE;
		if (Value == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("[PanelTour] unknown widget type %s"), *Kind);
			return nullptr;
		}
		const TSubclassOf<UUserWidget> WidgetClass = TableMgr->GetWidgetClass(static_cast<EWidgetType>(Value));
		if (!WidgetClass || !WidgetClass->IsChildOf(UCommonActivatableWidget::StaticClass()))
		{
			UE_LOG(LogTemp, Warning, TEXT("[PanelTour] %s has no activatable class"), *Kind);
			return nullptr;
		}
		UCommonActivatableWidget* Widget = UIBase->PushPromptClass(WidgetClass.Get());
		if (Widget) PC->GoToUIMode();
		return Widget;
	}

	static void TapTab(UCommonActivatableWidget* Panel, const FString& TabProperty)
	{
		if (!Panel || TabProperty.IsEmpty()) return;
		FObjectProperty* Property = FindFProperty<FObjectProperty>(Panel->GetClass(), *TabProperty);
		UWidget* Tab = Property ? Cast<UWidget>(Property->GetObjectPropertyValue_InContainer(Panel)) : nullptr;
		// 탭 래퍼(UTabButtonWidget)는 안쪽 버튼을 누른다 — 래퍼 가운데에 장식이 덮여 있을 수 있다
		UCommonButtonBase* Button = Cast<UCommonButtonBase>(Tab);
		if (const UTabButtonWidget* Wrapper = Cast<UTabButtonWidget>(Tab)) Button = Wrapper->GetButton();
		const bool bTapped = TapWidgetCenter(Button ? static_cast<UWidget*>(Button) : Tab);
		const bool bSelected = Button && Button->GetSelected();
		UE_LOG(LogTemp, Display, TEXT("[PanelTour] tap %s -> %s, selected %d"), *TabProperty, bTapped ? TEXT("ok") : TEXT("missing"), bSelected ? 1 : 0);
	}

	static void PanelTour(const TArray<FString>& Arguments, UWorld* /*CommandWorld*/)
	{
		// -ExecCmds= 값은 첫 공백에서 잘리므로 -ExecCmds 로 부를 때는 인자 없이 부르고 명령줄 스위치로 넘긴다:
		//   -PanelTourOut=<폴더> -PanelTourEntries=<항목+항목...>
		// 콘솔에서 직접 부를 때는 마지막 인자 = 항목 목록, 그 앞은 전부 출력 폴더(공백 있는 경로는 여러 인자로 나뉜다)
		TSharedRef<FTourState> State = MakeShared<FTourState>();
		FString EntryList;
		if (Arguments.Num() >= 2)
		{
			State->OutDir = FString::Join(TArrayView<const FString>(Arguments.GetData(), Arguments.Num() - 1), TEXT(" "));
			EntryList = Arguments.Last();
		}
		else
		{
			FParse::Value(FCommandLine::Get(), TEXT("PanelTourOut="), State->OutDir);
			FParse::Value(FCommandLine::Get(), TEXT("PanelTourEntries="), EntryList);
		}
		EntryList.ParseIntoArray(State->Entries, TEXT("+"), true);
		if (State->OutDir.IsEmpty() || State->Entries.Num() == 0)
		{
			UE_LOG(LogTemp, Error, TEXT("[PanelTour] Usage: CGR.UI.PanelTour <OutDir> <Kind[:TabProperty]+...>  (or -PanelTourOut= -PanelTourEntries= on the command line)"));
			return;
		}
		IFileManager::Get().MakeDirectory(*State->OutDir, true);

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float DeltaSeconds)
		{
			UWorld* World = FindMainMapWorld();
			if (State->Index < 0)
			{
				// -ExecCmds 는 로딩 맵 단계에서 발사된다 — 메인 맵·세이브·UI 기반이 생길 때까지 기다린다
				State->Waited += DeltaSeconds;
				UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
				USaveLoadManager* SaveMgr = GameInstance ? GameInstance->GetSubsystem<USaveLoadManager>() : nullptr;
				if (!SaveMgr || !SaveMgr->GetCurrentSaveData() || !GetUIBase(World))
				{
					if (State->Waited < 180.f) return true;
					UE_LOG(LogTemp, Error, TEXT("[PanelTour] main map not ready after %.0fs"), State->Waited);
					FPlatformMisc::RequestExit(false);
					return false;
				}
				State->Index = 0;
				State->Phase = 0;
				State->Timer = -6.f;  // 첫 화면 안정화
				return true;
			}
			if (!World) return true;
			State->Timer += DeltaSeconds;

			if (!State->Entries.IsValidIndex(State->Index))
			{
				if (State->Timer < 1.f) return true;
				UE_LOG(LogTemp, Display, TEXT("[PanelTour] tour done"));
				FPlatformMisc::RequestExit(false);
				return false;
			}

			FString Kind, Tab;
			if (!State->Entries[State->Index].Split(TEXT(":"), &Kind, &Tab)) Kind = State->Entries[State->Index];
			if (State->Phase > 0 && !State->Opened.IsValid() && Kind.Equals(TEXT("Building"), ESearchCase::IgnoreCase))
			{
				State->Opened = FindActiveBuildingPanel(World);
			}
			switch (State->Phase)
			{
			case 0:  // 열기
				if (State->Timer < 0.f) return true;
				State->Opened = OpenEntry(World, Kind);
				UE_LOG(LogTemp, Display, TEXT("[PanelTour] open %s -> %s"), *Kind, *GetNameSafe(State->Opened.Get()));
				State->Phase = Tab.IsEmpty() ? 2 : 1;
				State->Timer = 0.f;
				return true;
			case 1:  // 탭 누르기
				if (State->Timer < 2.f) return true;
				TapTab(State->Opened.Get(), Tab);
				State->Phase = 2;
				State->Timer = 0.f;
				return true;
			case 2:  // 찍기
			{
				if (State->Timer < 2.5f) return true;
				FString Name = State->Entries[State->Index].Replace(TEXT(":"), TEXT("_"));
				const FString Path = State->OutDir / FString::Printf(TEXT("%02d_%s.png"), State->Index + 1, *Name);
				FScreenshotRequest::RequestScreenshot(Path, true, false);
				UE_LOG(LogTemp, Display, TEXT("[PanelTour] shot %s"), *Path);
				State->Phase = 3;
				State->Timer = 0.f;
				return true;
			}
			default:  // 닫기
				if (State->Timer < 0.8f) return true;
				if (UCommonActivatableWidget* Opened = State->Opened.Get())
				{
					Opened->DeactivateWidget();
				}
				State->Opened.Reset();
				State->Index += 1;
				State->Phase = 0;
				State->Timer = -1.f;
				return true;
			}
		}));
		UE_LOG(LogTemp, Display, TEXT("[PanelTour] armed %d entries -> %s"), State->Entries.Num(), *State->OutDir);
	}

	static FAutoConsoleCommandWithWorldAndArgs PanelTourCommand(TEXT("CGR.UI.PanelTour"),
		TEXT("Wait for the main map, then open each listed panel (Building | Factory | EWidgetType name, optional :TabProperty), capture it with UI and quit. Run on a save copy."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PanelTour));

	// 한 창만 연다 ― 찍기·닫기·종료는 부르는 쪽(검수 스크립트)이 맡는다. 여는 경로는 PanelTour 와 같다
	static void OpenPanel(const TArray<FString>& Arguments, UWorld* World)
	{
		if (!World || !World->GetGameInstance() || Arguments.Num() == 0)
		{
			UE_LOG(LogTemp, Error, TEXT("[PanelTour] Usage: CGR.UI.OpenPanel <Building | Factory | EWidgetType name> (game world required)"));
			return;
		}
		const UCommonActivatableWidget* Opened = OpenEntry(World, Arguments[0]);
		UE_LOG(LogTemp, Display, TEXT("[PanelTour] open %s -> %s"), *Arguments[0], Opened ? *Opened->GetClass()->GetName() : TEXT("none"));
	}

	static FAutoConsoleCommandWithWorldAndArgs OpenPanelCommand(TEXT("CGR.UI.OpenPanel"),
		TEXT("Open one panel (Building | Factory | EWidgetType name) the same way as CGR.UI.PanelTour, without capturing or quitting. Run on a save copy."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&OpenPanel));
}

#endif
