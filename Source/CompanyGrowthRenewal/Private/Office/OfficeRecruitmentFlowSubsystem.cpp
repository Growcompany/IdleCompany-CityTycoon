#include "Office/OfficeRecruitmentFlowSubsystem.h"
#include "Office/RecruitmentSkipGesture.h"
#include "Office/OfficeManager.h"
#include "Office/OfficeInterior.h"
#include "Office/WorkstationActorBase.h"
#include "Entity/Door/InteractiveDoorActor.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Components/AudioComponent.h"
#include "Entity/Officeworker/Officeworker.h"
#include "Entity/Officeworker/FunnyOfficeworker.h"
#include "Entity/Officeworker/EmployeeBehaviorComponent.h"
#include "GameMode/OfficeGameMode.h"
#include "Core/CGGameInstance.h"
#include "Manager/EmployeeManager.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/RecruitmentManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "Player/OfficeCameraPawn.h"
#include "UI/Panel/EmployeeGachaPresentationWidget.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameViewportClient.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Widgets/Layout/SBorder.h"
#include "Components/CapsuleComponent.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Enum/WidgetType.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"

namespace
{
constexpr float PortraitReadyTimeout = 8.f;

// 카드 위의 투명 입력막이 마우스·터치를 한 경로로 소비한다.
class SRecruitmentSkipInput final : public SBorder
{
public:
	SLATE_BEGIN_ARGS(SRecruitmentSkipInput) {}
		SLATE_EVENT(FSimpleDelegate, OnSkip)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		SkipDelegate = InArgs._OnSkip;
		Gesture.Arm(FPlatformTime::Seconds());
		SBorder::Construct(SBorder::FArguments().BorderBackgroundColor(FLinearColor::Transparent));
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!Event.IsTouchEvent() && Event.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			Gesture.Begin(FPlatformTime::Seconds(), Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), INDEX_NONE);
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		return OnMouseButtonDown(Geometry, Event);
	}

	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!Event.IsTouchEvent()) Gesture.Move(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), INDEX_NONE);
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!Event.IsTouchEvent() && Event.GetEffectingButton() == EKeys::LeftMouseButton)
			EndTap(Geometry, Event, INDEX_NONE);
		return FReply::Handled().ReleaseMouseCapture();
	}

	virtual FReply OnTouchStarted(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		Gesture.Begin(FPlatformTime::Seconds(), Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), Event.GetPointerIndex());
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	virtual FReply OnTouchMoved(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		Gesture.Move(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), Event.GetPointerIndex());
		return FReply::Handled();
	}

	virtual FReply OnTouchEnded(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		EndTap(Geometry, Event, Event.GetPointerIndex());
		return FReply::Handled().ReleaseMouseCapture();
	}

private:
	void EndTap(const FGeometry& Geometry, const FPointerEvent& Event, int32 PointerIndex)
	{
		if (Gesture.End(FPlatformTime::Seconds(), Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), PointerIndex))
			SkipDelegate.ExecuteIfBound();
	}

	FRecruitmentSkipGesture Gesture;
	FSimpleDelegate SkipDelegate;
};
}

bool UOfficeRecruitmentFlowSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* CandidateWorld = Cast<UWorld>(Outer);
	return CandidateWorld && CandidateWorld->IsGameWorld();
}

TStatId UOfficeRecruitmentFlowSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOfficeRecruitmentFlowSubsystem, STATGROUP_Tickables);
}

bool UOfficeRecruitmentFlowSubsystem::IsTickable() const
{
	return bBusy && !IsTemplate();
}

int32 UOfficeRecruitmentFlowSubsystem::GetFreeSeatCount() const
{
	const UOfficeManager* OfficeMgr = GetWorld() ? GetWorld()->GetSubsystem<UOfficeManager>() : nullptr;
	int32 Count = 0;
	if (OfficeMgr)
	{
		for (const AWorkstationActorBase* Workstation : OfficeMgr->GetPlacedWorkstations())
		{
			if (!IsValid(Workstation)) continue;
			for (int32 SeatIndex = 0; SeatIndex < Workstation->GetChairCount(); ++SeatIndex)
			{
				if (Workstation->GetAssignedEmployeeID(SeatIndex) < 0) ++Count;
			}
		}
	}
	return Count;
}

bool UOfficeRecruitmentFlowSubsystem::RequestRecruitment(EGachaTier Tier, int32 RequestedCount,
	EProductionDiscipline PrimaryDiscipline, AWorkstationActorBase* PreferredWorkstation, bool bHoldEntranceUntilReleased)
{
	UCGGameInstance* GI = GetWorld() ? Cast<UCGGameInstance>(GetWorld()->GetGameInstance()) : nullptr;
	URecruitmentManagerSubsystem* RecruitMgr = GI ? GI->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;
	AOfficeGameMode* OfficeGM = GetWorld() ? GetWorld()->GetAuthGameMode<AOfficeGameMode>() : nullptr;
	UItemInventoryManager* ItemMgr = GI ? GI->GetSubsystem<UItemInventoryManager>() : nullptr;
	if (!GI || !RecruitMgr || !ItemMgr || !OfficeGM || GI->IsVisitMode() || GI->IsLevelTransitionActive() || bBusy
		|| RequestedCount < 1 || RequestedCount > 5 || PrimaryDiscipline >= EProductionDiscipline::Count)
	{
		return false;
	}
	AOfficeInterior* Interior = OfficeGM->GetOfficeInterior();
	if (!IsValid(Interior) || !IsValid(Interior->GetRecruitmentDoor()))
	{
		UE_LOG(LogTemp, Warning, TEXT("[OfficeRecruitment] Office entrance door is unavailable; payment not requested"));
		return false;
	}
	BuildingIndex = GI->GetCurrentManagedBuildingIndex();
	if (RequestedCount > FMath::Min(GetFreeSeatCount(), RecruitMgr->GetFreeCapacity(BuildingIndex))) return false;

	bBusy = true;
	bPaymentPending = true;
	bAppearanceWaitTimedOut = false;
	bCommitted = false;
	bCardsStarted = false;
	bSkippingEntrance = false;
	bSaveFailureReported = false;
	SettlementNotice = FText::GetEmpty();
	bSettlementRefunded = false;
	CommitAttempts = 0;
	CommitRetryElapsed = 0.f;
	CardElapsed = 0.f;
	SkipElapsed = 0.f;
	SelectedTier = Tier;
	Preferred = PreferredWorkstation;
	Elapsed = 0.f;
	PendingResults.Reset();
	Arrivals.Reset();
	EntranceHold.Reset();
	if (bHoldEntranceUntilReleased) EntranceHold.Request();

	// 투명 입력막은 결제 중 중복 채용과 좌석 편집, 연출 중 오피스 조작을 막는다.
	if (UGameViewportClient* ViewportClient = GI->GetGameViewportClient())
	{
		InputBlocker = SNew(SBorder).BorderBackgroundColor(FLinearColor::Transparent)
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			.OnMouseButtonUp_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); });
		ViewportClient->AddViewportWidgetContent(InputBlocker.ToSharedRef(), 990);
	}
	RecruitMgr->RequestGachaPull(Tier, BuildingIndex, RequestedCount,
		URecruitmentManagerSubsystem::FOnGachaPullDone::CreateUObject(this,
			&UOfficeRecruitmentFlowSubsystem::HandlePull), PrimaryDiscipline,
		ItemMgr->GetItemCount(RecruitMgr->GetTicketTypeForTier(Tier)) == 0);
	return true;
}

void UOfficeRecruitmentFlowSubsystem::HandlePull(bool bOk, const TArray<FGachaResultData>& Results)
{
	if (!bBusy)
	{
		// 흐름이 이미 내려간 뒤(월드 정리) 도착한 결제 결과 ― 이 월드의 입력막·연출을 다시 세우지 않고 결제분 전부를 환급한다
		UCGGameInstance* GI = UCGGameInstance::GetInstance();
		URecruitmentManagerSubsystem* RecruitMgr = GI ? GI->GetSubsystem<URecruitmentManagerSubsystem>() : nullptr;
		if (RecruitMgr && !Results.IsEmpty())
		{
			TArray<bool> NoneHired;
			NoneHired.Init(false, Results.Num());
			FRecruitRefundPlan RefundPlan;
			const ERecruitRefundOutcome RefundOutcome = RecruitMgr->RefundUnhiredPulls(Results, NoneHired, RefundPlan);
			UE_LOG(LogTemp, Warning, TEXT("[OfficeRecruitment] Pull result arrived after the flow closed; refund=%d units=%d"),
				static_cast<int32>(RefundOutcome), RefundPlan.RefundUnits);
		}
		return;
	}
	bPaymentPending = false;
	if (!bOk || Results.IsEmpty())
	{
		FinishEntrance();
		OnRequestFinished.Broadcast(false, bOk ? FName(TEXT("Replayed")) : FName(TEXT("PaymentFailed")));
		return;
	}
	PendingResults = Results;
	Elapsed = 0.f;
	AppearanceAssetPaths.Reset();
	// 결제 저장과 같은 프레임에 고용도 저장한다 ― 외형 로드를 기다리는 사이 종료되면 채용권만 사라진다. 외형 로드·워커 스폰은 저장 뒤 Tick 이 맡는다
	CommitResults();
}

bool UOfficeRecruitmentFlowSubsystem::CommitResults()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(OfficeRecruitment_CommitResults);
	UGameInstance* GI = GetWorld()->GetGameInstance();
	URecruitmentManagerSubsystem* RecruitMgr = GI->GetSubsystem<URecruitmentManagerSubsystem>();
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	// 매니저·결과가 없어도 시도는 센다 ― 결제 뒤 입력막이 풀리는 길은 시도 상한 하나뿐이다
	++CommitAttempts;
	TArray<bool> HiredByRoll;
	int32 HiredCount = CollectHiredRolls(HiredByRoll);
	bool bPersisted = false;
	if (RecruitMgr && SaveMgr)
	{
		if (HiredCount < PendingResults.Num())
		{
			// 이미 고용된 직원은 중복 ID 로 일괄 전체가 거절되므로 빼고, 정원을 넘는 몫도 일괄 전체를 거절시키므로 남은 정원만큼만 요청한다
			TArray<FGachaResultData> HireRequest;
			for (int32 RollIndex = 0; RollIndex < PendingResults.Num(); ++RollIndex)
				if (!HiredByRoll[RollIndex]) HireRequest.Add(PendingResults[RollIndex]);
			HireRequest.SetNum(FRecruitCommitRules::HireRequestCount(HireRequest.Num(), RecruitMgr->GetFreeCapacity(BuildingIndex)));
			if (!HireRequest.IsEmpty())
			{
				TGuardValue<bool> CommitGuard(bCommittingSeats, true);
				int32 SeatedCount = 0;
				int32 BenchedCount = 0;
				bPersisted = RecruitMgr->ConfirmGachaHireBatch(HireRequest, Preferred.Get(), SeatedCount, BenchedCount, true);
			}
			HiredCount = CollectHiredRolls(HiredByRoll);
		}
		else
		{
			// 이미 생성된 직원은 다시 고용하지 않고 저장만 재시도한다.
			bPersisted = SaveMgr->SaveGameData();
		}
		// 로스터에 이미 들어갔으니 이후 어떤 저장이든 함께 실린다 ― 저장 불능(용량 부족·저장 억제)에 입력·전환을 영구히 묶지 않는다.
		if (!bPersisted && bSaveFailureReported && HiredCount == PendingResults.Num())
		{
			SaveMgr->RequestDeferredSave();
			bPersisted = true;
		}
	}

	switch (FRecruitCommitRules::Decide(PendingResults.Num(), HiredCount, bPersisted, CommitAttempts))
	{
	case ERecruitCommitStep::Committed:
		// 전원 고용됐다 ― 환급 근거인 결제 영수증을 닫는다
		if (RecruitMgr) RecruitMgr->CloseCommittedPull(PendingResults);
		CompleteCommit();
		return true;
	case ERecruitCommitStep::Retry:
		if (!bSaveFailureReported)
		{
			bSaveFailureReported = true;
			UE_LOG(LogTemp, Error, TEXT("[OfficeRecruitment] Hire commit pending (hired %d/%d, attempt %d/%d); retrying without another payment"),
				HiredCount, PendingResults.Num(), CommitAttempts, FRecruitCommitRules::MaxAttempts);
			if (UUIManagerSubsystem* UIMgr = GI->GetSubsystem<UUIManagerSubsystem>())
				UIMgr->ShowNotification(NSLOCTEXT("OfficeRecruitment", "SaveRetry", "채용 결과 저장을 다시 시도하고 있습니다"), 4.f, ENotificationType::Failed);
		}
		return false;
	default:
		SettleCommitFailure(HiredByRoll);
		return bCommitted;
	}
}

int32 UOfficeRecruitmentFlowSubsystem::CollectHiredRolls(TArray<bool>& OutHiredByRoll)
{
	UEmployeeManager* EmpMgr = GetWorld()->GetGameInstance()->GetSubsystem<UEmployeeManager>();
	OutHiredByRoll.Init(false, PendingResults.Num());
	int32 HiredCount = 0;
	for (int32 RollIndex = 0; RollIndex < PendingResults.Num(); ++RollIndex)
	{
		const FGachaResultData& Result = PendingResults[RollIndex];
		const FEmployeeInstance* Employee = EmpMgr ? EmpMgr->GetEmployeeData(Result.ResultEmployee.EmployeeID) : nullptr;
		OutHiredByRoll[RollIndex] = Employee && Employee->AssignedBuildingIndex == Result.TargetBuildingIndex;
		if (OutHiredByRoll[RollIndex]) ++HiredCount;
	}
	return HiredCount;
}

void UOfficeRecruitmentFlowSubsystem::SettleCommitFailure(const TArray<bool>& HiredByRoll)
{
	UGameInstance* GI = GetWorld()->GetGameInstance();
	URecruitmentManagerSubsystem* RecruitMgr = GI->GetSubsystem<URecruitmentManagerSubsystem>();
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	FRecruitRefundPlan RefundPlan;
	const ERecruitRefundOutcome RefundOutcome = RecruitMgr
		? RecruitMgr->RefundUnhiredPulls(PendingResults, HiredByRoll, RefundPlan, /*bShouldSave=*/false)
		: ERecruitRefundOutcome::Failed;
	// 고용분과 환급을 한 번에 저장한다. 실패하면 다음 저장에 함께 싣고 입력은 더 붙들지 않는다
	if (SaveMgr && !SaveMgr->SaveGameData()) SaveMgr->RequestDeferredSave();

	TArray<FGachaResultData> HiredResults;
	for (int32 RollIndex = 0; RollIndex < PendingResults.Num(); ++RollIndex)
		if (HiredByRoll.IsValidIndex(RollIndex) && HiredByRoll[RollIndex]) HiredResults.Add(PendingResults[RollIndex]);
	const int32 UnhiredCount = PendingResults.Num() - HiredResults.Num();
	const bool bRefunded = RefundOutcome == ERecruitRefundOutcome::Refunded;
	UE_LOG(LogTemp, Error, TEXT("[OfficeRecruitment] Hire commit settled after %d attempts: hired=%d unhired=%d refund=%d units=%d"),
		CommitAttempts, HiredResults.Num(), UnhiredCount, static_cast<int32>(RefundOutcome), RefundPlan.RefundUnits);

	if (HiredResults.IsEmpty())
	{
		// 아무도 들어오지 못해 채용 창이 열린 채 남는다 ― 토스트는 창 제목을 가리므로 창 안 실패 문구가 안내한다
		FinishEntrance();
		OnRequestFinished.Broadcast(false, bRefunded ? FName(TEXT("HireFailedRefunded")) : FName(TEXT("HireFailedNotRefunded")));
		return;
	}

	// 공개·입장은 실제로 고용된 직원만 받는다
	PendingResults = MoveTemp(HiredResults);
	if (UnhiredCount > 0)
	{
		bSettlementRefunded = bRefunded;
		SettlementNotice = FText::Format(bRefunded
			? NSLOCTEXT("OfficeRecruitment", "UnhiredRefunded", "채용하지 못한 직원 {0}명분 비용을 돌려드렸습니다")
			: NSLOCTEXT("OfficeRecruitment", "UnhiredNotRefunded", "직원 {0}명은 채용하지 못했습니다"),
			FText::AsNumber(UnhiredCount));
	}
	CompleteCommit();
}

void UOfficeRecruitmentFlowSubsystem::CompleteCommit()
{
	UGameInstance* GI = GetWorld()->GetGameInstance();
	bCommitted = true;
	int32 SeatedCount = 0;
	int32 BenchedCount = 0;
	if (UEmployeeManager* EmpMgr = GI->GetSubsystem<UEmployeeManager>())
	{
		for (const FGachaResultData& Result : PendingResults)
		{
			const FEmployeeInstance* Employee = EmpMgr->GetEmployeeData(Result.ResultEmployee.EmployeeID);
			if (Employee && Employee->bIsAssigned) ++SeatedCount;
			else if (Employee) ++BenchedCount;
		}
	}
	// 고용 중 지급된 장비까지 준비한 뒤 입장 워커에 외형을 적용한다.
	for (const FGachaResultData& Result : PendingResults)
		AFunnyOfficeworker::GatherAppearanceAssets(GI, Result.ResultEmployee.EmployeeID,
			Result.ResultEmployee.Gender, AppearanceAssetPaths);
	AppearanceLoadHandle = AppearanceAssetPaths.IsEmpty() ? nullptr
		: UAssetManager::GetStreamableManager().RequestAsyncLoad(AppearanceAssetPaths);
	UE_LOG(LogTemp, Log, TEXT("[OfficeRecruitment] Saved %d employees, seated=%d benched=%d"),
		PendingResults.Num(), SeatedCount, BenchedCount);
	OnRequestFinished.Broadcast(true, NAME_None);
	// 모달이 퇴장 연출을 마칠 때까지 문 입장을 미룬다(ReleaseEntrance 또는 안전 시한).
	if (EntranceHold.OnCommitted()) BeginEntrance();
}

void UOfficeRecruitmentFlowSubsystem::BeginEntrance()
{
	APlayerController* OfficePlayerController = GetWorld()->GetFirstPlayerController();
	if (AMainMapPlayerController* OfficePC = Cast<AMainMapPlayerController>(OfficePlayerController)) OfficePC->GoToUIMode();
	if (AOfficeCameraPawn* OfficeCamera = OfficePlayerController ? Cast<AOfficeCameraPawn>(OfficePlayerController->GetPawn()) : nullptr)
	{
		OfficeCamera->StopFollowingEmployee();
		OfficeCamera->StopCameraTransition();
		OfficeCamera->ApplyInitialOfficeFraming(true);
	}
	AOfficeGameMode* OfficeGM = GetWorld()->GetAuthGameMode<AOfficeGameMode>();
	AOfficeInterior* Interior = OfficeGM ? OfficeGM->GetOfficeInterior() : nullptr;
	Door = Interior ? Interior->GetRecruitmentDoor() : nullptr;
	if (Door.IsValid() && Door->OpenDoorForRecruitment())
	{
		if (USoundManagerSubsystem* SoundMgr = GetWorld()->GetGameInstance()->GetSubsystem<USoundManagerSubsystem>())
			DoorActionSound = SoundMgr->PlayActionSound(TEXT("Recruit_DoorOpen"));
	}
	Elapsed = 0.f;
	UOfficeManager* OfficeMgr = GetWorld()->GetSubsystem<UOfficeManager>();
	for (int32 Index = 0; Index < PendingResults.Num(); ++Index)
	{
		FArrival& Arrival = Arrivals.AddDefaulted_GetRef();
		Arrival.Workstation = OfficeMgr ? OfficeMgr->FindWorkstationByEmployeeID(PendingResults[Index].ResultEmployee.EmployeeID) : nullptr;
		if (Arrival.Workstation.IsValid())
			for (int32 SeatIndex = 0; SeatIndex < Arrival.Workstation->GetChairCount(); ++SeatIndex)
				if (Arrival.Workstation->GetAssignedEmployeeID(SeatIndex) == PendingResults[Index].ResultEmployee.EmployeeID)
					{ Arrival.SeatIndex = SeatIndex; break; }
	}
	BeginCards();
	if (UGameViewportClient* ViewportClient = GetWorld()->GetGameInstance()->GetGameViewportClient())
	{
		if (InputBlocker) ViewportClient->RemoveViewportWidgetContent(InputBlocker.ToSharedRef());
		InputBlocker = SNew(SRecruitmentSkipInput)
			.OnSkip(FSimpleDelegate::CreateUObject(this, &ThisClass::RequestSkipEntrance));
		ViewportClient->AddViewportWidgetContent(InputBlocker.ToSharedRef(), 1001);
	}
	// 채용 창이 닫힌 뒤라 미고용 안내가 창 제목을 가리지 않는다
	if (!SettlementNotice.IsEmpty())
	{
		if (UUIManagerSubsystem* UIMgr = GetWorld()->GetGameInstance()->GetSubsystem<UUIManagerSubsystem>())
			UIMgr->ShowNotification(SettlementNotice, 4.f,
				bSettlementRefunded ? ENotificationType::Warning : ENotificationType::Failed);
		SettlementNotice = FText::GetEmpty();
	}
}

void UOfficeRecruitmentFlowSubsystem::PrepareArrivalWorker(int32 ArrivalIndex)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(OfficeRecruitment_PrepareArrivalWorker);
	FArrival& Arrival = Arrivals[ArrivalIndex];
	Arrival.bWorkerPrepared = true;
	const int32 EmployeeID = PendingResults[ArrivalIndex].ResultEmployee.EmployeeID;
	AOfficeGameMode* OfficeGM = GetWorld()->GetAuthGameMode<AOfficeGameMode>();
	UEmployeeManager* EmpMgr = GetWorld()->GetGameInstance()->GetSubsystem<UEmployeeManager>();
	const FEmployeeInstance* Employee = EmpMgr ? EmpMgr->GetEmployeeData(EmployeeID) : nullptr;
	if (OfficeGM && Employee && Arrival.Workstation.IsValid() && Arrival.SeatIndex != INDEX_NONE)
		OfficeGM->SpawnWorkerForAssignment(*Employee, Arrival.Workstation.Get(), Arrival.SeatIndex);
	AOfficeworker* Worker = OfficeGM ? OfficeGM->FindEmployeeActorByID(EmployeeID) : nullptr;
	Arrival.Worker = Worker;
	UE_LOG(LogTemp, Log, TEXT("[OfficeRecruitment] arrival worker prepared roll=%d employee=%d frame=%llu"),
		ArrivalIndex, EmployeeID, GFrameCounter);
	if (!Worker || !Worker->BehaviorComponent)
	{
		UE_LOG(LogTemp, Warning, TEXT("[OfficeRecruitment] Arrival worker unavailable for saved employee=%d"), EmployeeID);
		return;
	}
	Worker->BehaviorComponent->BeginRecruitmentArrival();
	UCapsuleComponent* ArrivalCapsule = Worker->GetCapsuleComponent();
	Arrival.PawnCollisionResponse = ArrivalCapsule->GetCollisionResponseToChannel(ECC_Pawn);
	ArrivalCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Arrival.bPawnCollisionOverridden = true;
	Arrival.Target = Worker->GetWorkstationApproachLocation();
	Worker->SetActorHiddenInGame(true);
	AOfficeInterior* Interior = OfficeGM ? OfficeGM->GetOfficeInterior() : nullptr;
	if (Door.IsValid() && Interior)
	{
		// 문 로컬 -Y가 실내 방향이다. NavMesh에서 이동을 시작한다.
		FVector Entrance = Door->GetActorLocation() - Interior->GetActorRightVector() * 55.f;
		FNavLocation EntranceNav;
		if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(GetWorld()))
			if (NavSys->ProjectPointToNavigation(Entrance, EntranceNav, FVector(240.f, 240.f, 300.f)))
				Entrance = EntranceNav.Location;
		Entrance.Z = Interior->GetActorTransform().TransformPosition(FVector(0.f, 0.f,
			Interior->GetStructuralFloorZLocal())).Z + ArrivalCapsule->GetScaledCapsuleHalfHeight();
		Worker->SetActorLocation(Entrance, false, nullptr, ETeleportType::TeleportPhysics);
	}
	Arrival.LastLocation = Worker->GetActorLocation();
	Arrival.MoveTimeout = FMath::Clamp(FVector::Dist2D(Arrival.LastLocation, Arrival.Target) / 450.f + 1.f, 1.f, 4.f);
}

void UOfficeRecruitmentFlowSubsystem::Tick(float DeltaTime)
{
	if (!bBusy || bPaymentPending) return;
	if (!bCommitted)
	{
		CommitRetryElapsed += DeltaTime;
		if (CommitRetryElapsed >= FRecruitCommitRules::RetryIntervalSeconds)
		{
			CommitRetryElapsed = 0.f;
			CommitResults();
		}
		return;
	}
	if (EntranceHold.IsHeld())
	{
		if (EntranceHold.Tick(DeltaTime))
		{
			if (EntranceHold.DidTimeOut())
				UE_LOG(LogTemp, Warning, TEXT("[OfficeRecruitment] Modal exit did not release entrance; starting after timeout"));
			BeginEntrance();
		}
		return;
	}
	Elapsed += DeltaTime;
	const UEmployeeManager* EmpMgr = GetWorld()->GetGameInstance()->GetSubsystem<UEmployeeManager>();
	const bool bAppearanceReady = (!AppearanceLoadHandle || AppearanceLoadHandle->HasLoadCompleted())
		&& AFunnyOfficeworker::AreAppearanceAssetsReady(AppearanceAssetPaths);
	if (!bAppearanceReady && !bAppearanceWaitTimedOut && Elapsed >= PortraitReadyTimeout)
	{
		bAppearanceWaitTimedOut = true;
		UE_LOG(LogTemp, Warning, TEXT("[OfficeRecruitment] Appearance preparation timed out; attempting saved workers one at a time"));
	}
	if (bSkippingEntrance)
	{
		SkipElapsed += DeltaTime;
		TickSkippedEntrance(bAppearanceReady || bAppearanceWaitTimedOut);
		return;
	}
	bool bAllComplete = true;
	bool bPreparedThisTick = false;
	int32 PreparedIndex = INDEX_NONE;
	for (int32 ArrivalIndex = 0; ArrivalIndex < Arrivals.Num(); ++ArrivalIndex)
	{
		FArrival& Arrival = Arrivals[ArrivalIndex];
		if (!Arrival.bWorkerPrepared && !bPreparedThisTick)
		{
			if (bAppearanceReady || bAppearanceWaitTimedOut)
			{
				PrepareArrivalWorker(ArrivalIndex);
				bPreparedThisTick = true;
				PreparedIndex = ArrivalIndex;
			}
		}
		if (Arrival.bWorkerPrepared && !Arrival.bStarted && ArrivalIndex != PreparedIndex)
		{
			Arrival.bStarted = true;
			if (AOfficeworker* Worker = Arrival.Worker.Get(); Worker && Worker->BehaviorComponent)
			{
				Worker->SetActorHiddenInGame(false);
				Worker->MoveToWorkstationArea();
			}
			else SettleArrivalWorker(Arrival);
			UE_LOG(LogTemp, Log, TEXT("[OfficeRecruitment] entrance started roll=%d employee=%d frame=%llu"),
				ArrivalIndex, PendingResults[ArrivalIndex].ResultEmployee.EmployeeID, GFrameCounter);
		}
		if (Arrival.bStarted && !Arrival.bSettled)
		{
			AOfficeworker* Worker = Arrival.Worker.Get();
			if (!Worker || !Worker->BehaviorComponent || !Arrival.Workstation.IsValid())
				SettleArrivalWorker(Arrival);
			else
			{
				Arrival.MoveElapsed += DeltaTime;
				const FVector CurrentLocation = Worker->GetActorLocation();
				const float Progress = FVector::Dist2D(CurrentLocation, Arrival.LastLocation);
				Arrival.StillElapsed = Progress > 3.f ? 0.f : Arrival.StillElapsed + DeltaTime;
				if (Progress > 3.f) Arrival.LastLocation = CurrentLocation;
				AAIController* ArrivalController = Cast<AAIController>(Worker->GetController());
				const UPathFollowingComponent* PathFollowing = ArrivalController ? ArrivalController->GetPathFollowingComponent() : nullptr;
				const bool bIdle = !PathFollowing || PathFollowing->GetStatus() == EPathFollowingStatus::Idle;
				if (FVector::Dist2D(CurrentLocation, Arrival.Target) <= 65.f)
					SettleArrivalWorker(Arrival);
				else if (bIdle && Arrival.MoveElapsed >= 0.1f && !Arrival.bFallbackMove && Door.IsValid())
				{
					// 책상 접근점이 다른 NavMesh 섬이면 문 안쪽의 짧은 목표로 한 번 더 걷는다.
					AOfficeGameMode* OfficeGM = GetWorld()->GetAuthGameMode<AOfficeGameMode>();
					AOfficeInterior* Interior = OfficeGM ? OfficeGM->GetOfficeInterior() : nullptr;
					FVector ShortTarget = Interior
						? Door->GetActorLocation() - Interior->GetActorRightVector() * 180.f : CurrentLocation;
					FNavLocation ShortNav;
					if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(GetWorld()))
						if (NavSys->ProjectPointToNavigation(ShortTarget, ShortNav, FVector(240.f, 240.f, 300.f)))
							ShortTarget = ShortNav.Location;
					Arrival.bFallbackMove = true;
					Arrival.Target = ShortTarget;
					Arrival.MoveElapsed = 0.f;
					Arrival.StillElapsed = 0.f;
					Arrival.MoveTimeout = FMath::Clamp(FVector::Dist2D(CurrentLocation, ShortTarget) / 450.f + 1.f, 1.f, 4.f);
					if (!ArrivalController || ArrivalController->MoveToLocation(ShortTarget, 50.f, false) == EPathFollowingRequestResult::Failed)
						SettleArrivalWorker(Arrival);
				}
				else if ((bIdle && Arrival.MoveElapsed >= 0.1f) || Arrival.StillElapsed >= 0.45f
					|| Arrival.MoveElapsed >= Arrival.MoveTimeout)
					SettleArrivalWorker(Arrival);
			}
		}
		if (Arrival.bSettled && !Arrival.bSeatLogged)
		{
			Arrival.bSeatLogged = true;
			UE_LOG(LogTemp, Log, TEXT("[OfficeRecruitment] seat revealed roll=%d employee=%d frame=%llu"),
				ArrivalIndex, PendingResults[ArrivalIndex].ResultEmployee.EmployeeID, GFrameCounter);
		}
		if (Arrival.bSettled && !Arrival.bCardNotified)
		{
			const bool bPortraitReady = !Presentation || Presentation->IsOfficePortraitReady(ArrivalIndex);
			const bool bPortraitFailed = !EmpMgr || !EmpMgr->IsPortraitCapturing();
			if (bPortraitReady || bPortraitFailed || Elapsed - Arrival.SeatedAt >= PortraitReadyTimeout)
			{
				if (!bPortraitReady)
					UE_LOG(LogTemp, Warning, TEXT("[OfficeRecruitment] Portrait unavailable; continuing saved hire employee=%d"),
						PendingResults[ArrivalIndex].ResultEmployee.EmployeeID);
				Arrival.bCardNotified = true;
				if (Presentation) Presentation->NotifyOfficeEmployeeArrived(ArrivalIndex);
			}
		}
		bAllComplete &= Arrival.bSettled && Arrival.bCardNotified;
	}
	if (bAllComplete && bCardsStarted)
	{
		CardElapsed += DeltaTime;
		if (!Presentation || Presentation->IsOfficeArrivalFinished() || CardElapsed > 10.f) FinishEntrance();
	}
}

void UOfficeRecruitmentFlowSubsystem::BeginCards()
{
	bCardsStarted = true;
	UGameInstance* GI = GetWorld()->GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	TSubclassOf<UUserWidget> CardClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::EmployeeGachaPresentation) : nullptr;
	Presentation = CardClass ? CreateWidget<UEmployeeGachaPresentationWidget>(GI, CardClass) : nullptr;
	if (!Presentation) return;
	TArray<FVector> Targets;
	for (const FArrival& Arrival : Arrivals)
	{
		Targets.Add(Arrival.Workstation.IsValid() && Arrival.SeatIndex != INDEX_NONE
			? Arrival.Workstation->GetSeatLocation(Arrival.SeatIndex) : FVector::ZeroVector);
	}
	if (UMissionManagerSubsystem* MissionMgr = GI->GetSubsystem<UMissionManagerSubsystem>())
		MissionMgr->SetRecruitmentPresentationActive(true);
	Presentation->AddToViewport(1000);
	Presentation->SetupOfficeArrival(PendingResults, SelectedTier, BuildingIndex, Targets);
}

void UOfficeRecruitmentFlowSubsystem::RequestSkipEntrance()
{
	if (!bBusy || !bCommitted || !bCardsStarted || EntranceHold.IsHeld() || bSkippingEntrance) return;
	bSkippingEntrance = true;
	SkipElapsed = 0.f;
	if (UAudioComponent* ActiveSound = DoorActionSound.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	DoorActionSound.Reset();
	if (Presentation) { Presentation->RemoveFromParent(); Presentation = nullptr; }
	for (FArrival& Arrival : Arrivals)
		if (Arrival.bWorkerPrepared) SettleArrivalWorker(Arrival);
	UE_LOG(LogTemp, Log, TEXT("[OfficeRecruitment] skip requested employees=%d frame=%llu"), PendingResults.Num(), GFrameCounter);
}

void UOfficeRecruitmentFlowSubsystem::TickSkippedEntrance(bool bCanPrepareWorker)
{
	for (int32 ArrivalIndex = 0; ArrivalIndex < Arrivals.Num(); ++ArrivalIndex)
	{
		FArrival& Arrival = Arrivals[ArrivalIndex];
		if (!Arrival.bWorkerPrepared)
		{
			if (bCanPrepareWorker) PrepareArrivalWorker(ArrivalIndex);
			// 새 워커는 한 Tick 에 한 명만 준비하고 다음 Tick 에 착석·표시한다.
			return;
		}
		SettleArrivalWorker(Arrival);
	}
	// 스킵 직후 이어지는 짧은 연타가 오피스 버튼으로 새지 않게 한다.
	if (SkipElapsed >= 0.2f) FinishEntrance();
}

void UOfficeRecruitmentFlowSubsystem::SettleArrivalWorker(FArrival& Arrival)
{
	if (Arrival.bSettled) return;
	Arrival.bSettled = true;
	Arrival.SeatedAt = Elapsed;
	if (AOfficeworker* Worker = Arrival.Worker.Get())
	{
		if (AAIController* ArrivalController = Cast<AAIController>(Worker->GetController()))
			ArrivalController->StopMovement();
		if (Worker->BehaviorComponent) Worker->BehaviorComponent->EndRecruitmentArrival();
		Worker->SetActorHiddenInGame(false);
		if (Arrival.bPawnCollisionOverridden)
		{
			Worker->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, Arrival.PawnCollisionResponse);
			Arrival.bPawnCollisionOverridden = false;
		}
	}
}

void UOfficeRecruitmentFlowSubsystem::FinishEntrance()
{
	if (!bBusy) return;
	const bool bWasCommitted = bCommitted;
	if (AppearanceLoadHandle) AppearanceLoadHandle->CancelHandle();
	AppearanceLoadHandle.Reset();
	AppearanceAssetPaths.Reset();
	for (FArrival& Arrival : Arrivals) SettleArrivalWorker(Arrival);
	if (Presentation) { Presentation->RemoveFromParent(); Presentation = nullptr; }
	if (UAudioComponent* ActiveSound = DoorActionSound.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	DoorActionSound.Reset();
	if (Door.IsValid() && Door->CloseDoorForRecruitment())
	{
		if (USoundManagerSubsystem* SoundMgr = GetWorld()->GetGameInstance()->GetSubsystem<USoundManagerSubsystem>())
			DoorActionSound = SoundMgr->PlayActionSound(TEXT("Recruit_DoorClose"));
	}
	Door.Reset();
	if (InputBlocker)
	{
		if (UGameViewportClient* ViewportClient = GetWorld()->GetGameInstance()->GetGameViewportClient())
			ViewportClient->RemoveViewportWidgetContent(InputBlocker.ToSharedRef());
		InputBlocker.Reset();
	}
	bBusy = false;
	bPaymentPending = false;
	bSkippingEntrance = false;
	bCardsStarted = false;
	SettlementNotice = FText::GetEmpty();
	EntranceHold.Reset();
	Arrivals.Reset();
	PendingResults.Reset();
	if (UWorld* CurrentWorld = GetWorld())
	{
		if (bWasCommitted)
			if (AMainMapPlayerController* OfficePC = Cast<AMainMapPlayerController>(CurrentWorld->GetFirstPlayerController())) OfficePC->GoToNormalMode();
		if (UGameInstance* GI = CurrentWorld->GetGameInstance())
			if (UMissionManagerSubsystem* MissionMgr = GI->GetSubsystem<UMissionManagerSubsystem>())
			{
				if (bWasCommitted) MissionMgr->NotifyRecruitPanelClosed();
				MissionMgr->SetRecruitmentPresentationActive(false);
			}
	}
}

void UOfficeRecruitmentFlowSubsystem::ReleaseEntrance()
{
	EntranceHold.Release();
}

void UOfficeRecruitmentFlowSubsystem::Deinitialize()
{
	FinishEntrance();
	if (UAudioComponent* ActiveSound = DoorActionSound.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	DoorActionSound.Reset();
	OnRequestFinished.Clear();
	Super::Deinitialize();
}
