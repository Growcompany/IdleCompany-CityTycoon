#include "UI/Element/Trade/DrawerInfoRowWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "CommonBorder.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Engine/Texture2D.h"

UWidget* UDrawerInfoRowWidget::GetActionButtonWidget() const
{
	return ActionButton;
}

void UDrawerInfoRowWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (ActionButton)
	{
		ActionButton->OnClicked().AddUObject(this, &UDrawerInfoRowWidget::HandleActionClicked);
	}

	if (!bWarnedMissingBindings && (!NameText || !ValueText))
	{
		bWarnedMissingBindings = true;
		UE_LOG(LogTemp, Warning, TEXT("[DrawerInfoRow] %s 바인딩 누락 Name=%d Value=%d — author_drawer_onepage.py 저작 확인"),
			*GetClass()->GetName(), NameText != nullptr, ValueText != nullptr);
	}
}

void UDrawerInfoRowWidget::NativeDestruct()
{
	if (ActionButton)
	{
		ActionButton->OnClicked().RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UDrawerInfoRowWidget::SetRow(UTexture2D* Icon, const FText& Number, const FText& Name, bool bDimName,
	const FText& Detail, const FText& Value, EDrawerRowTone ValueTone)
{
	bLocked = false;
	bEmpty = false;
	bLineHeight = false;
	auto ApplyText = [](UCommonTextBlock* Block, const FText& InText)
	{
		if (!Block)
		{
			return;
		}
		Block->SetText(InText);
		Block->SetVisibility(InText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	};

	if (IconImage)
	{
		if (Icon)
		{
			IconImage->SetBrushFromTexture(Icon, true);
			IconImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	ApplyText(NumberText, Number);
	ApplyText(NameText, Name);
	bNameDimmed = bDimName;
	ApplyText(DetailText, Detail);
	ApplyText(ValueText, Value);
	if (ValueText)
	{
		ValueText->SetColorAndOpacity(InkForTone(ValueTone));
	}
	ApplyAppearance();
}

void UDrawerInfoRowWidget::SetAction(const FText& Label, bool bEnabled)
{
	if (!ActionButton)
	{
		return;
	}
	ActionButton->SetButtonText(Label);
	ActionButton->SetIsEnabled(bEnabled);
	ApplyActionOutline();
	bHasAction = !Label.IsEmpty();
	ApplyActionVisibility();
}

void UDrawerInfoRowWidget::SetLocked(bool bInLocked)
{
	bLocked = bInLocked;
	bLineHeight = true;
	ApplyAppearance();
}

void UDrawerInfoRowWidget::SetEmptyPlate(bool bShow)
{
	bEmpty = bShow;
	ApplyAppearance();
}

void UDrawerInfoRowWidget::ApplyAppearance()
{
	if (RowHeight)
	{
		RowHeight->SetMinDesiredHeight(bLocked ? LockedRowMinHeight
			: bLineHeight ? NormalRowMinHeight : OrderRowMinHeight);
	}
	if (LockIcon)
	{
		LockIcon->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (LockPlate)
	{
		LockPlate->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (PlateCellSize)
	{
		PlateCellSize->SetVisibility(bLocked ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (EmptyPlate)
	{
		EmptyPlate->SetVisibility(bEmpty && !bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	ApplyNameInk();
	ApplyDetailInk();
	ApplyFace();
	ApplyActionOutline();
	ApplyActionVisibility();
}

void UDrawerInfoRowWidget::ApplyActionOutline()
{
	if (!ActionButton)
	{
		return;
	}
	// 처음 손대기 전의 저작 외곽선을 기억해 두고, 빈 줄에서만 끄며 비지 않은 줄에서는 그 값으로 되돌린다
	if (!bActionOutlineCaptured)
	{
		bActionOutlineCaptured = true;
		bAuthoredActionOutline = ActionButton->GetTextOutlineEnabled();
		AuthoredActionOutlineSize = ActionButton->GetTextOutlineSize();
		AuthoredActionOutlineColor = ActionButton->GetTextOutlineColor();
	}
	const bool bWantOutline = bAuthoredActionOutline && !bEmpty;
	if (ActionButton->GetTextOutlineEnabled() != bWantOutline)
	{
		ActionButton->SetTextOutlineEnabled(bWantOutline, AuthoredActionOutlineSize, AuthoredActionOutlineColor);
	}
}

void UDrawerInfoRowWidget::ApplyNameInk()
{
	if (NameText)
	{
		NameText->SetColorAndOpacity(bLocked ? LockedNameInk
			: bEmpty ? EmptyNameInk : bNameDimmed ? NameDimInk : NameInk);
	}
}

void UDrawerInfoRowWidget::ApplyDetailInk()
{
	if (DetailText)
	{
		DetailText->SetColorAndOpacity(bEmpty && !bLocked ? EmptyDetailInk : NormalDetailInk);
	}
}

void UDrawerInfoRowWidget::ApplyFace()
{
	if (RowFace)
	{
		RowFace->SetBrush(bEmpty && !bLocked ? EmptyRowBrush : NormalRowBrush);
	}
}

void UDrawerInfoRowWidget::ApplyActionVisibility()
{
	const bool bShow = bHasAction && !bLocked;
	if (ActionButton)
	{
		ActionButton->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (ActionSize)
	{
		ActionSize->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UDrawerInfoRowWidget::HandleActionClicked()
{
	ActionClicked.Broadcast(this);
}

const FSlateColor& UDrawerInfoRowWidget::InkForTone(EDrawerRowTone Tone) const
{
	switch (Tone)
	{
	case EDrawerRowTone::Good: return ToneGoodInk;
	case EDrawerRowTone::Pending: return TonePendingInk;
	case EDrawerRowTone::Muted: return ToneMutedInk;
	default: return ToneNormalInk;
	}
}
