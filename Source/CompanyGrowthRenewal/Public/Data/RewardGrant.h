#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Table/MissionTable.h"
#include "Data/RewardClaimTransaction.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/ItemInventoryManager.h"

/** 무작위 드랍 출처 1개 = 출처 키 + 그 출처에서 클라가 굴린 보상(고정 몫은 서버가 정하므로 넣지 않는다) */
struct FRolledRewardSource
{
	FString Source;
	TArray<FMissionReward> Rolled;
};

/**
 * 보상 지급의 단일 경계 — 출석/퀘스트/우편/이벤트/출시·인수 전리품/본사 레벨업/채용 정원/출장·연구소·스카이라인이 전부 이 함수만 부른다.
 * - 로컬 경제: 기기 매니저에 바로 지급한다.
 * - 서버 경제(`UCGDevSettings::IsServerEconomy`): 서버가 들고 있는 몫(다이아·아이템)은 출처 키만 `POST /reward/claim` 으로
 *   보내고 응답 state 로 반영된다. 서버가 들고 있지 않은 자원(벽돌·원자재)만 기기에 바로 지급한다.
 */
struct COMPANYGROWTHRENEWAL_API FRewardGrant
{
	/**
	 * ServerSources = 이 보상의 출처 키(`CloudRewardSource::*`). 수령 표시를 저장하기 **전에** 불러야 한다 ―
	 * 서버 저널이 같은 세이브 스냅샷에 실린다.
	 */
	static void Commit(UGameInstance* GI, const TArray<FMissionReward>& Rewards, const TArray<FString>& ServerSources);

	/**
	 * 출처 없는 지급(로컬 경제 쿠폰·치트 우편). 서버 경제에서는 서버 몫을 기기에 넣지 않는다 ―
	 * 서버 원장에 없는 다이아·아이템은 다음 상태 동기화가 지우는 유령이고, 기기 몫(벽돌·원자재)만 준다.
	 */
	static void Commit(UGameInstance* GI, const TArray<FMissionReward>& Rewards);

	/**
	 * 클라가 굴린 드랍이 있는 지급. Rewards = 지급·표시할 전부, RolledSources = 서버 출처마다 그 출처에서 굴린 몫.
	 * 서버는 출처의 고정 몫(본사 레벨업 티켓 등)을 스스로 정하고 굴린 몫은 드랍 표 상한으로만 검증한다.
	 */
	static void CommitRolled(UGameInstance* GI, const TArray<FMissionReward>& Rewards, const TArray<FRolledRewardSource>& RolledSources);

	/** 서버가 들고 있는 몫(다이아·아이템)이 있는가 ― 없으면 서버에 보낼 출처도 없다(서버 카탈로그에 그 출처가 없다) */
	static bool HasServerShare(const TArray<FMissionReward>& Rewards);

	/** 서버로 보낼 롤 결과 = 서버 몫만 종류별로 합친다(키 = "Diamond" 또는 EItemType 식별자). 기기 몫·0 수량은 빠진다 */
	static FRewardClaimRoll ToClaimRoll(const FString& Source, const TArray<FMissionReward>& Rolled);
};
