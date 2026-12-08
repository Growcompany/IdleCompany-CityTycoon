<div align="center">

# Idle Company: City Tycoon

**Unreal Engine 5.4 C++ client architecture for a cross-platform idle city tycoon**

<p>
  <img src="https://img.shields.io/badge/Unreal%20Engine-5.4-0E1128?style=for-the-badge&logo=unrealengine&logoColor=white" alt="Unreal Engine 5.4">
  <img src="https://img.shields.io/badge/C++-Client-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++ Client">
  <img src="https://img.shields.io/badge/UI-CommonUI-7B61FF?style=for-the-badge" alt="CommonUI">
  <img src="https://img.shields.io/badge/Validated-Windows%20%7C%20Android-2E7D32?style=for-the-badge" alt="Validated on Windows and Android">
  <img src="https://img.shields.io/badge/Status-In%20Development-F59E0B?style=for-the-badge" alt="In Development">
</p>

<img src="docs/images/company-growth-android-city.jpg" alt="CompanyGrowthRenewal Android Vulkan in-engine night city with mission HUD and company skin/lighting UI" width="960">

<sub>Android Vulkan ES3.1 in-engine rendering preview · 야간 도시 + 미션 HUD + 회사 스킨·조명 UI</sub><br>
<sub>자체 클라이언트 시스템·라이팅·모바일 검증을 보여주는 화면이며, 라이선스된 제3자 시각 에셋의 원저작권을 주장하지 않습니다.</sub>

<br>

<a href="https://www.youtube.com/watch?v=lzwi1ru7XzU">
  <img src="docs/images/demo-trailer-thumb.jpg" alt="Idle Company: City Tycoon 데모 트레일러 재생 — 31초 인게임 영상" width="480">
</a>

<sub>건물 성장 · 외관/조명 스킨 · 직원 채용 · 프로젝트 시뮬레이션 · 방치 수익 · 도시 인수</sub>

<p>
  <a href="https://youtu.be/YxQk9j35TEU"><b>Gameplay Video (2:59)</b></a>
  &nbsp;·&nbsp;
  <a href="https://www.youtube.com/watch?v=lzwi1ru7XzU"><b>Demo Trailer</b></a>
  &nbsp;·&nbsp;
  <a href="docs/ARCHITECTURE.md"><b>Architecture</b></a>
  &nbsp;·&nbsp;
  <a href="#code-tour"><b>Code Tour</b></a>
  &nbsp;·&nbsp;
  <a href="docs/TROUBLESHOOTING.md"><b>Troubleshooting</b></a>
</p>

<code>2025.11 – Present</code> · <code>Individual Development</code> · <code>UE5.4 / C++</code>

</div>

> [!NOTE]
> 라이선스 에셋, 레벨, WBP·DataTable 에셋, 운영 설정과 외부 플러그인 바이너리를 제외한 **source-only snapshot**입니다. 이 저장소만으로 완성 게임을 실행하거나 전체 UE 빌드를 재현할 수는 없습니다. 기준 revision과 공개 수치는 [SNAPSHOT.md](SNAPSHOT.md)에 정리했습니다.

### 포트폴리오 코드 안내

| 사례 | 확인할 구현 |
|---|---|
| 건물 이동 시 도로 재연결 | [도로 메시 클리핑과 정점 보간](Source/CompanyGrowthRenewal/Private/Entity/Plot/CityPlotStreetSurface.cpp), [배치 판정](Source/CompanyGrowthRenewal/Private/Player/Components/PlacementHandler.cpp) |
| 생산 시뮬레이션 | [고정 스텝·난수·진행 상태](Source/CompanyGrowthRenewal/Private/Utils/ManufacturingWorkSimulator.cpp), [오프라인 중복 구간 제외](Source/CompanyGrowthRenewal/Private/Manager/ManufacturingDevelopmentManager.cpp) |
| 카메라 자동 프레이밍과 가림 처리 | [줌 계산](Source/CompanyGrowthRenewal/Private/Player/Components/CameraFramingMath.cpp), [가림 조회](Source/CompanyGrowthRenewal/Private/Player/Components/FocusOcclusionHandler.cpp) |
| Firebase 서버 연동 | [재화·아이템 요청과 재전송](Source/CompanyGrowthRenewal/Private/Manager/CloudEconomySubsystem.cpp), [인증 재시도 상태](Source/CompanyGrowthRenewal/Public/Data/CloudAuthRetryState.h), [인증](Source/CompanyGrowthRenewal/Private/Manager/FirebaseAuthSubsystem.cpp), [채팅](Source/CompanyGrowthRenewal/Private/Manager/ChatManagerSubsystem.cpp), [랭킹·도시 방문](Source/CompanyGrowthRenewal/Private/Manager/RankingManagerSubsystem.cpp) |
| 저사양 실기기 프레임 저하 | [화면 내 차량 대수·활성 상한·ISM 갱신](Source/CompanyGrowthRenewal/Private/Entity/Ambient/TrafficManager.cpp) |
| 여러 직원 동시 채용 시 멈춤 | [직원 생성 분산](Source/CompanyGrowthRenewal/Private/Office/OfficeRecruitmentFlowSubsystem.cpp), [사진 버퍼 이동·비동기 저장·요청 검사](Source/CompanyGrowthRenewal/Private/Entity/Officeworker/Officeworker.cpp) |
| 맵 전환과 서브시스템 수명 분리 | [월드 종료 시 촬영 작업 정리](Source/CompanyGrowthRenewal/Private/Manager/EmployeeManager.cpp) |
| 로딩 화면 | [로딩 화면 제어](Source/CompanyGrowthRenewal/Private/Core/CGGameInstance.cpp) |
| HISM 변환·복구 도구 | [변환·복구](Tools/CityOpt/hism_convert.py), [왕복 비교](Tools/CityOpt/verify_roundtrip.py) |
| 위젯 등록 자동화 | [기존 행 보존 검사와 저장 차단](Source/CompanyGrowthRenewal/Private/Editor/ModalStyleAuthoring.cpp) |
| Balance Studio | [미리보기 이후 원본 변경 검사](Tools/Balance/studio/apply.js) |

타일 머티리얼 에셋은 공개 대상에서 제외했습니다.

<div align="center">

[Cropout → C++](#cropout-redesign) · [Highlights](#engineering-highlights) · [Architecture](#system-architecture) · [Validation](#visual-validation) · [Code](#code-tour) · [Problems](#troubleshooting) · [AI Workflow](#ai-workflow)

</div>

---

<a id="cropout-redesign"></a>

## 1. Cropout Reference → C++ Redesign

<div align="center">
  <a href="https://www.unrealengine.com/blog/cropout-casual-rts-game-sample-project">
    <img src="docs/images/cropout-to-cpp.svg" alt="Cropout에서 참고한 패턴과 CompanyGrowthRenewal에서 직접 구축한 C++ 시스템 비교" width="960">
  </a>
  <br>
  <sub><b>Learned from Cropout</b> — Common UI · Enhanced Input · Save/Load · Mobile/PC baseline</sub><br>
  <sub><b>Built for this project</b> — lifecycle topology · typed data/UI routing · camera domain · deterministic gameplay pipelines</sub><br>
  <sub>Official learning reference · <a href="https://www.unrealengine.com/blog/cropout-casual-rts-game-sample-project">Epic Games — Cropout Sample Project</a></sub>
</div>

[Cropout](https://www.unrealengine.com/blog/cropout-casual-rts-game-sample-project)은 Epic Games가 Unreal Engine의 기능과 구조를 직접 보여주기 위해 Blueprint로 제작·공개한 공식 크로스플랫폼 예제입니다. 엔진이 의도한 시스템 구성과 크로스플랫폼 구현 방식을 신뢰도 높게 학습할 수 있는 좋은 표본이라고 판단해 설계 기준으로 선택했습니다. 초반에는 Cropout의 구조(입력·카메라·배치 흐름, UI·저장 방식)를 참고해, Blueprint로 되어 있던 구현을 C++로 옮겨 적용한 뒤 확장했습니다. Cropout의 콘텐츠와 프로젝트 파일은 이 저장소에 포함하지 않습니다.

반면 **이 프로젝트에서 직접 구현한 시스템**은 장기 수명 서비스의 역할 분리, 타입이 보장되는 DataTable SOT, CommonUI 3-Stack 라우터, PC·터치 공용 카메라 도메인, 배치 판정 SSOT, 얼굴 사진 촬영 요청을 큐에서 순서대로 처리하는 구조입니다. 서브시스템 수명 구조는 게임 규모와 수명주기에 맞춰 새로 설계했습니다.

| Cropout에서 참고한 패턴 | CompanyGrowthRenewal에서 직접 재설계한 구조 | Evidence |
|---|---|---|
| 크로스플랫폼 탑다운 구조 | 장기 수명 서비스와 월드 객체를 <code>GameInstanceSubsystem · Manager · ActorComponent</code>로 분리 | [CGGameInstance.cpp](Source/CompanyGrowthRenewal/Private/Core/CGGameInstance.cpp), [Architecture](docs/ARCHITECTURE.md) |
| Common UI 활용 | Main·Prompt·Bottom 3-Stack 라우터와 입력 모드 수명주기 중앙화 | [UIBase.cpp](Source/CompanyGrowthRenewal/Private/UI/UIBase.cpp), [UIManagerSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/UIManagerSubsystem.cpp) |
| Enhanced Input | PC 가속 이동과 모바일 터치 드래그를 분리하고 카메라 도메인 API는 공유 | [MovementInputHandler.cpp](Source/CompanyGrowthRenewal/Private/Player/Components/MovementInputHandler.cpp), [PlayerCamera.cpp](Source/CompanyGrowthRenewal/Private/Player/PlayerCamera.cpp) |
| Blueprint 데이터 흐름 | 명시적 C++ 타입과 DataTable SOT·캐시·Loud Failure 파이프라인 구축 | [TableManagerSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/TableManagerSubsystem.cpp), [CSV sample](DataImport/Samples/DT_WidgetClass_Import.csv) |
| Blueprint Interface로 책임을 나누는 방식 | 미리보기·확정이 공유하는 배치 판정 SSOT와 자동화 테스트<br>얼굴 사진 촬영 요청은 큐에서 순서대로 처리 | [PlacementHandler.cpp](Source/CompanyGrowthRenewal/Private/Player/Components/PlacementHandler.cpp), [EmployeeManager.cpp](Source/CompanyGrowthRenewal/Private/Manager/EmployeeManager.cpp), [PlotPlacementRulesTests.cpp](Source/CompanyGrowthRenewal/Private/Tests/PlotPlacementRulesTests.cpp) |

> Cropout은 구조 학습 기준이며 이 저장소는 독립 프로젝트입니다. Epic Games와 제휴하거나 공식 승인을 받은 저장소가 아니며, Cropout 프로젝트 파일의 코드와 게임 콘텐츠는 포함하지 않습니다.

<a id="engineering-highlights"></a>

## 2. Engineering Highlights

| Engineering decision | 구조적 가치 | Evidence |
|---|---|---|
| **Subsystem lifecycle boundaries** | 레벨 전환 후 유지할 도메인 상태와 월드 종속 표현을 분리 | [Architecture](docs/ARCHITECTURE.md) |
| **Data-driven content pipeline** | 위젯 클래스·표시 문자열·밸런스를 코드 수정 없이 CSV Reimport로 교체 | [TableManager](Source/CompanyGrowthRenewal/Private/Manager/TableManagerSubsystem.cpp), [Widget row](Source/CompanyGrowthRenewal/Public/Table/WidgetDataTable.h) |
| **CommonUI stack routing** | 화면·모달·하단 시트의 생성, 활성화와 입력 모드를 하나의 경로로 관리 | [UIBase](Source/CompanyGrowthRenewal/Public/UI/UIBase.h), [Animated widget](Source/CompanyGrowthRenewal/Private/UI/AnimatedActivatableWidget.cpp) |
| **Save & offline settlement** | 로드 완료 가드, 저장 스로틀과 서버 시간 기반 경과 계산으로 상태 안전성 확보 | [SaveLoadManager](Source/CompanyGrowthRenewal/Public/Manager/SaveLoadManager.h), [Offline report](Source/CompanyGrowthRenewal/Private/UI/Panel/OfflineReportModalWidget.cpp) |
| **PC / mobile input split** | 플랫폼별 체감은 별도 경로로 튜닝하고 게임 도메인 동작은 공유 | [Camera movement](docs/01_Systems/Player/CAMERA_MOVEMENT_SYSTEM.md) |
| **Backend contract boundaries** | Firebase 인증·재화·채팅·랭킹 HTTP/JSON 클라이언트의 서버 판정 범위와 오류 처리 분리 | [Backend architecture](docs/01_Systems/Backend/BACKEND_ARCHITECTURE.md) |

<a id="system-architecture"></a>

## 3. System Architecture

<div align="center">
  <img src="docs/images/runtime-map-architecture.svg" alt="LoadingMap 부팅 후 MainMap, OfficeMap, WorldMap으로 전환하며 GameInstanceSubsystem 도메인 상태와 레벨별 월드 표현을 분리한 구조" width="960">
  <br>
  <sub>3개 플레이 맵 + 1개 부팅 맵 · 가챠와 채용은 별도 맵이 아닌 활성 맵의 CommonUI 흐름</sub>
</div>

- <code>CSV → Table cache → Domain/UI</code>: 콘텐츠와 표시 데이터를 코드 분기에서 분리합니다.
- <code>Input → Controller/Component → Domain</code>: 플랫폼 입력과 게임 규칙의 책임을 나눕니다.
- <code>Server time → Offline settlement → Pending report → CommonUI</code>: 계산과 표현의 소비 시점을 분리합니다.

<a id="visual-validation"></a>

## 4. Visual Validation

<div align="center">
  <img src="docs/images/night-readability-ab.jpg" alt="Android Vulkan night readability A/B comparison" width="960">
  <br>
  <sub>p50 = 이미지 픽셀 선형 휘도의 중앙값 · OLD 0.013(과도하게 어두움) · N1 0.058(휴리스틱 0.045–0.065 범위) · N2 0.104(과도하게 밝은 비교 후보)</sub><br>
  <sub>스크린샷의 제3자 시각 에셋은 검증 장면에만 사용되며 저장소에 포함하거나 직접 제작한 아트로 주장하지 않습니다.</sub>
</div>

야간 화면 문제를 감각적인 수동 튜닝으로 처리하지 않고 노출·AA·Tonemapper·해상도를 독립 변수로 분리했습니다. OLD·N1·N2는 최종 설정으로 저장한 값이 아니라, 동일 구도에서 휴리스틱의 통과 구간과 과보정 경계를 확인한 A/B 후보입니다. 캡처와 밝기 시계열로 가설을 기각한 뒤 설정과 판정 스크립트를 재사용 가능한 검증 도구로 남겼습니다.

- [모바일 렌더링 기록](docs/08_Optimization/MOBILE_RENDERING.md)
- [Flickering·Shimmer 진단](docs/07_Reference/TROUBLESHOOTING_FLICKERING.md)
- [Night readability validator](Tools/MainMapPreview/validate_night_readability_ab.py)

<a id="code-tour"></a>

## 5. Code Tour

| Area | 핵심 설계 | Starting points |
|---|---|---|
| **Subsystem Architecture** | 레벨을 넘어 유지되는 서비스와 월드 객체의 수명주기 분리 | [CGGameInstance.cpp](Source/CompanyGrowthRenewal/Private/Core/CGGameInstance.cpp)<br>[SoundManagerSubsystem.h](Source/CompanyGrowthRenewal/Public/Manager/SoundManagerSubsystem.h) |
| **DataTable Pipeline** | 생성자 로드 → 초기화 캐시 → 타입별 Getter → 빈 값과 경고 | [TableManagerSubsystem.h](Source/CompanyGrowthRenewal/Private/Manager/TableManagerSubsystem.h)<br>[TableManagerSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/TableManagerSubsystem.cpp)<br>[CSV samples](DataImport/Samples) |
| **CommonUI Stack** | <code>EWidgetType → DT_WidgetClass → TableManager → Stack Push</code> | [UIBase.cpp](Source/CompanyGrowthRenewal/Private/UI/UIBase.cpp)<br>[UIManagerSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/UIManagerSubsystem.cpp) |
| **Save & Offline** | 로드 가드, 지연 저장, SaveData 집계와 오프라인 결과 전달 | [SaveLoadManager.cpp](Source/CompanyGrowthRenewal/Private/Manager/SaveLoadManager.cpp)<br>[GameSaveData.h](Source/CompanyGrowthRenewal/Public/Data/GameSaveData.h)<br>[Round-trip test](Source/CompanyGrowthRenewal/Private/Tests/OfficeExteriorSaveRoundTripTests.cpp) |
| **Input & Camera** | PC 가속 이동·모바일 드래그·줌·회전·포커싱 상태 전이 | [PlayerCamera.cpp](Source/CompanyGrowthRenewal/Private/Player/PlayerCamera.cpp)<br>[MovementInputHandler.cpp](Source/CompanyGrowthRenewal/Private/Player/Components/MovementInputHandler.cpp)<br>[InputTypeManager.cpp](Source/CompanyGrowthRenewal/Private/Player/InputTypeManager.cpp) |
| **Firebase Backend** | 인증·재화·아이템·채팅·랭킹·도시 방문 요청과 재전송·오류 처리 | [FirebaseAuthSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/FirebaseAuthSubsystem.cpp)<br>[CloudEconomySubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/CloudEconomySubsystem.cpp)<br>[RankingManagerSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/RankingManagerSubsystem.cpp)<br>[ChatManagerSubsystem.cpp](Source/CompanyGrowthRenewal/Private/Manager/ChatManagerSubsystem.cpp) |
| **Tests & Tools** | 상태 불변식, 밸런스, 렌더링 A/B와 C++·문서 동기화 자동화 | [Atomic commit rules](Source/CompanyGrowthRenewal/Private/Tests/TutorialMissionAtomicCommitRulesTests.cpp)<br>[Balance assertions](Tools/Balance/verify/assertions.js)<br>[Cheat doc guard](Tools/CheatDoc/verify_cheat_docs.py) |
| **Engineering Playbooks** | 반복 실패를 코드 수정으로 끝내지 않고 재발 방지 규칙으로 전환 | [Capabilities map](docs/07_Reference/CAPABILITIES_MAP.md)<br>[UI playbook](docs/05_UI/UI_CREATION_PLAYBOOK.md)<br>[Backend playbook](docs/01_Systems/Backend/BACKEND_PLAYBOOK.md) |

<a id="troubleshooting"></a>

## 6. Troubleshooting

| 대표 사례 | 조사와 선택 | 확인한 결과 |
|---|---|---|
| **저사양 실기기 프레임 저하** | Galaxy A9의 드로우 호출 내부 대기를 추적하고 ISM 숨김·픽셀 예산 진단으로 렌더링 부하의 반응을 확인했습니다. 넓은 면적의 공용 타일은 월드 투영을 유지하면서 셰이더를 단순화했고, 차량은 활성 대수와 ISM 갱신량을 줄였습니다. | GPUScene을 끈 빌드에서 RHI 스레드 **196→34ms**. 타일 에디터 컴파일 통계: 명령 **376→222**, 샘플 **12→6**. 여러 조정을 함께 적용한 최종 빌드에서 표시 간격 중앙값 **133→33.3ms**(초당 7프레임 → 30프레임 수준). |
| **여러 직원 동시 채용 시 멈춤** | 실제 직원·촬영용 캐릭터 생성, 외형 준비와 직원별 저장이 같은 프레임에 겹쳤습니다. 사진 재사용·공용 촬영·알림과 저장 묶음 처리, Tick당 한 명 준비를 적용했습니다. 사진 버퍼는 작업 스레드로 이동하고 최종 반영 시 객체·요청·직원·외형을 검사합니다. | PIE에서 **5명 준비가 서로 다른 5개 프레임**에 분산되고 모두 착석했습니다. |

[구현·문제 해결 기록](docs/TROUBLESHOOTING.md)

<a id="ai-workflow"></a>

## 7. AI 에이전트 활용 — Claude Code와 Codex

기본 아키텍처, 시스템 경계, 데이터 흐름, 완료 조건과 최종 채택·기각은 직접 결정했습니다. AI는 기존 API 탐색, 영향 범위 분석, 복수 가설 생성, 반복 구현과 독립 리뷰의 처리량을 높이는 도구로 사용했습니다.

- **Claude Code** — 긴 기능 명세를 구현 단위로 나누고, UI 흐름·UE C++·에디터 자동화 시안을 반복할 때 주로 활용했습니다.
- **Codex** — 저장소 전체의 기존 구현과 영향 범위를 감사하고, 구현 뒤 독립 리뷰·빌드·테스트·쿠킹·발행 결과를 검증할 때 주로 활용했습니다.

두 도구의 역할을 완전히 고정하지는 않았습니다. 같은 SOT와 체크리스트 아래 탐색·구현·검토에 투입하고, 결과의 채택 여부는 측정과 검증으로 결정했습니다.

~~~text
직접 정의한 제약·SOT·완료 조건
→ 역할별 탐색 · 설계 · 구현 · 리뷰
→ 로그와 측정값으로 가설 기각·채택
→ UBT · Automation Test · PIE · Android 실기기 검증
→ Test · Skill · Hook · Playbook으로 재발 방지
~~~

| 실제 문제 | AI로 확장한 처리량 | 직접 내린 판단과 검증 |
|---|---|---|
| **Android 야간 가독성·Shimmer** | 관련 CVar와 설정 영향 범위 탐색, A/B 캡처·지표 스크립트 작성, 독립 리뷰 병렬화 | 시간축 문제와 정지 화질을 분리하고 변수·허용 구간을 정의. Android Vulkan 동일 조건 결과로 후보를 채택·기각 |
| **Save/Load 수명주기** | 호출부·직렬화 필드의 교차 탐색, Round-trip 테스트 골격과 누락 경로 검토 | 저장 담당 범위, 로드 완료 가드와 스로틀 정책을 결정하고 코드·테스트 대칭성 확인 |
| **반복되는 구현 실수** | 기존 사고를 규칙·Hook·테스트·문서 동기화 도구로 전환하는 반복 작업 가속 | SOT와 실패 조건을 직접 정의하고, 자동 검사가 실제 누락을 차단하는지 회귀 테스트 |

측정하지 않은 시간 절감률을 주장하지 않고, 저장소에 남은 코드·테스트·검증 도구로 확인할 수 있는 활용만 기술합니다.

| 운영 증거 | 확인 위치 |
|---|---|
| Codex 프로젝트 엔지니어링 규칙 | [AGENTS.md](AGENTS.md) |
| Claude Code 역할·Hook·작업 원칙 | [CLAUDE.md](CLAUDE.md), [.claude/agents](.claude/agents), [.claude/hooks](.claude/hooks) |
| 반복 가능한 분석·리뷰 Skill | [.agents/skills](.agents/skills) |
| 개발자와 AI의 역할 분담 | [AI_WORKFLOW.md](docs/AI_WORKFLOW.md) |

<a id="repository-scope"></a>

## 8. Repository Scope

<details>
<summary><strong>포함·제외 범위와 빌드 제한 보기</strong></summary>

### Included

- 프로젝트 <code>Source</code> 전체
- C++ Automation Test 소스
- 선별한 DataTable CSV 샘플
- 밸런스·렌더링·문서 동기화 도구
- 아키텍처·UI·입력·백엔드·최적화 기술 문서
- Agent·Skill·Hook과 AI 협업 규칙

### Excluded

- <code>Content</code>, 맵, WBP·DataTable 에셋과 외부/Fab/Marketplace 에셋
- 실제 <code>Config</code>, Firebase 값과 운영 배포 주소
- Firebase 서버 구현, <code>Plugins</code>, 바이너리와 빌드·캐시 결과
- 비공개 게임 기획과 Azure Git 히스토리

<code>CompanyGrowthRenewal.uproject</code>는 UE5.4와 의존성을 설명하기 위해 포함했습니다. 실제 실행에는 공개하지 않은 콘텐츠와 <code>AsyncLoadingScreen</code>, <code>NiagaraUIRenderer</code> 등의 외부 플러그인이 필요합니다.

</details>

## Technical Documents

- [Architecture overview](docs/ARCHITECTURE.md)
- [Level & lifecycle architecture](docs/00_Core/ARCHITECTURE.md)
- [UI creation playbook](docs/05_UI/UI_CREATION_PLAYBOOK.md)
- [UI style catalog](docs/05_UI/UI_STYLE_CATALOG.md)
- [Typography rules](docs/05_UI/UI_TYPOGRAPHY.md)
- [Reusable API map](docs/07_Reference/CAPABILITIES_MAP.md)
- [Performance optimization](docs/08_Optimization/PERFORMANCE_OPTIMIZATION.md)

## Links & Notice

- Developer: **Jinhwan Lee (이진환)**
- Third-party names and images remain the property of their respective owners.
- Project-specific source and documentation: Copyright © 2025–2026 Jinhwan Lee. All rights reserved.

See [NOTICE.md](NOTICE.md) for third-party attribution and repository terms.

