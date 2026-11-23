#include "UI/Element/Office/OfficeRosterSummaryWidget.h"
#include "UI/Element/Office/OfficeRosterRowWidget.h"
#include "Components/Image.h"
#include "Core/CGGameInstance.h"
#include "Data/EmployeeTypes.h"
#include "Data/OfficeRosterSummary.h"
#include "Enum/ProductionDiscipline.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/EmployeeManager.h"

void UOfficeRosterSummaryWidget::NativeConstruct()
{
	Super::NativeConstruct();
	PlateSizer.Bind(PlateBG, PlateLine);
	if (UEmployeeManager* EmpMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEmployeeManager>() : nullptr)
	{
		EmpMgr->OnEmployeeRosterChanged.AddUObject(this, &UOfficeRosterSummaryWidget::HandleRosterChanged);
		// 레벨업 직능 포인트는 DisciplineChanged, 강화·큐브는 StatsChanged 로 온다
		EmpMgr->OnEmployeeDisciplineChanged.AddUObject(this, &UOfficeRosterSummaryWidget::HandleEmployeeChanged);
		EmpMgr->OnEmployeeStatsChanged.AddUObject(this, &UOfficeRosterSummaryWidget::HandleEmployeeChanged);
	}
	Refresh();
}

void UOfficeRosterSummaryWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PlateSizer.Update();
}

void UOfficeRosterSummaryWidget::NativeDestruct()
{
	if (UEmployeeManager* EmpMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEmployeeManager>() : nullptr)
	{
		EmpMgr->OnEmployeeRosterChanged.RemoveAll(this);
		EmpMgr->OnEmployeeDisciplineChanged.RemoveAll(this);
		EmpMgr->OnEmployeeStatsChanged.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UOfficeRosterSummaryWidget::Refresh()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UEmployeeManager* EmpMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!EmpMgr)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	TArray<FOfficeRosterLine> Lines;
	int32 MemberCount = 0;
	OfficeRosterSummary::BuildForBuilding(EmpMgr->GetAllEmployeesRef(), GI->GetCurrentManagedBuildingIndex(),
		Lines, MemberCount, GI->GetCurrentBuildingCompanyType());
	ApplyLines(Lines, MemberCount);
}

void UOfficeRosterSummaryWidget::ApplyLines(const TArray<FOfficeRosterLine>& Lines, int32 MemberCount)
{
	if (MemberCount <= 0)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		if (UOfficeRosterRowWidget* Row = GetRow(Index))
		{
			Row->SetLine(UGlobalUtilFunctions::GetDisciplineIcon(Index, Lines.Num()),
				UGlobalUtilFunctions::AbbreviateNumber(Lines[Index].Power));
		}
	}
	for (int32 Index = Lines.Num(); Index < static_cast<int32>(EProductionDiscipline::Count); ++Index)
	{
		if (UOfficeRosterRowWidget* Row = GetRow(Index)) { Row->SetVisibility(ESlateVisibility::Collapsed); }
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

UOfficeRosterRowWidget* UOfficeRosterSummaryWidget::GetRow(int32 Index) const
{
	UOfficeRosterRowWidget* const Rows[] = { Row0.Get(), Row1.Get(), Row2.Get(), Row3.Get(), Row4.Get(), Row5.Get() };
	return (Index >= 0 && Index < static_cast<int32>(UE_ARRAY_COUNT(Rows))) ? Rows[Index] : nullptr;
}
