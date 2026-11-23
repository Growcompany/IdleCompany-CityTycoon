#include "Entity/Factory/FactoryLaborerViewComponent.h"

#include "Components/MeshComponent.h"
#include "ConvexVolume.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Entity/Factory/BrickFactory.h"
#include "GameFramework/PlayerController.h"
#include "SceneView.h"

namespace
{
	// 잡부 파츠·보행 흔들림이 부지 경계를 살짝 넘어도 화면 가장자리에서 멈춰 보이지 않게 둘레를 넓힌다.
	constexpr double LaborerViewMarginCm = 300.0;
	// 문턱 높이에서 잡부 머리 위까지. 공장 본체 높이와 합쳐 세로 범위를 정한다.
	constexpr double LaborerHeadroomCm = 400.0;
}

UFactoryLaborerViewComponent::UFactoryLaborerViewComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	// 카메라 관리자 갱신(TG_PostPhysics 뒤) 이후라 이번 프레임에 그려질 시점으로 판정한다.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UFactoryLaborerViewComponent::SetMonitoring(bool bEnable)
{
	if (!bEnable && !bOnScreen)
	{
		bOnScreen = true;
		OnViewChanged.Broadcast(true);
	}
	SetComponentTickEnabled(bEnable);
}

void UFactoryLaborerViewComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const ABrickFactory* Factory = Cast<ABrickFactory>(GetOwner());
	// 재배치 중에는 잡부가 숨고 멈춰 있다. 끝나면 경로를 다시 잡으며 자리를 맞춘다.
	if (!Factory || Factory->IsRelocating())
	{
		return;
	}

	bool bNowOnScreen = true;
	if (!TryEvaluateOnScreen(*Factory, bNowOnScreen))
	{
		bNowOnScreen = true;
	}
	if (bNowOnScreen == bOnScreen)
	{
		return;
	}
	bOnScreen = bNowOnScreen;
	OnViewChanged.Broadcast(bOnScreen);
}

bool UFactoryLaborerViewComponent::TryEvaluateOnScreen(const ABrickFactory& Factory, bool& bOutOnScreen)
{
	const UWorld* World = GetWorld();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const ULocalPlayer* LocalPlayer = Controller && Controller->IsLocalController()
		? Controller->GetLocalPlayer() : nullptr;
	if (!LocalPlayer || !LocalPlayer->ViewportClient || !LocalPlayer->ViewportClient->Viewport)
	{
		return false;
	}
	FSceneViewProjectionData Projection;
	if (!LocalPlayer->GetProjectionData(LocalPlayer->ViewportClient->Viewport, Projection))
	{
		return false;
	}

	const FTransform& OwnerTransform = Factory.GetActorTransform();
	if (!bFootprintCached || !OwnerTransform.Equals(FootprintSourceTransform))
	{
		FootprintSourceTransform = OwnerTransform;
		FootprintCenter = Factory.GetPlacementFootprintCenter();
		FootprintHalfExtent = Factory.GetPlacementFootprintHalfExtent(true);
		bFootprintCached = true;
	}

	// 잡부 경로는 부지 사각형 안으로 제한된다. 문은 본체에 붙어 있으므로 세로는 본체 범위와 잡부 키를 함께 덮는다.
	double MinZ = FootprintCenter.Z;
	double MaxZ = FootprintCenter.Z + LaborerHeadroomCm;
	if (const UPrimitiveComponent* Body = Factory.GetMainMeshComponent())
	{
		const FBox BodyBox = Body->Bounds.GetBox();
		MinZ = FMath::Min(MinZ, BodyBox.Min.Z);
		MaxZ = FMath::Max(MaxZ, BodyBox.Max.Z);
	}
	const FVector Extent(
		FootprintHalfExtent.X + LaborerViewMarginCm,
		FootprintHalfExtent.Y + LaborerViewMarginCm,
		(MaxZ - MinZ) * 0.5 + LaborerViewMarginCm);
	const FVector Center(FootprintCenter.X, FootprintCenter.Y, (MinZ + MaxZ) * 0.5);

	FConvexVolume ViewFrustum;
	GetViewFrustumBounds(ViewFrustum, Projection.ComputeViewProjectionMatrix(), true);
	bOutOnScreen = ViewFrustum.IntersectBox(Center, Extent);
	return true;
}
