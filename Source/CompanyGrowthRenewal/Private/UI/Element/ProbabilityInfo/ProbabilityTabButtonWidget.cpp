#include "UI/Element/ProbabilityInfo/ProbabilityTabButtonWidget.h"

#include "Components/TextBlock.h"

void UProbabilityTabButtonWidget::SetLabels(FText Label, FText SubLabel)
{
	if (!LabelText || !SubLabelText)
	{
		return;
	}
	LabelText->SetText(Label);
	SubLabelText->SetText(SubLabel);
	SubLabelText->SetVisibility(SubLabel.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	ApplySelectionInk();
}

void UProbabilityTabButtonWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ApplySelectionInk();
}

void UProbabilityTabButtonWidget::NativeOnSelected(bool bBroadcast)
{
	Super::NativeOnSelected(bBroadcast);
	ApplySelectionInk();
}

void UProbabilityTabButtonWidget::NativeOnDeselected(bool bBroadcast)
{
	Super::NativeOnDeselected(bBroadcast);
	ApplySelectionInk();
}

void UProbabilityTabButtonWidget::ApplySelectionInk()
{
	// 선택 상태는 디자이너 미리보기에서도 바뀐다 ― 저작 중인 트리엔 글자 칸이 아직 없을 수 있다
	if (!LabelText || !SubLabelText)
	{
		return;
	}
	const bool bIsSelected = GetSelected();
	LabelText->SetColorAndOpacity(FSlateColor(bIsSelected ? SelectedLabelColor : LabelColor));
	SubLabelText->SetColorAndOpacity(FSlateColor(bIsSelected ? SelectedSubLabelColor : SubLabelColor));
}
