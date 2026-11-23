#include "UI/Element/Skyline/SkylineLogRowWidget.h"

#include "CommonTextBlock.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Utils/GachaSparkSim.h"

void USkylineLogRowWidget::SetRow(int32 Floor, const FText& Label, bool bBoss)
{
	if (FloorText) FloorText->SetText(FText::Format(NSLOCTEXT("Skyline", "LogFloor", "{0}F"), FText::AsNumber(Floor)));
	if (LabelText) LabelText->SetText(Label);
	const ESlateVisibility BossVisibility = bBoss ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (BossFace) BossFace->SetVisibility(BossVisibility);
	if (BossIcon) BossIcon->SetVisibility(BossVisibility);
	if (CheckIcon) CheckIcon->SetVisibility(bBoss ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void USkylineLogRowWidget::PlayEnter(bool bInstant)
{
	const bool bSkipMotion = bInstant || EnterSeconds <= 0.f || USettingsManagerSubsystem::IsReduceMotion(this);
	ApplyEnter(bSkipMotion ? 1.f : 0.f);
}

void USkylineLogRowWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (EnterAlpha >= 1.f) return;
	ApplyEnter(FMath::Min(EnterAlpha + InDeltaTime / FMath::Max(EnterSeconds, KINDA_SMALL_NUMBER), 1.f));
}

void USkylineLogRowWidget::ApplyEnter(float Alpha)
{
	EnterAlpha = Alpha;
	// 시안 throwIn: 투명도 변화 없이 움직임만, y1 1.3 이 제자리를 살짝 지나쳤다 돌아온다
	const float Eased = GachaFXMath::CubicBezier(EnterAlpha, .2f, 1.3f, .4f, 1.f);
	if (RowBody)
	{
		RowBody->SetRenderTranslation(FVector2D(EnterOffset * (1.f - Eased), 0.f));
		RowBody->SetRenderOpacity(1.f);
	}
}
