#include "UI/Panel/ProbabilityInfo/ProbabilityInfoPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Button.h"
#include "Components/GridPanel.h"
#include "Components/GridSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "Global/GlobalUtilFunctions.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Manager/TableManagerSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGradeCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGroupHeaderWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityItemRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityMatrixCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityPityRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityTabButtonWidget.h"

namespace ProbabilityInfoPanelLocal
{
	void ShowIf(UWidget* Widget, bool bShow, ESlateVisibility Shown = ESlateVisibility::SelfHitTestInvisible)
	{
		Widget->SetVisibility(bShow ? Shown : ESlateVisibility::Collapsed);
	}

	// 칸을 감싼 판은 WBP 에 따라 없을 수 있다
	void ShowSection(UWidget* Section, bool bShow)
	{
		if (Section)
		{
			Section->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	// 칩은 WBP 에 미리 놓은 판이다 ― 런타임에 TextBlock 을 만들면 글꼴이 폴백된다
	UTextBlock* FindChipText(UWidget* Widget, int32 Depth = 0)
	{
		if (!Widget || Depth > 8)
		{
			return nullptr;
		}
		if (UTextBlock* Text = Cast<UTextBlock>(Widget))
		{
			return Text;
		}
		if (UUserWidget* User = Cast<UUserWidget>(Widget))
		{
			return FindChipText(User->GetRootWidget(), Depth + 1);
		}
		if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
			{
				if (UTextBlock* Found = FindChipText(Panel->GetChildAt(Index), Depth + 1))
				{
					return Found;
				}
			}
		}
		return nullptr;
	}

	FLinearColor Opaque(const FLinearColor& Color)
	{
		return FLinearColor(Color.R, Color.G, Color.B, 1.f);
	}
}

UProbabilityInfoPanelWidget* UProbabilityInfoPanelWidget::Open(APlayerController* PC, const FProbabilityInfoSpec& Spec, int32 ZOrder)
{
	UGameInstance* GI = PC ? PC->GetGameInstance() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const TSubclassOf<UUserWidget> PanelClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::ProbabilityInfoPanel) : nullptr;
	if (!PanelClass || !PanelClass->IsChildOf(UProbabilityInfoPanelWidget::StaticClass()))
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] DT_WidgetClass 의 ProbabilityInfoPanel 행이 없거나 클래스가 맞지 않습니다 (%s)"),
			*GetNameSafe(PanelClass.Get()));
		return nullptr;
	}

	UProbabilityInfoPanelWidget* Panel = CreateWidget<UProbabilityInfoPanelWidget>(PC, PanelClass);
	if (!Panel)
	{
		return nullptr;
	}
	Panel->SetSpec(Spec);
	Panel->AddToViewport(ZOrder);
	return Panel;
}

void UProbabilityInfoPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 디자이너 미리보기에서 빈 내용으로 칸을 다 접어 버리면 저작 중인 판이 안 보인다
	if (IsDesignTime())
	{
		return;
	}

	UIE_CloseButton->OnCloseClicked.AddUniqueDynamic(this, &UProbabilityInfoPanelWidget::HandleCloseClicked);
	BackgroundBtn->OnClicked.AddUniqueDynamic(this, &UProbabilityInfoPanelWidget::HandleBackdropClicked);

	TabGroup = NewObject<UCommonButtonGroupBase>(this);
	TabGroup->SetSelectionRequired(true);
	TabGroup->NativeOnSelectedButtonBaseChanged.AddUObject(this, &UProbabilityInfoPanelWidget::HandleTabSelected);

	RebuildAll();
}

void UProbabilityInfoPanelWidget::NativeDestruct()
{
	// 디자이너 미리보기도 여기를 지난다 ― 저작 중인 트리엔 바인딩 칸이 아직 없을 수 있다
	if (UIE_CloseButton)
	{
		UIE_CloseButton->OnCloseClicked.RemoveDynamic(this, &UProbabilityInfoPanelWidget::HandleCloseClicked);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UProbabilityInfoPanelWidget::HandleBackdropClicked);
	}

	if (TabGroup)
	{
		TabGroup->NativeOnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 탭을 다시 고른다
		TabGroup->SetSelectionRequired(false);
		TabGroup->RemoveAll();
		TabGroup = nullptr;
	}

	Super::NativeDestruct();
}

int32 UProbabilityInfoPanelWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId,
	const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (ShellImage && ShellPixelParams.Num() > 0 && !IsDesignTime())
	{
		const FVector2D ShellSize = ShellImage->GetCachedGeometry().GetLocalSize();
		const float ShortSide = static_cast<float>(FMath::Min(ShellSize.X, ShellSize.Y));
		UMaterialInstanceDynamic* ShellMaterial = ShortSide > UE_KINDA_SMALL_NUMBER ? ShellImage->GetDynamicMaterial() : nullptr;
		if (ShellMaterial && (CachedShellMaterial.Get() != ShellMaterial || !CachedShellSize.Equals(ShellSize)))
		{
			for (const TPair<FName, float>& Param : ShellPixelParams)
			{
				ShellMaterial->SetScalarParameterValue(Param.Key, 2.f * Param.Value / ShortSide);
			}
			CachedShellMaterial = ShellMaterial;
			CachedShellSize = ShellSize;
		}
	}
	return Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
}

void UProbabilityInfoPanelWidget::SetSpec(const FProbabilityInfoSpec& InSpec)
{
	CurrentSpec = InSpec;
	SelectedTab = CurrentSpec.Tabs.IsValidIndex(CurrentSpec.DefaultTab) ? CurrentSpec.DefaultTab : 0;
	if (CurrentSpec.Tabs.Num() > 0 && !CurrentSpec.Tabs.IsValidIndex(CurrentSpec.DefaultTab))
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] 「%s」 DefaultTab %d 이 탭 %d개 밖이라 첫 탭을 엽니다"),
			*CurrentSpec.Title.ToString(), CurrentSpec.DefaultTab, CurrentSpec.Tabs.Num());
	}

	// 화면에 오르기 전이면 NativeConstruct 가 그린다
	if (TabGroup)
	{
		RebuildAll();
	}
}

void UProbabilityInfoPanelWidget::SelectTab(int32 Index)
{
	if (!CurrentSpec.Tabs.IsValidIndex(Index))
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] SelectTab(%d) ― 탭 %d개 밖"), Index, CurrentSpec.Tabs.Num());
		return;
	}
	SelectedTab = Index;
	if (!TabGroup)
	{
		return;
	}
	if (Index < TabGroup->GetButtonCount())
	{
		TGuardValue<bool> Guard(bSuppressTabEvent, true);
		TabGroup->SelectButtonAtIndex(Index, /*bAllowSound*/ false);
	}
	DrawSelectedTab();
}

void UProbabilityInfoPanelWidget::Close()
{
	const bool bWasShown = IsInViewport() || GetParent() != nullptr;
	RemoveFromParent();
	if (bWasShown)
	{
		OnClosed.Broadcast();
	}
}

void UProbabilityInfoPanelWidget::HandleCloseClicked()
{
	Close();
}

void UProbabilityInfoPanelWidget::HandleBackdropClicked()
{
	Close();
}

void UProbabilityInfoPanelWidget::HandleTabSelected(UCommonButtonBase* Button, int32 ButtonIndex)
{
	if (bSuppressTabEvent || ButtonIndex == SelectedTab || !CurrentSpec.Tabs.IsValidIndex(ButtonIndex))
	{
		return;
	}
	SelectedTab = ButtonIndex;
	DrawSelectedTab();
}

TSubclassOf<UUserWidget> UProbabilityInfoPanelWidget::ResolveElementClass(EWidgetType Type, const UClass* Expected) const
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const TSubclassOf<UUserWidget> ElementClass = TableMgr ? TableMgr->GetWidgetClass(Type) : nullptr;
	if (!ElementClass || !ElementClass->IsChildOf(Expected))
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] DT_WidgetClass 의 %s 행이 없거나 %s 가 아닙니다 (%s)"),
			*UEnum::GetValueAsString(Type), *GetNameSafe(Expected), *GetNameSafe(ElementClass.Get()));
		return nullptr;
	}
	return ElementClass;
}

void UProbabilityInfoPanelWidget::RebuildAll()
{
	using ProbabilityInfoPanelLocal::ShowIf;

	PanelSize->SetWidthOverride(CurrentSpec.PanelWidth);
	TitleText->SetText(CurrentSpec.Title);
	FootText->SetText(CurrentSpec.FootText);
	ShowIf(FootText, !CurrentSpec.FootText.IsEmpty());

	RebuildTabs();
	DrawDecision();
	DrawMatrix();
	DrawSelectedTab();
}

void UProbabilityInfoPanelWidget::RebuildTabs()
{
	using ProbabilityInfoPanelLocal::ShowIf;

	// 다시 짜는 동안 그룹이 먼저 고르는 첫 탭 신호로 내용을 그리지 않는다
	TGuardValue<bool> Guard(bSuppressTabEvent, true);
	TabGroup->SetSelectionRequired(false);
	TabGroup->RemoveAll();
	TabRow->ClearChildren();
	TabGroup->SetSelectionRequired(true);

	const TArray<FProbabilityInfoTab>& SpecTabs = CurrentSpec.Tabs;
	const TSubclassOf<UUserWidget> TabClass = SpecTabs.Num() > 1
		? ResolveElementClass(EWidgetType::ProbabilityTabButton, UProbabilityTabButtonWidget::StaticClass())
		: nullptr;
	ShowIf(TabRow, TabClass.Get() != nullptr);
	ProbabilityInfoPanelLocal::ShowSection(TabTray, TabClass.Get() != nullptr);
	if (!TabClass)
	{
		return;
	}

	for (int32 Index = 0; Index < SpecTabs.Num(); ++Index)
	{
		UProbabilityTabButtonWidget* TabButton = CreateWidget<UProbabilityTabButtonWidget>(this, TabClass);
		if (!TabButton)
		{
			// 탭 번호가 내용 번호와 어긋나면 안 되므로 반쯤 만든 줄은 버린다
			TabGroup->SetSelectionRequired(false);
			TabGroup->RemoveAll();
			TabRow->ClearChildren();
			TabGroup->SetSelectionRequired(true);
			ShowIf(TabRow, false);
			ProbabilityInfoPanelLocal::ShowSection(TabTray, false);
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] 탭 버튼 생성 실패 ― 탭 줄을 숨깁니다"));
			return;
		}
		// 값보다 먼저 붙인다 ― AddChild 가 Slate 를 세우며 PreConstruct 를 다시 돌린다
		if (UHorizontalBoxSlot* TabSlot = TabRow->AddChildToHorizontalBox(TabButton))
		{
			TabSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TabSlot->SetPadding(FMargin(Index > 0 ? TabGap : 0.f, 0.f, 0.f, 0.f));
		}
		TabButton->SetLabels(SpecTabs[Index].Label, SpecTabs[Index].SubLabel);
		TabButton->SetIsSelectable(true);
		TabGroup->AddWidget(TabButton);
	}
	TabGroup->SelectButtonAtIndex(SelectedTab, /*bAllowSound*/ false);
}

void UProbabilityInfoPanelWidget::DrawDecision()
{
	using ProbabilityInfoPanelLocal::ShowIf;
	using ProbabilityInfoPanelLocal::Opaque;

	const FProbabilityDecision& Decision = CurrentSpec.Decision;
	const bool bShow = Decision.Percent >= 0.f;
	ShowIf(DecisionBox, bShow);
	if (!bShow)
	{
		return;
	}
	DecisionWhoText->SetText(Decision.Who);
	DecisionSubText->SetText(Decision.Sub);
	ShowIf(DecisionSubText, !Decision.Sub.IsEmpty());
	DecisionFromText->SetText(Decision.FromGrade);
	DecisionFromText->SetColorAndOpacity(FSlateColor(Opaque(Decision.FromColor)));
	DecisionToText->SetText(Decision.ToGrade);
	DecisionToText->SetColorAndOpacity(Decision.bAtCeiling ? DecisionCapColor : FSlateColor(Opaque(Decision.ToColor)));
	ShowIf(DecisionPercentText, !Decision.bAtCeiling);
	if (!Decision.bAtCeiling)
	{
		DecisionPercentText->SetText(UGlobalUtilFunctions::FormatProbabilityPercent(Decision.Percent));
	}
}

void UProbabilityInfoPanelWidget::DrawMatrix()
{
	using ProbabilityInfoPanelLocal::ShowIf;

	MatrixGrid->ClearChildren();
	const FProbabilityMatrix& Matrix = CurrentSpec.Matrix;
	const int32 Columns = Matrix.ColumnTitles.Num();
	const TSubclassOf<UUserWidget> CellClass = (Matrix.Rows.Num() > 0 && Columns > 0)
		? ResolveElementClass(EWidgetType::ProbabilityMatrixCell, UProbabilityMatrixCellWidget::StaticClass())
		: nullptr;
	ShowIf(MatrixGrid, CellClass.Get() != nullptr);
	ProbabilityInfoPanelLocal::ShowSection(MatrixWell, CellClass.Get() != nullptr);
	if (!CellClass)
	{
		return;
	}

	auto AddCell = [this, &CellClass](int32 GridRow, int32 GridColumn, int32 ColumnSpan) -> UProbabilityMatrixCellWidget*
	{
		UProbabilityMatrixCellWidget* Cell = CreateWidget<UProbabilityMatrixCellWidget>(this, CellClass);
		if (!Cell)
		{
			return nullptr;
		}
		if (UGridSlot* CellSlot = MatrixGrid->AddChildToGrid(Cell, GridRow, GridColumn))
		{
			CellSlot->SetColumnSpan(ColumnSpan);
			CellSlot->SetHorizontalAlignment(HAlign_Fill);
			CellSlot->SetVerticalAlignment(VAlign_Fill);
		}
		return Cell;
	};

	if (UProbabilityMatrixCellWidget* Corner = AddCell(0, 0, 1))
	{
		Corner->SetCorner(NSLOCTEXT("ProbabilityInfo", "MatrixCorner", "현재 등급"));
	}
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		if (UProbabilityMatrixCellWidget* Header = AddCell(0, Column + 1, 1))
		{
			Header->SetHeader(Matrix.ColumnTitles[Column],
				Matrix.ColumnCaptions.IsValidIndex(Column) ? Matrix.ColumnCaptions[Column] : FText::GetEmpty(),
				Matrix.ColumnColors.IsValidIndex(Column) ? Matrix.ColumnColors[Column] : FLinearColor::White,
				Column == Matrix.SelectedColumn);
		}
	}

	for (int32 RowIndex = 0; RowIndex < Matrix.Rows.Num(); ++RowIndex)
	{
		const FProbabilityMatrixRow& MatrixRow = Matrix.Rows[RowIndex];
		const bool bCurrent = RowIndex == Matrix.CurrentRow;
		if (UProbabilityMatrixCellWidget* Label = AddCell(RowIndex + 1, 0, 1))
		{
			Label->SetRowLabel(MatrixRow.GradeName, MatrixRow.GradeColor, bCurrent);
		}
		if (!MatrixRow.SpanText.IsEmpty())
		{
			if (UProbabilityMatrixCellWidget* Span = AddCell(RowIndex + 1, 1, Columns))
			{
				Span->SetSpan(MatrixRow.SpanText, bCurrent);
			}
			continue;
		}
		if (MatrixRow.Cells.Num() != Columns)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] 표 줄 「%s」 칸 %d개 ≠ 열 %d개 ― 모자란 칸은 「상한」"),
				*MatrixRow.GradeName.ToString(), MatrixRow.Cells.Num(), Columns);
		}
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			if (UProbabilityMatrixCellWidget* ValueCell = AddCell(RowIndex + 1, Column + 1, 1))
			{
				const float Value = MatrixRow.Cells.IsValidIndex(Column) ? MatrixRow.Cells[Column] : -1.f;
				ValueCell->SetValue(Value, bCurrent, bCurrent && Column == Matrix.SelectedColumn);
			}
		}
	}
}

void UProbabilityInfoPanelWidget::DrawSelectedTab()
{
	using ProbabilityInfoPanelLocal::ShowIf;

	const FProbabilityInfoTab EmptyTab;
	if (!CurrentSpec.Tabs.IsValidIndex(SelectedTab) && CurrentSpec.Matrix.Rows.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] 「%s」 그릴 탭이 없습니다"), *CurrentSpec.Title.ToString());
	}
	const FProbabilityInfoTab& Tab = CurrentSpec.Tabs.IsValidIndex(SelectedTab) ? CurrentSpec.Tabs[SelectedTab] : EmptyTab;

	DrawBand(Tab);
	DrawSummary(Tab);
	DrawList(Tab);
	DrawPity(Tab);
	NoteText->SetText(Tab.NoteText);
	ShowIf(NoteText, !Tab.NoteText.IsEmpty());
	ProbabilityInfoPanelLocal::ShowSection(NoteBand, !Tab.NoteText.IsEmpty());
}

void UProbabilityInfoPanelWidget::DrawBand(const FProbabilityInfoTab& Tab)
{
	using ProbabilityInfoPanelLocal::ShowIf;

	const bool bHasText = !Tab.BandText.IsEmpty();
	BandText->SetText(Tab.BandText);
	ShowIf(BandText, bHasText);

	const int32 ChipSlots = BandChipRow->GetChildrenCount();
	bool bAnyChip = false;
	for (int32 Index = 0; Index < ChipSlots; ++Index)
	{
		UWidget* Chip = BandChipRow->GetChildAt(Index);
		const bool bUse = Tab.BandChips.IsValidIndex(Index) && !Tab.BandChips[Index].IsEmpty();
		if (bUse)
		{
			if (UTextBlock* ChipText = ProbabilityInfoPanelLocal::FindChipText(Chip))
			{
				ChipText->SetText(Tab.BandChips[Index]);
				bAnyChip = true;
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] BandChipRow 의 %d번 칩에 TextBlock 이 없습니다"), Index);
			}
		}
		if (Chip)
		{
			ShowIf(Chip, bUse);
		}
	}
	if (Tab.BandChips.Num() > ChipSlots)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityInfo] 띠 칩 %d개 > WBP 칩 칸 %d개 ― 넘치는 칩은 안 보입니다"), Tab.BandChips.Num(), ChipSlots);
	}
	ShowIf(BandChipRow, bAnyChip);
	ShowIf(BandBox, bHasText || bAnyChip);
}

void UProbabilityInfoPanelWidget::DrawSummary(const FProbabilityInfoTab& Tab)
{
	using ProbabilityInfoPanelLocal::ShowIf;

	SummaryRow->ClearChildren();
	const TSubclassOf<UUserWidget> CellClass = Tab.Summary.Num() > 0
		? ResolveElementClass(EWidgetType::ProbabilityGradeCell, UProbabilityGradeCellWidget::StaticClass())
		: nullptr;
	ShowIf(SummaryRow, CellClass.Get() != nullptr);
	if (!CellClass)
	{
		return;
	}
	for (int32 Index = 0; Index < Tab.Summary.Num(); ++Index)
	{
		UProbabilityGradeCellWidget* Cell = CreateWidget<UProbabilityGradeCellWidget>(this, CellClass);
		if (!Cell)
		{
			continue;
		}
		if (UUniformGridSlot* CellSlot = SummaryRow->AddChildToUniformGrid(Cell, 0, Index))
		{
			CellSlot->SetHorizontalAlignment(HAlign_Fill);
			CellSlot->SetVerticalAlignment(VAlign_Fill);
		}
		Cell->SetCell(Tab.Summary[Index]);
	}
}

void UProbabilityInfoPanelWidget::DrawList(const FProbabilityInfoTab& Tab)
{
	using ProbabilityInfoPanelLocal::ShowIf;

	ListBox->ClearChildren();
	LockedBox->ClearChildren();

	const bool bHasGroups = Tab.Groups.Num() > 0;
	const bool bHasRows = Tab.Rows.Num() > 0;
	const bool bHasLocked = Tab.LockedRows.Num() > 0;
	ShowIf(ListScroll, bHasGroups || bHasRows || bHasLocked, ESlateVisibility::Visible);
	ProbabilityInfoPanelLocal::ShowSection(ListSection, bHasGroups || bHasRows || bHasLocked);
	ProbabilityInfoPanelLocal::ShowSection(ListWell, bHasGroups);
	if (UScrollBoxSlot* ListBoxSlot = Cast<UScrollBoxSlot>(ListBox->Slot))
	{
		ListBoxSlot->SetPadding(bHasGroups ? GroupListPadding : FMargin(0.f));
	}
	LockedHeaderText->SetText(Tab.LockedHeader);
	ShowIf(LockedHeaderText, bHasLocked && !Tab.LockedHeader.IsEmpty());
	ShowIf(LockedBox, bHasLocked);
	if (!bHasGroups && !bHasRows && !bHasLocked)
	{
		return;
	}
	ListScroll->ScrollToStart();

	if (bHasGroups)
	{
		const TSubclassOf<UUserWidget> HeaderClass = ResolveElementClass(EWidgetType::ProbabilityGroupHeader, UProbabilityGroupHeaderWidget::StaticClass());
		const TSubclassOf<UUserWidget> ItemClass = ResolveElementClass(EWidgetType::ProbabilityItemRow, UProbabilityItemRowWidget::StaticClass());
		for (const FProbabilityGroup& Group : Tab.Groups)
		{
			if (UProbabilityGroupHeaderWidget* Header = HeaderClass ? CreateWidget<UProbabilityGroupHeaderWidget>(this, HeaderClass) : nullptr)
			{
				ListBox->AddChildToVerticalBox(Header);
				Header->SetGroup(Group);
			}
			if (!ItemClass || Group.Items.Num() == 0)
			{
				continue;
			}

			UUniformGridPanel* ItemGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass());
			ItemGrid->SetSlotPadding(ItemGridSlotPadding);
			if (UVerticalBoxSlot* ListSlot = ListBox->AddChildToVerticalBox(ItemGrid))
			{
				ListSlot->SetPadding(ItemGridOuterPadding);
			}
			for (int32 Index = 0; Index < Group.Items.Num(); ++Index)
			{
				UProbabilityItemRowWidget* ItemRow = CreateWidget<UProbabilityItemRowWidget>(this, ItemClass);
				if (!ItemRow)
				{
					continue;
				}
				if (UUniformGridSlot* ItemSlot = ItemGrid->AddChildToUniformGrid(ItemRow, Index / 2, Index % 2))
				{
					ItemSlot->SetHorizontalAlignment(HAlign_Fill);
					ItemSlot->SetVerticalAlignment(VAlign_Center);
				}
				ItemRow->SetItem(Group.Items[Index], Group.GradeColor);
			}
			// 품목이 하나뿐이면 균등 격자가 1열이 되어 줄이 판 전체로 늘어난다 ― 빈 둘째 열로 2열을 지킨다
			if (Group.Items.Num() == 1)
			{
				USpacer* SecondColumn = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
				ItemGrid->AddChildToUniformGrid(SecondColumn, 0, 1);
			}
		}
	}

	if (bHasRows || bHasLocked)
	{
		const TSubclassOf<UUserWidget> RewardClass = ResolveElementClass(EWidgetType::ProbabilityRewardRow, UProbabilityItemRowWidget::StaticClass());
		if (!RewardClass)
		{
			return;
		}
		auto AddRewardRows = [this, &RewardClass](UVerticalBox* Box, const TArray<FProbabilityItem>& Items)
		{
			for (const FProbabilityItem& Item : Items)
			{
				UProbabilityItemRowWidget* RewardRow = CreateWidget<UProbabilityItemRowWidget>(this, RewardClass);
				if (!RewardRow)
				{
					continue;
				}
				UVerticalBoxSlot* RowSlot = Box->AddChildToVerticalBox(RewardRow);
				if (RowSlot && Box->GetChildrenCount() > 1)
				{
					RowSlot->SetPadding(FMargin(0.f, RewardRowGap, 0.f, 0.f));
				}
				RewardRow->SetItem(Item, FLinearColor::White);
			}
		};
		AddRewardRows(ListBox, Tab.Rows);
		AddRewardRows(LockedBox, Tab.LockedRows);
	}
}

void UProbabilityInfoPanelWidget::DrawPity(const FProbabilityInfoTab& Tab)
{
	using ProbabilityInfoPanelLocal::ShowIf;

	PityRow->ClearChildren();
	const TSubclassOf<UUserWidget> PityClass = Tab.Pity.Num() > 0
		? ResolveElementClass(EWidgetType::ProbabilityPityRow, UProbabilityPityRowWidget::StaticClass())
		: nullptr;
	ShowIf(PityRow, PityClass.Get() != nullptr);
	if (!PityClass)
	{
		return;
	}
	for (int32 Index = 0; Index < Tab.Pity.Num(); ++Index)
	{
		UProbabilityPityRowWidget* PityWidget = CreateWidget<UProbabilityPityRowWidget>(this, PityClass);
		if (!PityWidget)
		{
			continue;
		}
		if (UHorizontalBoxSlot* PitySlot = PityRow->AddChildToHorizontalBox(PityWidget))
		{
			PitySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			PitySlot->SetPadding(FMargin(Index > 0 ? PityGap : 0.f, 0.f, 0.f, 0.f));
		}
		PityWidget->SetPity(Tab.Pity[Index]);
	}
}
