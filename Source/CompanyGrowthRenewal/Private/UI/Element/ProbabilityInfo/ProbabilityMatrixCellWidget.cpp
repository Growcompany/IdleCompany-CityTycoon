#include "UI/Element/ProbabilityInfo/ProbabilityMatrixCellWidget.h"

#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Global/GlobalUtilFunctions.h"

namespace ProbabilityMatrixCellLocal
{
	void ShowIf(UWidget* Widget, bool bShow)
	{
		Widget->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UProbabilityMatrixCellWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	ValueColor = ValueText->GetColorAndOpacity();
}

void UProbabilityMatrixCellWidget::ResetParts(bool bHeaderRow)
{
	using ProbabilityMatrixCellLocal::ShowIf;
	CellSize->SetHeightOverride(bHeaderRow ? HeaderHeight : BodyHeight);
	ShowIf(HeaderBg, bHeaderRow);
	ShowIf(CurrentRowBg, false);
	ShowIf(SelectRing, false);
	ShowIf(TitleText, false);
	ShowIf(CaptionText, false);
	ShowIf(GradeText, false);
	ShowIf(NowTag, false);
	ShowIf(ValueText, false);
	ShowIf(CapText, false);
	ShowIf(MutedText, false);
}

void UProbabilityMatrixCellWidget::SetCorner(const FText& Text)
{
	ResetParts(true);
	MutedText->SetText(Text);
	ProbabilityMatrixCellLocal::ShowIf(MutedText, true);
}

void UProbabilityMatrixCellWidget::SetHeader(const FText& Title, const FText& Caption, FLinearColor CaptionColor, bool bSelected)
{
	using ProbabilityMatrixCellLocal::ShowIf;
	ResetParts(true);
	TitleText->SetText(Title);
	ShowIf(TitleText, true);
	CaptionText->SetText(Caption);
	CaptionText->SetColorAndOpacity(FSlateColor(FLinearColor(CaptionColor.R, CaptionColor.G, CaptionColor.B, 1.f)));
	ShowIf(CaptionText, !Caption.IsEmpty());
	ShowIf(SelectRing, bSelected);
}

void UProbabilityMatrixCellWidget::SetRowLabel(const FText& GradeName, FLinearColor GradeColor, bool bCurrent)
{
	using ProbabilityMatrixCellLocal::ShowIf;
	ResetParts(false);
	GradeText->SetText(GradeName);
	GradeText->SetColorAndOpacity(FSlateColor(FLinearColor(GradeColor.R, GradeColor.G, GradeColor.B, 1.f)));
	ShowIf(GradeText, true);
	ShowIf(NowTag, bCurrent);
	ShowIf(CurrentRowBg, bCurrent);
}

void UProbabilityMatrixCellWidget::SetValue(float Percent, bool bCurrentRow, bool bHit)
{
	using ProbabilityMatrixCellLocal::ShowIf;
	ResetParts(false);
	ShowIf(CurrentRowBg, bCurrentRow);
	if (Percent < 0.f)
	{
		CapText->SetText(NSLOCTEXT("ProbabilityInfo", "MatrixCap", "상한"));
		ShowIf(CapText, true);
		return;
	}
	ValueText->SetText(UGlobalUtilFunctions::FormatProbabilityPercent(Percent));
	ValueText->SetColorAndOpacity(bHit ? FSlateColor(HitValueColor) : ValueColor);
	ShowIf(ValueText, true);
	ShowIf(SelectRing, bHit);
}

void UProbabilityMatrixCellWidget::SetSpan(const FText& Text, bool bCurrentRow)
{
	using ProbabilityMatrixCellLocal::ShowIf;
	ResetParts(false);
	ShowIf(CurrentRowBg, bCurrentRow);
	MutedText->SetText(Text);
	ShowIf(MutedText, true);
}
