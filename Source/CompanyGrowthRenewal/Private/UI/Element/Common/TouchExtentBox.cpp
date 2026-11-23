// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Common/TouchExtentBox.h"

#include "Components/Button.h"
#include "Components/PanelSlot.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/Element/Common/STouchExtentBox.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "CGRTouchExtentBox"

UTouchExtentBox::UTouchExtentBox()
{
	bIsVariable = false;
	SetVisibilityInternal(ESlateVisibility::SelfHitTestInvisible);
}

TSharedRef<SWidget> UTouchExtentBox::RebuildWidget()
{
	MyTouchBox = SNew(STouchExtentBox)
		.MinTouchSize(MinTouchSize)
		.TouchBias(TouchBias)
		.OnClicked(FSimpleDelegate::CreateUObject(this, &UTouchExtentBox::HandleClicked))
		.OnPressed(FSimpleDelegate::CreateUObject(this, &UTouchExtentBox::HandlePressed))
		.OnReleased(FSimpleDelegate::CreateUObject(this, &UTouchExtentBox::HandleReleased));

	if (GetChildrenCount() > 0)
	{
		UWidget* Content = GetContentSlot()->Content;
		MyTouchBox->SetContent(Content ? Content->TakeWidget() : SNullWidget::NullWidget);
	}
	return MyTouchBox.ToSharedRef();
}

void UTouchExtentBox::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (MyTouchBox.IsValid())
	{
		MyTouchBox->SetTouchExtent(MinTouchSize, TouchBias);
	}
}

void UTouchExtentBox::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyTouchBox.Reset();
}

void UTouchExtentBox::OnSlotAdded(UPanelSlot* InSlot)
{
	if (MyTouchBox.IsValid())
	{
		MyTouchBox->SetContent(InSlot->Content ? InSlot->Content->TakeWidget() : SNullWidget::NullWidget);
	}
}

void UTouchExtentBox::OnSlotRemoved(UPanelSlot* InSlot)
{
	if (MyTouchBox.IsValid())
	{
		MyTouchBox->SetContent(SNullWidget::NullWidget);
	}
}

UButton* UTouchExtentBox::GetContentButton() const
{
	return Cast<UButton>(GetContent());
}

void UTouchExtentBox::HandleClicked()
{
	UButton* Button = GetContentButton();
	if (!Button || !Button->GetIsEnabled())
	{
		return;
	}
	// 버튼 자신이 받은 클릭과 같은 델리게이트 ― 소유 위젯은 넓힌 테두리 탭을 구분하지 않는다(눌림음은 HandlePressed)
	Button->OnClicked.Broadcast();
}

void UTouchExtentBox::HandlePressed()
{
	UButton* Button = GetContentButton();
	if (Button && Button->GetIsEnabled())
	{
		FSlateApplication::Get().PlaySound(Button->GetStyle().PressedSlateSound);
		Button->OnPressed.Broadcast();
	}
}

void UTouchExtentBox::HandleReleased()
{
	UButton* Button = GetContentButton();
	if (Button && Button->GetIsEnabled())
	{
		Button->OnReleased.Broadcast();
	}
}

#if WITH_EDITOR
const FText UTouchExtentBox::GetPaletteCategory()
{
	return LOCTEXT("Panel", "Panel");
}
#endif

#undef LOCTEXT_NAMESPACE
