#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CitySmallPropCullSubsystem.generated.h"

class ULevel;
class UStaticMesh;
class UStaticMeshComponent;

// 도시를 축소하면 작은 소품을 거리로 숨긴다. 이 카메라는 축소하면 화면 전체가 함께 멀어지므로 거리 컷이 곧 축소 단계 컷이다.
// 거리 컷은 프록시를 다시 만들지 않아 경계를 넘을 때 끊김이 없다.
UCLASS(Config = Game)
class COMPANYGROWTHRENEWAL_API UCitySmallPropCullSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UCitySmallPropCullSubsystem();

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// 실행 중에 소품 메시 컴포넌트를 만드는 곳이 등록 직후 부른다.
	static void ApplyToComponent(UStaticMeshComponent* Component);

	bool IsSmallProp(const UStaticMesh* Mesh) const;

	// 메시 패키지가 이 폴더 바로 아래에 있어야 소품으로 본다(하위 폴더의 도로·건물 조각은 제외).
	UPROPERTY(Config)
	TArray<FString> PropFolders;

	UPROPERTY(Config)
	TArray<FName> ExcludedMeshNames;

	UPROPERTY(Config)
	float MaxPropRadiusCm = 400.f;

private:
	void HandleLevelAdded(ULevel* AddedLevel, UWorld* LevelWorld);
	void ApplyToLevel(ULevel* Level);
	void Apply(UStaticMeshComponent* Component);

	bool bActive = false;
	TMap<FName, int32> AppliedCounts;
};
