#include "UI/Element/Skyline/SkylineAceCardWidget.h"

#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Data/SkylineLobbyView.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Manager/EmployeeManager.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/CompanyInfoTable.h"
#include "UI/Element/Employee/EmployeeRosterCardWidget.h"
#include "Utils/GachaSparkSim.h"

void USkylineAceCardWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (PortraitImage) PortraitImageSize = PortraitImage->GetBrush().GetImageSize();
}

void USkylineAceCardWidget::SetAce(const FSkylineAce& Ace, const FEmployeeInstance* Employee)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;

	// 분야 표시명은 DT 가 단일 진실 — 매핑이 없으면 빈 칸(로비 행과 같은 규칙)
	const FText Label = (TableMgr && Ace.Slot != INDEX_NONE) ? TableMgr->GetDisciplineDisplayName(Ace.Industry, Ace.Slot) : FText::GetEmpty();
	if (Label.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineAceCard] 분야 표시명 없음 (산업 %d, 슬롯 %d)"), static_cast<int32>(Ace.Industry), Ace.Slot);
	}
	if (DisciplineText) DisciplineText->SetText(Label);
	if (PowerText) PowerText->SetText(FSkylineLobbyView::MakePowerText(Ace.Power));

	if (PortraitImage && !PortraitImageSize.IsZero()) PortraitImage->SetDesiredSizeOverride(PortraitImageSize);
	if (BuildingIconPlate) BuildingIconPlate->SetVisibility(ESlateVisibility::Collapsed);
	CurrentEmployeeID = Employee ? Employee->EmployeeID : INDEX_NONE;

	// 재사용 카드라 매번 다시 건다 — 초상 촬영이 끝나면 실루엣을 사진으로 바꾼다
	if (UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr)
	{
		EmployeeMgr->OnEmployeePortraitUpdated.RemoveAll(this);
		if (Employee) EmployeeMgr->OnEmployeePortraitUpdated.AddUObject(this, &USkylineAceCardWidget::HandlePortraitUpdated);
	}
	ApplyPortrait();
}

void USkylineAceCardWidget::SetBuilding(const FSkylineAce& Building)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;

	bool bHasInfo = false;
	const FCompanyInfoTable Info = TableMgr ? TableMgr->GetCompanyInfo(Building.Industry, bHasInfo) : FCompanyInfoTable();
	if (!bHasInfo || Info.DisplayName.IsEmpty() || Info.PanelIcon.IsNull())
	{
		UE_LOG(LogTemp, Warning, TEXT("[SkylineAceCard] DT_CompanyInfo 업종 표시명·PanelIcon 없음 (업종 %d)"), static_cast<int32>(Building.Industry));
	}
	if (DisciplineText) DisciplineText->SetText(bHasInfo ? Info.DisplayName : FText::GetEmpty());
	if (PowerText) PowerText->SetText(FSkylineLobbyView::MakePowerText(Building.Power));

	CurrentEmployeeID = INDEX_NONE;
	if (UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr) EmployeeMgr->OnEmployeePortraitUpdated.RemoveAll(this);

	UTexture2D* Icon = (bHasInfo && !Info.PanelIcon.IsNull()) ? Info.PanelIcon.LoadSynchronous() : nullptr;
	if (PortraitImage)
	{
		if (Icon)
		{
			PortraitImage->SetBrushResourceObject(Icon);
			PortraitImage->SetDesiredSizeOverride(BuildingIconSize);
		}
		PortraitImage->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (BuildingIconPlate) BuildingIconPlate->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (EmptyPortrait) EmptyPortrait->SetVisibility(Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void USkylineAceCardWidget::SetHot(bool bHot, const FText& MulLabel, bool bInstant)
{
	if (MulText) MulText->SetText(MulLabel);
	const ESlateVisibility Shown = bHot ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (HotRing) HotRing->SetVisibility(Shown);
	if (MulChip) MulChip->SetVisibility(Shown);

	const float NewTarget = bHot ? 1.f : 0.f;
	if (bInstant || LiftSeconds <= 0.f || USettingsManagerSubsystem::IsReduceMotion(this))
	{
		LiftTarget = NewTarget;
		LiftProgress = 1.f;
		ApplyLift(NewTarget);
		return;
	}
	if (!FMath::IsNearlyEqual(NewTarget, LiftTarget) || LiftProgress >= 1.f)
	{
		LiftFrom = LiftPosition;
		LiftTarget = NewTarget;
		LiftProgress = FMath::IsNearlyEqual(LiftFrom, LiftTarget) ? 1.f : 0.f;
	}
}

void USkylineAceCardWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (LiftProgress >= 1.f) return;

	LiftProgress = FMath::Min(LiftProgress + InDeltaTime / FMath::Max(LiftSeconds, KINDA_SMALL_NUMBER), 1.f);
	ApplyLift(FMath::Lerp(LiftFrom, LiftTarget, GachaFXMath::CubicBezier(LiftProgress, .3f, 1.8f, .5f, 1.f)));
}

void USkylineAceCardWidget::ApplyLift(float Position)
{
	LiftPosition = Position;
	if (CardLift) CardLift->SetRenderTranslation(FVector2D(0.f, -HotLift * Position));
}

void USkylineAceCardWidget::NativeDestruct()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>()) EmployeeMgr->OnEmployeePortraitUpdated.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void USkylineAceCardWidget::HandlePortraitUpdated(int32 EmployeeID, int64 Revision)
{
	if (EmployeeID == CurrentEmployeeID) ApplyPortrait();
}

void USkylineAceCardWidget::ApplyPortrait()
{
	UTexture2D* Portrait = CurrentEmployeeID != INDEX_NONE
		? UEmployeeRosterCardWidget::GetCachedPortrait(CurrentEmployeeID, PortraitLoadSize) : nullptr;
	if (PortraitImage)
	{
		// 브러시 모양·크기는 WBP 그대로, 그림만 바꾼다
		if (Portrait) PortraitImage->SetBrushResourceObject(Portrait);
		PortraitImage->SetVisibility(Portrait ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (EmptyPortrait) EmptyPortrait->SetVisibility(Portrait ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}
