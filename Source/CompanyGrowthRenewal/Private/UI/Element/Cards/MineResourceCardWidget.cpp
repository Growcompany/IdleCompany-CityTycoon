#include "UI/Element/Cards/MineResourceCardWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/MineManager.h"
#include "Table/ResourceInfo.h"
#include "Components/Image.h"
#include "Components/Widget.h"
#include "CommonTextBlock.h"
#include "Engine/Texture2D.h"

void UMineResourceCardWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (AcceptButton)
	{
		AcceptButton->OnClicked().RemoveAll(this);
		AcceptButton->OnClicked().AddUObject(this, &UMineResourceCardWidget::HandleSelectClicked);
	}
	RefreshDisplay();
}

void UMineResourceCardWidget::NativeDestruct()
{
	if (AcceptButton) AcceptButton->OnClicked().RemoveAll(this);
	Super::NativeDestruct();
}

void UMineResourceCardWidget::SetResource(ECountryType Country, EResourceType Resource)
{
	CachedCountry = Country;
	CachedResource = Resource;
	RefreshDisplay();
}

void UMineResourceCardWidget::SetSelected(bool bInSelected)
{
	bSelected = bInSelected;
	ApplyState();
}

void UMineResourceCardWidget::SetOccupied(int32 LineNumber)
{
	OccupiedLineNumber = FMath::Max(0, LineNumber);
	RefreshDisplay();
}

void UMineResourceCardWidget::RefreshDisplay()
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UMineManager* MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	bool bFound = false;
	const FResourceInfo Info = TableMgr ? TableMgr->GetResourceInfo(CachedResource, bFound) : FResourceInfo();
	if (!bFound && CachedResource != EResourceType::None)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MineResourceCard] Missing DT_Resource row for %s"), *UEnum::GetValueAsString(CachedResource));
	}
	if (ProductionNameText)
	{
		ProductionNameText->SetText(bFound ? Info.DisplayName : FText::GetEmpty());
		ProductionNameText->SetVisibility(bFound && !Info.DisplayName.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (EntityImage)
	{
		UTexture2D* Icon = bFound && !Info.Icon.IsNull() ? Info.Icon.LoadSynchronous() : nullptr;
		if (Icon) EntityImage->SetBrushFromTexture(Icon);
		else EntityImage->SetBrush(FSlateBrush());
		EntityImage->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (RateText)
	{
		const float Rate = bFound && MineMgr ? Info.MiningRatePerMinute * MineMgr->GetRateMultiplier(CachedCountry) : 0.0f;
		RateText->SetText(bFound && Rate > 0.0f ? FText::Format(NSLOCTEXT("MinePicker", "RatePerMinute", "1분에 {0}개"), FText::AsNumber(Rate)) : FText::GetEmpty());
		RateText->SetVisibility(bFound && Rate > 0.0f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (OccupiedLineText)
	{
		OccupiedLineText->SetText(OccupiedLineNumber > 0 ? FText::Format(NSLOCTEXT("MinePicker", "InstalledLineCount", "라인 {0}개 설치"), FText::AsNumber(OccupiedLineNumber)) : FText::GetEmpty());
	}
	ApplyState();
}

void UMineResourceCardWidget::ApplyState()
{
	const bool bOccupied = OccupiedLineNumber > 0;
	if (SelectRing) SelectRing->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (SelectCheck) SelectCheck->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (OccupiedLineText) OccupiedLineText->SetVisibility(bOccupied ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UnavailableText) UnavailableText->SetVisibility(ESlateVisibility::Collapsed);
	if (RateText) RateText->SetVisibility(bOccupied || RateText->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (CardFace) CardFace->SetRenderOpacity(1.0f);
	if (EntityImage) EntityImage->SetRenderOpacity(1.0f);
}

void UMineResourceCardWidget::HandleSelectClicked()
{
	if (CachedResource != EResourceType::None) OnSelected.Broadcast(CachedResource);
}
