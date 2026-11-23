#include "UI/Element/ProbabilityInfo/ProbabilityPityRowWidget.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"

float UProbabilityPityRowWidget::GetFillFraction(const FProbabilityPity& Pity)
{
	return Pity.Max > 0 ? FMath::Clamp(static_cast<float>(Pity.Current) / static_cast<float>(Pity.Max), 0.f, 1.f) : 0.f;
}

void UProbabilityPityRowWidget::SetPity(const FProbabilityPity& Pity)
{
	LabelText->SetText(Pity.Label);
	CountText->SetText(FText::AsNumber(Pity.Current));
	MaxText->SetText(FText::Format(NSLOCTEXT("ProbabilityInfo", "PityMax", "/ {0}회"), FText::AsNumber(Pity.Max)));
	Bar->SetPercent(GetFillFraction(Pity));
	RuleText->SetText(Pity.RuleText);
	RuleText->SetVisibility(Pity.RuleText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
}
