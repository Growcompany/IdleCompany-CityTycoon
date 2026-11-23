#include "UI/Element/ProbabilityInfo/ProbabilityGradeCellWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Global/GlobalUtilFunctions.h"

void UProbabilityGradeCellWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	PercentColor = PercentText->GetColorAndOpacity();
}

void UProbabilityGradeCellWidget::BuildSubLine(const FProbabilityGradeCell& Cell, FText& OutSub, FText& OutUp)
{
	OutSub = FText::GetEmpty();
	OutUp = FText::GetEmpty();

	// 보이는 글자로 비교한다 ― 반올림하면 같아지는 차이로 「다음 1회」를 띄우지 않는다
	const FString Shown = UGlobalUtilFunctions::FormatProbabilityNumber(Cell.Percent);
	if (Cell.NextPullPercent >= 0.f && UGlobalUtilFunctions::FormatProbabilityNumber(Cell.NextPullPercent) != Shown)
	{
		OutSub = FText::Format(NSLOCTEXT("ProbabilityInfo", "NextPull", "다음 1회 {0}"),
			UGlobalUtilFunctions::FormatProbabilityPercent(Cell.NextPullPercent));
		return;
	}
	if (Cell.BasePercent >= 0.f && UGlobalUtilFunctions::FormatProbabilityNumber(Cell.BasePercent) != Shown)
	{
		OutSub = FText::Format(NSLOCTEXT("ProbabilityInfo", "BasePercent", "기본 {0}"),
			UGlobalUtilFunctions::FormatProbabilityPercent(Cell.BasePercent));
		if (Cell.Percent > Cell.BasePercent)
		{
			OutUp = FText::Format(NSLOCTEXT("ProbabilityInfo", "UpDelta", "▲{0}"),
				FText::FromString(UGlobalUtilFunctions::FormatProbabilityNumber(Cell.Percent - Cell.BasePercent)));
		}
	}
}

void UProbabilityGradeCellWidget::SetCell(const FProbabilityGradeCell& Cell)
{
	const bool bZero = !(Cell.Percent > 0.f);
	const FLinearColor Ink(Cell.GradeColor.R, Cell.GradeColor.G, Cell.GradeColor.B, 1.f);

	GradeText->SetText(Cell.GradeName);
	GradeText->SetColorAndOpacity(FSlateColor(FLinearColor(Ink.R, Ink.G, Ink.B, bZero ? ZeroGradeAlpha : 1.f)));

	PercentText->SetText(UGlobalUtilFunctions::FormatProbabilityPercent(Cell.Percent));
	PercentText->SetColorAndOpacity(bZero ? FSlateColor(ZeroPercentColor) : PercentColor);

	FText Sub;
	FText Up;
	BuildSubLine(Cell, Sub, Up);
	SubText->SetText(Sub);
	// 빈 줄도 자리는 지킨다 ― 이웃 칸과 큰 숫자 높이가 어긋나지 않게
	SubText->SetVisibility(Sub.IsEmpty() ? ESlateVisibility::Hidden : ESlateVisibility::SelfHitTestInvisible);
	UpText->SetText(Up);
	UpText->SetVisibility(Up.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);

	const ESlateVisibility GlowVisibility = bZero ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
	GlowLine->SetColorAndOpacity(Ink);
	GlowLine->SetVisibility(GlowVisibility);
	if (GlowBloom)
	{
		GlowBloom->SetColorAndOpacity(Ink);
		GlowBloom->SetVisibility(GlowVisibility);
	}
}
