#include "UI/Element/ProbabilityInfo/ProbabilityGroupHeaderWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Global/GlobalUtilFunctions.h"

void UProbabilityGroupHeaderWidget::SetGroup(const FProbabilityGroup& Group)
{
	const FLinearColor Ink(Group.GradeColor.R, Group.GradeColor.G, Group.GradeColor.B, 1.f);

	GradeText->SetText(Group.GradeName);
	GradeText->SetColorAndOpacity(FSlateColor(Ink));

	CountText->SetText(FText::Format(NSLOCTEXT("ProbabilityInfo", "GroupCount", "{0}종"), FText::AsNumber(Group.ItemCount)));
	CountText->SetVisibility(Group.ItemCount > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	PercentText->SetText(UGlobalUtilFunctions::FormatProbabilityPercent(Group.Percent));

	GlowLine->SetColorAndOpacity(Ink);
}
