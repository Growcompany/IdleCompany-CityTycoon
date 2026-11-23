#include "Entity/Ambient/CitySmallPropCullSubsystem.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"

DEFINE_LOG_CATEGORY_STATIC(LogSmallPropCull, Log, All);

static TAutoConsoleVariable<float> CVarCitySmallPropCullDistance(
	TEXT("cg.City.SmallPropCullDistance"), 15000.f,
	TEXT("도시 작은 소품을 숨기는 카메라 거리(cm). 카메라 거리 약 110m 이하 확대에선 전부 보이고 최대 축소에선 전부 숨는다. 0 = 끔. 맵을 다시 열 때 적용."));

UCitySmallPropCullSubsystem::UCitySmallPropCullSubsystem()
{
	PropFolders = {
		TEXT("/Game/City_Pack/Meshes"),
		TEXT("/Game/City_Pack/Meshes/Vehicles"),
		TEXT("/Game/City_Pack/Meshes/Foliage"),
		TEXT("/Game/RPGTinyFantasyForest/Mesh/Rock"),
	};
	// 가로등은 야간 발광이 메시에 붙고, 공원 담장은 축소해도 구역 윤곽으로 읽힌다.
	ExcludedMeshNames = {
		TEXT("SM_Street_Lamp"),
		TEXT("SM_Street_Lamp_Large"),
		TEXT("SM_Park_Light"),
		TEXT("SM_Park_Wall"),
		TEXT("SM_Park_Wall_Column"),
	};
}

bool UCitySmallPropCullSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* OuterWorld = Cast<UWorld>(Outer);
	return OuterWorld && OuterWorld->IsGameWorld();
}

void UCitySmallPropCullSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	bActive = CVarCitySmallPropCullDistance.GetValueOnGameThread() > 0.f
		&& InWorld.GetMapName().Contains(TEXT("MainMap"));
	if (!bActive)
	{
		return;
	}
	for (ULevel* Level : InWorld.GetLevels())
	{
		ApplyToLevel(Level);
	}
	// WP 셀은 이 뒤에 붙는다.
	FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UCitySmallPropCullSubsystem::HandleLevelAdded);

	int32 Total = 0;
	TArray<FString> Summary;
	for (const TPair<FName, int32>& Pair : AppliedCounts)
	{
		Total += Pair.Value;
		Summary.Add(FString::Printf(TEXT("%s x%d"), *Pair.Key.ToString(), Pair.Value));
	}
	Summary.Sort();
	UE_LOG(LogSmallPropCull, Log, TEXT("[SmallPropCull] %d components at %.0fcm: %s"),
		Total, CVarCitySmallPropCullDistance.GetValueOnGameThread(), *FString::Join(Summary, TEXT(", ")));
}

void UCitySmallPropCullSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	AppliedCounts.Reset();
	bActive = false;
	Super::Deinitialize();
}

void UCitySmallPropCullSubsystem::ApplyToComponent(UStaticMeshComponent* Component)
{
	UWorld* ComponentWorld = Component ? Component->GetWorld() : nullptr;
	UCitySmallPropCullSubsystem* SmallProps = ComponentWorld ? ComponentWorld->GetSubsystem<UCitySmallPropCullSubsystem>() : nullptr;
	if (SmallProps && SmallProps->bActive)
	{
		SmallProps->Apply(Component);
	}
}

bool UCitySmallPropCullSubsystem::IsSmallProp(const UStaticMesh* Mesh) const
{
	if (!Mesh || ExcludedMeshNames.Contains(Mesh->GetFName()) || Mesh->GetBounds().SphereRadius > MaxPropRadiusCm)
	{
		return false;
	}
	return PropFolders.Contains(FPackageName::GetLongPackagePath(Mesh->GetOutermost()->GetName()));
}

void UCitySmallPropCullSubsystem::HandleLevelAdded(ULevel* AddedLevel, UWorld* LevelWorld)
{
	if (LevelWorld == GetWorld())
	{
		ApplyToLevel(AddedLevel);
	}
}

void UCitySmallPropCullSubsystem::ApplyToLevel(ULevel* Level)
{
	if (!IsValid(Level))
	{
		return;
	}
	for (AActor* LevelActor : Level->Actors)
	{
		// 레벨에 놓인 환경 메시(정적 메시 액터·병합 홀더)만 — 게임 액터의 메시는 각자 규칙을 따른다.
		if (!IsValid(LevelActor) || !(LevelActor->GetClass() == AActor::StaticClass() || LevelActor->IsA<AStaticMeshActor>()))
		{
			continue;
		}
		TInlineComponentArray<UStaticMeshComponent*> MeshComponents(LevelActor);
		for (UStaticMeshComponent* MeshComponent : MeshComponents)
		{
			Apply(MeshComponent);
		}
	}
}

void UCitySmallPropCullSubsystem::Apply(UStaticMeshComponent* Component)
{
	const float Distance = CVarCitySmallPropCullDistance.GetValueOnGameThread();
	if (Distance <= 0.f || !IsValid(Component) || !IsSmallProp(Component->GetStaticMesh()))
	{
		return;
	}
	if (UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(Component))
	{
		// 이미 저작된 컷(빈 부지 꾸미기 등)은 그대로 둔다.
		if (Instances->InstanceEndCullDistance > 0)
		{
			return;
		}
		Instances->SetCullDistances(0, FMath::RoundToInt(Distance));
	}
	else
	{
		if (Component->LDMaxDrawDistance > 0.f)
		{
			return;
		}
		Component->SetCullDistance(Distance);
	}
	++AppliedCounts.FindOrAdd(Component->GetStaticMesh()->GetFName());
}
