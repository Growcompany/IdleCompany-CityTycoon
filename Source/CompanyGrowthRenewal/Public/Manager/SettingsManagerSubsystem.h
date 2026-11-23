// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/GameSettings.h"
#include "SettingsManagerSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnReduceMotionChanged, bool);

/**
 * 게임 설정 매니저 (그래픽 품질/FPS/연출 감소/상자 직접 열기)
 * 저장은 오디오 설정과 동일하게 GameSlot(FGameSaveData.GameSettings) 경유 — 저장 경로 단일화.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USettingsManagerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 스냅샷 수집 진입점 — 세이브 슬롯이 아직 없어도 설정이 실려 나간다(SaveLoadManager 가 부른다).
	void CollectSaveData(struct FGameSaveData& OutData) const;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void SetQualityPreset(EGraphicsQualityPreset Preset);

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void SetFrameRateLimit(int32 NewLimit);

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void SetReduceMotion(bool bReduce);

	void SetHandOpenBox(bool bOn);
	void SetCityMinimapFolded(bool bFolded);

	UFUNCTION(BlueprintPure, Category = "Settings")
	EGraphicsQualityPreset GetQualityPreset() const { return Settings.QualityPreset; }

	UFUNCTION(BlueprintPure, Category = "Settings")
	int32 GetFrameRateLimit() const { return Settings.FrameRateLimit; }

	// 이 기기에서 고를 수 있는 프레임 제한(오름차순). 모바일은 화면 박자로 맞출 수 있는 값만 담는다.
	TArray<int32> GetSupportedFrameRates() const;
	// 저장값을 지원 목록 안으로 내린, 실제로 적용되는 프레임 제한.
	int32 GetEffectiveFrameRate() const;

	UFUNCTION(BlueprintPure, Category = "Settings")
	bool IsReduceMotionEnabled() const { return Settings.bReduceMotion; }

	bool IsHandOpenBox() const { return Settings.bHandOpenBox; }
	bool IsCityMinimapFolded() const { return Settings.bCityMinimapFolded; }

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void SaveSettings();

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void LoadSettings();

	// 셰이크/juice 게이트용 축약 — 월드 컨텍스트만으로 조회
	static bool IsReduceMotion(const UObject* WorldContextObject);

	FOnReduceMotionChanged OnReduceMotionChanged;

private:
	void ApplyGraphicsSettings();
	// 디스크 쓰기 없이 세이브 캐시만 갱신 — 백그라운드/디바운스 저장이 최신값을 집어가게
	void PushToSaveCache();

	UPROPERTY()
	FGameSettings Settings;
};
