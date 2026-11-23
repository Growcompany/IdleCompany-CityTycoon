#include "UI/Element/Employee/OfficeRosterFilterRowWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"

void UOfficeRosterFilterRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (RowButton) RowButton->OnClicked.AddDynamic(this, &ThisClass::HandleRowClicked);
}

void UOfficeRosterFilterRowWidget::NativeDestruct()
{
	if (RowButton) RowButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleRowClicked);
	Super::NativeDestruct();
}

void UOfficeRosterFilterRowWidget::ShowOnly(UWidget* Group)
{
	for (UWidget* Each : { OptionGroup.Get(), HeaderGroup.Get(), DividerGroup.Get() })
	{
		if (Each)
		{
			Each->SetVisibility(Each == Group
				? (Each == OptionGroup ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::HitTestInvisible)
				: ESlateVisibility::Collapsed);
		}
	}
}

void UOfficeRosterFilterRowWidget::ConfigureOption(int32 InOptionIndex, const FText& Label, int32 Count, bool bSelected)
{
	OptionIndex = InOptionIndex;
	ShowOnly(OptionGroup);
	if (SelectedFace) SelectedFace->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (LabelText)
	{
		LabelText->SetText(Label);
		LabelText->SetColorAndOpacity(FSlateColor(bSelected ? SelectedLabelInk : LabelInk));
	}
	if (CountText)
	{
		CountText->SetText(FText::Format(NSLOCTEXT("OfficeRosterFilterRow", "Count", "{0}명"), FText::AsNumber(Count)));
		CountText->SetColorAndOpacity(FSlateColor(bSelected ? SelectedLabelInk : CountInk));
	}
}

void UOfficeRosterFilterRowWidget::ConfigureHeader(const FText& Label)
{
	OptionIndex = INDEX_NONE;
	ShowOnly(HeaderGroup);
	if (HeaderText) HeaderText->SetText(Label);
}

void UOfficeRosterFilterRowWidget::ConfigureDivider()
{
	OptionIndex = INDEX_NONE;
	ShowOnly(DividerGroup);
}

void UOfficeRosterFilterRowWidget::HandleRowClicked()
{
	if (OptionIndex != INDEX_NONE)
	{
		OnFilterRowPicked.Broadcast(OptionIndex);
	}
}
