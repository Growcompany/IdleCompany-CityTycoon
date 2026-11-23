#include "UI/Element/Office/OfficeRosterRowWidget.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "UI/Element/Common/IconBrushUtils.h"

void UOfficeRosterRowWidget::SetLine(UTexture2D* Icon, const FText& PowerLabel)
{
	CGIconBrush::ApplyResource(DisciplineIcon, Icon);
	PowerText->SetText(PowerLabel);
	SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
