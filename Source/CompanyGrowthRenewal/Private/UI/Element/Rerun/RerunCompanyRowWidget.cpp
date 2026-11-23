#include "UI/Element/Rerun/RerunCompanyRowWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Data/OperationData.h"
#include "Engine/GameInstance.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/ProjectOperationManager.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Common/ToggleSwitchWidget.h"
#include "UI/Panel/RerunUIUtils.h"

void URerunCompanyRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (AutoSwitch) { AutoSwitch->OnToggled().AddUObject(this, &URerunCompanyRowWidget::HandleAutoToggled); }
	if (RerunButton)
	{
		RerunButton->SetButtonText(NSLOCTEXT("Rerun", "RowAction", "재출시"));
		RerunButton->OnClicked().AddUObject(this, &URerunCompanyRowWidget::HandleRerunClicked);
	}
}

void URerunCompanyRowWidget::NativeDestruct()
{
	if (AutoSwitch) { AutoSwitch->OnToggled().RemoveAll(this); }
	if (RerunButton) { RerunButton->OnClicked().RemoveAll(this); }
	Super::NativeDestruct();
}

void URerunCompanyRowWidget::Configure(int32 InBuildingID)
{
	BuildingID = InBuildingID;
	UGameInstance* GI = GetGameInstance();
	const UProjectOperationManager* OpMgr = GI ? GI->GetSubsystem<UProjectOperationManager>() : nullptr;
	const FBestLaunchRecord* Record = OpMgr ? OpMgr->GetBestLaunchRecord(BuildingID) : nullptr;
	if (!Record) return;
	if (TitleText)
	{
		TitleText->SetText(FText::Format(NSLOCTEXT("Rerun", "RowTitle", "{0} · {1}"),
			CGRerunUI::CompanyName(GI, BuildingID), FText::FromString(Record->ProjectName)));
	}
	CGRerunUI::ApplyCover(CoverImage, GI, *Record);
	CGRerunUI::ApplyGrade(GI, BuildingID, *Record, GradeBadgeBox, GradeBadgeText);
	RefreshState();
}

void URerunCompanyRowWidget::RefreshState()
{
	const UProjectOperationManager* OpMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UProjectOperationManager>() : nullptr;
	if (!OpMgr || BuildingID == INDEX_NONE) return;
	const ERerunState State = OpMgr->GetRerunState(BuildingID);
	const bool bAuto = OpMgr->IsRerunAutoEnabled(BuildingID);
	FText Status;
	switch (State)
	{
	case ERerunState::Running:
		Status = FText::Format(NSLOCTEXT("Rerun", "RowRunning", "재출시 중 {0} · {1}/초"),
			CGRerunUI::FormatCountdown(OpMgr->GetRerunRemainingSeconds(BuildingID)),
			CGRerunUI::FormatMoney(OpMgr->GetBuildingDisplayNetPerSec(BuildingID)));
		break;
	case ERerunState::Idle:
		Status = FText::Format(NSLOCTEXT("Rerun", "RowIdle", "대기 · 재출시하면 {0}/초"),
			CGRerunUI::FormatMoney(OpMgr->GetRerunRatePerSecond(BuildingID)));
		break;
	case ERerunState::PausedOperating:
		Status = bAuto && OpMgr->IsRerunAutoMasterEnabled()
			? NSLOCTEXT("Rerun", "RowOperatingAuto", "새 프로젝트 운영 중 · 끝나면 재출시 차례")
			: NSLOCTEXT("Rerun", "RowOperating", "새 프로젝트 운영 중");
		break;
	case ERerunState::PausedDeveloping:
		Status = NSLOCTEXT("Rerun", "RowDeveloping", "개발 중");
		break;
	default:
		break;
	}
	if (StatusText) { StatusText->SetText(Status); }
	if (AutoSwitch)
	{
		AutoSwitch->SetIsOn(bAuto);
		// 전체 자동이 꺼져 있으면 회사 스위치가 켜져 있어도 쓰지 않는다 ― 흐리게 보여 준다(누르면 값은 바뀐다)
		AutoSwitch->SetRenderOpacity(OpMgr->IsRerunAutoMasterEnabled() ? 1.0f : 0.45f);
	}
	if (RerunButton)
	{
		const bool bActionable = State == ERerunState::Idle || State == ERerunState::Running;
		RerunButton->SetVisibility(bActionable ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
	}
	if (RowPlate) { RowPlate->SetRenderOpacity(State == ERerunState::PausedOperating ? PausedPlateOpacity : 1.0f); }
}

void URerunCompanyRowWidget::HandleAutoToggled(bool bNowOn)
{
	if (UProjectOperationManager* OpMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UProjectOperationManager>() : nullptr)
	{
		OpMgr->SetRerunAutoEnabled(BuildingID, bNowOn);
	}
	RefreshState();
}

void URerunCompanyRowWidget::HandleRerunClicked()
{
	RerunRequestedEvent.Broadcast(BuildingID);
}
