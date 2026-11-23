#include "UI/Panel/MinePickerWidget.h"
#include "UI/Element/Cards/MineResourceCardWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Table/CountryInfoTable.h"
#include "Table/ResourceInfo.h"
#include "UI/UISoundTags.h"
#include "Enum/WidgetType.h"
#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/Spacer.h"
#include "Blueprint/WidgetTree.h"

UWidget* UMinePickerWidget::GetResourceCardWidget(EResourceType Resource) const
{
	for (UMineResourceCardWidget* Card : SpawnedCards)
	{
		if (Card && Card->GetResource() == Resource)
		{
			return Card;
		}
	}
	return nullptr;
}

UWidget* UMinePickerWidget::GetStartButtonWidget() const
{
	return StartButton;
}

void UMinePickerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UCloseButtonWidget* PanelClose = ModalFrame ? ModalFrame->GetCloseButton() : CloseButton.Get())
	{
		PanelClose->OnCloseClicked.RemoveDynamic(this, &UMinePickerWidget::HandleCloseClicked);
		PanelClose->OnCloseClicked.AddDynamic(this, &UMinePickerWidget::HandleCloseClicked);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UMinePickerWidget::HandleBackgroundClicked);
		BackgroundBtn->OnClicked.AddDynamic(this, &UMinePickerWidget::HandleBackgroundClicked);
	}
	if (StartButton)
	{
		StartButton->OnClicked().RemoveAll(this);
		StartButton->OnClicked().AddUObject(this, &UMinePickerWidget::HandleStartClicked);
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		MineMgr = GI->GetSubsystem<UMineManager>();
		ResourceMgr = GI->GetSubsystem<UResourceItemManager>();
	}
	if (MineMgr)
	{
		MineMgr->OnLineCreated.RemoveDynamic(this, &UMinePickerWidget::HandleLineCreated);
		MineMgr->OnUpgradeChanged.RemoveDynamic(this, &UMinePickerWidget::HandleUpgradeChanged);
		MineMgr->OnLineCreated.AddDynamic(this, &UMinePickerWidget::HandleLineCreated);
		MineMgr->OnUpgradeChanged.AddDynamic(this, &UMinePickerWidget::HandleUpgradeChanged);
	}
	if (ResourceMgr)
	{
		ResourceMgr->OnResourceChanged.RemoveAll(this);
		ResourceMgr->OnResourceChanged.AddUObject(this, &UMinePickerWidget::HandleResourceChanged);
	}
	RebuildResourceList();
	RefreshSubtitle();
	RefreshSelected();
}

void UMinePickerWidget::NativeDestruct()
{
	if (UCloseButtonWidget* PanelClose = ModalFrame ? ModalFrame->GetCloseButton() : CloseButton.Get())
		PanelClose->OnCloseClicked.RemoveDynamic(this, &UMinePickerWidget::HandleCloseClicked);
	if (BackgroundBtn) BackgroundBtn->OnClicked.RemoveDynamic(this, &UMinePickerWidget::HandleBackgroundClicked);
	if (StartButton) StartButton->OnClicked().RemoveAll(this);
	if (MineMgr)
	{
		MineMgr->OnLineCreated.RemoveDynamic(this, &UMinePickerWidget::HandleLineCreated);
		MineMgr->OnUpgradeChanged.RemoveDynamic(this, &UMinePickerWidget::HandleUpgradeChanged);
		MineMgr = nullptr;
	}
	if (ResourceMgr)
	{
		ResourceMgr->OnResourceChanged.RemoveAll(this);
		ResourceMgr = nullptr;
	}
	for (UMineResourceCardWidget* Card : SpawnedCards)
		if (Card) Card->OnSelected.RemoveDynamic(this, &UMinePickerWidget::HandleResourceSelected);
	SpawnedCards.Reset();
	Super::NativeDestruct();
}

void UMinePickerWidget::InitializeForCountry(ECountryType Country)
{
	CurrentCountry = Country;
	SelectedResource = EResourceType::None;
	if (UGameInstance* GI = GetGameInstance()) MineMgr = GI->GetSubsystem<UMineManager>();
	RefreshSubtitle();
	RebuildResourceList();
	RefreshSelected();
}

int32 UMinePickerWidget::CountInstalledLines(EResourceType Resource) const
{
	if (!MineMgr) return 0;
	const TArray<FMineLineState> Lines = MineMgr->GetMineLines(CurrentCountry);
	int32 Count = 0;
	for (const FMineLineState& Line : Lines)
		if (Line.Resource == Resource) ++Count;
	return Count;
}

float UMinePickerWidget::GetNewLineRatePerMinute(EResourceType Resource) const
{
	const UGameInstance* GI = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	bool bFound = false;
	const FResourceInfo Info = TableMgr ? TableMgr->GetResourceInfo(Resource, bFound) : FResourceInfo();
	return bFound && MineMgr && FMath::IsFinite(Info.MiningRatePerMinute)
		? Info.MiningRatePerMinute * MineMgr->GetRateMultiplier(CurrentCountry) : 0.0f;
}

void UMinePickerWidget::RebuildResourceList()
{
	if (!ResourceGrid || !MineMgr) return;
	for (UMineResourceCardWidget* Card : SpawnedCards)
		if (Card) Card->OnSelected.RemoveDynamic(this, &UMinePickerWidget::HandleResourceSelected);
	ResourceGrid->ClearChildren();
	SpawnedCards.Reset();
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return;
	bool bFound = false;
	const FCountryInfoTable CountryInfo = TableMgr->GetCountryInfo(CurrentCountry, bFound);
	const TSubclassOf<UUserWidget> CardClass = TableMgr->GetWidgetClass(EWidgetType::MineResourceCard);
	if (!bFound || !CardClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MinePicker] Missing country row or MineResourceCard class for %s"), *UEnum::GetValueAsString(CurrentCountry));
		return;
	}
	TSet<EResourceType> Seen;
	int32 TileIndex = 0;
	bool bSelectionStillAvailable = false;
	for (EResourceType Resource : CountryInfo.MinableResources)
	{
		if (Resource == EResourceType::None || Seen.Contains(Resource)) continue;
		Seen.Add(Resource);
		UMineResourceCardWidget* Card = CreateWidget<UMineResourceCardWidget>(this, CardClass);
		if (!Card) continue;
		Card->SetResource(CurrentCountry, Resource);
		Card->SetOccupied(CountInstalledLines(Resource));
		Card->OnSelected.AddDynamic(this, &UMinePickerWidget::HandleResourceSelected);
		if (UUniformGridSlot* GridSlot = ResourceGrid->AddChildToUniformGrid(Card, TileIndex / 3, TileIndex % 3))
		{
			const int32 Column = TileIndex % 3;
			GridSlot->SetHorizontalAlignment(Column == 0 ? HAlign_Left : Column == 1 ? HAlign_Center : HAlign_Right);
		}
		SpawnedCards.Add(Card);
		++TileIndex;
		if (Resource == SelectedResource) bSelectionStillAvailable = true;
	}
	if (TileIndex > 0 && TileIndex < 3 && WidgetTree)
	{
		USpacer* ColumnAnchor = WidgetTree->ConstructWidget<USpacer>();
		ColumnAnchor->SetSize(FVector2D(544.0f, 480.0f));
		ColumnAnchor->SetVisibility(ESlateVisibility::HitTestInvisible);
		ResourceGrid->AddChildToUniformGrid(ColumnAnchor, 0, 2);
	}
	if (!bSelectionStillAvailable)
	{
		SelectedResource = EResourceType::None;
		for (UMineResourceCardWidget* Card : SpawnedCards)
		{
			if (Card)
			{
				SelectedResource = Card->GetResource();
				break;
			}
		}
	}
	RefreshSelected();
}

void UMinePickerWidget::RefreshSubtitle()
{
	if (ModalFrame) ModalFrame->SetTitle(NSLOCTEXT("MinePicker", "Title", "채광 자원 선택"));
	if (!SubtitleText) return;
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	bool bFound = false;
	const FCountryInfoTable Info = TableMgr ? TableMgr->GetCountryInfo(CurrentCountry, bFound) : FCountryInfoTable();
	const int32 NextLine = MineMgr ? MineMgr->GetActiveLineCount(CurrentCountry) + 1 : 1;
	SubtitleText->SetText(bFound && !Info.DisplayName.IsEmpty() ? FText::Format(
		NSLOCTEXT("MinePicker", "Subtitle", "{0} 광산 {1}번 라인에서 캘 자원을 고릅니다"), Info.DisplayName, FText::AsNumber(NextLine)) : FText::GetEmpty());
	SubtitleText->SetVisibility(bFound && !Info.DisplayName.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UMinePickerWidget::RefreshSelected()
{
	const bool bStorage = MineMgr && MineMgr->GetMaxStorage(CurrentCountry) > 0;
	const bool bSlot = MineMgr && MineMgr->GetActiveLineCount(CurrentCountry) < MineMgr->GetMaxLines(CurrentCountry);
	for (UMineResourceCardWidget* Card : SpawnedCards)
		if (Card) Card->SetSelected(Card->GetResource() == SelectedResource);
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	bool bFound = false;
	const FResourceInfo Info = Tables && SelectedResource != EResourceType::None ? Tables->GetResourceInfo(SelectedResource, bFound) : FResourceInfo();
	if (SelectedResourceText)
	{
		SelectedResourceText->SetText(bFound && !Info.DisplayName.IsEmpty() ? FText::Format(NSLOCTEXT("MinePicker", "SelectedResource", "고른 자원: {0}"), Info.DisplayName) : FText::GetEmpty());
		SelectedResourceText->SetVisibility(bFound && !Info.DisplayName.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	const float Rate = SelectedResource != EResourceType::None ? GetNewLineRatePerMinute(SelectedResource) : 0.0f;
	if (AutoDepositText)
	{
		AutoDepositText->SetText(!bStorage ? NSLOCTEXT("MinePicker", "MissingStorageLimit", "저장 한도를 확인할 수 없습니다")
			: !bSlot ? NSLOCTEXT("MinePicker", "NoAvailableLine", "빈 광산 라인이 없습니다")
			: Rate > 0 ? FText::Format(NSLOCTEXT("MinePicker", "AutoDeposit", "분당 {0}개 채굴, 창고에 자동 입고"), FText::AsNumber(Rate)) : FText::GetEmpty());
		AutoDepositText->SetVisibility(!bStorage || !bSlot || Rate > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (StartButton)
	{
		const bool bLocked = !bStorage || !bSlot || SelectedResource == EResourceType::None || Rate <= 0;
		StartButton->SetButtonText(NSLOCTEXT("MinePicker", "InstallLine", "채광 라인 설치"));
		StartButton->SetLockedState(bLocked);
		StartButton->SetCost(!bLocked ? MineMgr->GetCreateLineCost(SelectedResource) : 0, EResourceType::Money, true);
		UTextBlock* Label = StartButton->WidgetTree ? Cast<UTextBlock>(StartButton->WidgetTree->FindWidget(TEXT("BtnText"))) : nullptr;
		if (Label && StartButton->bOverrideTextStyle)
		{
			const FSlateColor LockedInk(FLinearColor::FromSRGBColor(FColor(0x1B, 0x23, 0x30)));
			Label->SetColorAndOpacity(bLocked ? LockedInk : StartButton->BtnTextColor);
		}
	}
}

void UMinePickerWidget::HandleResourceSelected(EResourceType Resource)
{
	if (bCreatingLine) return;
	SelectedResource = Resource;
	RefreshSelected();
}

void UMinePickerWidget::HandleLineCreated(ECountryType Country, FMineLineState /*LineState*/)
{
	if (Country != CurrentCountry || bCreatingLine) return;
	RebuildResourceList();
	RefreshSubtitle();
}

void UMinePickerWidget::HandleUpgradeChanged(ECountryType Country, EMineUpgradeType /*UpgradeType*/, int32 /*NewLevel*/)
{
	if (Country != CurrentCountry || bCreatingLine) return;
	RebuildResourceList();
	RefreshSelected();
}

void UMinePickerWidget::HandleResourceChanged(EResourceType Resource, int64 /*NewValue*/)
{
	if (Resource == EResourceType::Money && !bCreatingLine) RefreshSelected();
}

void UMinePickerWidget::HandleStartClicked()
{
	if (!MineMgr || bCreatingLine || SelectedResource == EResourceType::None
		|| MineMgr->GetMaxStorage(CurrentCountry) <= 0 || MineMgr->GetActiveLineCount(CurrentCountry) >= MineMgr->GetMaxLines(CurrentCountry)) return;
	const EResourceType ResourceToCreate = SelectedResource;
	bCreatingLine = true;
	const bool bCreated = MineMgr->CreateMineLine(CurrentCountry, ResourceToCreate);
	bCreatingLine = false;
	if (bCreated) { PlayCloseSound(); RemoveFromParent(); return; }
	UGameInstance* GI = GetGameInstance();
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	if (UIMgr)
	{
		const int64 Cost = MineMgr->GetCreateLineCost(ResourceToCreate);
		if (Cost > 0 && ResourceMgr && !ResourceMgr->HasResource(EResourceType::Money, Cost)) UIMgr->NotifyInsufficientResource(EResourceType::Money, Cost);
		else UIMgr->ShowRejectNotification(NSLOCTEXT("MinePicker", "CreateLineFailed", "채굴 라인을 만들 수 없습니다"));
	}
	RebuildResourceList();
	RefreshSubtitle();
}

void UMinePickerWidget::HandleCloseClicked() { PlayCloseSound(); RemoveFromParent(); }
void UMinePickerWidget::HandleBackgroundClicked() { PlayCloseSound(); RemoveFromParent(); }
void UMinePickerWidget::PlayCloseSound()
{
	if (UGameInstance* GI = GetGameInstance())
		if (USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>()) SM->PlayUISound(CGUISoundTags::ModalClose);
}
