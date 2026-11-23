#include "UI/Element/Skyline/SkylineGateNodeWidget.h"

#include "CommonTextBlock.h"

void USkylineGateNodeWidget::SetGate(int32 Floor, ESkylineGateNodeState State)
{
	const FText Label = FText::AsNumber(Floor);
	for (UCommonTextBlock* Text : { AheadText.Get(), ClearedText.Get(), NextText.Get() })
	{
		if (Text) Text->SetText(Label);
	}

	auto Show = [](UWidget* Root, bool bShown)
	{
		if (Root) Root->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};
	Show(AheadRoot, State == ESkylineGateNodeState::Ahead);
	Show(ClearedRoot, State == ESkylineGateNodeState::Cleared);
	Show(NextRoot, State == ESkylineGateNodeState::Next);
}
