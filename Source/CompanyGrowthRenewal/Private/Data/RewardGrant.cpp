#include "Data/RewardGrant.h"

#include "Data/CloudEconomyData.h"
#include "Global/CGDevSettings.h"
#include "Manager/CloudEconomySubsystem.h"

namespace
{
	void RewardGrantOnDevice(UGameInstance* GI, const TArray<FMissionReward>& Rewards, bool bSkipServerShare)
	{
		UResourceItemManager* ResMgr = GI->GetSubsystem<UResourceItemManager>();
		UItemInventoryManager* ItemMgr = GI->GetSubsystem<UItemInventoryManager>();
		for (const FMissionReward& R : Rewards)
		{
			const bool bServerResource = FCloudEconomyData::IsServerTrackedResource(R.ResourceType);
			if (ResMgr && R.ResourceType != EResourceType::None && R.Amount > 0 && !(bSkipServerShare && bServerResource))
			{
				ResMgr->StoreResource(R.ResourceType, R.Amount, /*bShouldSave=*/false);
			}
			if (ItemMgr && R.ItemType != EItemType::None && R.ItemAmount > 0 && !bSkipServerShare)
			{
				ItemMgr->AddItem(R.ItemType, R.ItemAmount, /*bShouldSave=*/false);
			}
		}
	}

	void CommitToLedger(UGameInstance* GI, const TArray<FMissionReward>& Rewards, const TArray<FString>& ServerSources,
		const TArray<FRewardClaimRoll>& Rolls)
	{
		if (!GI) return;
		for (const FMissionReward& R : Rewards)
		{
			// 데이터/호출부 실수를 지급 시점에 크게 알린다 (스펙 §0.5)
			ensureMsgf(R.ResourceType != EResourceType::Money, TEXT("FRewardGrant::Commit: Money reward is forbidden"));
		}

		// 출석은 서버가 일차 상태(state.attendance)를 소유하므로 보상 몫과 무관하게 서버로 보낸다
		const bool bServerOwnsSource = ServerSources.Contains(CloudRewardSource::Attendance());
		if (!UCGDevSettings::IsServerEconomy() || (!FRewardGrant::HasServerShare(Rewards) && !bServerOwnsSource))
		{
			RewardGrantOnDevice(GI, Rewards, /*bSkipServerShare=*/false);
			return;
		}

		if (ServerSources.IsEmpty())
		{
			// 서버가 검증할 출처가 없는 지급 ― 다이아·아이템은 서버 원장에 없으니 기기에 넣어도 다음 동기화가 지운다
			UE_LOG(LogTemp, Error, TEXT("[RewardGrant] 서버 경제에서 출처 없는 다이아·아이템 지급을 버린다 (rewards=%d) ― 기기 몫만 지급"),
				Rewards.Num());
			RewardGrantOnDevice(GI, Rewards, /*bSkipServerShare=*/true);
			return;
		}

		UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>();
		if (!Cloud || !Cloud->RequestRewardClaim(ServerSources, Rolls))
		{
			// 저널을 못 남겼다 ― 지금은 보이게 주되, 서버 동기화가 다이아·아이템을 서버 값으로 되돌린다
			UE_LOG(LogTemp, Warning, TEXT("[RewardGrant] 서버 경제인데 서버 수령 경로를 못 탔다 (sources=%d) ― 다이아·아이템은 다음 동기화에서 사라진다"),
				ServerSources.Num());
			RewardGrantOnDevice(GI, Rewards, /*bSkipServerShare=*/false);
			return;
		}

		// 서버 몫은 응답 state 가 넣는다 ― 여기서 더하면 응답 적용 전후로 두 번 보인다
		RewardGrantOnDevice(GI, Rewards, /*bSkipServerShare=*/true);
	}
}

bool FRewardGrant::HasServerShare(const TArray<FMissionReward>& Rewards)
{
	for (const FMissionReward& R : Rewards)
	{
		if ((R.ItemType != EItemType::None && R.ItemAmount > 0) ||
			(FCloudEconomyData::IsServerTrackedResource(R.ResourceType) && R.Amount > 0)) return true;
	}
	return false;
}

FRewardClaimRoll FRewardGrant::ToClaimRoll(const FString& Source, const TArray<FMissionReward>& Rolled)
{
	FRewardClaimRoll Roll;
	Roll.Source = Source;
	for (const FMissionReward& R : Rolled)
	{
		if (FCloudEconomyData::IsServerTrackedResource(R.ResourceType) && R.Amount > 0)
		{
			// 키 = enum 식별자(서버 SERVER_REWARD_RESOURCES 의 "Diamond")
			const FString Key = StaticEnum<EResourceType>()->GetNameStringByValue(static_cast<int64>(R.ResourceType));
			Roll.Amounts.FindOrAdd(Key) += static_cast<int32>(FMath::Min<int64>(R.Amount, MAX_int32));
		}
		if (R.ItemType != EItemType::None && R.ItemAmount > 0)
		{
			Roll.Amounts.FindOrAdd(FCloudEconomyData::ItemTypeToName(R.ItemType).ToString()) += R.ItemAmount;
		}
	}
	return Roll;
}

void FRewardGrant::Commit(UGameInstance* GI, const TArray<FMissionReward>& Rewards, const TArray<FString>& ServerSources)
{
	CommitToLedger(GI, Rewards, ServerSources, TArray<FRewardClaimRoll>());
}

void FRewardGrant::Commit(UGameInstance* GI, const TArray<FMissionReward>& Rewards)
{
	CommitToLedger(GI, Rewards, TArray<FString>(), TArray<FRewardClaimRoll>());
}

void FRewardGrant::CommitRolled(UGameInstance* GI, const TArray<FMissionReward>& Rewards, const TArray<FRolledRewardSource>& RolledSources)
{
	TArray<FString> Sources;
	TArray<FRewardClaimRoll> Rolls;
	for (const FRolledRewardSource& Rolled : RolledSources)
	{
		if (Rolled.Source.IsEmpty()) continue;
		Sources.AddUnique(Rolled.Source);
		FRewardClaimRoll Roll = ToClaimRoll(Rolled.Source, Rolled.Rolled);
		if (!Roll.Amounts.IsEmpty()) Rolls.Add(MoveTemp(Roll));
	}
	CommitToLedger(GI, Rewards, Sources, Rolls);
}
