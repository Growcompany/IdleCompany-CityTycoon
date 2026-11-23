#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "UI/Panel/WorkstationPromotionWidget.h"
#include "UI/Panel/HQLevelUpCelebrationWidget.h"
#include "UI/Panel/HQManagePanelWidget.h"
#include "UI/Element/Buttons/MenuTileWidget.h"
#include "UI/Element/Common/RewardChipUtils.h"
#include "UI/Element/HQ/HQCelebrationRewardCardWidget.h"
#include "UI/Element/HQ/HQCelebrationRewardText.h"
#include "UI/Element/HQ/HQPanelTypes.h"
#include "UI/UIBase.h"
#include "Core/CGGameInstance.h"
#include "Data/HQLevelUpReward.h"
#include "Enum/CompanyTitle.h"
#include "Enum/ItemType.h"
#include "Enum/WidgetType.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Office/WorkstationTypes.h"
#include "Player/MainMapPlayerController.h"
#include "Table/WorkstationTable.h"
#include "Utils/HQTowerClimbFxMath.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Layout/ArrangedChildren.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Slate/WidgetRenderer.h"
#include "TimerManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"

// 본사 창의 보상 칸 목록·랜덤 보상 그림은 비공개 — 이 하네스만 friend 로 읽는다
struct FHQCelebrationCaptureAccess
{
	static void CollectRewardSlots(const UHQManagePanelWidget& Panel, int32 HQLevel, TArray<FHQRewardSlot>& OutSlots)
	{
		Panel.CollectRewardSlots(HQLevel, OutSlots);
	}

	static UTexture2D* RandomRewardIcon(const UHQManagePanelWidget& Panel)
	{
		return Panel.RandomRewardIcon.Get();
	}

	static void PressLevelUp(UHQManagePanelWidget& Panel)
	{
		Panel.OnLevelUpButtonClicked();
	}
};

// 본사 레벨업·책상 강화 축하 창 캡처 하네스 — 창을 열기만 하고 세이브는 건드리지 않는다(PressLevelUp 만 예외: 실제 [레벨업] 처리기라 세이브 레벨이 오른다).
namespace HQCelebrationCapture
{
static void OpenDesk(UWorld* World)
{
	const bool bWorldOk = World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
	UCGGameInstance* GI = bWorldOk ? Cast<UCGGameInstance>(World->GetGameInstance()) : nullptr;
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIMgr ? UIMgr->GetUIBase() : nullptr;
	const TSubclassOf<UUserWidget> PromotionClass = Tables ? Tables->GetWidgetClass(EWidgetType::WorkstationPromotion) : nullptr;
	// 전후 캡처가 같은 그림을 쓰도록 DT_WorkstationSetupLevel 첫 행(Level1) 그림으로 고정한다
	const FComputerSetupLevelData* FirstGrade = Tables ? Tables->FindWorkstationSetupLevelData(EComputerSetupLevel::Level1) : nullptr;
	if (!UIBase || !PromotionClass || !FirstGrade)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.OpenDesk passed=0: game world, UIBase, WorkstationPromotion class and Level1 grade row required"));
		return;
	}

	const TSoftObjectPtr<UTexture2D> GradeImage = FirstGrade->PromotionImage;
	bool bConfigured = false;
	// 활성화 전에 값을 넣어야 NativeOnActivated 가 이 값으로 그린다 — 실제 호출부(WorkstationInfoWidget)와 같은 초기화 콜백 경로
	UCommonActivatableWidget* Opened = UIBase->PushPromptClass(PromotionClass.Get(),
		[&](UCommonActivatableWidget& Instance)
		{
			if (UWorkstationPromotionWidget* Promotion = Cast<UWorkstationPromotionWidget>(&Instance))
			{
				Promotion->SetPromotionInfo(3, 4, FText::FromString(TEXT("모니터 → 듀얼 모니터")), 5.f, GradeImage);
				bConfigured = true;
			}
		});
	if (Opened)
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GI->GetCurrentPlayerController()))
		{
			PC->GoToUIMode();
		}
	}

	const bool bPassed = Opened != nullptr && bConfigured;
	UE_LOG(LogTemp, Display, TEXT("HQCelebUI.OpenDesk passed=%d image=%s"), bPassed ? 1 : 0,
		*GradeImage.ToSoftObjectPath().ToString());
}

static FAutoConsoleCommandWithWorld OpenDeskCommand(TEXT("HQCelebUI.OpenDesk"),
	TEXT("Open the desk promotion window (grade 3 -> 4, speed +5%p, Level1 grade image) for before/after captures."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&OpenDesk));

// ===== 본사 레벨업·등급 승급 축하 창 =====

// 시안 측정기 skip_hidden 과 같은 문턱
constexpr float HiddenOpacity = 0.01f;
// 본사 창 열림 전환을 기다리는 최대 프레임
constexpr int32 PanelWaitFrames = 120;
constexpr int32 RewardCardCapacity = 8;

struct FCelebContext
{
	UCGGameInstance* GI = nullptr;
	UUIBase* UIBase = nullptr;
	UTableManagerSubsystem* Tables = nullptr;
	TSubclassOf<UUserWidget> CelebClass;
	TSubclassOf<UUserWidget> PanelClass;
};

static bool ResolveCeleb(UWorld* World, FCelebContext& Out)
{
	const bool bWorldOk = World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
	Out.GI = bWorldOk ? Cast<UCGGameInstance>(World->GetGameInstance()) : nullptr;
	UUIManagerSubsystem* UIMgr = Out.GI ? Out.GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	Out.UIBase = UIMgr ? UIMgr->GetUIBase() : nullptr;
	Out.Tables = Out.GI ? Out.GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	Out.CelebClass = Out.Tables ? Out.Tables->GetWidgetClass(EWidgetType::HQLevelUpCelebration) : nullptr;
	Out.PanelClass = Out.Tables ? Out.Tables->GetWidgetClass(EWidgetType::HQManagePanel) : nullptr;
	return Out.UIBase && Out.CelebClass && Out.PanelClass;
}

template <typename TWidget>
static TWidget* FindActive(UWorld* World)
{
	for (TObjectIterator<TWidget> It; It; ++It)
	{
		if (!It->HasAnyFlags(RF_ClassDefaultObject) && It->GetWorld() == World && It->IsActivated()) return *It;
	}
	return nullptr;
}

using FPanelStep = TFunction<void(UHQManagePanelWidget&)>;

static void RunWhenActive(TWeakObjectPtr<UHQManagePanelWidget> WeakPanel, int32 FramesLeft, const FString& Command, FPanelStep Step)
{
	UHQManagePanelWidget* Panel = WeakPanel.Get();
	if (Panel && Panel->IsActivated())
	{
		Step(*Panel);
		return;
	}
	UWorld* PanelWorld = Panel ? Panel->GetWorld() : nullptr;
	if (!PanelWorld || FramesLeft <= 0)
	{
		UE_LOG(LogTemp, Error, TEXT("%s passed=0: HQ panel did not activate"), *Command);
		return;
	}
	PanelWorld->GetTimerManager().SetTimerForNextTick([WeakPanel, FramesLeft, Command, Step]()
	{
		RunWhenActive(WeakPanel, FramesLeft - 1, Command, Step);
	});
}

// 본사 창이 떠 있으면 바로, 없으면 실제 진입(BuildOpenWidget)처럼 열고 활성화된 뒤에 잇는다 — 열리는 전환 중에 또 push 하면 스택 전환이 꼬인다
static void WithHQPanel(UWorld* World, const FCelebContext& Context, const FString& Command, FPanelStep Step)
{
	if (UHQManagePanelWidget* OpenPanel = FindActive<UHQManagePanelWidget>(World))
	{
		Step(*OpenPanel);
		return;
	}
	UHQManagePanelWidget* Panel = Cast<UHQManagePanelWidget>(Context.UIBase->PushPromptClass(Context.PanelClass.Get()));
	if (!Panel)
	{
		UE_LOG(LogTemp, Error, TEXT("%s passed=0: HQ panel push failed"), *Command);
		return;
	}
	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(World->GetFirstPlayerController()))
	{
		PC->GoToUIMode();
	}
	RunWhenActive(Panel, PanelWaitFrames, Command, MoveTemp(Step));
}

static bool RejectIfCelebrationOpen(UWorld* World, const TCHAR* Command)
{
	if (!FindActive<UHQLevelUpCelebrationWidget>(World)) return false;
	UE_LOG(LogTemp, Error, TEXT("%s passed=0: a celebration is already open (HQCelebUI.Tap to close it first)"), Command);
	return true;
}

static void OpenLevel(const TArray<FString>& Args, UWorld* World)
{
	FCelebContext Context;
	const int32 FromLevel = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 4;
	const int32 ToLevel = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : FromLevel + 1;
	if (!ResolveCeleb(World, Context) || FromLevel < 1 || ToLevel <= FromLevel || ToLevel > Context.Tables->GetMaxHQLevel())
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.OpenLevel passed=0: usage <Old> <New> with 1 <= Old < New <= max HQ level; game world and DT_WidgetClass rows required"));
		return;
	}
	if (RejectIfCelebrationOpen(World, TEXT("HQCelebUI.OpenLevel"))) return;

	WithHQPanel(World, Context, TEXT("HQCelebUI.OpenLevel"), [FromLevel, ToLevel](UHQManagePanelWidget& Panel)
	{
		TArray<FHQRewardSlot> Rewards;
		FHQCelebrationCaptureAccess::CollectRewardSlots(Panel, ToLevel, Rewards);
		Panel.ShowLevelUpCelebration(FromLevel, ToLevel);
		UE_LOG(LogTemp, Display, TEXT("HQCelebUI.OpenLevel passed=1 level=%d->%d rewards=%d"), FromLevel, ToLevel, Rewards.Num());
	});
}

static void OpenRank(const TArray<FString>& Args, UWorld* World)
{
	FCelebContext Context;
	constexpr int32 TopTitleIndex = static_cast<int32>(ECompanyTitle::Elite);
	const int32 FromIndex = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1;
	const int32 ToIndex = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : FromIndex + 1;
	if (!ResolveCeleb(World, Context) || FromIndex < 0 || ToIndex <= FromIndex || ToIndex > TopTitleIndex)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.OpenRank passed=0: usage <OldTitleIndex> <NewTitleIndex> [over] with 0 <= Old < New <= %d (ECompanyTitle)"), TopTitleIndex);
		return;
	}
	// over = 레벨업 축하가 떠 있는 채로 승급 창을 덮는다(덮였다 돌아오기 확인)
	const bool bOver = Args.Num() > 2 && Args[2] == TEXT("over");
	const UHQLevelUpCelebrationWidget* Covered = bOver ? FindActive<UHQLevelUpCelebrationWidget>(World) : nullptr;
	if (!bOver && RejectIfCelebrationOpen(World, TEXT("HQCelebUI.OpenRank"))) return;

	const ECompanyTitle FromTitle = static_cast<ECompanyTitle>(FromIndex);
	const ECompanyTitle ToTitle = static_cast<ECompanyTitle>(ToIndex);
	// UUIManagerSubsystem::ShowPendingTitlePromotion 과 같은 순서(활성화 전에 값)
	bool bConfigured = false;
	Context.UIBase->PushPromptClass(Context.CelebClass.Get(), [&](UCommonActivatableWidget& Instance)
	{
		if (UHQLevelUpCelebrationWidget* Celebration = Cast<UHQLevelUpCelebrationWidget>(&Instance))
		{
			Celebration->SetTitlePromotion(
				FText::FromString(CompanyTitleToString(FromTitle)),
				FText::FromString(CompanyTitleToString(ToTitle)),
				FromIndex + 1,
				ToIndex + 1);
			bConfigured = true;
		}
	});
	UE_LOG(LogTemp, Display, TEXT("HQCelebUI.OpenRank passed=%d title=%s->%s over=%d covered_still_activated=%d"), bConfigured ? 1 : 0,
		*CompanyTitleToString(FromTitle), *CompanyTitleToString(ToTitle), Covered ? 1 : 0, Covered && Covered->IsActivated() ? 1 : 0);
}

// 시안 C안 카드 4장과 같은 구성 — 아이콘은 실제 메뉴 타일·아이템 표·본사 창 저작값
static void BuildFixtureRewards(const FCelebContext& Context, const UHQManagePanelWidget& Panel, TArray<FHQRewardSlot>& OutRewards, FString& OutMissing)
{
	const UWidgetBlueprintGeneratedClass* MenuBlueprint = Cast<UWidgetBlueprintGeneratedClass>(Context.Tables->GetWidgetClass(EWidgetType::MenuPanel).Get());
	const UWidgetTree* MenuTree = MenuBlueprint ? MenuBlueprint->GetWidgetTreeArchetype() : nullptr;
	const UMenuTileWidget* SkylineTile = MenuTree ? Cast<UMenuTileWidget>(MenuTree->FindWidget(FName(TEXT("SkylineTile")))) : nullptr;
	{
		FHQRewardSlot& MenuReward = OutRewards.AddDefaulted_GetRef();
		MenuReward.Style = EHQRewardSlotStyle::Menu;
		MenuReward.Icon = SkylineTile ? SkylineTile->GetTileIcon() : nullptr;
		MenuReward.Caption = SkylineTile ? SkylineTile->GetTileLabel() : FText::GetEmpty();
	}

	auto AddItemReward = [&Context, &OutRewards](EItemType ItemType)
	{
		CGRewardChip::FDisplayEntry ChipEntry;
		ChipEntry.ItemType = ItemType;
		ChipEntry.Quantity = 1;
		FHQRewardSlot& ItemReward = OutRewards.AddDefaulted_GetRef();
		ItemReward.Icon = CGRewardChip::ResolveIcon(Context.GI, ChipEntry);
		ItemReward.Caption = GetItemTypeDisplayName(ItemType);
		ItemReward.Count = CGRewardChip::FormatQuantity(ChipEntry);
	};
	AddItemReward(HQLevelUpReward::IndustryTicketType);
	{
		FHQRewardSlot& LootReward = OutRewards.AddDefaulted_GetRef();
		LootReward.Icon = FHQCelebrationCaptureAccess::RandomRewardIcon(Panel);
		LootReward.Caption = NSLOCTEXT("HQ", "RandomRewardSlot", "랜덤 보상");
		LootReward.Count = FText::Format(NSLOCTEXT("Reward", "Qty", "x{0}"), FText::AsNumber(1));
	}
	AddItemReward(HQLevelUpReward::LevelTraitTicketType);

	for (int32 RewardIndex = 0; RewardIndex < OutRewards.Num(); ++RewardIndex)
	{
		if (!OutRewards[RewardIndex].Icon || OutRewards[RewardIndex].Caption.IsEmpty())
		{
			OutMissing += FString::Printf(TEXT("card%d "), RewardIndex);
		}
	}
}

static void OpenFixture(const TArray<FString>& Args, UWorld* World)
{
	FCelebContext Context;
	const int32 FromLevel = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 4;
	const int32 ToLevel = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : FromLevel + 1;
	const bool bLongName = Args.Num() > 2 && Args[2] == TEXT("long");
	if (!ResolveCeleb(World, Context) || FromLevel < 1 || ToLevel <= FromLevel)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.OpenFixture passed=0: usage [Old New [long]] (default 4 5); game world and DT_WidgetClass rows required"));
		return;
	}
	if (RejectIfCelebrationOpen(World, TEXT("HQCelebUI.OpenFixture"))) return;

	WithHQPanel(World, Context, TEXT("HQCelebUI.OpenFixture"), [FromLevel, ToLevel, bLongName](UHQManagePanelWidget& Panel)
	{
		FCelebContext Ready;
		if (!ResolveCeleb(Panel.GetWorld(), Ready))
		{
			UE_LOG(LogTemp, Error, TEXT("HQCelebUI.OpenFixture passed=0: context lost while the HQ panel opened"));
			return;
		}
		TArray<FHQRewardSlot> Rewards;
		FString Missing;
		BuildFixtureRewards(Ready, Panel, Rewards, Missing);
		if (bLongName)
		{
			// 말줄임 스트레스: 축소 맞춤 하한(70%)으로도 칸을 넘는 빌딩 이름
			Rewards[0].Style = EHQRewardSlotStyle::Building;
			Rewards[0].Caption = FText::FromString(TEXT("글로벌 초고층 복합 스마트 빌딩"));
			Rewards[0].Count = FText::FromString(TEXT("12종"));
		}
		bool bConfigured = false;
		Ready.UIBase->PushPromptClass(Ready.CelebClass.Get(), [&](UCommonActivatableWidget& Instance)
		{
			if (UHQLevelUpCelebrationWidget* Celebration = Cast<UHQLevelUpCelebrationWidget>(&Instance))
			{
				Celebration->SetLevelUpInfo(FromLevel, ToLevel, Rewards);
				bConfigured = true;
			}
		});
		const bool bPassed = bConfigured && Missing.IsEmpty();
		UE_LOG(LogTemp, Display, TEXT("HQCelebUI.OpenFixture passed=%d level=%d->%d cards=%d missing=[%s]"),
			bPassed ? 1 : 0, FromLevel, ToLevel, Rewards.Num(), *Missing);
	});
}

static void Tap(UWorld* World)
{
	UHQLevelUpCelebrationWidget* Celebration = FindActive<UHQLevelUpCelebrationWidget>(World);
	UButton* Background = Celebration ? Cast<UButton>(Celebration->GetWidgetFromName(TEXT("BackgroundBtn"))) : nullptr;
	if (!Background)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.Tap passed=0: no open celebration"));
		return;
	}
	// 실제 터치와 같은 경로 — 건너뛰기/닫기 판정은 창이 한다(FreezeAt 고정 중엔 바로 닫힘)
	Background->OnClicked.Broadcast();
	UE_LOG(LogTemp, Display, TEXT("HQCelebUI.Tap passed=1 still_activated=%d"), Celebration->IsActivated() ? 1 : 0);
}

// 튜토리얼 실흐름 확인용 — 본사 창을 실제 진입처럼 열고(이미 열려 있으면 그대로) [레벨업] 버튼 처리기를 부른다(세이브가 실제로 오른다)
static void PressLevelUp(UWorld* World)
{
	FCelebContext Context;
	if (!ResolveCeleb(World, Context))
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.PressLevelUp passed=0: game world and DT_WidgetClass rows required"));
		return;
	}
	WithHQPanel(World, Context, TEXT("HQCelebUI.PressLevelUp"), [](UHQManagePanelWidget& Panel)
	{
		USaveLoadManager* SaveMgr = Panel.GetGameInstance() ? Panel.GetGameInstance()->GetSubsystem<USaveLoadManager>() : nullptr;
		const int32 FromLevel = SaveMgr ? SaveMgr->GetHQLevel() : -1;
		FHQCelebrationCaptureAccess::PressLevelUp(Panel);
		const int32 ToLevel = SaveMgr ? SaveMgr->GetHQLevel() : -1;
		UE_LOG(LogTemp, Display, TEXT("HQCelebUI.PressLevelUp passed=%d level=%d->%d"), ToLevel > FromLevel ? 1 : 0, FromLevel, ToLevel);
	});
}

// 안내가 짚을 닫기 대상(연출 중 = 없음, 끝 = 「화면을 터치하면 닫힙니다」)과 진행 중 미션
static void GuideState(UWorld* World)
{
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	const UMissionManagerSubsystem* Missions = GI ? GI->GetSubsystem<UMissionManagerSubsystem>() : nullptr;
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	const UHQLevelUpCelebrationWidget* Celebration = FindActive<UHQLevelUpCelebrationWidget>(World);
	const UWidget* CloseTarget = Celebration ? Celebration->GetCloseTargetWidget() : nullptr;
	// 실제 튜토리얼 안내가 지금 짚는 걸음(도출형 미션일 때) — 닫기 대상과 같은지 본다
	const bool bDerived = Missions && Missions->IsDerivedGuideActive();
	const FGoalGuideStep GuideStep = bDerived ? Missions->GetDerivedStep() : FGoalGuideStep();
	UE_LOG(LogTemp, Display, TEXT("HQCelebUI.GuideState mission=%s hq=%d celebration=%d close_target=%s guide_step=%d guide_anchor=%s"),
		Missions ? *Missions->GetActiveMissionID().ToString() : TEXT("?"), SaveMgr ? SaveMgr->GetHQLevel() : -1,
		Celebration ? 1 : 0, CloseTarget ? *CloseTarget->GetName() : TEXT("none"),
		bDerived ? GuideStep.Index : INDEX_NONE, GuideStep.Anchor ? *GuideStep.Anchor->GetName() : TEXT("none"));
}

// ----- 측정 -----

struct FArtInfo
{
	FVector2D Size = FVector2D::ZeroVector;
	FVector2D Ref = FVector2D::ZeroVector;
	FVector2D Front = FVector2D::ZeroVector;
	double BaselinePx = -1.0;
};
using FArtMap = TMap<FName, FArtInfo>;

static FVector2D ReadPair(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Object.IsValid() && Object->TryGetArrayField(Field, Values) && Values && Values->Num() >= 2)
	{
		return FVector2D((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber());
	}
	return FVector2D::ZeroVector;
}

// 앞면·기준선 값의 출처 = Task 4 그림 생성기의 layout.json (그림 px)
static bool LoadArt(FArtMap& Out, FString& OutError)
{
	const FString Path = FPaths::ProjectDir() / TEXT("Tools/HQCelebration/out/layout.json");
	FString Json;
	TSharedPtr<FJsonObject> Root;
	const TSharedPtr<FJsonObject>* Images = nullptr;
	const TSharedPtr<FJsonObject>* Constants = nullptr;
	if (!FFileHelper::LoadFileToString(Json, *Path)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()
		|| !Root->TryGetObjectField(TEXT("images"), Images) || !Root->TryGetObjectField(TEXT("constants"), Constants))
	{
		OutError = FString::Printf(TEXT("layout.json unreadable (run py -I Tools/HQCelebration/make_art.py): %s"), *Path);
		return false;
	}
	double TowerFrontW = 0.0;
	double FloorH = 0.0;
	(*Constants)->TryGetNumberField(TEXT("tower_front_w"), TowerFrontW);
	(*Constants)->TryGetNumberField(TEXT("floor_h"), FloorH);
	for (const TPair<FString, TSharedPtr<FJsonValue>>& ImageEntry : (*Images)->Values)
	{
		const TSharedPtr<FJsonObject> ImageObject = ImageEntry.Value.IsValid() ? ImageEntry.Value->AsObject() : nullptr;
		FArtInfo& Info = Out.Add(FName(*ImageEntry.Key));
		Info.Size = ReadPair(ImageObject, TEXT("size"));
		Info.Ref = ReadPair(ImageObject, TEXT("ref"));
		Info.Front = ReadPair(ImageObject, TEXT("front_size"));
		// 층 그림은 앞면 크기를 따로 적지 않는다 — 탑 상수(앞면 폭·층 높이)
		if (Info.Front.IsZero() && ImageEntry.Key.StartsWith(TEXT("T_HQClimb_Floor")))
		{
			Info.Front = FVector2D(TowerFrontW, FloorH);
		}
	}
	const TSharedPtr<FJsonObject>* Title = nullptr;
	const TSharedPtr<FJsonObject>* Letters = nullptr;
	if (Root->TryGetObjectField(TEXT("title"), Title) && (*Title)->TryGetObjectField(TEXT("letters"), Letters))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& LetterEntry : (*Letters)->Values)
		{
			const TSharedPtr<FJsonObject> LetterObject = LetterEntry.Value.IsValid() ? LetterEntry.Value->AsObject() : nullptr;
			FString Texture;
			double BaselinePx = -1.0;
			if (LetterObject.IsValid() && LetterObject->TryGetStringField(TEXT("texture"), Texture)
				&& LetterObject->TryGetNumberField(TEXT("baseline_y_px"), BaselinePx))
			{
				if (FArtInfo* Info = Out.Find(FName(*Texture)))
				{
					Info->BaselinePx = BaselinePx;
				}
			}
		}
	}
	return true;
}

static const UWidget* ParentAcrossTrees(const UWidget* Item)
{
	if (const UWidget* Parent = Item->GetParent()) return Parent;
	// 카드처럼 자식 UserWidget 안의 루트는 부모 패널 대신 그 UserWidget 으로 올라간다
	const UWidgetTree* OwnerTree = Cast<UWidgetTree>(Item->GetOuter());
	return OwnerTree ? Cast<UWidget>(OwnerTree->GetOuter()) : nullptr;
}

static bool IsUnderWidget(const UWidget* Item, const UWidget* Ancestor)
{
	for (const UWidget* Node = Item; Node; Node = ParentAcrossTrees(Node))
	{
		if (Node == Ancestor) return true;
	}
	return false;
}

static bool IsLaidOutTo(const UWidget* Item, const UWidget* Ref)
{
	for (const UWidget* Node = Item; Node; Node = ParentAcrossTrees(Node))
	{
		if (!Node->IsVisible()) return false;
		if (Node == Ref) break;
	}
	return Item != nullptr;
}

// 기준 부품까지(포함) 하나라도 숨김이거나 불투명도 곱(이미지는 틴트 알파 포함) ≤ 0.01 이면 내지 않는다 — 시안 skip_hidden 과 같은 규칙
static bool IsShownTo(const UWidget* Item, const UWidget* Ref, float& OutOpacity)
{
	if (!IsLaidOutTo(Item, Ref)) return false;
	float ChainOpacity = 1.f;
	for (const UWidget* Node = Item; Node; Node = ParentAcrossTrees(Node))
	{
		ChainOpacity *= Node->GetRenderOpacity();
		if (Node == Ref) break;
	}
	if (const UImage* AsImage = Cast<UImage>(Item))
	{
		ChainOpacity *= AsImage->GetColorAndOpacity().A;
	}
	OutOpacity = ChainOpacity;
	return ChainOpacity > HiddenOpacity;
}

static FBox2D ToRefBox(const FGeometry& RefGeometry, const FGeometry& ItemGeometry, const FBox2D& LocalBox)
{
	FBox2D RefBox(ForceInit);
	const FVector2D Corners[] = {
		LocalBox.Min, FVector2D(LocalBox.Max.X, LocalBox.Min.Y), LocalBox.Max, FVector2D(LocalBox.Min.X, LocalBox.Max.Y) };
	for (const FVector2D& Corner : Corners)
	{
		const FVector2D InRef = RefGeometry.AbsoluteToLocal(ItemGeometry.LocalToAbsolute(Corner));
		RefBox += InRef;
	}
	return RefBox;
}

// Slate 는 클립 밖(화면 밖) 위젯을 그리지 않아 캐시 기하가 비어 있다 ― 그때는 부모가 지금 배치하는 자리로 잰다
static FGeometry GeometryOf(const UWidget& Item)
{
	const FGeometry& Cached = Item.GetCachedGeometry();
	const UPanelWidget* Parent = Item.GetParent();
	if (!Cached.GetLocalSize().IsZero() || !Parent) return Cached;
	const TSharedPtr<SWidget> ParentSlate = Parent->GetCachedWidget();
	const TSharedPtr<SWidget> ItemSlate = Item.GetCachedWidget();
	if (!ParentSlate.IsValid() || !ItemSlate.IsValid()) return Cached;
	FArrangedChildren Arranged(EVisibility::All);
	ParentSlate->ArrangeChildren(GeometryOf(*Parent), Arranged);
	for (int32 ArrangedIndex = 0; ArrangedIndex < Arranged.Num(); ++ArrangedIndex)
	{
		if (Arranged[ArrangedIndex].Widget == ItemSlate) return Arranged[ArrangedIndex].Geometry;
	}
	return Cached;
}

static FBox2D WidgetBox(const FGeometry& RefGeometry, const UWidget& Item)
{
	const FGeometry ItemGeometry = GeometryOf(Item);
	const FVector2D ItemSize = ItemGeometry.GetLocalSize();
	return ToRefBox(RefGeometry, ItemGeometry, FBox2D(FVector2D::ZeroVector, ItemSize));
}

static TSharedPtr<FJsonObject> BoxJson(const FBox2D& Box, float BoxOpacity)
{
	TSharedPtr<FJsonObject> BoxObject = MakeShared<FJsonObject>();
	BoxObject->SetNumberField(TEXT("x"), Box.Min.X);
	BoxObject->SetNumberField(TEXT("y"), Box.Min.Y);
	BoxObject->SetNumberField(TEXT("w"), Box.Max.X - Box.Min.X);
	BoxObject->SetNumberField(TEXT("h"), Box.Max.Y - Box.Min.Y);
	BoxObject->SetNumberField(TEXT("o"), BoxOpacity);
	return BoxObject;
}

static const FArtInfo* FindArt(const FArtMap& Art, const UImage* Image)
{
	const UObject* Resource = Image ? Image->GetBrush().GetResourceObject() : nullptr;
	return Resource ? Art.Find(Resource->GetFName()) : nullptr;
}

// 그림 안 앞면(ref = 앞면 왼쪽 아래, front_size) → 기준 부품 상자. 세로로 늘린 이웃은 늘어난 만큼이 앞면 높이에 들어간다
static bool FrontBox(const FGeometry& RefGeometry, const UImage& Image, const FArtInfo& Info, FBox2D& OutBox)
{
	const FGeometry ImageGeometry = GeometryOf(Image);
	const FVector2D ImageSize = ImageGeometry.GetLocalSize();
	if (Info.Size.X <= 0.0 || Info.Front.X <= 0.0 || ImageSize.X <= 0.0) return false;
	const double PixelScale = ImageSize.X / Info.Size.X;
	const FVector2D TopLeft(Info.Ref.X * PixelScale, (Info.Ref.Y - Info.Front.Y) * PixelScale);
	const FVector2D BottomRight(TopLeft.X + Info.Front.X * PixelScale, ImageSize.Y - (Info.Size.Y - Info.Ref.Y) * PixelScale);
	OutBox = ToRefBox(RefGeometry, ImageGeometry, FBox2D(TopLeft, BottomRight));
	return true;
}

static void AddNamed(FJsonObject& Group, const UWidgetTree& Tree, const UWidget& Ref, const FGeometry& RefGeometry, bool bWholeTree)
{
	Tree.ForEachWidget([&](UWidget* Item)
	{
		float ItemOpacity = 0.f;
		if (Item == &Ref || (!bWholeTree && !IsUnderWidget(Item, &Ref)) || !IsShownTo(Item, &Ref, ItemOpacity)) return;
		Group.SetObjectField(Item->GetName(), BoxJson(WidgetBox(RefGeometry, *Item), ItemOpacity));
	});
}

static void AddChildBoxes(FJsonObject& Group, const UUserWidget& Owner, const UWidget& Ref, const FGeometry& RefGeometry,
	const TCHAR* PanelName, const TCHAR* ChildPrefix)
{
	const UPanelWidget* Panel = Cast<UPanelWidget>(Owner.GetWidgetFromName(PanelName));
	if (!Panel) return;
	for (int32 ChildIndex = 0; ChildIndex < Panel->GetChildrenCount(); ++ChildIndex)
	{
		const UWidget* Child = Panel->GetChildAt(ChildIndex);
		float ChildOpacity = 0.f;
		if (Child && IsShownTo(Child, &Ref, ChildOpacity))
		{
			Group.SetObjectField(FString::Printf(TEXT("%s.%s%d"), PanelName, ChildPrefix, ChildIndex),
				BoxJson(WidgetBox(RefGeometry, *Child), ChildOpacity));
		}
	}
}

// 칸 = UOverlay[글자 그림, 광택]. 기준선 = 글자 그림 안 (0, baseline_y_px) 점. 공백 칸은 그림이 없어 빠진다
static void AddBaselines(FJsonObject& Group, const UUserWidget& Owner, const UWidget& Ref, const FGeometry& RefGeometry,
	const TCHAR* RowName, const FArtMap& Art)
{
	const UPanelWidget* Row = Cast<UPanelWidget>(Owner.GetWidgetFromName(RowName));
	if (!Row) return;
	for (int32 LetterIndex = 0; LetterIndex < Row->GetChildrenCount(); ++LetterIndex)
	{
		const UPanelWidget* Cell = Cast<UPanelWidget>(Row->GetChildAt(LetterIndex));
		const UImage* Glyph = (Cell && Cell->GetChildrenCount() > 0) ? Cast<UImage>(Cell->GetChildAt(0)) : nullptr;
		const FArtInfo* Info = FindArt(Art, Glyph);
		float GlyphOpacity = 0.f;
		if (!Info || Info->BaselinePx < 0.0 || Info->Size.Y <= 0.0 || !IsShownTo(Glyph, &Ref, GlyphOpacity)) continue;
		const FGeometry GlyphGeometry = GeometryOf(*Glyph);
		const FVector2D GlyphSize = GlyphGeometry.GetLocalSize();
		const FVector2D Baseline = RefGeometry.AbsoluteToLocal(
			GlyphGeometry.LocalToAbsolute(FVector2D(0.0, GlyphSize.Y * Info->BaselinePx / Info->Size.Y)));
		Group.SetObjectField(FString::Printf(TEXT("%s.Letter%d.Baseline"), RowName, LetterIndex),
			BoxJson(FBox2D(Baseline, Baseline), GlyphOpacity));
	}
}

// 별의 보이는 크기 = 위젯 상자 × 그림의 알파 경계(알파 ≥ 0.5) — 박스만 보면 빛살이 그림의 일부만 차지하는 별이 작게 보여도 못 잡는다
static bool AlphaBoundsUV(const UTexture* Texture, FBox2D& OutUV, FString& OutError)
{
	static TMap<FName, FBox2D> Cache;
	if (!Texture) return false;
	if (const FBox2D* Cached = Cache.Find(Texture->GetFName()))
	{
		OutUV = *Cached;
		return true;
	}
	// 그림 원본 PNG(Task 4 생성물 또는 Content 안 원본) — 쿠킹된 플랫폼 데이터는 읽지 않는다
	const FString Name = Texture->GetName();
	const FString Candidates[] = {
		FPaths::ProjectDir() / TEXT("Tools/HQCelebration/out") / (Name + TEXT(".png")),
		FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Texture->GetPackage()->GetName(), TEXT(".png"))) };
	FImage Pixels;
	bool bLoaded = false;
	for (const FString& Candidate : Candidates)
	{
		if (FPaths::FileExists(Candidate) && FImageUtils::LoadImage(*Candidate, Pixels))
		{
			bLoaded = true;
			break;
		}
	}
	if (!bLoaded)
	{
		OutError = FString::Printf(TEXT("star art PNG not found for %s"), *Name);
		return false;
	}
	FImage Bgra;
	Pixels.CopyTo(Bgra, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	const TArrayView64<FColor> Texels = Bgra.AsBGRA8();
	int32 MinX = Bgra.SizeX, MinY = Bgra.SizeY, MaxX = -1, MaxY = -1;
	for (int32 Y = 0; Y < Bgra.SizeY; ++Y)
	{
		for (int32 X = 0; X < Bgra.SizeX; ++X)
		{
			if (Texels[static_cast<int64>(Y) * Bgra.SizeX + X].A >= 128)
			{
				MinX = FMath::Min(MinX, X); MinY = FMath::Min(MinY, Y);
				MaxX = FMath::Max(MaxX, X); MaxY = FMath::Max(MaxY, Y);
			}
		}
	}
	if (MaxX < 0)
	{
		OutError = FString::Printf(TEXT("star art %s has no alpha >= 0.5"), *Name);
		return false;
	}
	OutUV = FBox2D(FVector2D(double(MinX) / Bgra.SizeX, double(MinY) / Bgra.SizeY),
		FVector2D(double(MaxX + 1) / Bgra.SizeX, double(MaxY + 1) / Bgra.SizeY));
	Cache.Add(Texture->GetFName(), OutUV);
	return true;
}

static void AddStarVisible(FJsonObject& Group, const UUserWidget& Owner, const UWidget& Ref, const FGeometry& RefGeometry, TArray<FString>& Errors)
{
	const UPanelWidget* Layer = Cast<UPanelWidget>(Owner.GetWidgetFromName(TEXT("StarLayer")));
	for (int32 StarIndex = 0; Layer && StarIndex < Layer->GetChildrenCount(); ++StarIndex)
	{
		const UImage* Star = Cast<UImage>(Layer->GetChildAt(StarIndex));
		float StarOpacity = 0.f;
		if (!Star || !IsShownTo(Star, &Ref, StarOpacity)) continue;
		FBox2D UV(ForceInit);
		FString Problem;
		if (!AlphaBoundsUV(Cast<UTexture>(Star->GetBrush().GetResourceObject()), UV, Problem))
		{
			Errors.AddUnique(Problem);
			continue;
		}
		const FGeometry StarGeometry = GeometryOf(*Star);
		const FVector2D Size = StarGeometry.GetLocalSize();
		Group.SetObjectField(FString::Printf(TEXT("StarLayer.Star%d.Visible"), StarIndex),
			BoxJson(ToRefBox(RefGeometry, StarGeometry, FBox2D(UV.Min * Size, UV.Max * Size)), StarOpacity));
	}
}

// TowerFront = 기존 층 16장 앞면 합집합(로비·새 층 제외), NewFloor.Front = TopPiece 의 꺼진 층, Neighbor<i>.Front = 시안 C 목록 순서 이름
static int32 AddFronts(FJsonObject& Group, const UUserWidget& Owner, const UWidget& Ref, const FGeometry& RefGeometry, const FArtMap& Art)
{
	static const FName FloorTextures[] = { FName(TEXT("T_HQClimb_FloorA")), FName(TEXT("T_HQClimb_FloorB")), FName(TEXT("T_HQClimb_FloorC")) };
	static const FName NewFloorTexture(TEXT("T_HQClimb_FloorDark"));
	const UWidget* Tower = Owner.GetWidgetFromName(TEXT("TowerRoot"));
	const UWidget* Top = Owner.GetWidgetFromName(TEXT("TopPiece"));
	FBox2D TowerUnion(ForceInit);
	float TowerOpacity = 0.f;
	int32 FloorCount = 0;
	if (Tower && Owner.WidgetTree)
	{
		Owner.WidgetTree->ForEachWidget([&](UWidget* Item)
		{
			const UImage* FloorImage = Cast<UImage>(Item);
			const UObject* Resource = FloorImage ? FloorImage->GetBrush().GetResourceObject() : nullptr;
			const FArtInfo* Info = FindArt(Art, FloorImage);
			float FloorOpacity = 0.f;
			FBox2D Front(ForceInit);
			if (!Resource || !Info || !IsUnderWidget(FloorImage, Tower) || !IsShownTo(FloorImage, &Ref, FloorOpacity)
				|| !FrontBox(RefGeometry, *FloorImage, *Info, Front)) return;
			const bool bInTop = Top && IsUnderWidget(FloorImage, Top);
			const FName ResourceName = Resource->GetFName();
			if (bInTop && ResourceName == NewFloorTexture)
			{
				Group.SetObjectField(TEXT("NewFloor.Front"), BoxJson(Front, FloorOpacity));
			}
			else if (!bInTop && (ResourceName == FloorTextures[0] || ResourceName == FloorTextures[1] || ResourceName == FloorTextures[2]))
			{
				TowerUnion += Front;
				TowerOpacity = FMath::Max(TowerOpacity, FloorOpacity);
				++FloorCount;
			}
		});
	}
	if (FloorCount > 0)
	{
		Group.SetObjectField(TEXT("TowerFront"), BoxJson(TowerUnion, TowerOpacity));
	}

	for (int32 NeighborIndex = 0; NeighborIndex < 8; ++NeighborIndex)
	{
		const UImage* Neighbor = Cast<UImage>(Owner.GetWidgetFromName(*FString::Printf(TEXT("Neighbor%d"), NeighborIndex)));
		const FArtInfo* Info = FindArt(Art, Neighbor);
		float NeighborOpacity = 0.f;
		FBox2D Front(ForceInit);
		if (Info && IsShownTo(Neighbor, &Ref, NeighborOpacity) && FrontBox(RefGeometry, *Neighbor, *Info, Front))
		{
			Group.SetObjectField(FString::Printf(TEXT("Neighbor%d.Front"), NeighborIndex), BoxJson(Front, NeighborOpacity));
		}
	}
	return FloorCount;
}

// 줄 우선 칸 번호 그대로(보이는 카드만) — 시안 RewardCard<i>·card<i> 와 같은 번호
static TArray<TPair<int32, UHQCelebrationRewardCardWidget*>> ShownCards(const UUserWidget& Owner, const UWidget& Ref)
{
	TArray<TPair<int32, UHQCelebrationRewardCardWidget*>> Cards;
	const UPanelWidget* Area = Cast<UPanelWidget>(Owner.GetWidgetFromName(TEXT("RewardArea")));
	int32 SlotIndex = 0;
	for (int32 RowIndex = 0; Area && RowIndex < Area->GetChildrenCount(); ++RowIndex)
	{
		const UPanelWidget* CardRow = Cast<UPanelWidget>(Area->GetChildAt(RowIndex));
		for (int32 CardIndex = 0; CardRow && CardIndex < CardRow->GetChildrenCount(); ++CardIndex, ++SlotIndex)
		{
			UHQCelebrationRewardCardWidget* Card = Cast<UHQCelebrationRewardCardWidget>(CardRow->GetChildAt(CardIndex));
			float CardOpacity = 0.f;
			if (Card && IsShownTo(Card, &Ref, CardOpacity))
			{
				Cards.Emplace(SlotIndex, Card);
			}
		}
	}
	return Cards;
}

// 줄바꿈 없는 글자가 받은 칸보다 넓으면 잘린다(말줄임 포함) ― 원하는 폭 > 배치 폭
static void AddOverflow(TArray<TSharedPtr<FJsonValue>>& Out, const UWidgetTree& Tree, const UWidget& Scope, const FString& OwnerLabel)
{
	Tree.ForEachWidget([&](UWidget* Item)
	{
		const UTextBlock* Text = Cast<UTextBlock>(Item);
		if (!Text || Text->GetText().IsEmpty() || !IsUnderWidget(Text, &Scope) || !IsLaidOutTo(Text, &Scope)) return;
		const FVector2D Desired = Text->GetDesiredSize();
		const FVector2D Allocated = Text->GetCachedGeometry().GetLocalSize();
		if (Allocated.X <= 0.0) return;
		if (Desired.X > Allocated.X + 0.5 || Desired.Y > Allocated.Y + 0.5)
		{
			TSharedPtr<FJsonObject> OverflowEntry = MakeShared<FJsonObject>();
			OverflowEntry->SetStringField(TEXT("widget"), OwnerLabel + TEXT(".") + Text->GetName());
			OverflowEntry->SetStringField(TEXT("text"), Text->GetText().ToString());
			OverflowEntry->SetNumberField(TEXT("desired_w"), Desired.X);
			OverflowEntry->SetNumberField(TEXT("allocated_w"), Allocated.X);
			OverflowEntry->SetNumberField(TEXT("desired_h"), Desired.Y);
			OverflowEntry->SetNumberField(TEXT("allocated_h"), Allocated.Y);
			Out.Add(MakeShared<FJsonValueObject>(OverflowEntry));
		}
	});
}

static FString TextOf(const UUserWidget& Owner, const TCHAR* Name)
{
	const UTextBlock* Text = Cast<UTextBlock>(Owner.GetWidgetFromName(Name));
	return Text ? Text->GetText().ToString() : FString();
}

static bool IsWidgetShown(const UUserWidget& Owner, const TCHAR* Name)
{
	const UWidget* Found = Owner.GetWidgetFromName(Name);
	return Found && IsLaidOutTo(Found, nullptr);
}

static FString RunDirectory()
{
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("HQClimb") / TEXT("run");
	IFileManager::Get().MakeDirectory(*Directory, true);
	return Directory;
}

static bool SaveReport(const TSharedPtr<FJsonObject>& Report, const FString& FileName)
{
	FString Json;
	FJsonSerializer::Serialize(Report.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
	return FFileHelper::SaveStringToFile(Json, *(RunDirectory() / (FileName + TEXT(".json"))), FFileHelper::EEncodingOptions::ForceUTF8);
}

// 폭×1440 가상 창에 4번 그린다 — 배치·틱(FreezeAt)·제목 줄 첫 배치 뒤 광택·별 위치까지 반영된 캐시 기하를 창 비율과 무관하게 얻는다
static bool DrawOffscreen(UUserWidget& Widget, int32 Width, const FString& FileName)
{
	FWidgetRenderer Renderer(true);
	const FVector2D DrawSize(Width, HQTowerClimbFx::VirtualH);
	TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, false));
	if (!Target.IsValid()) return false;
	const TSharedRef<SWidget> SlateWidget = Widget.TakeWidget();
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		Renderer.DrawWidget(Target.Get(), SlateWidget, 1.f, DrawSize, 0.f);
		FlushRenderingCommands();
	}
	FImage Pixels;
	if (!FImageUtils::GetRenderTargetImage(Target.Get(), Pixels)) return false;
	Pixels.GammaSpace = EGammaSpace::sRGB;
	TArray64<uint8> Bytes;
	return FImageUtils::CompressImage(Bytes, TEXT("png"), Pixels) && FFileHelper::SaveArrayToFile(Bytes, *FileName);
}

static void Measure(const TArray<FString>& Args, UWorld* World)
{
	const int32 Width = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 2560;
	const FString MeasureName = Args.Num() > 1 ? Args[1] : FString(TEXT("measure"));
	const bool bLive = Args.Num() > 2 && Args[2] == TEXT("live");
	UHQLevelUpCelebrationWidget* Celebration = FindActive<UHQLevelUpCelebrationWidget>(World);
	if (!Celebration || !Celebration->WidgetTree || Width <= 0)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.Measure passed=0: usage <Width> <Name> [live]; an open celebration is required"));
		return;
	}

	TArray<FString> Errors;
	const FString PngPath = RunDirectory() / (MeasureName + TEXT(".png"));
	if (!bLive && !DrawOffscreen(*Celebration, Width, PngPath))
	{
		Errors.Add(TEXT("offscreen draw failed (-nullrhi gives empty geometry)"));
	}

	FArtMap Art;
	FString ArtError;
	const bool bArtLoaded = LoadArt(Art, ArtError);
	if (!bArtLoaded)
	{
		Errors.Add(ArtError);
	}

	const UWidget* Screen = Celebration->GetWidgetFromName(TEXT("MainCanvas"));
	if (!Screen)
	{
		Screen = Celebration->WidgetTree->RootWidget;
	}
	if (!Screen)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.Measure passed=0: celebration has no root widget"));
		return;
	}

	TSharedPtr<FJsonObject> Report = MakeShared<FJsonObject>();

	// ----- screen -----
	const FGeometry& ScreenGeometry = Screen->GetCachedGeometry();
	const FVector2D ScreenSize = ScreenGeometry.GetLocalSize();
	if (FMath::Abs(ScreenSize.X - Width) > 1.0 || FMath::Abs(ScreenSize.Y - HQTowerClimbFx::VirtualH) > 1.0)
	{
		Errors.Add(FString::Printf(TEXT("screen ref %s is %.1fx%.1f, expected %dx%.0f"),
			*Screen->GetName(), ScreenSize.X, ScreenSize.Y, Width, HQTowerClimbFx::VirtualH));
	}
	TSharedPtr<FJsonObject> ScreenGroup = MakeShared<FJsonObject>();
	ScreenGroup->SetObjectField(TEXT("__ref"), BoxJson(WidgetBox(ScreenGeometry, *Screen), 1.f));
	AddNamed(*ScreenGroup, *Celebration->WidgetTree, *Screen, ScreenGeometry, false);
	AddChildBoxes(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, TEXT("TitleRowLevel"), TEXT("Letter"));
	AddChildBoxes(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, TEXT("TitleRowRank"), TEXT("Letter"));
	AddChildBoxes(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, TEXT("StarLayer"), TEXT("Star"));
	AddChildBoxes(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, TEXT("NewWindows"), TEXT("Win"));
	int32 FloorCount = 0;
	if (bArtLoaded)
	{
		AddBaselines(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, TEXT("TitleRowLevel"), Art);
		AddBaselines(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, TEXT("TitleRowRank"), Art);
		FloorCount = AddFronts(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, Art);
	}
	AddStarVisible(*ScreenGroup, *Celebration, *Screen, ScreenGeometry, Errors);

	// ----- 카드 -----
	TSharedPtr<FJsonObject> Texts = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Overflow;
	AddOverflow(Overflow, *Celebration->WidgetTree, *Screen, TEXT("screen"));
	const TArray<TPair<int32, UHQCelebrationRewardCardWidget*>> Cards = ShownCards(*Celebration, *Screen);
	for (const TPair<int32, UHQCelebrationRewardCardWidget*>& CardEntry : Cards)
	{
		UHQCelebrationRewardCardWidget* Card = CardEntry.Value;
		float CardOpacity = 0.f;
		IsShownTo(Card, Screen, CardOpacity);
		ScreenGroup->SetObjectField(FString::Printf(TEXT("RewardCard%d"), CardEntry.Key), BoxJson(WidgetBox(ScreenGeometry, *Card), CardOpacity));

		const FString GroupName = FString::Printf(TEXT("card%d"), CardEntry.Key);
		const FGeometry& CardGeometry = Card->GetCachedGeometry();
		TSharedPtr<FJsonObject> CardGroup = MakeShared<FJsonObject>();
		CardGroup->SetObjectField(TEXT("__ref"), BoxJson(WidgetBox(CardGeometry, *Card), CardOpacity));
		if (Card->WidgetTree)
		{
			AddNamed(*CardGroup, *Card->WidgetTree, *Card, CardGeometry, true);
			AddOverflow(Overflow, *Card->WidgetTree, *Card, GroupName);
		}
		Report->SetObjectField(GroupName, CardGroup);
		Texts->SetStringField(GroupName + TEXT(".SmallText"), TextOf(*Card, TEXT("SmallText")));
		Texts->SetStringField(GroupName + TEXT(".LargeText"), TextOf(*Card, TEXT("LargeText")));
	}
	Report->SetObjectField(TEXT("screen"), ScreenGroup);

	// ----- 명판 -----
	if (const UWidget* Plaque = Celebration->GetWidgetFromName(TEXT("Plaque")))
	{
		const FGeometry& PlaqueGeometry = Plaque->GetCachedGeometry();
		float PlaqueOpacity = 0.f;
		IsShownTo(Plaque, Screen, PlaqueOpacity);
		TSharedPtr<FJsonObject> PlaqueGroup = MakeShared<FJsonObject>();
		PlaqueGroup->SetObjectField(TEXT("__ref"), BoxJson(WidgetBox(PlaqueGeometry, *Plaque), PlaqueOpacity));
		AddNamed(*PlaqueGroup, *Celebration->WidgetTree, *Plaque, PlaqueGeometry, false);
		Report->SetObjectField(TEXT("plaque"), PlaqueGroup);
	}

	// ----- 모드 단언(Task 7 Step 5: 재사용 인스턴스의 다른 모드 잔재 0) -----
	const bool bRankMode = IsWidgetShown(*Celebration, TEXT("TitleRowRank"));
	const bool bModeClean = bRankMode
		? (!IsWidgetShown(*Celebration, TEXT("TitleRowLevel")) && !IsWidgetShown(*Celebration, TEXT("NumberClip"))
			&& !IsWidgetShown(*Celebration, TEXT("PlaqueLvText")) && !IsWidgetShown(*Celebration, TEXT("RewardArea"))
			&& IsWidgetShown(*Celebration, TEXT("NameClip")) && !TextOf(*Celebration, TEXT("PlaqueNameNew")).IsEmpty())
		: (!IsWidgetShown(*Celebration, TEXT("NameClip")) && IsWidgetShown(*Celebration, TEXT("TitleRowLevel")));
	if (!bModeClean)
	{
		Errors.Add(bRankMode ? TEXT("rank mode shows level-mode parts") : TEXT("level mode shows rank-mode parts"));
	}
	for (const TCHAR* TextName : { TEXT("EyebrowText"), TEXT("PlaqueLvText"), TEXT("PlaqueNumOld"), TEXT("PlaqueNumNew"),
		TEXT("PlaqueNameOld"), TEXT("PlaqueNameNew"), TEXT("TouchToCloseText") })
	{
		Texts->SetStringField(TextName, TextOf(*Celebration, TextName));
	}

	const IConsoleVariable* FreezeVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("cg.HQCelebration.FreezeAt"));
	const float FreezeAt = FreezeVariable ? FreezeVariable->GetFloat() : -1.f;
	const bool bPassed = Errors.IsEmpty() && Overflow.IsEmpty();

	TSharedPtr<FJsonObject> Meta = MakeShared<FJsonObject>();
	Meta->SetNumberField(TEXT("W"), Width);
	Meta->SetNumberField(TEXT("T"), FreezeAt);
	Meta->SetStringField(TEXT("name"), MeasureName);
	Meta->SetStringField(TEXT("mode"), bRankMode ? TEXT("rank") : TEXT("level"));
	Meta->SetBoolField(TEXT("mode_clean"), bModeClean);
	Meta->SetBoolField(TEXT("offscreen"), !bLive);
	Meta->SetStringField(TEXT("png"), bLive ? FString() : PngPath);
	Meta->SetStringField(TEXT("ref_widget"), Screen->GetName());
	Meta->SetNumberField(TEXT("tower_floors"), FloorCount);
	Meta->SetNumberField(TEXT("cards_shown"), Cards.Num());
	Meta->SetObjectField(TEXT("texts"), Texts);
	Meta->SetArrayField(TEXT("overflow"), Overflow);
	TArray<TSharedPtr<FJsonValue>> ErrorValues;
	for (const FString& Problem : Errors)
	{
		ErrorValues.Add(MakeShared<FJsonValueString>(Problem));
		UE_LOG(LogTemp, Warning, TEXT("HQCelebUI.Measure %s: %s"), *MeasureName, *Problem);
	}
	Meta->SetArrayField(TEXT("errors"), ErrorValues);
	Meta->SetBoolField(TEXT("passed"), bPassed);
	Report->SetObjectField(TEXT("__meta"), Meta);

	const bool bSaved = SaveReport(Report, MeasureName);
	UE_LOG(LogTemp, Display, TEXT("HQCelebUI.Measure %s passed=%d T=%.2f ref=%.1fx%.1f mode=%s cards=%d floors=%d overflow=%d errors=%d file=%s"),
		*MeasureName, (bPassed && bSaved) ? 1 : 0, FreezeAt, ScreenSize.X, ScreenSize.Y, bRankMode ? TEXT("rank") : TEXT("level"),
		Cards.Num(), FloorCount, Overflow.Num(), Errors.Num(), *(RunDirectory() / (MeasureName + TEXT(".json"))));
}

// ----- 보상 칸 개수 -----

// 축하 창 WBP 에 저작된 카드 클래스로 임시 카드 하나를 만든다 — 큰 줄 글자 폭을 실제 서체·크기 노브로 잰다
static UHQCelebrationRewardCardWidget* CreateMeasureCard(UWorld* World, const FCelebContext& Context)
{
	const UWidgetBlueprintGeneratedClass* CelebBlueprint = Cast<UWidgetBlueprintGeneratedClass>(Context.CelebClass.Get());
	const UWidgetTree* CelebTree = CelebBlueprint ? CelebBlueprint->GetWidgetTreeArchetype() : nullptr;
	UClass* CardClass = nullptr;
	if (CelebTree)
	{
		CelebTree->ForEachWidget([&CardClass](UWidget* Item)
		{
			if (!CardClass && Item->IsA<UHQCelebrationRewardCardWidget>()) CardClass = Item->GetClass();
		});
	}
	return CardClass ? CreateWidget<UHQCelebrationRewardCardWidget>(World, CardClass) : nullptr;
}

// 줄이기 전 큰 줄 폭 = 카드 클래스 기본 글자 크기(해금/아이템)로 잰 폭
static double RawLargeWidth(const UHQCelebrationRewardCardWidget& Card, const UTextBlock& LargeText, const FHQRewardSlot& Reward)
{
	const bool bUnlock = HQCelebrationReward::MakeCardText(Reward).bUnlock;
	const FFloatProperty* SizeProperty = FindFProperty<FFloatProperty>(Card.GetClass(), bUnlock ? TEXT("UnlockLargeFontSize") : TEXT("ItemLargeFontSize"));
	if (!SizeProperty || !FSlateApplication::IsInitialized()) return -1.0;
	FSlateFontInfo Font = LargeText.GetFont();
	Font.Size = SizeProperty->GetPropertyValue_InContainer(&Card);
	return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(HQCelebrationReward::MakeCardText(Reward).Large, Font).X;
}

static void RewardSlotCounts(UWorld* World)
{
	FCelebContext Context;
	if (!ResolveCeleb(World, Context))
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.RewardSlotCounts passed=0: game world and DT_WidgetClass rows required"));
		return;
	}
	UHQManagePanelWidget* Panel = FindActive<UHQManagePanelWidget>(World);
	if (!Panel)
	{
		// 열지 않은 임시 인스턴스로 충분하다 — 보상 표는 저작 기본값(랜덤 보상·세계지도 그림)과 게임 인스턴스만 읽는다
		Panel = CreateWidget<UHQManagePanelWidget>(World, Context.PanelClass);
	}
	UHQCelebrationRewardCardWidget* Card = CreateMeasureCard(World, Context);
	const UTextBlock* LargeText = Card ? Cast<UTextBlock>(Card->GetWidgetFromName(TEXT("LargeText"))) : nullptr;
	if (!Panel || !LargeText)
	{
		UE_LOG(LogTemp, Error, TEXT("HQCelebUI.RewardSlotCounts passed=0: HQ panel or reward card (LargeText) unavailable"));
		return;
	}
	const TSharedRef<SWidget> CardSlate = Card->TakeWidget();

	TArray<TSharedPtr<FJsonValue>> LevelValues;
	int32 MaxCount = 0;
	int32 MaxCountLevel = 0;
	double WidestLarge = 0.0;
	double WidestRaw = 0.0;
	int32 WidestLevel = 0;
	FString WidestText;
	TArray<int32> OverCapacityLevels;
	for (int32 HQLevel = 2; HQLevel <= Context.Tables->GetMaxHQLevel(); ++HQLevel)
	{
		TArray<FHQRewardSlot> Rewards;
		FHQCelebrationCaptureAccess::CollectRewardSlots(*Panel, HQLevel, Rewards);
		double LevelWidest = 0.0;
		double LevelWidestRaw = 0.0;
		FString LevelWidestText;
		for (const FHQRewardSlot& Reward : Rewards)
		{
			Card->SetRewardSlot(Reward);
			CardSlate->SlatePrepass(1.f);
			const double LargeWidth = LargeText->GetDesiredSize().X;
			LevelWidestRaw = FMath::Max(LevelWidestRaw, RawLargeWidth(*Card, *LargeText, Reward));
			if (LargeWidth > LevelWidest)
			{
				LevelWidest = LargeWidth;
				LevelWidestText = LargeText->GetText().ToString();
			}
		}
		TSharedPtr<FJsonObject> LevelObject = MakeShared<FJsonObject>();
		LevelObject->SetNumberField(TEXT("level"), HQLevel);
		LevelObject->SetNumberField(TEXT("count"), Rewards.Num());
		LevelObject->SetNumberField(TEXT("widest_large_w"), LevelWidest);
		LevelObject->SetNumberField(TEXT("widest_large_raw_w"), LevelWidestRaw);
		LevelObject->SetStringField(TEXT("widest_large_text"), LevelWidestText);
		LevelValues.Add(MakeShared<FJsonValueObject>(LevelObject));
		if (Rewards.Num() > MaxCount)
		{
			MaxCount = Rewards.Num();
			MaxCountLevel = HQLevel;
		}
		WidestRaw = FMath::Max(WidestRaw, LevelWidestRaw);
		if (LevelWidest > WidestLarge)
		{
			WidestLarge = LevelWidest;
			WidestLevel = HQLevel;
			WidestText = LevelWidestText;
		}
		if (Rewards.Num() > RewardCardCapacity)
		{
			OverCapacityLevels.Add(HQLevel);
		}
	}

	TSharedPtr<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetArrayField(TEXT("levels"), LevelValues);
	Report->SetNumberField(TEXT("capacity"), RewardCardCapacity);
	Report->SetNumberField(TEXT("max_count"), MaxCount);
	Report->SetNumberField(TEXT("max_count_level"), MaxCountLevel);
	Report->SetNumberField(TEXT("widest_large_w"), WidestLarge);
	Report->SetNumberField(TEXT("widest_large_raw_w"), WidestRaw);
	Report->SetNumberField(TEXT("widest_large_level"), WidestLevel);
	Report->SetStringField(TEXT("widest_large_text"), WidestText);
	TArray<TSharedPtr<FJsonValue>> OverValues;
	for (const int32 OverLevel : OverCapacityLevels)
	{
		OverValues.Add(MakeShared<FJsonValueNumber>(OverLevel));
	}
	Report->SetArrayField(TEXT("over_capacity_levels"), OverValues);
	const bool bSaved = SaveReport(Report, TEXT("RewardSlotCounts"));
	if (OverCapacityLevels.Num() > 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("HQCelebUI.RewardSlotCounts: %d level(s) exceed %d cards; stop and ask the user for an overflow rule (Task 7 Step 6)"),
			OverCapacityLevels.Num(), RewardCardCapacity);
	}
	UE_LOG(LogTemp, Display, TEXT("HQCelebUI.RewardSlotCounts passed=%d max=%d@Lv.%d widest_large=%.1f@Lv.%d \"%s\" raw=%.1f over8=%d file=%s"),
		bSaved ? 1 : 0, MaxCount, MaxCountLevel, WidestLarge, WidestLevel, *WidestText, WidestRaw, OverCapacityLevels.Num(),
		*(RunDirectory() / TEXT("RewardSlotCounts.json")));
}

static FAutoConsoleCommandWithWorldAndArgs OpenLevelCommand(TEXT("HQCelebUI.OpenLevel"),
	TEXT("<Old> <New>: open the HQ panel (if needed) and call ShowLevelUpCelebration with the real reward slots of <New>. No save change."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&OpenLevel));

static FAutoConsoleCommandWithWorldAndArgs OpenRankCommand(TEXT("HQCelebUI.OpenRank"),
	TEXT("<OldTitleIndex> <NewTitleIndex> [over]: ECompanyTitle values; opens the celebration like UIManager::ShowPendingTitlePromotion (over = on top of an open level-up celebration)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&OpenRank));

static FAutoConsoleCommandWithWorldAndArgs OpenFixtureCommand(TEXT("HQCelebUI.OpenFixture"),
	TEXT("[Old New]: open the level-up celebration with the mockup's 4 cards (Skyline menu, premium recruit x1, random reward x1, normal trait box x1)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&OpenFixture));

static FAutoConsoleCommandWithWorld TapCommand(TEXT("HQCelebUI.Tap"),
	TEXT("Press the open celebration's background button once (skip, then close; closes at once while cg.HQCelebration.FreezeAt >= 0)."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&Tap));

static FAutoConsoleCommandWithWorld PressLevelUpCommand(TEXT("HQCelebUI.PressLevelUp"),
	TEXT("Run the open HQ panel's [Level Up] button handler once (real save change; use an isolated save copy)."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&PressLevelUp));

static FAutoConsoleCommandWithWorld GuideStateCommand(TEXT("HQCelebUI.GuideState"),
	TEXT("Log the active mission, HQ level and the celebration's close target the tutorial guide points at."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&GuideState));

static FAutoConsoleCommandWithWorldAndArgs MeasureCommand(TEXT("HQCelebUI.Measure"),
	TEXT("<Width> <Name> [live]: draw the open celebration offscreen at Width x 1440 (or use the live window) and write Saved/HQClimb/run/<Name>.json (+ .png) in MockupParity format."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Measure));

static FAutoConsoleCommandWithWorld RewardSlotCountsCommand(TEXT("HQCelebUI.RewardSlotCounts"),
	TEXT("Log and save CollectRewardSlots counts and the widest card large line for HQ levels 2..max."),
	FConsoleCommandWithWorldDelegate::CreateStatic(&RewardSlotCounts));
}

#endif
