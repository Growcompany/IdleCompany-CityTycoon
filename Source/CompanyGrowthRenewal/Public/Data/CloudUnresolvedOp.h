#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "CloudUnresolvedOp.generated.h"

/**
 * 처리 여부를 아직 모르는 직접 지출(`POST /wallet/spend`) 또는 아이템 소모(`POST /item/consume`) 1건의 기억.
 * 요청을 보내기 전에 남기고(앱이 응답 전에 꺼져도 남도록) 확정 응답(성공·확정 거절)이 그 opId 만 지운다.
 * 서버가 이미 처리했을 수 있으므로 같은 행동을 같은 수량으로 다시 요청하면 이 opId 로 보내 영수증 리플레이를 받는다 ―
 * 새 opId 로 보내면 한 번 더 차감된다. 같은 행동이 다시 오지 않은 기억이 오래되면 서버에 그 결제 상태를 묻는다
 * (차감이 없었으면 버리고, 차감됐으면 문의 코드를 한 번 안내하고 남긴다 ― 되돌려 주기는 운영자만 한다).
 * 소유 = UCloudEconomySubsystem (같은 행동 키·재사용·상태 조회 규칙도 그쪽 순수 함수가 정한다)
 */
USTRUCT()
struct FCloudUnresolvedOp
{
	GENERATED_BODY()

	// 같은 행동 키(UCloudEconomySubsystem::BuildSpendReuseKey / BuildConsumeReuseKey) ― 계정 pid 가 들어 있다
	UPROPERTY(SaveGame)
	FString ReuseKey;

	UPROPERTY(SaveGame)
	FString OpId;

	// 서버 지문 중 키에 넣지 않은 몫(지출 금액 · 소모 수량) ― 다르면 같은 opId 가 409 OP_ID_MISMATCH 라 재사용하지 않는다
	UPROPERTY(SaveGame)
	int64 Amount = 0;

	// 이 opId 를 처음 기억한 경제 시각(unix 초, 요청을 보내기 직전) ― 서버 영수증 보존 기간·상태 조회 대기 판정의 기준
	UPROPERTY(SaveGame)
	int64 RecordedUnix = 0;

	// 서버가 차감됐다고 답해 문의 코드를 이미 안내했다 ― 다시 묻지도 안내하지도 않는다(같은 행동의 재요청은 이 opId 를 그대로 쓴다)
	UPROPERTY(SaveGame)
	bool bChargedReported = false;
};

/**
 * 미확정 지출·소모 기억의 디스크 사본(작은 별도 슬롯). 본 세이브(`FGameSaveData::UnresolvedEconomyOps`)는 효과와 같은 스냅샷에
 * 실려야 해서 매 요청마다 통째로 저장할 수 없다 ― 이 슬롯이 요청 전 기억과 확정 직후의 삭제를 바로 디스크에 남기고,
 * 다음 로드가 두 쪽을 opId 기준으로 합친다. 소유 = UCloudEconomySubsystem
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UCloudUnresolvedOpsSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	TArray<FCloudUnresolvedOp> Ops;
};
