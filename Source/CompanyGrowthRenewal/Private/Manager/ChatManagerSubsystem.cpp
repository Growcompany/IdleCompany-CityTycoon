// Fill out your copyright notice in the Description page of Project Settings.

#include "Manager/ChatManagerSubsystem.h"
#include "Global/CGDevSettings.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Utils/CloudHttp.h"
#include "Data/CloudEconomyData.h"
#include "Data/GameSaveData.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Http.h"
#include "TimerManager.h"
#include "Engine/GameInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Utils/CF1CaptureSavePolicy.h"
#include "Utils/CGTimerUtils.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/CloudErrorTextTable.h"

void UChatManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ShouldSuppressHttpRequests();
	LoadFirebaseConfig();

	UE_LOG(LogTemp, Log, TEXT("[ChatManager] 초기화 완료 (Firebase URL: %s)"), *FirebaseBaseUrl);
}

void UChatManagerSubsystem::Deinitialize()
{
	StopPolling();
	Super::Deinitialize();
}

void UChatManagerSubsystem::LoadFirebaseConfig()
{
	// DefaultGame.ini [/Script/CompanyGrowthRenewal.ChatManagerSubsystem] 섹션에서 읽음
	const FString IniSection = TEXT("/Script/CompanyGrowthRenewal.ChatManagerSubsystem");

	// Firebase Base URL — ini가 단일 진실 원천
	FString LoadedUrl;
	const bool bRead = GConfig && GConfig->GetString(*IniSection, TEXT("FirebaseBaseUrl"), LoadedUrl, GGameIni);

	// 빈 값이 아니라 스킴까지 본다 — ini 값에 따옴표가 없으면 파서가 '//' 이후를 주석으로 잘라
	// "https:" 만 남는데, 그건 IsEmpty() 를 통과해 죽은 URL 로 폴링만 반복하게 된다 (PLAYBOOK §3.10)
	const bool bWellFormed = LoadedUrl.StartsWith(TEXT("https://")) || LoadedUrl.StartsWith(TEXT("http://"));

	if (bRead && bWellFormed)
	{
		FirebaseBaseUrl = LoadedUrl;
	}
	else
	{
		// 폴백 (배포 URL 변경은 ini만 수정)
		FirebaseBaseUrl = TEXT("https://YOUR_SERVICE_URL.example.com");
		UE_LOG(LogTemp, Error,
			TEXT("[ChatManager] ini FirebaseBaseUrl 이 유효하지 않아 폴백 사용 (읽은 값: '%s') — ini 값을 큰따옴표로 감쌌는지 확인할 것"),
			*LoadedUrl);
	}

	// 폴링 간격 — ini 없으면 3.0초 폴백
	float LoadedInterval = 0.0f;
	if (GConfig && GConfig->GetFloat(*IniSection, TEXT("PollIntervalSeconds"), LoadedInterval, GGameIni) && LoadedInterval > 0.0f)
	{
		ConfigPollIntervalSeconds = LoadedInterval;
	}
	else
	{
		ConfigPollIntervalSeconds = 3.0f;
	}

	UE_LOG(LogTemp, Log, TEXT("[ChatManager] FirebaseBaseUrl = %s, PollIntervalSeconds = %.1f"), *FirebaseBaseUrl, ConfigPollIntervalSeconds);
}

void UChatManagerSubsystem::SendMessage(const FString& Content, const FString& Channel)
{
	if (ShouldSuppressHttpRequests())
	{
		return;
	}

	if (FirebaseBaseUrl.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[ChatManager] Firebase URL이 설정되지 않음"));
		return;
	}

	if (Content.IsEmpty())
	{
		return;
	}

	// 서버가 확정적으로 거절할 전송(길이 초과·빈도 제한)과 보낼 수 없는 전송(미인증 ― 서버가 Bearer 를 요구한다, 설계서 §3.5)은
	// 보내지도 띄우지도 않는다 ― 로컬 에코만 남아 나만 보는 메시지가 된다
	const FText RejectReason = GetSendRejectReason(Content);
	if (!RejectReason.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[ChatManager] 메시지 전송 거절(요청 미전송): %s"), *RejectReason.ToString());
		return;
	}

	// 로컬 에코의 발신자 = 인증 매니저의 pid·표시 이름(서버가 토큰 pid 와 서버 이름으로 같은 메시지를 돌려준다)
	FString SenderId = TEXT("anonymous");
	FString SenderName = TEXT("Anonymous");

	UGameInstance* GI = GetGameInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;

	if (AuthMgr && !AuthMgr->GetPid().IsEmpty())
	{
		SenderId = AuthMgr->GetPid();
		SenderName = AuthMgr->GetDisplayName().IsEmpty() ? AuthMgr->GetPid() : AuthMgr->GetDisplayName();
	}

	// 프로필 이미지는 로컬 세이브가 권위 — 랭킹 업로드(RankingManagerSubsystem "pi")와 같은 출처
	int32 ProfileImageID = 0;
	if (USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr)
	{
		if (USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData())
		{
			ProfileImageID = SaveData->GameData.ProfileImageID;
		}
	}

	// JSON 바디 구성 — 발신자 pid·이름은 보내지 않는다. 서버가 토큰 pid 와 서버 정본 이름으로 고정한다
	TSharedRef<FJsonObject> JsonBody = MakeShareable(new FJsonObject());
	JsonBody->SetStringField(TEXT("content"), Content);
	JsonBody->SetStringField(TEXT("channel"), Channel);
	JsonBody->SetNumberField(TEXT("profileImageId"), ProfileImageID);

	FString RequestBody;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&RequestBody);
	FJsonSerializer::Serialize(JsonBody, Writer);

	// 내 메시지는 로컬에서 즉시 표시 (서버 응답 안 기다림). 실패 응답이 정확히 이 에코만 거두도록 요청에 식별자를 묶는다
	FChatMessage LocalMsg;
	LocalMsg.LocalEchoId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString SendUrl = DispatchSendRequest(RequestBody, /*bAllowRetry=*/true, LocalMsg.LocalEchoId);

	LocalMsg.SenderId = SenderId;
	LocalMsg.SenderName = SenderName;
	LocalMsg.Content = Content;
	LocalMsg.Channel = Channel;
	LocalMsg.ProfileImageID = ProfileImageID;
	LocalMsg.CreatedAt = FDateTime::UtcNow().ToIso8601();

	CachedMessages.Add(LocalMsg);
	while (CachedMessages.Num() > MaxCachedMessages)
	{
		CachedMessages.RemoveAt(0);
	}

	// ⚠ 전송으로는 커서를 옮기지 않는다 ― 로컬 시계는 서버와 어긋나고, 내 전송 시각으로 옮기면 직전 조회와 내 전송 사이에
	// 들어온 남의 메시지(createdAt 이 더 이르다)를 다음 조회(after=커서)가 건너뛴다. 커서는 조회 결과로만 전진하고,
	// 다음 조회로 돌아오는 내 메시지는 발신자+내용으로 이 에코와 맞춰 한 번만 보인다(OnFetchMessagesResponse).

	OnMessagesReceived.Broadcast({LocalMsg});

	UE_LOG(LogTemp, Log, TEXT("[ChatManager] 메시지 전송 요청 (URL: %s, Channel: %s)"), *SendUrl, *Channel);
}

void UChatManagerSubsystem::FetchRecentMessages(const FString& Channel, int32 Limit)
{
	if (ShouldSuppressHttpRequests())
	{
		return;
	}

	if (FirebaseBaseUrl.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[ChatManager] Firebase URL이 설정되지 않음"));
		return;
	}

	// 서버가 Bearer 를 요구한다 — 미인증이면 폴링도 요청을 보내지 않는다(설계서 §3.5)
	const FString IdToken = AcquireIdTokenOrLogOnce();
	if (IdToken.IsEmpty())
	{
		return;
	}

	// 앞선 조회가 아직 돌아오지 않았다 ― 같은 커서로 다시 보내면 같은 메시지를 또 읽을 뿐이고, 끊긴 망에서는 연결만 쌓인다
	if (bFetchInFlight)
	{
		return;
	}

	// URL 쿼리 파라미터 구성
	FString Url = FString::Printf(TEXT("%s?channel=%s&limit=%d"),
		*FCloudHttp::JoinUrl(FirebaseBaseUrl, TEXT("/chat/messages")), *Channel, Limit);

	// 폴링 최적화: 마지막 타임스탬프 이후 메시지만 요청
	if (!LastMessageTimestamp.IsEmpty())
	{
		// ISO 타임스탬프의 특수문자 URL 인코딩 (+, :)
		FString EncodedTimestamp = LastMessageTimestamp;
		EncodedTimestamp = EncodedTimestamp.Replace(TEXT("+"), TEXT("%2B"));
		EncodedTimestamp = EncodedTimestamp.Replace(TEXT(":"), TEXT("%3A"));
		Url += FString::Printf(TEXT("&after=%s"), *EncodedTimestamp);
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpRequest = FHttpModule::Get().CreateRequest();
	HttpRequest->SetURL(Url);
	HttpRequest->SetVerb(TEXT("GET"));
	FCloudHttp::ApplyCommonHeaders(HttpRequest, IdToken, FString());
	HttpRequest->OnProcessRequestComplete().BindUObject(this, &UChatManagerSubsystem::OnFetchMessagesResponse);
	bFetchInFlight = true;
	ProcessChatHttpRequest(HttpRequest);
}

FString UChatManagerSubsystem::AcquireIdTokenOrLogOnce()
{
	UGameInstance* GI = GetGameInstance();
	UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;

	if (AuthMgr && AuthMgr->IsAuthReady() && !AuthMgr->GetIdToken().IsEmpty())
	{
		// 복구 후 다시 끊기면 한 번 더 알려야 한다
		bUnauthenticatedLogged = false;
		return AuthMgr->GetIdToken();
	}

	if (!bUnauthenticatedLogged)
	{
		bUnauthenticatedLogged = true;
		// 채팅 태그를 재사용하지 않는다 — CF1 캡처 launcher 가 그 태그의 허용 목록을 정확히 검사한다
		UE_LOG(LogTemp, Warning, TEXT("[ChatAuth] 인증 대기 — Firebase idToken 이 없어 채팅 요청을 보내지 않음"));
	}

	return FString();
}

FString UChatManagerSubsystem::DispatchSendRequest(const FString& RequestBody, bool bAllowRetry, const FString& LocalEchoId)
{
	if (ShouldSuppressHttpRequests()) return FString();

	// 말단 슬래시가 섞인 ini 값이 '//chat/send'(404) 가 되지 않게 JoinUrl 로 합친다
	const FString SendUrl = FCloudHttp::JoinUrl(FirebaseBaseUrl, TEXT("/chat/send"));

	// 전송 요청은 직접 만들고 공용 헤더(토큰·Content-Type)만 FCloudHttp 로 붙인다
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpRequest = FHttpModule::Get().CreateRequest();
	HttpRequest->SetURL(SendUrl);
	HttpRequest->SetVerb(TEXT("POST"));
	FCloudHttp::ApplyCommonHeaders(HttpRequest, AcquireIdTokenOrLogOnce(), TEXT("application/json"));
	HttpRequest->SetContentAsString(RequestBody);
	// 재전송 상태를 멤버 1칸에 두면 연타 시 A 의 401 이 B 의 바디를 재전송하고 A 를 잃는다 ― 요청별로 캡처한다.
	TWeakObjectPtr<UChatManagerSubsystem> WeakSelf(this);
	const FString CapturedBody = RequestBody;
	const bool bCapturedAllowRetry = bAllowRetry;
	const FString CapturedEchoId = LocalEchoId;
	HttpRequest->OnProcessRequestComplete().BindLambda(
		[WeakSelf, CapturedBody, bCapturedAllowRetry, CapturedEchoId](FHttpRequestPtr Req, FHttpResponsePtr Res, bool bOk)
		{
			if (UChatManagerSubsystem* Self = WeakSelf.Get())
			{
				Self->OnSendMessageResponse(Req, Res, bOk, CapturedBody, bCapturedAllowRetry, CapturedEchoId);
			}
		});
	ProcessChatHttpRequest(HttpRequest);
	// 서버 빈도 제한은 실제로 나간 요청 기준이다(401 재전송 포함)
	LastSendRequestSeconds = FPlatformTime::Seconds();

	return SendUrl;
}

FText UChatManagerSubsystem::GetSendRejectReason(const FString& Content) const
{
	// 서버는 JS 문자열 길이(UTF-16 코드 단위)로 센다 ― TCHAR 폭이 다른 플랫폼에서도 같은 단위로 맞춘다
	if (FTCHARToUTF16(*Content, Content.Len()).Length() > MaxMessageLength)
	{
		return FText::Format(NSLOCTEXT("Chat", "SendTooLong", "메시지는 {0}자까지 보낼 수 있어요"), FText::AsNumber(MaxMessageLength));
	}
	// 서버가 같은 이유로 돌려주는 코드의 문구(DT_CloudErrorText)를 그대로 쓴다
	const UGameInstance* GI = GetGameInstance();
	const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	// 토큰이 없으면 SendMessage 가 요청을 보내지 않는다 ― 미리 막아야 입력이 지워지지 않는다
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!AuthMgr || !AuthMgr->IsAuthReady() || AuthMgr->GetIdToken().IsEmpty())
	{
		const FName AuthCode = AuthMgr && AuthMgr->IsAccountBanned() ? CloudErr::AccountBanned : CloudErr::AuthRequired;
		return TableMgr ? TableMgr->GetCloudErrorText(AuthCode) : FCloudErrorTextRules::LastResort();
	}
	if (FPlatformTime::Seconds() - LastSendRequestSeconds < MinSendIntervalSeconds)
	{
		return TableMgr ? TableMgr->GetCloudErrorText(CloudErr::ChatRateLimited) : FCloudErrorTextRules::LastResort();
	}
	return FText::GetEmpty();
}

bool UChatManagerSubsystem::HandleAuthRejection(const FString& ResponseBody, const FString& RetryBody, bool bAllowResend,
	const FString& LocalEchoId)
{
	FCloudResponse Parsed;
	FCloudHttp::ParseEnvelope(401, ResponseBody, Parsed);

	UGameInstance* GI = GetGameInstance();
	UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!AuthMgr)
	{
		return false;
	}

	if (!bAllowResend)
	{
		AuthMgr->NotifyAuthRejected(Parsed.Code);
		return false;
	}

	TWeakObjectPtr<UChatManagerSubsystem> WeakSelf(this);
	const FName RejectCode = Parsed.Code.IsEmpty() ? NAME_None : FName(*Parsed.Code);
	// 콜백은 예약됐을 때만(반환 true) 정확히 1회 불린다 ― 복구되면 재전송 응답이, 포기하면 여기서 실패를 끝낸다
	return AuthMgr->NotifyAuthRejected(Parsed.Code, [WeakSelf, RetryBody, LocalEchoId, RejectCode](bool bRecovered)
	{
		UChatManagerSubsystem* Self = WeakSelf.Get();
		if (!Self)
		{
			return;
		}
		if (!bRecovered)
		{
			Self->FailSentMessage(LocalEchoId, RejectCode);
		}
		else if (Self->DispatchSendRequest(RetryBody, /*bAllowRetry=*/false, LocalEchoId).IsEmpty())
		{
			// 재전송이 억제되면(오프라인 전환 등) 응답이 영영 오지 않는다 ― 그때도 실패로 끝낸다
			Self->FailSentMessage(LocalEchoId, NAME_None);
		}
	});
}

void UChatManagerSubsystem::StartPolling(float IntervalSeconds)
{
	if (ShouldSuppressHttpRequests())
	{
		return;
	}

	if (bIsPolling)
	{
		// 폴링 타이머는 월드 소속이라 레벨 전환 때 월드와 함께 사라진다 ― 현재 월드에서 살아 있을 때만 중복으로 본다
		const UWorld* PollWorld = GetGameInstance()->GetWorld();
		if (PollWorld && PollWorld->GetTimerManager().IsTimerActive(PollingTimerHandle))
		{
			return;
		}
		PollingTimerHandle.Invalidate();
	}

	// 인자 미지정(음수 기본값) 시 ini 설정값(ConfigPollIntervalSeconds) 사용, 양수면 호출자 지정값 우선
	const float ActualInterval = (IntervalSeconds > 0.0f) ? IntervalSeconds : ConfigPollIntervalSeconds;

	bIsPolling = true;

	// 즉시 한 번 조회
	FetchRecentMessages(CurrentPollingChannel);

	// 타이머 설정
	if (UWorld* World = GetGameInstance()->GetWorld())
	{
		World->GetTimerManager().SetTimer(
			PollingTimerHandle,
			this,
			&UChatManagerSubsystem::PollMessages,
			ActualInterval,
			true // 반복
		);
	}

	UE_LOG(LogTemp, Log, TEXT("[ChatManager] 폴링 시작 (간격: %.1f초, 채널: %s)"), ActualInterval, *CurrentPollingChannel);
}

void UChatManagerSubsystem::StopPolling()
{
	if (!bIsPolling)
	{
		return;
	}

	bIsPolling = false;

	// Deinitialize 에서도 불린다 ― GameInstance 가 먼저 파괴된 경로는 CGTimer::GetLive 가 거른다
	if (FTimerManager* Timers = CGTimer::GetLive(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr))
	{
		Timers->ClearTimer(PollingTimerHandle);
	}

	UE_LOG(LogTemp, Log, TEXT("[ChatManager] 폴링 중지"));
}

void UChatManagerSubsystem::PollMessages()
{
	if (ShouldSuppressHttpRequests())
	{
		return;
	}

	FetchRecentMessages(CurrentPollingChannel);
}

bool UChatManagerSubsystem::ShouldSuppressHttpRequests()
{
	if (UCGDevSettings::IsOfflineMode())
	{
		StopPolling();
		if (bConnectionHealthy)
		{
			bConnectionHealthy = false;
			OnChatConnectionChanged.Broadcast(false);
		}
		return true;
	}

	if (!bCaptureIsolationEvaluated)
	{
		bSuppressHttpRequestsForCapture =
			CGR::CF1CaptureSavePolicy::ShouldSuppressOnlineRequests(
				FCommandLine::Get(), FPaths::ProjectSavedDir());
		bCaptureIsolationEvaluated = true;
	}

	if (!bSuppressHttpRequestsForCapture)
	{
		return false;
	}

	bIsPolling = false;
	if (!bCaptureIsolationMarkerLogged)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CF1Isolation] CHAT_HTTP_SUPPRESSED"));
		bCaptureIsolationMarkerLogged = true;
	}

	return true;
}

void UChatManagerSubsystem::ProcessChatHttpRequest(
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe>& HttpRequest)
{
	if (!ShouldSuppressHttpRequests())
	{
		HttpRequest->ProcessRequest();
	}
}

// ===== HTTP 응답 핸들러 =====

void UChatManagerSubsystem::OnSendMessageResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful,
	const FString& SentBody, bool bAllowResend, const FString& LocalEchoId)
{
	if (ShouldSuppressHttpRequests())
	{
		if (UCGDevSettings::IsOfflineMode()) FailSentMessage(LocalEchoId, NAME_None);
		return;
	}
	if (!bWasSuccessful || !Response.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("[ChatManager] 메시지 전송 실패: HTTP 요청 에러"));
		FailSentMessage(LocalEchoId, NAME_None);
		return;
	}

	const int32 ResponseCode = Response->GetResponseCode();
	if (ResponseCode != 200)
	{
		UE_LOG(LogTemp, Error, TEXT("[ChatManager] 메시지 전송 실패 (HTTP %d): %s"), ResponseCode, *Response->GetContentAsString());
		FCloudResponse Parsed;
		FCloudHttp::ParseEnvelope(ResponseCode, Response->GetContentAsString(), Parsed);
		const FName FailureCode = Parsed.Code.IsEmpty() ? NAME_None : FName(*Parsed.Code);
		// 재전송을 예약했으면 그 응답이 이 메시지의 성패를 정한다 ― 지금 실패로 끝내면 곧 성공할 메시지를 지운다
		if (ResponseCode == 401 && HandleAuthRejection(Response->GetContentAsString(), SentBody, bAllowResend, LocalEchoId))
		{
			return;
		}
		if (ResponseCode == 403 && FailureCode == CloudErr::AccountBanned)
		{
			// 차단 계정 ― 남은 토큰으로 다른 요청이 새지 않게 인증을 영구 잠근다
			UE_LOG(LogTemp, Error, TEXT("[ChatManager] 메시지 전송 거절: 차단된 계정(ACCOUNT_BANNED)"));
			UGameInstance* BanGI = GetGameInstance();
			if (UFirebaseAuthSubsystem* BanAuth = BanGI ? BanGI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr)
			{
				BanAuth->NotifyAccountBanned();
			}
		}
		FailSentMessage(LocalEchoId, FailureCode);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[ChatManager] 메시지 전송 성공"));

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			AuthMgr->NotifyAuthAccepted();
		}
	}
}

void UChatManagerSubsystem::FailSentMessage(const FString& LocalEchoId, FName FailureCode)
{
	if (!LocalEchoId.IsEmpty())
	{
		// 응답만 끊겼고 서버는 저장했다면 조회가 이미 이 에코를 서버 사본과 맞춰 두었다(MessageId) ― 보낸 메시지라 지우지도 알리지도 않는다
		const FChatMessage* Echo = CachedMessages.FindByPredicate([&LocalEchoId](const FChatMessage& Msg) { return Msg.LocalEchoId == LocalEchoId; });
		if (Echo && !Echo->MessageId.IsEmpty())
		{
			UE_LOG(LogTemp, Log, TEXT("[ChatManager] 전송 응답은 실패했지만 서버 사본이 이미 도착 ― 에코 유지"));
			return;
		}
		// 캐시 상한으로 이미 잘려 나갔어도 화면 목록에는 남아 있을 수 있다 ― 방송은 항상 한다
		CachedMessages.RemoveAll([&LocalEchoId](const FChatMessage& Msg) { return Msg.LocalEchoId == LocalEchoId; });
		OnLocalEchoRemoved.Broadcast(LocalEchoId);
	}

	// 패널을 닫았어도 보이게 전역 안내로 띄운다. 잠금이면 3상태, 코드가 있으면 DT_CloudErrorText, 없으면 DEFAULT 문구
	UGameInstance* GI = GetGameInstance();
	if (UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr)
	{
		UIMgr->NotifyCloudOpFailureWithText(FailureCode, FText::GetEmpty());
	}
}

void UChatManagerSubsystem::OnFetchMessagesResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
	// 억제 검사보다 먼저 푼다 ― 응답을 버리는 경로에서도 다음 조회가 막히지 않게
	bFetchInFlight = false;
	if (ShouldSuppressHttpRequests()) return;

	if (!bWasSuccessful || !Response.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[ChatManager] 메시지 조회 실패: HTTP 요청 에러"));
		HandleFetchFailure();
		return;
	}

	if (Response->GetResponseCode() != 200)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ChatManager] 메시지 조회 실패 (HTTP %d)"), Response->GetResponseCode());
		if (Response->GetResponseCode() == 401)
		{
			// 폴링은 3초 뒤 다시 오므로 재전송을 예약하지 않는다
			HandleAuthRejection(Response->GetContentAsString(), FString(), /*bAllowResend=*/false, FString());
		}
		HandleFetchFailure();
		return;
	}

	HandleFetchSuccess();

	TArray<FChatMessage> NewMessages = ParseMessagesFromJson(Response->GetContentAsString());

	// 커서 = 받은 목록(서버 createdAt 오름차순)의 마지막. 내 메시지 사본을 걸러내기 전에 잡는다 ―
	// 걸러낸 뒤로 잡으면 내 메시지만 온 조회에서 커서가 멈춰 같은 메시지를 폴링마다 다시 받는다.
	// 서버 ISO(UTC 'Z' 고정)는 사전식 비교 = 시간순이고, 커서는 되돌리지 않는다
	if (NewMessages.Num() > 0 && NewMessages.Last().CreatedAt.Compare(LastMessageTimestamp, ESearchCase::CaseSensitive) > 0)
	{
		LastMessageTimestamp = NewMessages.Last().CreatedAt;
	}

	// Optimistic UI 중복 방지: 이미 캐시에 있는 메시지 ID는 스킵
	NewMessages.RemoveAll([this](const FChatMessage& Msg)
	{
		for (FChatMessage& Cached : CachedMessages)
		{
			// 로컬에서 보낸 메시지는 MessageId가 비어있으므로 SenderId+Content+시간 근접으로 비교
			if (!Cached.MessageId.IsEmpty() && Cached.MessageId == Msg.MessageId)
			{
				return true;
			}
			// 로컬 즉시 표시된 메시지 (MessageId 없음)와 서버에서 온 같은 메시지 비교
			if (Cached.MessageId.IsEmpty()
				&& Cached.SenderId == Msg.SenderId
				&& Cached.Content == Msg.Content)
			{
				// 서버가 받았다는 증거 ― 늦게 온 전송 실패 응답이 이 에코를 거두지 않게, 다음 사본이 같은 에코에 또 묻히지 않게 표시한다
				if (!Cached.LocalEchoId.IsEmpty())
				{
					Cached.MessageId = Msg.MessageId;
				}
				return true;
			}
		}
		return false;
	});

	if (NewMessages.Num() > 0)
	{
		// 캐시에 추가
		CachedMessages.Append(NewMessages);

		// 캐시 크기 제한
		while (CachedMessages.Num() > MaxCachedMessages)
		{
			CachedMessages.RemoveAt(0);
		}

		OnMessagesReceived.Broadcast(NewMessages);

		UE_LOG(LogTemp, Log, TEXT("[ChatManager] 새 메시지 %d개 수신"), NewMessages.Num());
	}
}

void UChatManagerSubsystem::HandleFetchFailure()
{
	++ConsecutiveFetchFailures;

	// 한 번 끊긴 걸로 경고하지 않고, 임계값에 닿는 순간 딱 한 번만 알린다 ― 처음부터 못 붙은 경우도 로그에 남긴다
	if (ConsecutiveFetchFailures == FetchFailureThreshold)
	{
		UE_LOG(LogTemp, Error, TEXT("[ChatManager] 폴링 %d회 연속 실패 — 채팅 서버에 연결할 수 없음 (URL: %s)"),
			ConsecutiveFetchFailures, *FirebaseBaseUrl);
	}
	if (ConsecutiveFetchFailures >= FetchFailureThreshold && bConnectionHealthy)
	{
		bConnectionHealthy = false;
		OnChatConnectionChanged.Broadcast(false);
	}
}

void UChatManagerSubsystem::HandleFetchSuccess()
{
	ConsecutiveFetchFailures = 0;

	// 인증이 붙은 요청이 실제로 통과했다 ― 재인증 거절 카운터는 여기서만 리셋된다
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UFirebaseAuthSubsystem* AuthMgr = GI->GetSubsystem<UFirebaseAuthSubsystem>())
		{
			AuthMgr->NotifyAuthAccepted();
		}
	}

	if (!bConnectionHealthy)
	{
		bConnectionHealthy = true;
		UE_LOG(LogTemp, Log, TEXT("[ChatManager] 채팅 서버 연결 복구"));
		OnChatConnectionChanged.Broadcast(true);
	}
}

TArray<FChatMessage> UChatManagerSubsystem::ParseMessagesFromJson(const FString& JsonString)
{
	TArray<FChatMessage> Result;

	TSharedPtr<FJsonObject> RootObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[ChatManager] JSON 파싱 실패"));
		return Result;
	}

	const TArray<TSharedPtr<FJsonValue>>* MessagesArray;
	if (!RootObject->TryGetArrayField(TEXT("messages"), MessagesArray))
	{
		return Result;
	}

	for (const TSharedPtr<FJsonValue>& MsgValue : *MessagesArray)
	{
		const TSharedPtr<FJsonObject>& MsgObj = MsgValue->AsObject();
		if (!MsgObj.IsValid())
		{
			continue;
		}

		FChatMessage Msg;
		Msg.MessageId = MsgObj->GetStringField(TEXT("messageId"));
		Msg.SenderId = MsgObj->GetStringField(TEXT("senderId"));
		Msg.SenderName = MsgObj->GetStringField(TEXT("senderName"));
		Msg.Content = MsgObj->GetStringField(TEXT("content"));
		Msg.Channel = MsgObj->GetStringField(TEXT("channel"));
		Msg.CreatedAt = MsgObj->GetStringField(TEXT("createdAt"));

		// 서버 배포 이전에 쌓인 문서엔 필드가 없다 — 없으면 0(기본 아이콘)으로 둔다
		double ParsedProfileImageID = 0.0;
		if (MsgObj->TryGetNumberField(TEXT("profileImageId"), ParsedProfileImageID))
		{
			Msg.ProfileImageID = static_cast<int32>(ParsedProfileImageID);
		}

		Result.Add(Msg);
	}

	return Result;
}
