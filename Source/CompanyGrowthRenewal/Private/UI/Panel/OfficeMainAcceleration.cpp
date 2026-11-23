#include "UI/Panel/OfficeMainWidget.h"

#include "Core/CGGameInstance.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/ProjectDataTable.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Panel/OperationAccelerationWidget.h"
#include "UI/UIBase.h"

void UOfficeMainWidget::OpenOperationAcceleration()
{
	if (OperationAccelerationWindow.IsValid() && OperationAccelerationWindow->IsInViewport()) return;
	const UCGGameInstance* Instance = Cast<UCGGameInstance>(GetGameInstance());
	if (!Instance || !IsProjectType(Instance->GetCurrentBuildingCompanyType())) return;
	const FOperationData* Operation = GetCurrentBuildingOperation();
	if (!Operation || Operation->State != EOperationState::Operating) return;
	UTableManagerSubsystem* Tables = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	const TSubclassOf<UUserWidget> WidgetClass = Tables ? Tables->GetWidgetClass(EWidgetType::OperationAcceleration) : nullptr;
	APlayerController* Controller = GetOwningPlayer();
	if (!WidgetClass || !Controller)
	{
		UE_LOG(LogTemp, Error, TEXT("[OperationAcceleration] Missing widget registration or owning player"));
		return;
	}
	bool bFoundProject = false;
	const FProjectData Project = Tables->ResolveProjectData(Operation->ProjectID, bFoundProject);
	UOperationAccelerationWidget* Window = CreateWidget<UOperationAccelerationWidget>(Controller, WidgetClass);
	if (!Window) return;
	OperationAccelerationWindow = Window;
	// 튜토리얼 안내 층(9000) 아래 — 튜토리얼이 창 안 [모두 사용]을 밝히고 그 버튼만 누르게 한다
	Window->AddToViewport(8900);
	Window->Configure(Operation->BuildingID, bFoundProject ? Project.Icon.LoadSynchronous() : nullptr);
	Window->PlayOverlayAppear();
	Window->OnCancelled().AddWeakLambda(this, [this]() { OperationAccelerationWindow.Reset(); });
}

UWidget* UOfficeMainWidget::GetOperationAccelerationButtonWidget() const
{
	return OpAccelerationButton;
}

UOperationAccelerationWidget* UOfficeMainWidget::GetOperationAccelerationWindow() const
{
	UOperationAccelerationWidget* Window = OperationAccelerationWindow.Get();
	return Window && Window->IsInViewport() ? Window : nullptr;
}

void UOfficeMainWidget::CloseOperationAcceleration()
{
	if (UOperationAccelerationWidget* Window = OperationAccelerationWindow.Get())
	{
		Window->OnCancelled().RemoveAll(this);
		Window->Dismiss();
	}
	OperationAccelerationWindow.Reset();
}
