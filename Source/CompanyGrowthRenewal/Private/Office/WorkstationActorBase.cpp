// Fill out your copyright notice in the Description page of Project Settings.

#include "Office/WorkstationActorBase.h"
#include "Office/WorkstationDevFxComponent.h"
#include "GameMode/OfficeGameMode.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "NavigationSystem.h"
#include "NavAreas/NavArea_Null.h"
#include "Engine/DataTable.h"
#include "Entity/Officeworker/Officeworker.h"
#include "Table/WorkstationTable.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Office/OfficeManager.h"
#include "Global/GlobalAssetCache.h"
#include "Core/CGGameInstance.h"
#include "Enum/ResourceType.h"
#include "Enum/PrimitiveShapeType.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace WorkstationActorBaseLocal
{
	// 책상·의자·장비 메시의 월드 바운드 합집합. 하이라이트 상자와 개발 연출 조각은 빼야 자기 크기를 다시 재지 않는다.
	FBox ComputeVisualMeshBounds(const AActor& Workstation, const UStaticMeshComponent* HighlightMesh)
	{
		FBox WorldBox(ForceInit);
		TInlineComponentArray<UStaticMeshComponent*> Meshes(&Workstation);
		for (const UStaticMeshComponent* MeshComponent : Meshes)
		{
			if (MeshComponent && MeshComponent != HighlightMesh && MeshComponent->GetStaticMesh()
				&& !MeshComponent->ComponentHasTag(UWorkstationDevFxComponent::FxComponentTag))
			{
				WorldBox += MeshComponent->Bounds.GetBox();
			}
		}
		return WorldBox;
	}
}

AWorkstationActorBase::AWorkstationActorBase()
{
	PrimaryActorTick.bCanEverTick = false;

	// 루트 컴포넌트
	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	// 책상 메시 (NavMesh 차단용)
	DeskMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DeskMesh"));
	DeskMesh->SetupAttachment(RootScene);
	DeskMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DeskMesh->SetCollisionObjectType(ECC_WorldStatic);
	DeskMesh->SetCollisionResponseToAllChannels(ECR_Block);
	DeskMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);  // 클릭 감지
	DeskMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore); // 배치 모드 전용 채널 (미리보기만 반응)
	DeskMesh->SetCanEverAffectNavigation(true);

	// BoxComponent 생성 (배치 시 Overlap 충돌 감지용)
	BoxComponent = CreateDefaultSubobject<UBoxComponent>(TEXT("BoxComponent"));
	BoxComponent->SetupAttachment(RootScene);
	BoxComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	BoxComponent->SetCollisionObjectType(ECC_WorldDynamic);
	BoxComponent->SetGenerateOverlapEvents(true);
	BoxComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	BoxComponent->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	// 클릭 감지 폴백 — 데스크 SM에 simple collision이 없어도 책상 바운드 박스로 클릭을 받음
	BoxComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);

	// NavBlocker — 직원 AI 가 책상/의자를 가로질러 걷지 않도록 NavMesh 에 "구멍"(통행 불가)을 내는 동적 장애물.
	// bDynamicObstacle + AreaClassOverride(NavArea_Null) → 영역 모디파이어가 박스 형상만큼 navmesh 를 통행 불가로 만든다.
	// (기본 NavArea_Obstacle 은 비용만 올릴 뿐 구멍이 아니다.) area 모디파이어는 콜리전 응답과 무관하므로
	// OverlapAll 로 두어 물리 차단을 없앤다 → 의자에 텔레포트로 앉은 직원이 밀려나지 않는다.
	NavBlocker = CreateDefaultSubobject<UBoxComponent>(TEXT("NavBlocker"));
	NavBlocker->SetupAttachment(RootScene);
	NavBlocker->SetMobility(EComponentMobility::Movable);
	NavBlocker->SetCanEverAffectNavigation(true);
	NavBlocker->bDynamicObstacle = true;
	NavBlocker->SetAreaClassOverride(UNavArea_Null::StaticClass());
	NavBlocker->SetCollisionProfileName(TEXT("OverlapAll"));
	NavBlocker->SetHiddenInGame(true);

	// 하이라이트 SMC 생성
	HighlightSMC = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HighlightMesh"));
	HighlightSMC->SetupAttachment(RootScene);
	HighlightSMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HighlightSMC->SetVisibility(false);
	HighlightSMC->SetCastShadow(false);

	DevFxComponent = CreateDefaultSubobject<UWorkstationDevFxComponent>(TEXT("DevFx"));
}

void AWorkstationActorBase::BeginPlay()
{
	Super::BeginPlay();
	InitializeWorkstation();

	// GlobalAssetCache 캐시 및 하이라이트 SMC 머티리얼 설정
	GlobalAssetCache = UCGGameInstance::GetInstance()->GetGlobalAssetCache();
	if (GlobalAssetCache && HighlightSMC)
	{
		HighlightSMC->SetStaticMesh(GlobalAssetCache->GetPrimitiveShapeMesh(EPrimitiveShapeType::Cube));
		HighlightSMC->SetMaterial(0, GlobalAssetCache->GetPlaceableMaterial());
	}
}

FVector AWorkstationActorBase::GetBubbleAnchorPosition() const
{
	// 책상 상단보다 살짝 위(앉은 직원 머리 높이 근처)에서 버블이 뜨도록 보정
	constexpr float BubbleAnchorZOffset = 110.0f;

	if (DeskMesh)
	{
		const FBoxSphereBounds WorldBounds = DeskMesh->Bounds;
		return FVector(
			WorldBounds.Origin.X,
			WorldBounds.Origin.Y,
			WorldBounds.Origin.Z + WorldBounds.BoxExtent.Z + BubbleAnchorZOffset);
	}

	return GetActorLocation() + FVector(0.0f, 0.0f, BubbleAnchorZOffset);
}

// ========== 초기화 ==========

void AWorkstationActorBase::InitializeWorkstation()
{
	if (GetWorld() && GetWorld()->GetAuthGameMode<AOfficeGameMode>())
	{
		// 의자/PC/추가 슬롯은 자식 생성자가 만든 동일 액터 컴포넌트다.
		TInlineComponentArray<UStaticMeshComponent*> WorkstationMeshes(this);
		for (UStaticMeshComponent* WorkstationMesh : WorkstationMeshes)
		{
			WorkstationMesh->SetLightingChannels(false, true, false);
		}
	}
	// 고유 ID 생성
	if (InstanceID.IsEmpty())
	{
		InstanceID = FGuid::NewGuid().ToString();
	}

	// BoxComponent 크기 재계산 — 클릭 인터랙션 볼륨(GameTraceChannel1 Block은 생성자에서 설정)
	RecalcBoxExtent();

	UE_LOG(LogTemp, Log, TEXT("[WorkstationActorBase] Initialized: %s (ID: %s)"),
		*WorkstationTypeID.ToString(), *InstanceID);
}

void AWorkstationActorBase::RecalcBoxExtent()
{
	if (!DeskMesh || !BoxComponent) return;

	// DeskMesh를 부모(RootScene) 공간으로 투영한 바운드 — CalcLocalBounds는 컴포넌트 스케일(0.16)을 무시해 박스가 ~6배 커짐. GetActorBounds는 BoxComponent까지 포함해 재귀적으로 커지므로 회피.
	FBoxSphereBounds MeshBounds = DeskMesh->CalcBounds(DeskMesh->GetRelativeTransform());
	FVector BoundExtent = MeshBounds.BoxExtent;

	// BoxComponent 크기 및 위치 설정
	BoxComponent->SetBoxExtent(BoundExtent);
	BoxComponent->SetRelativeLocation(MeshBounds.Origin);

	// Overlap 정보 즉시 업데이트 (스폰 직후 충돌 감지용)
	BoxComponent->UpdateOverlaps();

	// NavBlocker 를 책상+의자+모니터(Highlight 제외) 모든 비주얼 메시의 월드 바운드 합집합으로 맞춘다.
	// MC->Bounds 는 이미 월드 공간(실제 스케일 반영)이라 상대변환/스케일 수동계산 오차가 없다.
	if (NavBlocker)
	{
		const FBox WorldBox = WorkstationActorBaseLocal::ComputeVisualMeshBounds(*this, HighlightSMC);
		if (WorldBox.IsValid)
		{
			FVector WorldExtent = WorldBox.GetExtent();
			WorldExtent.Z = FMath::Max(WorldExtent.Z, 90.f);  // 바닥 슬랩을 확실히 관통(과하지 않게)
			const float WS = FMath::Max(NavBlocker->GetComponentScale().X, KINDA_SMALL_NUMBER);
			NavBlocker->SetBoxExtent(WorldExtent / WS);  // 부모 스케일을 상쇄 → 월드 크기 = WorldExtent
			NavBlocker->SetWorldLocation(FVector(WorldBox.GetCenter().X, WorldBox.GetCenter().Y, GetActorLocation().Z));
			RefreshNavObstacle();
		}
	}
}

void AWorkstationActorBase::RefreshNavObstacle()
{
	if (!NavBlocker) return;

	// 런타임에 resize/move 한 동적 장애물은 navmesh 에 자동 재반영되지 않는다 —
	// nav 관련성을 토글(off→on)해 강제 재등록(현재 박스 크기/위치로 다시 스탬프)시킨다.
	NavBlocker->SetCanEverAffectNavigation(false);
	NavBlocker->SetCanEverAffectNavigation(true);

	if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(GetWorld()))
	{
		NavSys->AddDirtyArea(NavBlocker->Bounds.GetBox(), ENavigationDirtyFlag::All);
	}
}

void AWorkstationActorBase::RestoreFromSaveData(const FWorkstationSaveData& SaveData)
{
	WorkstationTypeID = SaveData.WorkstationTypeID;
	SetActorTransform(SaveData.Transform);
	CurrentSetupLevel = SaveData.ComputerSetupLevel;
	UpgradeLevels = SaveData.UpgradeLevels;

	// 레벨 적용 (슬롯 메시)
	ApplySetupLevel();

	RecalculateStats();

	UE_LOG(LogTemp, Log, TEXT("[WorkstationActorBase] Restored: %s (Level: %d)"),
		*WorkstationTypeID.ToString(), static_cast<int32>(CurrentSetupLevel));
}

FWorkstationSaveData AWorkstationActorBase::GetSaveData() const
{
	FWorkstationSaveData SaveData;
	SaveData.WorkstationType = GetWorkstationType();
	SaveData.WorkstationTypeID = WorkstationTypeID;
	SaveData.Transform = GetActorTransform();
	SaveData.ComputerSetupLevel = CurrentSetupLevel;
	SaveData.UpgradeLevels = UpgradeLevels;

	return SaveData;
}

// ========== 컴퓨터 세팅 레벨 ==========

bool AWorkstationActorBase::TryUpgradeSetupLevel()
{
	if (!CanPromoteSetup()) return false;
	FComputerSetupLevelData NextLevelData;
	if (!GetNextSetupLevelData(NextLevelData))
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationActorBase] No valid next setup level from %d"),
			static_cast<int32>(CurrentSetupLevel));
		return false;
	}

	FString ValidationError;
	if (!ValidateAndLoadSetupMeshes(NextLevelData, ValidationError))
	{
		UE_LOG(LogTemp, Error, TEXT("[WorkstationActorBase] Setup Level%d rejected before payment: %s"),
			static_cast<int32>(NextLevelData.Level) + 1, *ValidationError);
		return false;
	}

	CurrentSetupLevel = NextLevelData.Level;
	for (uint8 Index = 0; Index < static_cast<uint8>(EWorkstationUpgradeType::Count); ++Index)
	{
		UpgradeLevels.Add(static_cast<EWorkstationUpgradeType>(Index), 1);
	}
	ApplySetupLevel();
	RecalculateStats();
	SaveWorkstationData();
	if (UMissionManagerSubsystem* Missions = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>() : nullptr)
	{
		Missions->NotifyWorkstationGrowthChanged(true);
	}
	UE_LOG(LogTemp, Log, TEXT("[WorkstationActorBase] Promoted setup to Level%d"),
		static_cast<int32>(CurrentSetupLevel) + 1);
	return true;
}

int32 AWorkstationActorBase::GetUpgradeLevel(EWorkstationUpgradeType Type) const
{
	return UpgradeLevels.FindRef(Type) > 0 ? UpgradeLevels.FindRef(Type) : 1;
}

int32 AWorkstationActorBase::GetUpgradeMaxLevel(EWorkstationUpgradeType Type) const
{
	UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FWorkstationUpgradeDefinition* Definition = Tables ? Tables->FindWorkstationUpgradeDefinition(Type) : nullptr;
	return Definition ? Definition->MaxLevel : 0;
}

float AWorkstationActorBase::GetComponentBonus(EWorkstationUpgradeType Type) const
{
	UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const FWorkstationUpgradeDefinition* Definition = Tables ? Tables->FindWorkstationUpgradeDefinition(Type) : nullptr;
	return Definition ? WorkstationUpgradeRules::GetCumulativeBonus(*Definition, CurrentSetupLevel, GetUpgradeLevel(Type)) : 0.0f;
}

bool AWorkstationActorBase::GetUpgradeQuote(EWorkstationUpgradeType Type, int32 RequestedCount,
	bool bMaxAffordable, FWorkstationUpgradeQuote& OutQuote) const
{
	OutQuote = FWorkstationUpgradeQuote();
	UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	const UResourceItemManager* Resources = GameInstance ? GameInstance->GetSubsystem<UResourceItemManager>() : nullptr;
	const FWorkstationUpgradeDefinition* Definition = Tables ? Tables->FindWorkstationUpgradeDefinition(Type) : nullptr;
	if (!Definition || !Resources) return false;
	return WorkstationUpgradeRules::BuildQuote(*Definition, CurrentSetupLevel, GetUpgradeLevel(Type),
		RequestedCount, bMaxAffordable, Resources->GetResourceAmount(EResourceType::Money), OutQuote);
}

bool AWorkstationActorBase::TryUpgradeComponent(EWorkstationUpgradeType Type, int32 RequestedCount,
	bool bMaxAffordable)
{
	FWorkstationUpgradeQuote Quote;
	if (!GetUpgradeQuote(Type, RequestedCount, bMaxAffordable, Quote) || !Quote.bValid
		|| Quote.Count <= 0 || Quote.TotalCost > Quote.Available)
	{
		return false;
	}
	UGameInstance* GameInstance = GetGameInstance();
	UResourceItemManager* Resources = GameInstance ? GameInstance->GetSubsystem<UResourceItemManager>() : nullptr;
	if (!Resources) return false;
	int64 Withdrawn = 0;
	if (!Resources->ExtractResource(EResourceType::Money, Quote.TotalCost, Withdrawn, false)
		|| Withdrawn != Quote.TotalCost)
	{
		return false;
	}
	UpgradeLevels.Add(Type, GetUpgradeLevel(Type) + Quote.Count);
	RecalculateStats();
	SaveWorkstationData();
	if (UMissionManagerSubsystem* Missions = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMissionManagerSubsystem>() : nullptr)
	{
		Missions->NotifyWorkstationGrowthChanged(false, Quote.Count);
	}
	return true;
}

bool AWorkstationActorBase::CanPromoteSetup() const
{
	if (IsMaxLevel()) return false;
	UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!Tables) return false;
	for (uint8 Index = 0; Index < static_cast<uint8>(EWorkstationUpgradeType::Count); ++Index)
	{
		const EWorkstationUpgradeType Type = static_cast<EWorkstationUpgradeType>(Index);
		const FWorkstationUpgradeDefinition* Definition = Tables->FindWorkstationUpgradeDefinition(Type);
		if (!Definition || GetUpgradeLevel(Type) != Definition->MaxLevel) return false;
	}
	return true;
}

bool AWorkstationActorBase::GetCurrentSetupLevelData(FComputerSetupLevelData& OutData) const
{
	const FComputerSetupLevelData* LevelData = FindSetupLevelData(CurrentSetupLevel);
	if (!LevelData)
	{
		return false;
	}

	OutData = *LevelData;
	return true;
}

bool AWorkstationActorBase::GetNextSetupLevelData(FComputerSetupLevelData& OutData) const
{
	EComputerSetupLevel NextLevel = CurrentSetupLevel;
	if (!TryGetNextComputerSetupLevel(CurrentSetupLevel, NextLevel))
	{
		return false;
	}

	const FComputerSetupLevelData* LevelData = FindSetupLevelData(NextLevel);
	if (!LevelData || LevelData->Level != NextLevel)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationActorBase] Missing or mismatched setup row for Level%d"),
			static_cast<int32>(NextLevel) + 1);
		return false;
	}

	OutData = *LevelData;
	return true;
}

bool AWorkstationActorBase::IsMaxLevel() const
{
	return IsMaxComputerSetupLevel(CurrentSetupLevel);
}

bool AWorkstationActorBase::GetMaxVariantData(FComputerSetupLevelData& OutData) const
{
	EComputerSetupLevel Other = CurrentSetupLevel;
	if (!TryGetMaxVariantCounterpart(CurrentSetupLevel, Other))
	{
		return false;
	}

	const FComputerSetupLevelData* LevelData = FindSetupLevelData(Other);
	if (!LevelData || LevelData->Level != Other)
	{
		return false;
	}

	OutData = *LevelData;
	return true;
}

bool AWorkstationActorBase::CanSwapMaxVariant() const
{
	FComputerSetupLevelData Unused;
	return GetMaxVariantData(Unused);
}

bool AWorkstationActorBase::TrySwapMaxVariant()
{
	EComputerSetupLevel Other = CurrentSetupLevel;
	if (!TryGetMaxVariantCounterpart(CurrentSetupLevel, Other))
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationActorBase] Setup Level%d has no appearance variant"),
			GetComputerSetupLevelNumber(CurrentSetupLevel));
		return false;
	}

	const FComputerSetupLevelData* OtherData = FindSetupLevelData(Other);
	if (!OtherData || OtherData->Level != Other)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationActorBase] Missing or mismatched variant row for the max level"));
		return false;
	}

	FString ValidationError;
	if (!ValidateAndLoadSetupMeshes(*OtherData, ValidationError))
	{
		UE_LOG(LogTemp, Error, TEXT("[WorkstationActorBase] Variant rejected: %s"), *ValidationError);
		return false;
	}

	CurrentSetupLevel = Other;
	ApplySetupLevel();
	RecalculateStats();
	SaveWorkstationData();

	UE_LOG(LogTemp, Log, TEXT("[WorkstationActorBase] Swapped max-level appearance"));
	return true;
}

// ========== 슬롯 메시 ==========

void AWorkstationActorBase::SetSlotMesh(EWorkstationSlot Slot, UStaticMesh* NewMesh)
{
	if (UStaticMeshComponent* MeshComp = GetMeshComponentForSlot(Slot))
	{
		MeshComp->SetStaticMesh(NewMesh);
	}
}

void AWorkstationActorBase::SetSlotVisibility(EWorkstationSlot Slot, bool bVisible)
{
	if (UStaticMeshComponent* MeshComp = GetMeshComponentForSlot(Slot))
	{
		MeshComp->SetVisibility(bVisible);
	}
}

UStaticMeshComponent* AWorkstationActorBase::GetMeshComponentForSlot(EWorkstationSlot Slot) const
{
	// 베이스 클래스에서는 nullptr 반환 - 자식에서 오버라이드
	return nullptr;
}

// ========== 스탯 계산 ==========

void AWorkstationActorBase::RecalculateStats()
{
	WorkSpeedBonusRate = 0.0f;

	if (const FComputerSetupLevelData* LevelData = FindSetupLevelData(CurrentSetupLevel))
	{
		WorkSpeedBonusRate = LevelData->WorkSpeedBonusRate
			+ GetComponentBonus(EWorkstationUpgradeType::Processing);
	}

	UE_LOG(LogTemp, Verbose, TEXT("[WorkstationActorBase] Work speed +%.1f%%"),
		WorkSpeedBonusRate * 100.0f);
}

const FComputerSetupLevelData* AWorkstationActorBase::FindSetupLevelData(EComputerSetupLevel Level) const
{
	UGameInstance* GameInstance = GetGameInstance();
	const UTableManagerSubsystem* TableManager = GameInstance
		? GameInstance->GetSubsystem<UTableManagerSubsystem>()
		: nullptr;
	if (!TableManager)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WorkstationActorBase] Table manager is unavailable"));
		return nullptr;
	}

	return TableManager->FindWorkstationSetupLevelData(Level);
}

bool AWorkstationActorBase::ValidateAndLoadSetupMeshes(
	const FComputerSetupLevelData& LevelData,
	FString& OutError) const
{
	if (!LevelData.IsValidConfiguration(&OutError))
	{
		return false;
	}

	auto LoadRequired = [&OutError](
		const TSoftObjectPtr<UStaticMesh>& MeshReference,
		bool bRequired,
		const TCHAR* EquipmentName)
	{
		if (!bRequired)
		{
			return true;
		}
		if (MeshReference.LoadSynchronous())
		{
			return true;
		}

		OutError = FString::Printf(TEXT("Failed to load %s mesh: %s"),
			EquipmentName, *MeshReference.ToSoftObjectPath().ToString());
		return false;
	};

	return LoadRequired(LevelData.LaptopMesh, LevelData.LaptopPlacement != ELaptopPlacement::None, TEXT("laptop"))
		&& LoadRequired(LevelData.PrimaryMonitorMesh, LevelData.PrimaryMonitorType != EPrimaryMonitorType::None, TEXT("primary monitor"))
		&& LoadRequired(LevelData.VerticalMonitorMesh,
			LevelData.SecondMonitorType == ESecondMonitorType::Vertical, TEXT("vertical monitor"))
		&& LoadRequired(LevelData.DualMonitorMesh,
			LevelData.SecondMonitorType == ESecondMonitorType::Curved, TEXT("curved twin monitor"))
		&& LoadRequired(LevelData.KeyboardMesh, LevelData.bKeyboardActive, TEXT("keyboard"))
		&& LoadRequired(LevelData.MouseMesh, LevelData.bMouseActive, TEXT("mouse"))
		&& LoadRequired(LevelData.ComputerMesh, LevelData.bComputerActive, TEXT("computer"));
}

bool AWorkstationActorBase::AttachToSocket(USceneComponent* Component, FName SocketName)
{
	if (!Component || !DeskMesh)
	{
		return false;
	}

	if (!DeskMesh->DoesSocketExist(SocketName))
	{
		UE_LOG(LogTemp, Verbose, TEXT("[WorkstationActorBase] Socket %s not found, keeping default position"), *SocketName.ToString());
		return false;
	}

	// 소켓에 부착
	Component->AttachToComponent(DeskMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);

	UE_LOG(LogTemp, Verbose, TEXT("[WorkstationActorBase] Attached %s to socket %s"), *Component->GetName(), *SocketName.ToString());

	return true;
}

void AWorkstationActorBase::SaveWorkstationData()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UCGGameInstance* GI = Cast<UCGGameInstance>(World->GetGameInstance());
	if (!GI) return;

	USaveLoadManager* SaveLoadMgr = GI->GetSubsystem<USaveLoadManager>();
	if (UOfficeManager* OfficeManager = World->GetSubsystem<UOfficeManager>())
	{
		USaveGame_GameData* CurrentSave = SaveLoadMgr ? SaveLoadMgr->GetCurrentSaveData() : nullptr;
		FOfficeSaveData* OfficeData = CurrentSave && GI->GetCurrentManagedBuildingIndex() >= 0
			? CurrentSave->GameData.OfficeDataMap.Find(GI->GetCurrentManagedBuildingIndex()) : nullptr;
		if (OfficeData)
		{
			OfficeManager->FillOfficeSaveData(*OfficeData);
			if (UProjectOperationManager* Operations = GI->GetSubsystem<UProjectOperationManager>())
			{
				Operations->InvalidateStatBonusCache(GI->GetCurrentManagedBuildingIndex());
			}
		}
	}

	if (SaveLoadMgr)
	{
		SaveLoadMgr->RequestDeferredSave();
	}
}

void AWorkstationActorBase::SetHighlight(bool bEnabled)
{
	if (!HighlightSMC)
	{
		return;
	}

	if (bEnabled)
	{
		// 액터 바운드(GetActorBounds)는 숨겨 둔 하이라이트 상자·NavBlocker 까지 합쳐 켤 때마다 상자가 커진다 — 비주얼 메시만 잰다
		const FBox VisualBounds = WorkstationActorBaseLocal::ComputeVisualMeshBounds(*this, HighlightSMC);
		if (!VisualBounds.IsValid)
		{
			HighlightSMC->SetVisibility(false);
			return;
		}
		const FVector BoundOrigin = VisualBounds.GetCenter();
		const FVector BoundExtent = VisualBounds.GetExtent();

		// 위치: 바운드 중심 (살짝 위로)
		HighlightSMC->SetWorldLocation(FVector(BoundOrigin.X, BoundOrigin.Y, BoundOrigin.Z + 1.0f));
		// 월드 축 정렬 바운드를 그대로 덮도록 축을 월드에 맞춘다 — 책상을 90도 돌려도 가로·세로가 뒤바뀌지 않는다
		HighlightSMC->SetWorldRotation(FRotator::ZeroRotator);

		// 크기: 바운드에 맞게 (1.05배로 살짝 크게)
		HighlightSMC->SetWorldScale3D((BoundExtent / 50.0f) * 1.05f);

		// MPC 파라미터 설정 (A=1.0이면 초록색)
		if (GlobalAssetCache)
		{
			UMaterialParameterCollection* CropoutMPC = GlobalAssetCache->GetCropoutMPC();
			if (CropoutMPC)
			{
				UMaterialParameterCollectionInstance* MPCInst = GetWorld()->GetParameterCollectionInstance(CropoutMPC);
				if (MPCInst)
				{
					FLinearColor TargetColor = FLinearColor(BoundOrigin);
					TargetColor.A = 1.0f;  // 초록색
					MPCInst->SetVectorParameterValue("Target Position", TargetColor);
				}
			}
		}

		HighlightSMC->SetVisibility(true);
	}
	else
	{
		HighlightSMC->SetVisibility(false);
	}
}
