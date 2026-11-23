#include "UI/Element/HQ/HQCelebrationRewardCardWidget.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "UI/Element/HQ/HQCelebrationRewardText.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

namespace HQCelebrationRewardCardFit
{
	// 글자 칸 폭 = 카드 380 − 글자 왼쪽 134 − 오른쪽 여백 22 (UIE_HQCelebrationRewardCard 저작값)
	constexpr float CardTextMaxWidth = 224.f;
	// 모바일 가독성 하한 — 이보다 작아질 글자는 말줄임
	constexpr float CardTextMinFitScale = 0.85f;

	// 칸보다 긴 줄은 그 줄만 글자 크기를 줄여 맞춘다(축소 전용 — 키우지 않는다)
	void SetFittedText(UCommonTextBlock& Text, const FText& Value, float BaseSize)
	{
		FSlateFontInfo Font = Text.GetFont();
		Font.Size = BaseSize;
		if (FSlateApplication::IsInitialized() && !Value.IsEmpty())
		{
			const float Measured = static_cast<float>(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Value, Font).X);
			if (Measured > CardTextMaxWidth)
			{
				// 줄인 크기의 실제 폭이 비례 계산보다 조금 넓게 나올 수 있어 2 를 남긴다
				Font.Size = BaseSize * FMath::Max(CardTextMinFitScale, (CardTextMaxWidth - 2.f) / Measured);
			}
		}
		Text.SetFont(Font);
		Text.SetText(Value);
	}
}

void UHQCelebrationRewardCardWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (IconImage && !IconImage->GetBrush().ImageSize.IsZero())
	{
		IconBoxSize = IconImage->GetBrush().ImageSize;
	}
}

void UHQCelebrationRewardCardWidget::SetRewardSlot(const FHQRewardSlot& Reward)
{
	const HQCelebrationReward::FCardText CardText = HQCelebrationReward::MakeCardText(Reward);

	if (UnlockPlate)
	{
		UnlockPlate->SetVisibility(CardText.bUnlock ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (ItemPlate)
	{
		ItemPlate->SetVisibility(CardText.bUnlock ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	if (IconImage)
	{
		if (Reward.Icon)
		{
			CGIconBrush::ApplyResource(IconImage, Reward.Icon, CGIconBrush::FitInBox(Reward.Icon, IconBoxSize));
			IconImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
			UE_LOG(LogTemp, Warning, TEXT("[HQCelebrationRewardCard] Icon missing for reward '%s'"), *Reward.Caption.ToString());
		}
	}

	if (SmallText)
	{
		SmallText->SetText(CardText.Small);
		SmallText->SetColorAndOpacity(CardText.bUnlock ? UnlockSmallInk : ItemSmallInk);
	}
	if (LargeText)
	{
		HQCelebrationRewardCardFit::SetFittedText(*LargeText, CardText.Large, CardText.bUnlock ? UnlockLargeFontSize : ItemLargeFontSize);
	}

	if (AccentLine)
	{
		const bool bIndustry = Reward.Style == EHQRewardSlotStyle::Industry;
		AccentLine->SetVisibility(bIndustry ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bIndustry)
		{
			AccentLine->SetColorAndOpacity(FLinearColor(Reward.Accent.R, Reward.Accent.G, Reward.Accent.B, AccentLineOpacity));
		}
	}
}
