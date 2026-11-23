#include "UI/Element/Common/ToggleSwitchWidget.h"

#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/OverlaySlot.h"

void UToggleSwitchWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (IsDesignTime())
	{
		bIsOn = bPreviewOn;
		ApplyVisual();
	}
}

void UToggleSwitchWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (SwitchButton) { SwitchButton->OnClicked.AddDynamic(this, &UToggleSwitchWidget::HandleClicked); }
	ApplyVisual();
}

void UToggleSwitchWidget::NativeDestruct()
{
	if (SwitchButton) { SwitchButton->OnClicked.RemoveDynamic(this, &UToggleSwitchWidget::HandleClicked); }
	Super::NativeDestruct();
}

void UToggleSwitchWidget::SetIsOn(bool bOn)
{
	bIsOn = bOn;
	ApplyVisual();
}

void UToggleSwitchWidget::HandleClicked()
{
	bIsOn = !bIsOn;
	ApplyVisual();
	ToggledEvent.Broadcast(bIsOn);
}

void UToggleSwitchWidget::ApplyVisual()
{
	if (TrackOn) { TrackOn->SetVisibility(bIsOn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden); }
	if (TrackOff) { TrackOff->SetVisibility(bIsOn ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible); }
	if (Knob)
	{
		if (UOverlaySlot* KnobSlot = Cast<UOverlaySlot>(Knob->Slot))
		{
			KnobSlot->SetHorizontalAlignment(bIsOn ? HAlign_Right : HAlign_Left);
		}
	}
	if (StateText)
	{
		StateText->SetText(bIsOn ? NSLOCTEXT("ToggleSwitch", "On", "켬") : NSLOCTEXT("ToggleSwitch", "Off", "끔"));
		StateText->SetColorAndOpacity(bIsOn ? OnTextColor : OffTextColor);
		if (UOverlaySlot* TextSlot = Cast<UOverlaySlot>(StateText->Slot))
		{
			TextSlot->SetHorizontalAlignment(bIsOn ? HAlign_Left : HAlign_Right);
		}
	}
}
