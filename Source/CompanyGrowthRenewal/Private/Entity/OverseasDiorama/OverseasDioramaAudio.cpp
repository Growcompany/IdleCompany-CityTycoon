#include "Entity/OverseasDiorama/OverseasDioramaStage.h"

#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Sound/SoundBase.h"
#include "Table/SoundTable.h"

namespace
{
	const FName FactoryWorkID(TEXT("Diorama_FactoryAssembly"));
	const FName MineDrillID(TEXT("Diorama_MineDrill"));
	const FName OilPumpID(TEXT("Diorama_OilPump"));
	constexpr float DioramaMix = 0.5f;
	constexpr float AudioFadeSeconds = 0.18f;
}

void AOverseasDioramaStage::RefreshProductionAudio()
{
	UGameInstance* GameInstance = GetGameInstance();
	USoundManagerSubsystem* SoundManager = GameInstance ? GameInstance->GetSubsystem<USoundManagerSubsystem>() : nullptr;
	if (!bLive || bBuiltMiniature || !bHasBuild || !SoundManager)
	{
		StopProductionAudio();
		return;
	}

	SoundManager->OnVolumeChanged.AddUniqueDynamic(this, &AOverseasDioramaStage::HandleAudioVolumeChanged);

	bool bFactoryRunning = false;
	if (FocusedModule == EDioramaModule::Factory && BuiltSpec.Factory.bPresent)
	{
		for (EDioramaSlotState State : BuiltSpec.Factory.Slots)
		{
			bFactoryRunning |= State == EDioramaSlotState::Running;
		}
	}

	bool bMineRunning = false;
	bool bOilRunning = false;
	if (FocusedModule == EDioramaModule::Mine && BuiltSpec.Mine.bPresent)
	{
		for (const FDioramaMineUnit& Unit : BuiltSpec.Mine.Units)
		{
			if (Unit.State == EDioramaSlotState::Running)
			{
				if (OverseasDiorama::MineKindFor(Unit.Resource) == EDioramaMineKind::Pump)
				{
					bOilRunning = true;
				}
				else
				{
					bMineRunning = true;
				}
			}
		}
	}

	// 시설 라인이 여러 개여도 같은 종류의 작업 루프는 하나만 유지한다.
	SyncProductionLoop(FactoryWorkAudio, FactoryWorkID, bFactoryRunning);
	SyncProductionLoop(MineDrillAudio, MineDrillID, bMineRunning);
	SyncProductionLoop(OilPumpAudio, OilPumpID, bOilRunning);
}

void AOverseasDioramaStage::SyncProductionLoop(TObjectPtr<UAudioComponent>& Audio, FName SoundID, bool bShouldPlay)
{
	if (!bShouldPlay)
	{
		if (IsValid(Audio))
		{
			Audio->FadeOut(AudioFadeSeconds, 0.f);
			Audio = nullptr;
		}
		return;
	}

	UGameInstance* GameInstance = GetGameInstance();
	USoundManagerSubsystem* SoundManager = GameInstance ? GameInstance->GetSubsystem<USoundManagerSubsystem>() : nullptr;
	if (!SoundManager)
	{
		return;
	}
	bool bFound = false;
	const FGameSFXTable SoundData = SoundManager->GetGameSFXData(SoundID, bFound);
	if (!bFound || SoundData.Sound.IsNull())
	{
		UE_LOG(LogTemp, Warning, TEXT("[OverseasDiorama] GameSFX row or sound missing: %s"), *SoundID.ToString());
		return;
	}
	const float Volume = SoundManager->GetFinalVolume(ESoundCategory::SFX, SoundData.VolumeMultiplier * DioramaMix);
	const float Pitch = SoundData.PitchMultiplier * FMath::Lerp(1.f, 1.08f,
		FMath::Clamp(ProductionSpeedMultiplier - 1.f, 0.f, 1.f));
	if (IsValid(Audio) && Audio->IsPlaying())
	{
		Audio->SetVolumeMultiplier(Volume);
		Audio->SetPitchMultiplier(Pitch);
		return;
	}
	USoundBase* Sound = SoundData.Sound.LoadSynchronous();
	if (!Sound)
	{
		UE_LOG(LogTemp, Warning, TEXT("[OverseasDiorama] Sound cannot load: %s"), *SoundID.ToString());
		return;
	}
	if (IsValid(Audio))
	{
		Audio->Stop();
		Audio = nullptr;
	}
	// 디오라마 무대는 플레이어에게서 멀리 떨어져 RT로만 보이므로 2D로 재생한다.
	Audio = UGameplayStatics::CreateSound2D(GetWorld(), Sound, Volume, Pitch, 0.f, nullptr, false, true);
	if (IsValid(Audio))
	{
		Audio->FadeIn(AudioFadeSeconds, 1.f);
	}
}

void AOverseasDioramaStage::StopProductionAudio()
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (USoundManagerSubsystem* SoundManager = GameInstance->GetSubsystem<USoundManagerSubsystem>())
		{
			SoundManager->OnVolumeChanged.RemoveDynamic(this, &AOverseasDioramaStage::HandleAudioVolumeChanged);
		}
	}
	for (TObjectPtr<UAudioComponent>* Audio : { &FactoryWorkAudio, &MineDrillAudio, &OilPumpAudio })
	{
		if (IsValid(*Audio))
		{
			(*Audio)->FadeOut(AudioFadeSeconds, 0.f);
			*Audio = nullptr;
		}
	}
}

void AOverseasDioramaStage::HandleAudioVolumeChanged(ESoundCategory Category, float)
{
	if (Category == ESoundCategory::Master || Category == ESoundCategory::SFX)
	{
		RefreshProductionAudio();
	}
}
