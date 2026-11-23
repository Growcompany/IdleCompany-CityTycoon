// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Scalability.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/PlatformFramePacer.h"
#include "Utils/FWidgetAnimationUtils.h"

void USettingsManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency(USaveLoadManager::StaticClass());
	LoadSettings();
}

void USettingsManagerSubsystem::SetQualityPreset(EGraphicsQualityPreset Preset)
{
	Settings.QualityPreset = Preset;
	ApplyGraphicsSettings();
	PushToSaveCache();
}

void USettingsManagerSubsystem::SetFrameRateLimit(int32 NewLimit)
{
	Settings.FrameRateLimit = FMath::Clamp(NewLimit, 30, 120);
	ApplyGraphicsSettings();
	PushToSaveCache();
}

void USettingsManagerSubsystem::SetReduceMotion(bool bReduce)
{
	if (Settings.bReduceMotion == bReduce)
	{
		return;
	}
	Settings.bReduceMotion = bReduce;
	FMotionGate::SetReduced(bReduce);
	OnReduceMotionChanged.Broadcast(bReduce);
	PushToSaveCache();
}

void USettingsManagerSubsystem::SetHandOpenBox(bool bOn)
{
	if (Settings.bHandOpenBox == bOn)
	{
		return;
	}
	Settings.bHandOpenBox = bOn;
	PushToSaveCache();
}

void USettingsManagerSubsystem::SetCityMinimapFolded(bool bFolded)
{
	if (Settings.bCityMinimapFolded == bFolded) return;
	Settings.bCityMinimapFolded = bFolded;
	PushToSaveCache();
}

void USettingsManagerSubsystem::PushToSaveCache()
{
	if (USaveLoadManager* SaveLoadManager = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		if (USaveGame_GameData* SaveData = SaveLoadManager->GetCurrentSaveData())
		{
			SaveData->GameData.GameSettings = Settings;
		}
	}
}

void USettingsManagerSubsystem::CollectSaveData(FGameSaveData& OutData) const
{
	// 캐시에 밀어넣는 것만으로는 첫 실행(슬롯 없음 → GetCurrentSaveData()==nullptr)에서 설정이 통째로 유실된다.
	// 스냅샷이 항상 여기서 받아가므로 캐시 존재 여부와 무관해진다.
	OutData.GameSettings = Settings;
}

void USettingsManagerSubsystem::SaveSettings()
{
	PushToSaveCache();
	// 스냅샷은 CollectSaveData 로 설정을 실어 가므로 세이브 슬롯이 아직 없는 첫 실행에서도 저장해야 한다
	if (USaveLoadManager* SaveLoadManager = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		SaveLoadManager->SaveGameData();
	}
}

void USettingsManagerSubsystem::LoadSettings()
{
	if (USaveLoadManager* SaveLoadManager = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		if (USaveGame_GameData* SaveData = SaveLoadManager->GetCurrentSaveData())
		{
			Settings = SaveData->GameData.GameSettings;
			// 세이브 경계에서도 불변식 방어 — setter와 동일 클램프
			Settings.FrameRateLimit = FMath::Clamp(Settings.FrameRateLimit, 30, 120);
		}
	}
	FMotionGate::SetReduced(Settings.bReduceMotion);
	ApplyGraphicsSettings();
}

bool USettingsManagerSubsystem::IsReduceMotion(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return false;
	}
	const UWorld* CurrentWorld = WorldContextObject->GetWorld();
	if (!CurrentWorld)
	{
		return false;
	}
	const UGameInstance* GI = CurrentWorld->GetGameInstance();
	if (!GI)
	{
		return false;
	}
	const USettingsManagerSubsystem* Mgr = GI->GetSubsystem<USettingsManagerSubsystem>();
	return Mgr && Mgr->IsReduceMotionEnabled();
}

void USettingsManagerSubsystem::ApplyGraphicsSettings()
{
	// Low=0/Medium=1/High=2 → 엔진 Scalability 단일 레벨 (sg.* 일괄)
	Scalability::FQualityLevels Levels;
	Levels.SetFromSingleQualityLevel(static_cast<int32>(Settings.QualityPreset));
	Scalability::SetQualityLevels(Levels);

	if (GEngine)
	{
#if PLATFORM_ANDROID
		// 모바일은 화면 박자 하나로만 제한한다 — t.MaxFPS(게임 스레드 대기)를 겹치면 두 박자가 엇갈려 장면을 놓친다.
		GEngine->Exec(nullptr, TEXT("t.MaxFPS 0"));
		FPlatformRHIFramePacer::SetFramePace(GetEffectiveFrameRate());
#else
		// 콘솔 우선순위로 세팅 — 디바이스 프로파일의 t.MaxFPS를 확실히 이김
		GEngine->Exec(nullptr, *FString::Printf(TEXT("t.MaxFPS %d"), Settings.FrameRateLimit));
#endif
	}

	UE_LOG(LogTemp, Log, TEXT("[Settings] Quality=%d MaxFPS=%d (applied %d) ReduceMotion=%d"),
		static_cast<int32>(Settings.QualityPreset), Settings.FrameRateLimit, GetEffectiveFrameRate(), Settings.bReduceMotion ? 1 : 0);
}

TArray<int32> USettingsManagerSubsystem::GetSupportedFrameRates() const
{
#if PLATFORM_ANDROID
	// 안드로이드 화면 박자의 상한은 60 이다(엔진 기준 주사율). 기기가 박자를 못 맞추는 값은 뺀다.
	TArray<int32> Rates;
	for (const int32 Rate : { 30, 60 })
	{
		if (FPlatformRHIFramePacer::SupportsFramePace(Rate))
		{
			Rates.Add(Rate);
		}
	}
	return Rates.IsEmpty() ? TArray<int32>{ 60 } : Rates;
#else
	return { 30, 60, 120 };
#endif
}

int32 USettingsManagerSubsystem::GetEffectiveFrameRate() const
{
	const TArray<int32> Rates = GetSupportedFrameRates();
	int32 Effective = Rates[0];
	for (const int32 Rate : Rates)
	{
		if (Rate <= Settings.FrameRateLimit)
		{
			Effective = Rate;
		}
	}
	return Effective;
}
